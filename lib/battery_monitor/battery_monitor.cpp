#include "battery_monitor.h"

#include <math.h>

#if defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32S2) || defined(CONFIG_IDF_TARGET_ESP32S3) || \
    defined(CONFIG_IDF_TARGET_ESP32C3)
#include <driver/adc.h>
#endif

namespace {
constexpr size_t kSamplesPerReading = 8;
constexpr uint8_t kLowPercentThreshold = 15;
}  // namespace

BatteryMonitor::BatteryMonitor(int analogPin,
                               float resistorHighOhms,
                               float resistorLowOhms,
                               float emptyVoltage,
                               float fullVoltage)
    : analogPin_(analogPin) {
  if (resistorLowOhms <= 0.0f) {
    dividerScale_ = 1.0f;
  } else {
    dividerScale_ = (resistorHighOhms + resistorLowOhms) / resistorLowOhms;
  }

  if (fullVoltage <= emptyVoltage) {
    maxVoltage_ = emptyVoltage + 0.1f;
    minVoltage_ = emptyVoltage;
  } else {
    minVoltage_ = emptyVoltage;
    maxVoltage_ = fullVoltage;
  }
}

void BatteryMonitor::begin() {
  if (analogPin_ < 0) {
    initialized_ = false;
    return;
  }

#if defined(ESP32)
  analogReadResolution(12);
  adcAttachPin(analogPin_);
  analogSetPinAttenuation(analogPin_, ADC_11db);
#elif defined(ESP8266)
  analogReadResolution(10);
#else
  analogReadResolution(12);
#endif

  initialized_ = true;
}

BatterySample BatteryMonitor::sample() {
  if (!initialized_) {
    begin();
  }

  BatterySample invalid;
  invalid.available = false;

  if (!initialized_) {
    lastSample_ = invalid;
    return lastSample_;
  }

  uint32_t accumulatedMv = 0;
  size_t validSamples = 0;
  for (size_t i = 0; i < kSamplesPerReading; ++i) {
    const int millivolts = analogReadMilliVolts(analogPin_);
    if (millivolts > 0) {
      accumulatedMv += static_cast<uint32_t>(millivolts);
      ++validSamples;
    }
    delayMicroseconds(1500);
  }

  if (validSamples == 0) {
    lastSample_ = invalid;
    return lastSample_;
  }

  const float senseMv = static_cast<float>(accumulatedMv) / static_cast<float>(validSamples);
  lastSample_ = computeSample(senseMv);
  return lastSample_;
}

BatterySample BatteryMonitor::computeSample(float senseMillivolts) const {
  BatterySample result;
  result.available = true;

  const float batteryVoltage = (senseMillivolts * dividerScale_) / 1000.0f;
  result.voltage = batteryVoltage;

  const float span = maxVoltage_ - minVoltage_;
  float normalized = 0.0f;
  if (span > 0.0f) {
    normalized = (batteryVoltage - minVoltage_) / span;
  }
  normalized = constrain(normalized, 0.0f, 1.0f);
  result.percent = static_cast<uint8_t>(lroundf(normalized * 100.0f));
  result.low = result.percent <= kLowPercentThreshold;
  return result;
}
