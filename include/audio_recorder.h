#pragma once

#include <Arduino.h>
#include <array>
#include <memory>

#include "driver/i2s.h"
#include <esp_heap_caps.h>

#include "settings.h"

class AudioRecorder {
 public:
  AudioRecorder();

  void begin(DeviceSettings* settings);
  void onSettingsChanged();
  void loop(bool wifiConnected);

  struct RuntimeStatus {
    const char* phase;
    bool hasLastUpload;
    uint32_t lastUploadSeconds;
    size_t queueDepth;
    const char* qualityId;
    double activeSeconds;
    uint32_t sampleRateHz;
  };
  RuntimeStatus runtimeStatus() const;

 private:
  static constexpr i2s_port_t kI2SPort = I2S_NUM_0;
  static constexpr size_t kSamplesPerBatch = 1024;
  static constexpr const char* kApiKeyHeaderName = "X-API-Key";
  static constexpr uint32_t kMaxCaptureSeconds = 30;

  enum class Phase {
    kIdle,
    kRecording,
    kUploading
  };

  struct SampleStats {
    int16_t minSample;
    int16_t maxSample;
    int16_t peakToPeak;
    int16_t average;
    uint32_t zeroCrossings;
    size_t samplesRead;
  };

  template <typename T>
  struct EspArrayDeleter {
    void operator()(T* ptr) const { heap_caps_free(ptr); }
  };

  template <typename T>
  using EspArrayPtr = std::unique_ptr<T[], EspArrayDeleter<T>>;

  struct HttpUrl {
    String host;
    uint16_t port;
    String path;
    bool secure = false;
  };

  void initI2S();
  void applyRecordingQuality(bool allowClockUpdate);
  void updateCapturePlan();
  int16_t quantizeSample(int16_t sample) const;
  [[noreturn]] void panic(const char* message, esp_err_t err) const;
  bool ensureRecorderBuffer(size_t requestedSamples, size_t* providedSamples);
  static inline int16_t normalizeSample(int32_t raw) { return static_cast<int16_t>(raw >> 11); }
  SampleStats analyzeSamples16(const int16_t* samples, size_t count) const;
  void printSamplePreview16(const int16_t* samples, size_t count) const;
  void writeWavHeader(uint8_t* dst, size_t sampleCount) const;
  bool uploadRecording(const int16_t* samples, size_t sampleCount);
  String determineMicrophoneId() const;
  bool shouldIncludeCoordinate(double value) const;
  bool parseHttpUrl(const String& url, HttpUrl* out) const;
  bool probeRedirect(HttpUrl* url) const;

  DeviceSettings* settings_ = nullptr;
  Phase phase_ = Phase::kIdle;
  unsigned long nextStartMs_ = 0;
  unsigned long recordingStartMs_ = 0;
  size_t targetSamples_ = 0;
  size_t capturedSamples_ = 0;
  EspArrayPtr<int16_t> buffer_;
  size_t bufferCapacity_ = 0;
  bool scheduleDirty_ = false;
  bool wasConnected_ = false;
  unsigned long lastUploadSuccessMs_ = 0;
  std::array<int32_t, kSamplesPerBatch> rawSamples_{};
  bool cachedUploadUrlValid_ = false;
  HttpUrl cachedUploadUrl_;
  String cachedUploadSource_;
  uint32_t sampleRateHz_ = 16000;
  uint8_t quantizationBits_ = 16;
  uint8_t quantizationShift_ = 0;
  size_t plannedSamples_ = 0;
  double plannedSeconds_ = 0.0;
  bool i2sConfigured_ = false;
  String activeQualityId_;
};
