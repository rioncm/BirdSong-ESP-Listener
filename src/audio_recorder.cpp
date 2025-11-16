#include "audio_recorder.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Client.h>
#include "esp_idf_version.h"
#include <cstring>
#include <math.h>

namespace {
#if defined(CONFIG_IDF_TARGET_ESP32C3)
  // Avoid USB/JTAG pins (GPIO18/19) on ESP32-C3; Seeed XIAO pads D2/D3/D4 map to GPIO4/5/6.
  constexpr gpio_num_t kPinI2SWS = GPIO_NUM_4;   // LRCLK
  constexpr gpio_num_t kPinI2SCK = GPIO_NUM_5;   // BCLK
  constexpr gpio_num_t kPinI2SSD = GPIO_NUM_6;   // SD
#else
  // Default mapping for ESP32-WROOM style dev kits.
  constexpr gpio_num_t kPinI2SWS = GPIO_NUM_19;   // LRCLK
  constexpr gpio_num_t kPinI2SCK = GPIO_NUM_18;   // BCLK
  constexpr gpio_num_t kPinI2SSD = GPIO_NUM_21;   // SD
#endif

  // Leave room for TLS handshake buffers so HTTPS uploads do not fail with
  // MBEDTLS_ERR_SSL_ALLOC_FAILED when the audio buffer is large.
  constexpr size_t kTlsHeapReserveBytes = 70 * 1024;

  struct RecordingQualityProfile {
    const char* id;
    uint32_t sampleRate;
    uint8_t quantizationBits;
  };

  constexpr RecordingQualityProfile kQualityProfiles[] = {
      {"good", 8000, 8},
      {"better", 12000, 12},
      {"best", 16000, 16},
  };

  const RecordingQualityProfile& profileForQuality(const String& id) {
    for (const auto& profile : kQualityProfiles) {
      if (id.equalsIgnoreCase(profile.id)) {
        return profile;
      }
    }
    return kQualityProfiles[sizeof(kQualityProfiles) / sizeof(kQualityProfiles[0]) - 1];
  }
}  // namespace

AudioRecorder::AudioRecorder() = default;

void AudioRecorder::begin(DeviceSettings* settings) {
  if (!settings) {
    Serial.println("WARN: AudioRecorder::begin called without settings.");
    return;
  }

  settings_ = settings;
  buffer_.reset();
  cachedUploadUrlValid_ = false;
  cachedUploadSource_.clear();
  plannedSamples_ = 0;
  plannedSeconds_ = 0.0;
  targetSamples_ = 0;
  capturedSamples_ = 0;
  bufferCapacity_ = 0;
  scheduleDirty_ = false;
  wasConnected_ = false;
  lastUploadSuccessMs_ = 0;
  phase_ = Phase::kIdle;
  nextStartMs_ = millis();
  settings_->recordQuality = sanitizeRecordQuality(settings_->recordQuality);
  applyRecordingQuality(false);
  initI2S();
  applyRecordingQuality(true);
}

void AudioRecorder::onSettingsChanged() {
  scheduleDirty_ = true;
  cachedUploadUrlValid_ = false;
  cachedUploadSource_.clear();
  if (settings_) {
    settings_->recordQuality = sanitizeRecordQuality(settings_->recordQuality);
    applyRecordingQuality(true);
  }
}

