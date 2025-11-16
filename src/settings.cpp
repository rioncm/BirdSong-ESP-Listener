#include "settings.h"

#include <Preferences.h>
#include <WiFi.h>

namespace {
  Preferences prefs;
  constexpr char kNamespace[] = "bse-settings";
  constexpr char kKeyBirdUrl[] = "bird_url";
  constexpr char kKeyRecLen[] = "rec_len";
  constexpr char kKeyRecFreq[] = "rec_freq";
  constexpr char kKeyRecQuality[] = "rec_quality";
  constexpr char kKeyHost[] = "mdns_host";
  constexpr char kKeyApiKey[] = "api_key";
  constexpr char kKeyLocation[] = "location";
  constexpr char kKeyLatitude[] = "latitude";
  constexpr char kKeyLongitude[] = "longitude";
  bool prefsOpen = false;

  void ensurePrefsOpen() {
    if (!prefsOpen) {
      prefsOpen = prefs.begin(kNamespace, false);
      if (!prefsOpen) {
        Serial.println("WARN: Failed to open settings preferences.");
      }
    }
  }

  String defaultHostname() {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char suffix[7];
    snprintf(suffix, sizeof(suffix), "%02X%02X", mac[4], mac[5]);
    String host = F("birdsongear-");
    host += suffix;
    return host;
  }

}  // namespace

void applyDefaultDeviceSettings(DeviceSettings* settings) {
  if (!settings) {
    return;
  }

  if (settings->birdsongUrl.isEmpty()) {
    settings->birdsongUrl = F("https://api.birdsong.diy/remote/upload");
  }
  if (settings->recordLengthSec == 0) {
    settings->recordLengthSec = 5;
  }
  if (settings->recordIntervalSec == 0) {
    settings->recordIntervalSec = 60;
  }
  settings->recordIntervalSec = clampRecordInterval(settings->recordIntervalSec);
  if (settings->mdnsHost.isEmpty()) {
    settings->mdnsHost = defaultHostname();
  }
  if (settings->recordIntervalSec < settings->recordLengthSec) {
    settings->recordIntervalSec = settings->recordLengthSec;
  }
  settings->recordQuality = sanitizeRecordQuality(settings->recordQuality);
  if (settings->apiKey.isEmpty()) {
    settings->apiKey = "";
  }
  if (settings->locationName.isEmpty()) {
    settings->locationName = "";
  }
  if (settings->latitude < -90.0 || settings->latitude > 90.0) {
    settings->latitude = 0.0;
  }
  if (settings->longitude < -180.0 || settings->longitude > 180.0) {
    settings->longitude = 0.0;
  }
}

bool loadDeviceSettings(DeviceSettings* settings) {
  if (!settings) {
    return false;
  }

  ensurePrefsOpen();
  if (!prefsOpen) {
    applyDefaultDeviceSettings(settings);
    return false;
  }

  settings->birdsongUrl = prefs.getString(kKeyBirdUrl, "");
  settings->recordLengthSec = prefs.getUInt(kKeyRecLen, 0);
  settings->recordIntervalSec = prefs.getUInt(kKeyRecFreq, 0);
  settings->recordQuality = prefs.getString(kKeyRecQuality, "");
  settings->mdnsHost = prefs.getString(kKeyHost, "");
  settings->apiKey = prefs.getString(kKeyApiKey, "");
  settings->locationName = prefs.getString(kKeyLocation, "");
  settings->latitude = prefs.getDouble(kKeyLatitude, 0.0);
  settings->longitude = prefs.getDouble(kKeyLongitude, 0.0);

  applyDefaultDeviceSettings(settings);
  return true;
}

bool saveDeviceSettings(const DeviceSettings& settings) {
  ensurePrefsOpen();
  if (!prefsOpen) {
    return false;
  }

  prefs.putString(kKeyBirdUrl, settings.birdsongUrl);
  prefs.putUInt(kKeyRecLen, settings.recordLengthSec);
  prefs.putUInt(kKeyRecFreq, settings.recordIntervalSec);
  prefs.putString(kKeyRecQuality, settings.recordQuality);
  prefs.putString(kKeyHost, settings.mdnsHost);
  prefs.putString(kKeyApiKey, settings.apiKey);
  prefs.putString(kKeyLocation, settings.locationName);
  prefs.putDouble(kKeyLatitude, settings.latitude);
  prefs.putDouble(kKeyLongitude, settings.longitude);
  return true;
}

String sanitizeHostname(const String& name) {
  if (name.isEmpty()) {
    return "";
  }

  String sanitized = name;
  sanitized.toLowerCase();

  for (size_t i = 0; i < sanitized.length(); ++i) {
    char c = sanitized.charAt(i);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') {
      continue;
    }

    if (c == ' ' || c == '_' || c == '.') {
      sanitized.setCharAt(i, '-');
      continue;
    }

    sanitized.remove(i, 1);
    --i;
  }

  while (sanitized.startsWith("-")) {
    sanitized.remove(0, 1);
  }
  while (sanitized.endsWith("-")) {
    sanitized.remove(sanitized.length() - 1);
  }

  if (sanitized.isEmpty()) {
    sanitized = defaultHostname();
  }

  return sanitized;
}

const char* sanitizeRecordQuality(const String& qualityId) {
  static constexpr const char* kKnownQualities[] = {"good", "better", "best"};
  if (qualityId.isEmpty()) {
    return kDefaultRecordQualityId;
  }

  for (const char* candidate : kKnownQualities) {
    if (qualityId.equalsIgnoreCase(candidate)) {
      return candidate;
    }
  }
  return kDefaultRecordQualityId;
}

uint32_t clampRecordInterval(uint32_t seconds) {
  if (seconds < kRecordIntervalMinSec) {
    seconds = kRecordIntervalMinSec;
  }
  if (seconds > kRecordIntervalMaxSec) {
    seconds = kRecordIntervalMaxSec;
  }
  const uint32_t offset = seconds - kRecordIntervalMinSec;
  const uint32_t roundedSteps = (offset + (kRecordIntervalStepSec / 2)) / kRecordIntervalStepSec;
  uint32_t result = kRecordIntervalMinSec + (roundedSteps * kRecordIntervalStepSec);
  if (result > kRecordIntervalMaxSec) {
    result = kRecordIntervalMaxSec;
  }
  return result;
}
