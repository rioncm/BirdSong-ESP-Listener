#pragma once

#include <Arduino.h>

struct DeviceSettings {
  String birdsongUrl;
  uint32_t recordLengthSec;
  uint32_t recordIntervalSec;
  String recordQuality;
  String mdnsHost;
  String apiKey;
  String locationName;
  double latitude;
  double longitude;
};

constexpr uint32_t kRecordIntervalMinSec = 30;
constexpr uint32_t kRecordIntervalMaxSec = 120;
constexpr uint32_t kRecordIntervalStepSec = 15;
constexpr const char* kDefaultRecordQualityId = "best";

bool loadDeviceSettings(DeviceSettings* settings);
bool saveDeviceSettings(const DeviceSettings& settings);
void applyDefaultDeviceSettings(DeviceSettings* settings);
String sanitizeHostname(const String& name);
const char* sanitizeRecordQuality(const String& qualityId);
uint32_t clampRecordInterval(uint32_t seconds);