void AudioRecorder::loop(bool wifiConnected) {
  if (!settings_) {
    return;
  }

  if (!wifiConnected) {
    if (phase_ != Phase::kIdle) {
      Serial.println("Recorder: Wi-Fi unavailable, resetting state.");
      phase_ = Phase::kIdle;
      capturedSamples_ = 0;
      targetSamples_ = 0;
    }
    nextStartMs_ = millis();
    wasConnected_ = false;
    delay(100);
    return;
  }

  if (!wasConnected_ && wifiConnected) {
    nextStartMs_ = millis();
  }
  wasConnected_ = true;

  if (scheduleDirty_ && phase_ == Phase::kIdle) {
    scheduleDirty_ = false;
    applyRecordingQuality(true);
    nextStartMs_ = millis();
  }

  switch (phase_) {
    case Phase::kIdle: {
      if (nextStartMs_ == 0) {
        nextStartMs_ = millis();
      }
      if (millis() < nextStartMs_) {
        break;
      }

      size_t requestedSamples = plannedSamples_;
      if (requestedSamples == 0) {
        scheduleDirty_ = true;
        nextStartMs_ = millis() + 1000;
        break;
      }

      size_t allocatedSamples = requestedSamples;
      if (!ensureRecorderBuffer(requestedSamples, &allocatedSamples)) {
        scheduleDirty_ = true;
        nextStartMs_ = millis() + 5000;
        break;
      }

      if (allocatedSamples != plannedSamples_) {
        plannedSamples_ = allocatedSamples;
        plannedSeconds_ =
            static_cast<double>(plannedSamples_) / static_cast<double>(sampleRateHz_ ? sampleRateHz_ : 1);
        settings_->recordLengthSec = static_cast<uint32_t>(plannedSeconds_ + 0.5);
      }

      targetSamples_ = allocatedSamples;
      capturedSamples_ = 0;
      recordingStartMs_ = millis();
      phase_ = Phase::kRecording;

      const double recordSeconds = static_cast<double>(allocatedSamples) / static_cast<double>(sampleRateHz_);
      Serial.printf("Recorder: starting capture (%.2fs actual, quality %s @ %lu Hz, %u samples)\n",
                    recordSeconds,
                    settings_->recordQuality.c_str(),
                    static_cast<unsigned long>(sampleRateHz_),
                    static_cast<unsigned>(allocatedSamples));
      break;
    }

    case Phase::kRecording: {
      const size_t remaining = (targetSamples_ > capturedSamples_) ? (targetSamples_ - capturedSamples_) : 0;
      if (remaining == 0) {
        phase_ = Phase::kUploading;
        break;
      }

      const size_t framesToRequest = (remaining < kSamplesPerBatch) ? remaining : kSamplesPerBatch;
      size_t bytesRead = 0;
      const esp_err_t status =
          i2s_read(kI2SPort, reinterpret_cast<void*>(rawSamples_.data()), framesToRequest * sizeof(rawSamples_[0]),
                   &bytesRead, pdMS_TO_TICKS(1000));

      if (status != ESP_OK) {
        Serial.printf("WARN: i2s_read failed (err=%d)\n", static_cast<int>(status));
        delay(100);
        break;
      }

      const size_t framesRead = bytesRead / sizeof(rawSamples_[0]);
      if (framesRead == 0) {
        break;
      }

      for (size_t i = 0; i < framesRead && capturedSamples_ < targetSamples_; ++i) {
        int16_t sample = normalizeSample(rawSamples_[i]);
        buffer_[capturedSamples_++] = quantizeSample(sample);
      }

      if (capturedSamples_ >= targetSamples_) {
        const unsigned long elapsedMs = millis() - recordingStartMs_;
        const SampleStats stats = analyzeSamples16(buffer_.get(), capturedSamples_);
        Serial.printf("Recorder: capture complete (%u samples in %lu ms). min=%d max=%d p2p=%d avg=%d zeroCross=%u\n",
                      static_cast<unsigned>(stats.samplesRead),
                      elapsedMs,
                      static_cast<int>(stats.minSample),
                      static_cast<int>(stats.maxSample),
                      static_cast<int>(stats.peakToPeak),
                      static_cast<int>(stats.average),
                      static_cast<unsigned>(stats.zeroCrossings));
        printSamplePreview16(buffer_.get(), capturedSamples_);
        phase_ = Phase::kUploading;
      }
      break;
    }

    case Phase::kUploading: {
      if (!buffer_) {
        Serial.println("WARN: Recorder buffer missing; skipping upload.");
        nextStartMs_ = millis() + 5000;
        phase_ = Phase::kIdle;
        break;
      }

      const bool success = uploadRecording(buffer_.get(), capturedSamples_);
      const unsigned long configuredIntervalSec =
          (settings_->recordIntervalSec < settings_->recordLengthSec) ? settings_->recordLengthSec
                                                                      : settings_->recordIntervalSec;
      const unsigned long safeIntervalSec = (configuredIntervalSec == 0) ? 1UL : configuredIntervalSec;
      const unsigned long intervalMs = safeIntervalSec * 1000UL;
      const unsigned long fallbackMs = 10000UL;
      const unsigned long delayMs = success ? intervalMs : fallbackMs;

      if (success) {
        lastUploadSuccessMs_ = millis();
        Serial.println("Recorder: upload successful.");
      } else {
        Serial.println("WARN: Recorder upload failed; will retry after short delay.");
      }

      Serial.printf("Recorder: next capture in %.1f s\n", static_cast<double>(delayMs) / 1000.0);

      nextStartMs_ = millis() + delayMs;
      capturedSamples_ = 0;
      targetSamples_ = 0;
      phase_ = Phase::kIdle;
      break;
    }
  }

  delay(5);
}

