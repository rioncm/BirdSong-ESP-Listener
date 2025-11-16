#pragma once

#include <Arduino.h>

struct DeviceSettings;

class WifiProvisioner {
 public:
  void begin();
  void loop();
  bool isConnected() const;
  bool portalActive() const;
  String connectedSsid() const;
  void attachSettings(DeviceSettings* settings, void (*onSettingsChanged)(const DeviceSettings&));

 private:
  void ensureServer();
  void startPortal();
  void stopPortal();
  void tryConnect();
  void loadCredentials();
  void storeCredentials(const String& ssid, const String& password);
  void configureServerRoutes();
  void handleApiStatus();
  void handleApiSettingsGet();
  void handleApiSettingsPost();
  void handleApiWifiPost();
  void handleSpaRequest();
  void markSetupComplete();
  void handleRoot();
  void handleWifiForm();
  void handleWifiSubmit();
  void handleSettingsForm();
  void handleSettingsSubmit();

  String ssid_;
  String password_;
  bool portalActive_ = false;
  bool connectionRequested_ = false;
  bool hasCredentials_ = false;
  bool setupComplete_ = false;
  unsigned long connectStartMs_ = 0;
  bool awaitingConnection_ = false;
  bool serverStarted_ = false;
  DeviceSettings* settings_ = nullptr;
  void (*settingsChangedCallback_)(const DeviceSettings&) = nullptr;
  uint8_t retryCount_ = 0;
  unsigned long nextRetryRequestMs_ = 0;
  unsigned long portalReenableMs_ = 0;
};
