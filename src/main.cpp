#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include "audio_recorder.h"
#include "battery_monitor.h"
#include "settings.h"
#include "wifi_config.h"

WifiProvisioner gWifi;
DeviceSettings gDeviceSettings;
AudioRecorder gRecorder;
BatteryMonitor gBatteryMonitor;

namespace {
  bool mdnsActive = false;
  bool mdnsRestartPending = false;
  unsigned long lastMdnsAttemptMs = 0;

  void onSettingsChanged(const DeviceSettings& settings) {
    (void)settings;
    mdnsRestartPending = true;
    gRecorder.onSettingsChanged();
  }

  void ensureMdns() {
    if (!gWifi.isConnected()) {
      if (mdnsActive) {
        MDNS.end();
        mdnsActive = false;
      }
      mdnsRestartPending = true;
      return;
    }

    if (mdnsActive && !mdnsRestartPending) {
      return;
    }

    if (mdnsActive) {
      MDNS.end();
      mdnsActive = false;
      delay(10);
    }

    const unsigned long now = millis();
    if (!mdnsActive && mdnsRestartPending && lastMdnsAttemptMs != 0 && (now - lastMdnsAttemptMs) < 5000) {
      return;
    }

    lastMdnsAttemptMs = now;
    const String host = sanitizeHostname(gDeviceSettings.mdnsHost);
    gDeviceSettings.mdnsHost = host;

    if (!MDNS.begin(host.c_str())) {
      Serial.println("WARN: Failed to start mDNS responder.");
      mdnsRestartPending = true;
      return;
    }

    MDNS.addService("http", "tcp", 80);
    mdnsActive = true;
    mdnsRestartPending = false;
    Serial.printf("mDNS active: http://%s.local/\n", host.c_str());
  }
}  // namespace

void setup() {
  Serial.begin(115200);
  const unsigned long serialStart = millis();
  while (!Serial && (millis() - serialStart) < 2000) {
    delay(10);
  }

  Serial.println("\nBirdSongEar Mic Bring-up");
  const bool settingsLoaded = loadDeviceSettings(&gDeviceSettings);
  applyDefaultDeviceSettings(&gDeviceSettings);
  const String sanitizedHost = sanitizeHostname(gDeviceSettings.mdnsHost);
  if (sanitizedHost != gDeviceSettings.mdnsHost) {
    gDeviceSettings.mdnsHost = sanitizedHost;
    if (settingsLoaded) {
      saveDeviceSettings(gDeviceSettings);
    }
  }

  gWifi.attachSettings(&gDeviceSettings, onSettingsChanged);
  gWifi.begin();
  mdnsRestartPending = true;

  gRecorder.begin(&gDeviceSettings);
  gBatteryMonitor.begin();
  gBatteryMonitor.sample();
  Serial.println("I2S ready. Recorder standing by.");
}

void loop() {
  gWifi.loop();
  ensureMdns();
  gRecorder.loop(gWifi.isConnected());
}