AudioRecorder::RuntimeStatus AudioRecorder::runtimeStatus() const {
  RuntimeStatus status{};
  switch (phase_) {
    case Phase::kIdle:
      status.phase = "idle";
      break;
    case Phase::kRecording:
      status.phase = "recording";
      break;
    case Phase::kUploading:
      status.phase = "uploading";
      break;
  }
  status.queueDepth = 0;
  status.qualityId = activeQualityId_.isEmpty() ? kDefaultRecordQualityId : activeQualityId_.c_str();
  status.activeSeconds = plannedSeconds_;
  status.sampleRateHz = sampleRateHz_;
  if (lastUploadSuccessMs_ != 0) {
    const unsigned long now = millis();
    status.hasLastUpload = true;
    status.lastUploadSeconds =
        (now >= lastUploadSuccessMs_) ? static_cast<uint32_t>((now - lastUploadSuccessMs_) / 1000UL) : 0;
  } else {
    status.hasLastUpload = false;
    status.lastUploadSeconds = 0;
  }
  return status;
}

void AudioRecorder::initI2S() {
  const i2s_config_t config = {
      .mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX),
      .sample_rate = static_cast<int>(sampleRateHz_),
      .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
      .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
      .communication_format = static_cast<i2s_comm_format_t>(I2S_COMM_FORMAT_STAND_I2S),
      .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
      .dma_buf_count = 4,
      .dma_buf_len = 256,
      .use_apll = false,
      .tx_desc_auto_clear = false,
      .fixed_mclk = 0};

  i2s_pin_config_t pinConfig = {};
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(4, 4, 0)
  pinConfig.mck_io_num = I2S_PIN_NO_CHANGE;
#endif
  pinConfig.bck_io_num = kPinI2SCK;
  pinConfig.ws_io_num = kPinI2SWS;
  pinConfig.data_out_num = I2S_PIN_NO_CHANGE;
  pinConfig.data_in_num = kPinI2SSD;

  esp_err_t status = i2s_driver_install(kI2SPort, &config, 0, nullptr);
  if (status != ESP_OK) {
    panic("i2s_driver_install failed", status);
  }

  status = i2s_set_pin(kI2SPort, &pinConfig);
  if (status != ESP_OK) {
    panic("i2s_set_pin failed", status);
  }

  status = i2s_set_clk(kI2SPort, sampleRateHz_, I2S_BITS_PER_SAMPLE_32BIT, I2S_CHANNEL_MONO);
  if (status != ESP_OK) {
    panic("i2s_set_clk failed", status);
  }

  i2s_zero_dma_buffer(kI2SPort);
  i2sConfigured_ = true;
}

[[noreturn]] void AudioRecorder::panic(const char* message, esp_err_t err) const {
  Serial.printf("FATAL: %s (err=%d)\n", message, static_cast<int>(err));
  while (true) {
    delay(1000);
  }
}

bool AudioRecorder::ensureRecorderBuffer(size_t requestedSamples, size_t* providedSamples) {
  if (requestedSamples == 0) {
    return false;
  }

  const size_t currentCapacity = bufferCapacity_;
  if (buffer_ && currentCapacity >= requestedSamples) {
    if (providedSamples) {
      *providedSamples = requestedSamples;
    }
    return true;
  }

  size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  size_t largestInternal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (largestInternal > largest) {
    largest = largestInternal;
  }
  size_t largestDefault = heap_caps_get_largest_free_block(MALLOC_CAP_DEFAULT);
  if (largestDefault > largest) {
    largest = largestDefault;
  }

  if (largest > kTlsHeapReserveBytes) {
    largest -= kTlsHeapReserveBytes;
  } else {
    largest = 0;
  }

  size_t maxSamples = largest / sizeof(int16_t);
  if (currentCapacity > maxSamples) {
    maxSamples = currentCapacity;
  }

  if (maxSamples == 0) {
    Serial.println("WARN: Insufficient memory for audio buffer after reserving TLS heap. Reduce record length.");
    return false;
  }

  size_t targetSamples = requestedSamples;
  if (targetSamples > maxSamples) {
    static size_t lastWarnRequested = 0;
    static size_t lastWarnProvided = 0;
    if (requestedSamples != lastWarnRequested || maxSamples != lastWarnProvided) {
      const double requestedSeconds =
          (sampleRateHz_ == 0) ? 0.0 : static_cast<double>(requestedSamples) / static_cast<double>(sampleRateHz_);
      const double actualSeconds =
          (sampleRateHz_ == 0) ? 0.0 : static_cast<double>(maxSamples) / static_cast<double>(sampleRateHz_);
      Serial.printf("WARN: Memory limit reduced capture from %.2f s to %.2f s (samples %u -> %u).\n",
                    requestedSeconds,
                    actualSeconds,
                    static_cast<unsigned>(requestedSamples),
                    static_cast<unsigned>(maxSamples));
      lastWarnRequested = requestedSamples;
      lastWarnProvided = maxSamples;
    }
    targetSamples = maxSamples;
  }

  if (buffer_ && currentCapacity >= targetSamples) {
    if (providedSamples) {
      *providedSamples = targetSamples;
    }
    return true;
  }

  const size_t requiredBytes = targetSamples * sizeof(int16_t);
  int16_t* raw = static_cast<int16_t*>(heap_caps_malloc(requiredBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!raw) {
    raw = static_cast<int16_t*>(heap_caps_malloc(requiredBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
  if (!raw) {
    raw = static_cast<int16_t*>(heap_caps_malloc(requiredBytes, MALLOC_CAP_DEFAULT));
  }
  if (!raw) {
    Serial.printf("WARN: Unable to allocate recording buffer (%u bytes). Reduce record length or enable PSRAM.\n",
                  static_cast<unsigned>(requiredBytes));
    return false;
  }

  buffer_.reset(raw);
  bufferCapacity_ = targetSamples;
  if (providedSamples) {
    *providedSamples = targetSamples;
  }
  return true;
}

void AudioRecorder::applyRecordingQuality(bool allowClockUpdate) {
  if (!settings_) {
    return;
  }
  const char* normalized = sanitizeRecordQuality(settings_->recordQuality);
  settings_->recordQuality = normalized;
  const RecordingQualityProfile& profile = profileForQuality(settings_->recordQuality);
  const bool sampleRateChanged = sampleRateHz_ != profile.sampleRate;
  sampleRateHz_ = profile.sampleRate;
  quantizationBits_ = profile.quantizationBits;
  quantizationShift_ = (quantizationBits_ >= 16) ? 0 : (16 - quantizationBits_);
  activeQualityId_ = profile.id;
  updateCapturePlan();

  if (allowClockUpdate && i2sConfigured_ && sampleRateChanged) {
    esp_err_t status = i2s_set_clk(kI2SPort, sampleRateHz_, I2S_BITS_PER_SAMPLE_32BIT, I2S_CHANNEL_MONO);
    if (status != ESP_OK) {
      panic("i2s_set_clk failed", status);
    }
    i2s_zero_dma_buffer(kI2SPort);
  }
}

void AudioRecorder::updateCapturePlan() {
  if (!settings_) {
    plannedSamples_ = 0;
    plannedSeconds_ = 0.0;
    return;
  }
  const size_t maxSamples = static_cast<size_t>(sampleRateHz_) * kMaxCaptureSeconds;
  size_t allocatedSamples = maxSamples;
  if (!ensureRecorderBuffer(maxSamples, &allocatedSamples)) {
    plannedSamples_ = 0;
    plannedSeconds_ = 0.0;
    settings_->recordLengthSec = 0;
    return;
  }

  plannedSamples_ = allocatedSamples;
  plannedSeconds_ =
      (sampleRateHz_ == 0) ? 0.0 : static_cast<double>(plannedSamples_) / static_cast<double>(sampleRateHz_);
  settings_->recordLengthSec = static_cast<uint32_t>(plannedSeconds_ + 0.5);
  settings_->recordIntervalSec = clampRecordInterval(settings_->recordIntervalSec);
  if (settings_->recordIntervalSec < settings_->recordLengthSec) {
    settings_->recordIntervalSec = clampRecordInterval(settings_->recordLengthSec);
  }
}

int16_t AudioRecorder::quantizeSample(int16_t sample) const {
  if (quantizationShift_ == 0) {
    return sample;
  }
  const int16_t shifted = sample >> quantizationShift_;
  return shifted << quantizationShift_;
}

AudioRecorder::SampleStats AudioRecorder::analyzeSamples16(const int16_t* samples, size_t count) const {
  if (!samples || count == 0) {
    return {0, 0, 0, 0, 0, 0};
  }

  int16_t minSample = samples[0];
  int16_t maxSample = samples[0];
  int64_t sum = samples[0];
  uint32_t zeroCrossings = 0;
  int16_t previous = samples[0];

  for (size_t i = 1; i < count; ++i) {
    const int16_t sample = samples[i];
    if ((sample >= 0 && previous < 0) || (sample < 0 && previous >= 0)) {
      ++zeroCrossings;
    }
    previous = sample;

    if (sample < minSample) {
      minSample = sample;
    }
    if (sample > maxSample) {
      maxSample = sample;
    }
    sum += sample;
  }

  const int16_t average = static_cast<int16_t>(sum / static_cast<int64_t>(count));
  const int16_t peakToPeak = maxSample - minSample;

  return {minSample, maxSample, peakToPeak, average, zeroCrossings, count};
}

void AudioRecorder::printSamplePreview16(const int16_t* samples, size_t count) const {
  const size_t previewCount = (count < 16) ? count : 16;
  Serial.print("Preview[");
  for (size_t i = 0; i < previewCount; ++i) {
    Serial.printf("%d", samples[i]);
    if (i + 1 < previewCount) {
      Serial.print(", ");
    }
  }
  Serial.println("]");
}

void AudioRecorder::writeWavHeader(uint8_t* dst, size_t sampleCount) const {
  if (!dst) {
    return;
  }

  const uint16_t channels = 1;
  const uint16_t bitsPerSample = 16;
  const uint16_t blockAlign = channels * (bitsPerSample / 8);
  const uint32_t byteRate = sampleRateHz_ * blockAlign;
  const uint32_t dataSize = static_cast<uint32_t>(sampleCount * sizeof(int16_t));

  auto write32 = [](uint8_t* dest, uint32_t value) {
    dest[0] = static_cast<uint8_t>(value & 0xFF);
    dest[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
    dest[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
    dest[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
  };

  memcpy(dst, "RIFF", 4);
  write32(dst + 4, 36 + dataSize);
  memcpy(dst + 8, "WAVE", 4);
  memcpy(dst + 12, "fmt ", 4);
  write32(dst + 16, 16);
  dst[20] = 1;
  dst[21] = 0;
  dst[22] = static_cast<uint8_t>(channels & 0xFF);
  dst[23] = static_cast<uint8_t>((channels >> 8) & 0xFF);
  write32(dst + 24, static_cast<uint32_t>(sampleRateHz_));
  write32(dst + 28, byteRate);
  dst[32] = static_cast<uint8_t>(blockAlign & 0xFF);
  dst[33] = static_cast<uint8_t>((blockAlign >> 8) & 0xFF);
  dst[34] = static_cast<uint8_t>(bitsPerSample & 0xFF);
  dst[35] = static_cast<uint8_t>((bitsPerSample >> 8) & 0xFF);
  memcpy(dst + 36, "data", 4);
  write32(dst + 40, dataSize);
}

bool AudioRecorder::shouldIncludeCoordinate(double value) const {
  return fabs(value) > 0.000001;
}

String AudioRecorder::determineMicrophoneId() const {
  if (settings_ && !settings_->mdnsHost.isEmpty()) {
    return settings_->mdnsHost;
  }

  String mac = WiFi.macAddress();
  mac.replace(":", "");
  mac.toLowerCase();
  return mac;
}

bool AudioRecorder::parseHttpUrl(const String& url, HttpUrl* out) const {
  if (!out) {
    return false;
  }
  if (!url.startsWith("http://") && !url.startsWith("https://")) {
    Serial.println("WARN: Recording upload only supports http:// or https:// URLs.");
    return false;
  }

  const bool secure = url.startsWith("https://");
  const size_t schemeLen = secure ? strlen("https://") : strlen("http://");
  const int slashIndex = url.indexOf('/', schemeLen);
  const String hostPort = (slashIndex >= 0) ? url.substring(schemeLen, slashIndex) : url.substring(schemeLen);
  const String path = (slashIndex >= 0) ? url.substring(slashIndex) : String('/');

  int colonIndex = hostPort.indexOf(':');
  String host;
  uint16_t port = secure ? 443 : 80;
  if (colonIndex >= 0) {
    host = hostPort.substring(0, colonIndex);
    port = static_cast<uint16_t>(hostPort.substring(colonIndex + 1).toInt());
    if (port == 0) {
      port = secure ? 443 : 80;
    }
  } else {
    host = hostPort;
  }

  if (host.isEmpty()) {
    Serial.println("WARN: Unable to parse host from BirdSong URL.");
    return false;
  }

  out->host = host;
  out->port = port;
  out->path = path;
  out->secure = secure;
  return true;
}

bool AudioRecorder::probeRedirect(HttpUrl* url) const {
  if (!url || url->host.isEmpty()) {
    return false;
  }
  if (url->secure) {
    return false;
  }

  WiFiClient plainClient;
  if (!plainClient.connect(url->host.c_str(), url->port)) {
    return false;
  }

  plainClient.printf("HEAD %s HTTP/1.1\r\n", url->path.c_str());
  plainClient.printf("Host: %s\r\n", url->host.c_str());
  plainClient.print("User-Agent: BirdSongEar/1.0\r\n");
  plainClient.print("Connection: close\r\n\r\n");

  const unsigned long waitStart = millis();
  while (plainClient.connected() && !plainClient.available() && (millis() - waitStart) < 5000UL) {
    delay(10);
  }

  if (!plainClient.available()) {
    plainClient.stop();
    return false;
  }

  String statusLine = plainClient.readStringUntil('\n');
  statusLine.trim();
  int statusCode = -1;
  if (statusLine.startsWith("HTTP/1.")) {
    const int firstSpace = statusLine.indexOf(' ');
    const int secondSpace = statusLine.indexOf(' ', firstSpace + 1);
    if (firstSpace > 0) {
      const String codeStr =
          (secondSpace > firstSpace) ? statusLine.substring(firstSpace + 1, secondSpace)
                                     : statusLine.substring(firstSpace + 1);
      statusCode = codeStr.toInt();
    }
  }

  String redirectLocation;
  while (plainClient.available()) {
    String line = plainClient.readStringUntil('\n');
    if (line.length() <= 2 && (line == "\r" || line == "")) {
      break;
    }
    String trimmed = line;
    trimmed.trim();
    if (trimmed.startsWith("Location:")) {
      redirectLocation = trimmed.substring(strlen("Location:"));
      redirectLocation.trim();
    }
  }

  plainClient.stop();

  if (statusCode >= 300 && statusCode < 400 && !redirectLocation.isEmpty()) {
    HttpUrl redirected;
    if (!parseHttpUrl(redirectLocation, &redirected)) {
      return false;
    }
    *url = redirected;
    Serial.printf("Recorder: following redirect to %s://%s%s\n",
                  redirected.secure ? "https" : "http",
                  redirected.host.c_str(),
                  redirected.path.c_str());
    return true;
  }

  return false;
}

bool AudioRecorder::uploadRecording(const int16_t* samples, size_t sampleCount) {
  if (!samples || sampleCount == 0) {
    Serial.println("WARN: No samples available for upload.");
    return false;
  }

  if (!settings_ || settings_->birdsongUrl.isEmpty()) {
    Serial.println("WARN: BirdSong URL not configured; skipping upload.");
    return false;
  }

  if (settings_->apiKey.isEmpty()) {
    Serial.println("WARN: API key not configured; skipping upload.");
    return false;
  }

  const String boundary = String(F("------------------------bse")) + String(millis(), HEX);

  auto makeFieldPart = [&](const char* fieldName, const String& fieldValue) -> String {
    if (fieldValue.isEmpty()) {
      return String();
    }
    String part;
    part.reserve(boundary.length() + fieldValue.length() + 64);
    part += F("--");
    part += boundary;
    part += F("\r\nContent-Disposition: form-data; name=\"");
    part += fieldName;
    part += F("\"\r\n\r\n");
    part += fieldValue;
    part += F("\r\n");
    return part;
  };

  const String microphoneId = determineMicrophoneId();
  String partId = makeFieldPart("id", microphoneId);
  String partMicrophoneId = makeFieldPart("microphone_id", microphoneId);
  String partName = makeFieldPart("name", settings_->locationName);
  String partLatitude =
      shouldIncludeCoordinate(settings_->latitude) ? makeFieldPart("latitude", String(settings_->latitude, 6))
                                                   : String();
  String partLongitude =
      shouldIncludeCoordinate(settings_->longitude) ? makeFieldPart("longitude", String(settings_->longitude, 6))
                                                    : String();

  String wavHeader;
  wavHeader.reserve(boundary.length() + 96);
  wavHeader += F("--");
  wavHeader += boundary;
  wavHeader += F("\r\nContent-Disposition: form-data; name=\"wav\"; filename=\"recording.wav\"\r\n");
  wavHeader += F("Content-Type: audio/wav\r\n\r\n");
  const String wavFooter = F("\r\n");

  String closing;
  closing.reserve(boundary.length() + 8);
  closing += F("--");
  closing += boundary;
  closing += F("--\r\n");

  const size_t wavDataBytes = sampleCount * sizeof(int16_t);
  const size_t wavHeaderBytes = 44;
  const size_t payloadSize = partId.length() + partMicrophoneId.length() + partName.length() + partLatitude.length() +
                             partLongitude.length() + wavHeader.length() + wavHeaderBytes + wavFooter.length() +
                             closing.length() + wavDataBytes;

  const bool haveCachedUrl = cachedUploadUrlValid_ && (cachedUploadSource_ == settings_->birdsongUrl);
  HttpUrl url;
  if (haveCachedUrl) {
    url = cachedUploadUrl_;
  } else {
    if (!parseHttpUrl(settings_->birdsongUrl, &url)) {
      return false;
    }
    if (!url.secure) {
      if (probeRedirect(&url)) {
        Serial.printf("Recorder: caching redirect target %s://%s%s\n",
                      url.secure ? "https" : "http",
                      url.host.c_str(),
                      url.path.c_str());
      }
    }
    cachedUploadUrl_ = url;
    cachedUploadSource_ = settings_->birdsongUrl;
    cachedUploadUrlValid_ = true;
  }

  WiFiClient plainClient;
  WiFiClientSecure secureClient;
  Client* client = nullptr;

  if (url.secure) {
    Serial.printf("Recorder: connecting to %s:%u over HTTPS\n", url.host.c_str(), static_cast<unsigned>(url.port));
    secureClient.setTimeout(20000);
    secureClient.setHandshakeTimeout(15000);
    secureClient.setInsecure();  // Accept server certificate without validation; replace with CA for production.
    client = &secureClient;
  } else {
    Serial.printf("Recorder: connecting to %s:%u over HTTP\n", url.host.c_str(), static_cast<unsigned>(url.port));
    plainClient.setTimeout(20000);
    client = &plainClient;
  }

  IPAddress resolvedIp;
  const bool haveResolvedIp = WiFi.hostByName(url.host.c_str(), resolvedIp);
  if (!haveResolvedIp) {
    Serial.printf("WARN: DNS lookup failed for %s\n", url.host.c_str());
  } else {
    Serial.printf("Recorder: %s resolved to %s\n", url.host.c_str(), resolvedIp.toString().c_str());
  }

  if (url.secure) {
    Serial.printf("Recorder: TLS SNI host set to '%s'\n", url.host.c_str());
  }

  if (url.secure) {
    Serial.printf("Recorder: free default heap before TLS connect: %u bytes\n",
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DEFAULT)));
  }

  bool connected = false;
  if (url.secure) {
    if (haveResolvedIp) {
      Serial.printf("Recorder: attempting TLS via %s with SNI '%s'\n",
                    resolvedIp.toString().c_str(),
                    url.host.c_str());
      connected = secureClient.connect(resolvedIp, url.port, url.host.c_str(), nullptr, nullptr, nullptr);
    }
    if (!connected) {
      Serial.println("Recorder: falling back to hostname-only TLS connect");
      connected = secureClient.connect(url.host.c_str(), url.port);
    }
  } else {
    connected = plainClient.connect(url.host.c_str(), url.port);
  }

  if (!client || !connected) {
    Serial.printf("WARN: Failed to connect to BirdSong host %s:%u\n", url.host.c_str(), static_cast<unsigned>(url.port));
    if (url.secure) {
      char err[64];
      if (secureClient.lastError(err, sizeof(err)) != 0) {
        Serial.printf("TLS last error: %s\n", err);
      }
    }
    return false;
  }

  if (url.secure) {
    Serial.printf("Recorder: TLS session established with SNI '%s'\n", url.host.c_str());
  }

  uint8_t wavHeaderBytesBuf[44];
  writeWavHeader(wavHeaderBytesBuf, sampleCount);

  Serial.printf("Uploading %u bytes (audio %u bytes) to %s\n",
                static_cast<unsigned>(payloadSize),
                static_cast<unsigned>(wavDataBytes),
                settings_->birdsongUrl.c_str());

  client->printf("POST %s HTTP/1.1\r\n", url.path.c_str());
  client->printf("Host: %s\r\n", url.host.c_str());
  client->print("User-Agent: BirdSongEar/1.0\r\n");
  client->print("Accept: application/json\r\n");
  client->printf("Content-Type: multipart/form-data; boundary=%s\r\n", boundary.c_str());
  client->printf("%s: %s\r\n", kApiKeyHeaderName, settings_->apiKey.c_str());
  client->print("Connection: close\r\n");
  client->printf("Content-Length: %u\r\n\r\n", static_cast<unsigned>(payloadSize));

  auto writeString = [&](const String& value) {
    if (!value.isEmpty()) {
      client->print(value);
    }
  };

  writeString(partId);
  writeString(partMicrophoneId);
  writeString(partName);
  writeString(partLatitude);
  writeString(partLongitude);
  writeString(wavHeader);
  
  if (client->write(wavHeaderBytesBuf, sizeof(wavHeaderBytesBuf)) != sizeof(wavHeaderBytesBuf)) {
    Serial.println("WARN: Failed to write WAV header");
    client->stop();
    return false;
  }
  
  // Write audio data in chunks to avoid buffer overflow and connection reset
  constexpr size_t kChunkSize = 4096;  // 4KB chunks - safe for ESP32 WiFiClient
  const uint8_t* audioPtr = reinterpret_cast<const uint8_t*>(samples);
  size_t remaining = wavDataBytes;
  size_t offset = 0;
  
  while (remaining > 0) {
    const size_t toWrite = (remaining < kChunkSize) ? remaining : kChunkSize;
    const size_t written = client->write(audioPtr + offset, toWrite);
    
    if (written != toWrite) {
      Serial.printf("WARN: Failed to write audio chunk (wrote %u of %u bytes at offset %u)\n",
                    static_cast<unsigned>(written),
                    static_cast<unsigned>(toWrite),
                    static_cast<unsigned>(offset));
      client->stop();
      return false;
    }
    
    offset += written;
    remaining -= written;
    
    // Small delay to allow WiFi stack to process
    if (remaining > 0) {
      delay(1);
    }
  }
  
  writeString(wavFooter);
  writeString(closing);

  client->flush();

  const unsigned long waitStart = millis();
  const unsigned long responseTimeoutMs = 20000UL;
  while (client->connected() && !client->available() && (millis() - waitStart) < responseTimeoutMs) {
    delay(10);
  }

  if (!client->available()) {
    Serial.println("WARN: No response from server after upload.");
    client->stop();
    return false;
  }

  String statusLine = client->readStringUntil('\n');
  statusLine.trim();
  int statusCode = -1;
  if (statusLine.startsWith("HTTP/1.")) {
    const int firstSpace = statusLine.indexOf(' ');
    const int secondSpace = statusLine.indexOf(' ', firstSpace + 1);
    if (firstSpace > 0) {
      const String codeStr =
          (secondSpace > firstSpace) ? statusLine.substring(firstSpace + 1, secondSpace)
                                     : statusLine.substring(firstSpace + 1);
      statusCode = codeStr.toInt();
    }
  }

  while (client->available()) {
    String line = client->readStringUntil('\n');
    if (line.length() <= 2 && (line == "\r" || line == "")) {
      break;
    }
  }

  String responsePayload;
  while (client->available()) {
    responsePayload += client->readString();
  }
  client->stop();

  if (statusCode < 0) {
    Serial.printf("WARN: Failed to parse HTTP response: %s\n", statusLine.c_str());
    return false;
  }

  if (!responsePayload.isEmpty()) {
    Serial.printf("Response: %s\n", responsePayload.c_str());
  }

  Serial.printf("Upload status: %d\n", statusCode);
  return statusCode >= 200 && statusCode < 300;
}
