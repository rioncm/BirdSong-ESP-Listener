#include "wifi_config.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

#include "audio_recorder.h"
#include "battery_monitor.h"
#include "settings.h"

extern AudioRecorder gRecorder;
extern BatteryMonitor gBatteryMonitor;

namespace {
  Preferences prefs;
  WebServer server(80);
  constexpr char kPrefsNamespace[] = "bse-config";
  constexpr char kPrefsKeySsid[] = "wifi_ssid";
  constexpr char kPrefsKeyPass[] = "wifi_pass";
  constexpr char kPrefsKeySetupComplete[] = "setup_done";
  constexpr uint32_t kConnectTimeoutMs = 15000;
  constexpr unsigned long kPortalAutoResumeMs = 120000;  // 2 minutes fallback
  bool prefsOpen = false;
  bool routesConfigured = false;
  bool littleFsMounted = false;

  String htmlPage(const String& body) {
    String html = F("<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
                    "<title>BirdSongEar Setup</title>"
                    "<style>body{font-family:sans-serif;margin:2rem;}form{display:flex;flex-direction:column;max-width:320px;gap:0.75rem;}"
                    "label{display:flex;flex-direction:column;font-weight:600;}input{padding:0.5rem;font-size:1rem;}button{padding:0.6rem;font-size:1rem;}"
                    ".notice{margin-top:1rem;color:#555;}</style></head><body>");
    html += body;
    html += F("</body></html>");
    return html;
  }

  String htmlEscape(const String& input) {
    String escaped;
    escaped.reserve(input.length());
    for (size_t i = 0; i < input.length(); ++i) {
      const char c = input.charAt(i);
      switch (c) {
        case '&':
          escaped += F("&amp;");
          break;
        case '<':
          escaped += F("&lt;");
          break;
        case '>':
          escaped += F("&gt;");
          break;
        case '\'':
          escaped += F("&#39;");
          break;
        case '"':
          escaped += F("&quot;");
          break;
        default:
          escaped += c;
          break;
      }
    }
    return escaped;
  }

  String portalSsid() {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char suffix[7];
    snprintf(suffix, sizeof(suffix), "%02X%02X%02X", mac[3], mac[4], mac[5]);
    String ssid = F("BirdSongEar-Setup-");
    ssid += suffix;
    return ssid;
  }

  void sendJsonResponse(int code, const JsonDocument& doc) {
    String body;
    serializeJson(doc, body);
    server.send(code, "application/json", body);
  }

  void sendJsonError(int code, const String& message) {
    JsonDocument doc;
    doc["ok"] = false;
    doc["error"] = message;
    sendJsonResponse(code, doc);
  }

  bool ensureLittleFs() {
    if (littleFsMounted) {
      return true;
    }
    littleFsMounted = LittleFS.begin(true);
    if (!littleFsMounted) {
      Serial.println("WARN: LittleFS mount failed.");
    }
    return littleFsMounted;
  }

  String contentTypeForPath(const String& path) {
    if (path.endsWith(".html")) return "text/html";
    if (path.endsWith(".css")) return "text/css";
    if (path.endsWith(".js")) return "application/javascript";
    if (path.endsWith(".json")) return "application/json";
    if (path.endsWith(".png")) return "image/png";
    if (path.endsWith(".jpg") || path.endsWith(".jpeg")) return "image/jpeg";
    if (path.endsWith(".svg")) return "image/svg+xml";
    if (path.endsWith(".ico")) return "image/x-icon";
    if (path.endsWith(".woff")) return "font/woff";
    if (path.endsWith(".woff2")) return "font/woff2";
    return "text/plain";
  }
}  // namespace

void WifiProvisioner::attachSettings(DeviceSettings* settings, void (*onSettingsChanged)(const DeviceSettings&)) {
  settings_ = settings;
  settingsChangedCallback_ = onSettingsChanged;
}

void WifiProvisioner::begin() {
  if (!prefsOpen) {
    prefsOpen = prefs.begin(kPrefsNamespace, false);
    if (!prefsOpen) {
      Serial.println("WARN: Failed to open preferences; Wi-Fi credentials will not persist.");
    }
  }

  if (prefsOpen) {
    setupComplete_ = prefs.getBool(kPrefsKeySetupComplete, false);
  }

  ensureLittleFs();

  loadCredentials();

  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  retryCount_ = 0;
  nextRetryRequestMs_ = 0;

  if (hasCredentials_) {
    WiFi.mode(WIFI_STA);
    tryConnect();
  } else {
    startPortal();
  }
}

void WifiProvisioner::loop() {
  if (connectionRequested_) {
    connectionRequested_ = false;
    if (portalActive_) {
      stopPortal();
    }
    retryCount_ = 0;
    tryConnect();
  }

  if (awaitingConnection_) {
    wl_status_t status = WiFi.status();
    if (status == WL_CONNECTED) {
      awaitingConnection_ = false;
      Serial.printf("WiFi: connected to %s, IP %s\n", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
      if (portalActive_) {
        stopPortal();
      }
      ensureServer();
      retryCount_ = 0;
      nextRetryRequestMs_ = 0;
      portalReenableMs_ = 0;
    } else if (millis() - connectStartMs_ > kConnectTimeoutMs) {
      awaitingConnection_ = false;
      Serial.println("WiFi: connection timeout.");
      if (retryCount_ < 3) {
        nextRetryRequestMs_ = millis() + 5000;
        Serial.println("WiFi: scheduling retry in 5 seconds.");
      } else {
        if (!portalActive_) {
          startPortal();
        }
        nextRetryRequestMs_ = 0;
        retryCount_ = 0;
        portalReenableMs_ = 0;
      }
    }
  }

  if (!awaitingConnection_ && hasCredentials_ && !isConnected()) {
    if (nextRetryRequestMs_ != 0 && millis() >= nextRetryRequestMs_) {
      connectionRequested_ = true;
      nextRetryRequestMs_ = 0;
    }

    if (!portalActive_ && portalReenableMs_ != 0 && millis() >= portalReenableMs_) {
      Serial.println("WiFi: auto re-enabling setup portal due to repeated failures.");
      startPortal();
      portalReenableMs_ = 0;
    }
  }

  if (serverStarted_) {
    server.handleClient();
  }
}

bool WifiProvisioner::isConnected() const {
  return WiFi.status() == WL_CONNECTED;
}

bool WifiProvisioner::portalActive() const {
  return portalActive_;
}

String WifiProvisioner::connectedSsid() const {
  return WiFi.SSID();
}

void WifiProvisioner::startPortal() {
  if (portalActive_) {
    return;
  }

  Serial.println("WiFi: starting setup portal.");
  WiFi.mode(WIFI_AP);
  const String apName = portalSsid();
  if (!WiFi.softAP(apName.c_str())) {
    Serial.println("WARN: Failed to start SoftAP.");
  } else {
    Serial.printf("SoftAP active: %s (IP %s)\n", apName.c_str(), WiFi.softAPIP().toString().c_str());
  }

  ensureServer();
  configureServerRoutes();
  portalActive_ = true;
  portalReenableMs_ = 0;
}

void WifiProvisioner::stopPortal() {
  if (!portalActive_) {
    return;
  }
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalActive_ = false;
  portalReenableMs_ = millis() + kPortalAutoResumeMs;
}

void WifiProvisioner::tryConnect() {
  if (!hasCredentials_) {
    return;
  }

  if (portalActive_) {
    stopPortal();
  }

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  ++retryCount_;
  Serial.printf("WiFi: attempting connection to \"%s\" (attempt %u)...\n", ssid_.c_str(), static_cast<unsigned>(retryCount_));
  WiFi.begin(ssid_.c_str(), password_.c_str());
  awaitingConnection_ = true;
  connectStartMs_ = millis();
  if (!portalActive_) {
    portalReenableMs_ = millis() + kPortalAutoResumeMs;
  }
}

void WifiProvisioner::loadCredentials() {
  if (!prefsOpen) {
    hasCredentials_ = false;
    return;
  }

  ssid_ = prefs.getString(kPrefsKeySsid, "");
  password_ = prefs.getString(kPrefsKeyPass, "");
  ssid_.trim();
  password_.trim();
  hasCredentials_ = ssid_.length() > 0;

  if (hasCredentials_) {
    Serial.printf("WiFi: stored credentials found for \"%s\".\n", ssid_.c_str());
  } else {
    Serial.println("WiFi: no stored credentials.");
  }
}

void WifiProvisioner::storeCredentials(const String& ssid, const String& password) {
  if (!prefsOpen) {
    Serial.println("WARN: preferences unavailable; credentials not saved.");
    return;
  }
  prefs.putString(kPrefsKeySsid, ssid);
  prefs.putString(kPrefsKeyPass, password);
}

void WifiProvisioner::configureServerRoutes() {
  if (routesConfigured) {
    return;
  }
  routesConfigured = true;

  server.on("/", HTTP_GET, [this]() { handleRoot(); });
  server.on("/wifi", HTTP_GET, [this]() { handleWifiForm(); });
  server.on("/wifi", HTTP_POST, [this]() { handleWifiSubmit(); });
  server.on("/settings", HTTP_GET, [this]() { handleSettingsForm(); });
  server.on("/settings", HTTP_POST, [this]() { handleSettingsSubmit(); });
  server.on("/api/status", HTTP_GET, [this]() { handleApiStatus(); });
  server.on("/api/settings", HTTP_GET, [this]() { handleApiSettingsGet(); });
  server.on("/api/settings", HTTP_POST, [this]() { handleApiSettingsPost(); });
  server.on("/api/wifi", HTTP_POST, [this]() { handleApiWifiPost(); });
  server.onNotFound([this]() { handleSpaRequest(); });
}

void WifiProvisioner::ensureServer() {
  if (serverStarted_) {
    return;
  }
  configureServerRoutes();
  server.begin();
  serverStarted_ = true;
}

void WifiProvisioner::handleRoot() {
  if (ensureLittleFs() && LittleFS.exists("/index.html")) {
    File index = LittleFS.open("/index.html", "r");
    if (index) {
      server.streamFile(index, "text/html");
      index.close();
      return;
    }
  }

  String body;
  body += F("<h1>BirdSongEar Status</h1>");
  if (isConnected()) {
    body += F("<p>Status: <strong style='color:green;'>Connected</strong></p>");
    body += F("<p>Network: <strong>");
    body += htmlEscape(WiFi.SSID());
    body += F("</strong> &bull; IP: <code>");
    body += WiFi.localIP().toString();
    body += F("</code></p>");
    if (settings_ && !settings_->mdnsHost.isEmpty()) {
      body += F("<p>Device address: <code>http://");
      body += htmlEscape(settings_->mdnsHost);
      body += F(".local/</code></p>");
    }
    if (settings_ && (!settings_->locationName.isEmpty() || settings_->latitude != 0.0 || settings_->longitude != 0.0)) {
      body += F("<p>Location: ");
      if (!settings_->locationName.isEmpty()) {
        body += htmlEscape(settings_->locationName);
        body += F(" &bull; ");
      }
      body += String(settings_->latitude, 4);
      body += F(", ");
      body += String(settings_->longitude, 4);
      body += F("</p>");
    }
  } else if (awaitingConnection_) {
    body += F("<p>Status: <strong style='color:orange;'>Connecting...</strong></p>");
    body += F("<p>Attempting to join <strong>");
    body += htmlEscape(ssid_);
    body += F("</strong></p>");
  } else {
    body += F("<p>Status: <strong style='color:red;'>Offline</strong></p>");
    if (portalActive_) {
      body += F("<p>Setup portal SSID: <code>");
      body += portalSsid();
      body += F("</code></p>");
    }
  }

  const BatterySample battery = gBatteryMonitor.sample();
  body += F("<p>Battery: ");
  if (!battery.available) {
    body += F("<em>unavailable</em>");
  } else {
    body += F("<strong>");
    body += String(battery.percent);
    body += F("%</strong> (");
    body += String(battery.voltage, 2);
    body += F(" V)");
    if (battery.low) {
      body += F(" <span style='color:red;font-weight:600;'>(low)</span>");
    }
  }
  body += F("</p>");

  body += F("<nav><ul style='list-style:none;padding:0;display:flex;gap:1rem;'>"
            "<li><a href='/wifi'>Wi-Fi Setup</a></li>"
            "<li><a href='/settings'>Device Settings</a></li>"
            "</ul></nav>");

  server.send(200, "text/html", htmlPage(body));
}

void WifiProvisioner::handleWifiForm() {
  String body;
  body += F("<h1>Wi-Fi Configuration</h1>");
  if (hasCredentials_) {
    body += F("<p>Current saved network: <strong>");
    body += htmlEscape(ssid_);
    body += F("</strong></p>");
  } else {
    body += F("<p>No Wi-Fi credentials saved.</p>");
  }

  body += F("<form method='post' action='/wifi'>"
            "<label>Wi-Fi SSID<input name='ssid' required placeholder='Network name'></label>"
            "<label>Password<input name='password' type='password' placeholder='Optional'></label>"
            "<button type='submit'>Save & Connect</button></form>"
            "<p class='notice'><a href='/'>Back to status</a></p>");

  server.send(200, "text/html", htmlPage(body));
}

void WifiProvisioner::handleWifiSubmit() {
  if (!server.hasArg("ssid")) {
    server.send(400, "text/plain", "Missing SSID");
    return;
  }

  String newSsid = server.arg("ssid");
  String newPassword = server.hasArg("password") ? server.arg("password") : "";
  newSsid.trim();
  newPassword.trim();

  if (newSsid.isEmpty()) {
    server.send(400, "text/plain", "SSID cannot be empty.");
    return;
  }

  ssid_ = newSsid;
  password_ = newPassword;
  hasCredentials_ = true;
  storeCredentials(ssid_, password_);
  connectionRequested_ = true;

  String body;
  body += F("<h1>Credentials Saved</h1>"
            "<p>The device is attempting to connect to <strong>");
  body += htmlEscape(ssid_);
  body += F("</strong>. If the new settings are correct, this portal will close shortly.</p>"
            "<p>If it fails to connect, the setup network will reappear so you can retry.</p>");

  server.send(200, "text/html", htmlPage(body));
}

void WifiProvisioner::handleSettingsForm() {
  String body;
  body += F("<h1>Device Settings</h1>");
  if (!settings_) {
    body += F("<p>Settings service unavailable.</p>");
    server.send(500, "text/html", htmlPage(body));
    return;
  }

  body += F("<form method='post' action='/settings'>");
  body += F("<label>BirdSong Analyzer URL<input name='birdsong_url' required value='");
  body += htmlEscape(settings_->birdsongUrl);
  body += F("'></label>");
  body += F("<label>API Key<input name='api_key' type='password' value='");
  body += htmlEscape(settings_->apiKey);
  body += F("'></label>");
  body += F("<label>Recording Quality<select name='record_quality'>");
  const char* qualityOptions[] = {"good", "better", "best"};
  const char* qualityLabels[] = {"Good (8 kHz / 8-bit)", "Better (12 kHz / 12-bit)", "Best (16 kHz / 16-bit)"};
  for (size_t i = 0; i < sizeof(qualityOptions) / sizeof(qualityOptions[0]); ++i) {
    body += F("<option value='");
    body += qualityOptions[i];
    body += F("'");
    if (settings_->recordQuality.equalsIgnoreCase(qualityOptions[i])) {
      body += F(" selected");
    }
    body += F(">");
    body += qualityLabels[i];
    body += F("</option>");
  }
  body += F("</select></label>");
  body += F("<p>Actual capture length: <strong>");
  body += String(settings_->recordLengthSec);
  body += F(" seconds</strong> (auto-calculated)</p>");
  body += F("<label>Recording Interval<select name='record_frequency'>");
  for (uint32_t val = kRecordIntervalMinSec; val <= kRecordIntervalMaxSec; val += kRecordIntervalStepSec) {
    body += F("<option value='");
    body += String(val);
    body += F("'");
    if (settings_->recordIntervalSec == val) {
      body += F(" selected");
    }
    body += F(">");
    body += String(val);
    body += F(" seconds</option>");
  }
  body += F("</select></label>");
  body += F("<label>mDNS Hostname<input name='mdns_host' value='");
  body += htmlEscape(settings_->mdnsHost);
  body += F("'></label>");
  body += F("<label>Location Name<input name='location_name' value='");
  body += htmlEscape(settings_->locationName);
  body += F("'></label>");
  body += F("<label>Latitude<input name='latitude' type='number' step='0.000001' min='-90' max='90' value='");
  body += String(settings_->latitude, 6);
  body += F("'></label>");
  body += F("<label>Longitude<input name='longitude' type='number' step='0.000001' min='-180' max='180' value='");
  body += String(settings_->longitude, 6);
  body += F("'></label>");
  body += F("<button type='submit'>Save Settings</button></form>"
            "<p class='notice'><a href='/'>Back to status</a></p>");

  server.send(200, "text/html", htmlPage(body));
}

void WifiProvisioner::handleSettingsSubmit() {
  if (!settings_) {
    server.send(500, "text/plain", "Settings unavailable.");
    return;
  }

  if (!server.hasArg("record_frequency") || !server.hasArg("birdsong_url")) {
    server.send(400, "text/plain", "Missing fields");
    return;
  }

  DeviceSettings updated = *settings_;
  updated.birdsongUrl = server.arg("birdsong_url");
  updated.birdsongUrl.trim();
  const String freqStr = server.arg("record_frequency");
  const String hostStr = server.hasArg("mdns_host") ? server.arg("mdns_host") : "";
  const String apiKeyStr = server.hasArg("api_key") ? server.arg("api_key") : "";
  const String locationStr = server.hasArg("location_name") ? server.arg("location_name") : "";
  const String latStr = server.hasArg("latitude") ? server.arg("latitude") : "";
  const String lonStr = server.hasArg("longitude") ? server.arg("longitude") : "";
  const String qualityStr = server.hasArg("record_quality") ? server.arg("record_quality") : updated.recordQuality;

  uint32_t frequencySec = freqStr.toInt();
  frequencySec = clampRecordInterval(frequencySec == 0 ? kRecordIntervalMinSec : frequencySec);

  double latitude = latStr.toFloat();
  double longitude = lonStr.toFloat();
  if (latitude < -90.0) {
    latitude = -90.0;
  } else if (latitude > 90.0) {
    latitude = 90.0;
  }
  if (longitude < -180.0) {
    longitude = -180.0;
  } else if (longitude > 180.0) {
    longitude = 180.0;
  }

  if (updated.birdsongUrl.isEmpty()) {
    server.send(400, "text/plain", "BirdSong URL cannot be empty.");
    return;
  }

  updated.recordQuality = sanitizeRecordQuality(qualityStr);
  updated.recordIntervalSec = frequencySec;
  updated.mdnsHost = sanitizeHostname(hostStr);
  updated.apiKey = apiKeyStr;
  updated.apiKey.trim();
  updated.locationName = locationStr;
  updated.locationName.trim();
  updated.latitude = latitude;
  updated.longitude = longitude;

  applyDefaultDeviceSettings(&updated);

  if (!saveDeviceSettings(updated)) {
    server.send(500, "text/plain", "Failed to persist settings.");
    return;
  }

  *settings_ = updated;
  if (settingsChangedCallback_) {
    settingsChangedCallback_(*settings_);
  }
  markSetupComplete();

  String body;
  body += F("<h1>Settings Saved</h1>"
            "<p>Updates applied successfully.</p>"
            "<ul><li>BirdSong URL: <code>");
  body += htmlEscape(settings_->birdsongUrl);
  body += F("</code></li><li>API key: ");
  if (settings_->apiKey.isEmpty()) {
    body += F("<em>not set</em>");
  } else {
    body += F("<code>&bull;&bull;&bull;&bull;</code>");
  }
  body += F("</li><li>Record length: ");
  body += String(settings_->recordLengthSec);
  body += F(" s</li><li>Record frequency: ");
  body += String(settings_->recordIntervalSec);
  body += F(" s</li><li>mDNS hostname: <code>");
  body += htmlEscape(settings_->mdnsHost);
  body += F(".local</code></li><li>Location: ");
  if (settings_->locationName.isEmpty()) {
    body += F("<em>not set</em>");
  } else {
    body += htmlEscape(settings_->locationName);
  }
  body += F("</li><li>Coordinates: ");
  body += String(settings_->latitude, 6);
  body += F(", ");
  body += String(settings_->longitude, 6);
  body += F("</li></ul>"
            "<p class='notice'><a href='/'>Back to status</a></p>");

  server.send(200, "text/html", htmlPage(body));
}

void WifiProvisioner::handleApiStatus() {
  JsonDocument doc;
  JsonObject wifi = doc["wifi"].to<JsonObject>();
  const bool connected = isConnected();
  wifi["connected"] = connected;
  if (connected) {
    wifi["ssid"] = WiFi.SSID();
    wifi["rssi_dbm"] = WiFi.RSSI();
    wifi["ip"] = WiFi.localIP().toString();
  } else if (portalActive_) {
    wifi["ap_name"] = portalSsid();
    wifi["ip"] = WiFi.softAPIP().toString();
  }

  JsonObject recorder = doc["recorder"].to<JsonObject>();
  const auto runtime = gRecorder.runtimeStatus();
  recorder["phase"] = runtime.phase;
  recorder["queue_depth"] = runtime.queueDepth;
  recorder["quality"] = runtime.qualityId;
  recorder["sample_rate_hz"] = runtime.sampleRateHz;
  recorder["actual_secs"] = runtime.activeSeconds;
  if (settings_) {
    recorder["configured_secs"] = settings_->recordLengthSec;
  } else {
    recorder["configured_secs"] = nullptr;
  }
  if (runtime.hasLastUpload) {
    recorder["last_upload_secs"] = runtime.lastUploadSeconds;
  } else {
    recorder["last_upload_secs"] = nullptr;
  }

  JsonObject resources = doc["resources"].to<JsonObject>();
  resources["free_heap_bytes"] = ESP.getFreeHeap();
  if (ensureLittleFs()) {
    const size_t total = LittleFS.totalBytes();
    const size_t used = LittleFS.usedBytes();
    if (total > 0) {
      const double pct = (static_cast<double>(used) / static_cast<double>(total)) * 100.0;
      resources["flash_used_pct"] = pct;
    } else {
      resources["flash_used_pct"] = nullptr;
    }
  } else {
    resources["flash_used_pct"] = nullptr;
  }

  JsonObject system = doc["system"].to<JsonObject>();
  system["uptime_secs"] = static_cast<uint32_t>(millis() / 1000UL);
  system["firmware"] = ESP.getSdkVersion();
  if (connected) {
    system["ip"] = WiFi.localIP().toString();
  } else if (portalActive_) {
    system["ip"] = WiFi.softAPIP().toString();
  }
  system["mac"] = WiFi.macAddress();

  JsonObject battery = doc["battery"].to<JsonObject>();
  const BatterySample batterySample = gBatteryMonitor.sample();
  if (!batterySample.available) {
    battery["status"] = "unavailable";
    battery["percent"] = nullptr;
    battery["voltage"] = nullptr;
  } else {
    const char* status = "ok";
    if (batterySample.percent <= 5) {
      status = "critical";
    } else if (batterySample.low) {
      status = "low";
    }
    battery["status"] = status;
    battery["percent"] = batterySample.percent;
    battery["voltage"] = batterySample.voltage;
  }

  doc["setup_complete"] = setupComplete_;
  sendJsonResponse(200, doc);
}

void WifiProvisioner::handleApiSettingsGet() {
  if (!settings_) {
    sendJsonError(500, "Settings unavailable.");
    return;
  }

  JsonDocument doc;
  doc["setup_complete"] = setupComplete_;
  JsonObject wifi = doc["wifi"].to<JsonObject>();
  wifi["ssid"] = hasCredentials_ ? ssid_ : "";
  wifi["password"] = password_;

  JsonObject birdsong = doc["birdsong"].to<JsonObject>();
  birdsong["url"] = settings_->birdsongUrl;
  birdsong["api_key"] = settings_->apiKey;

  JsonObject recording = doc["recording"].to<JsonObject>();
  recording["length_sec"] = settings_->recordLengthSec;
  recording["interval_sec"] = settings_->recordIntervalSec;
  recording["actual_length_sec"] = settings_->recordLengthSec;
  recording["quality"] = settings_->recordQuality;

  JsonObject device = doc["device"].to<JsonObject>();
  device["mdns"] = settings_->mdnsHost;
  device["location_name"] = settings_->locationName;
  device["latitude"] = settings_->latitude;
  device["longitude"] = settings_->longitude;

  sendJsonResponse(200, doc);
}

void WifiProvisioner::handleApiSettingsPost() {
  if (!settings_) {
    sendJsonError(500, "Settings unavailable.");
    return;
  }

  if (!server.hasArg("plain")) {
    sendJsonError(400, "Missing body");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, server.arg("plain"));
  if (err) {
    sendJsonError(400, "Invalid JSON");
    return;
  }

  if (!doc["birdsong"].is<JsonObject>() || !doc["recording"].is<JsonObject>() || !doc["device"].is<JsonObject>()) {
    sendJsonError(400, "Missing required fields");
    return;
  }

  DeviceSettings updated = *settings_;
  updated.birdsongUrl = String(doc["birdsong"]["url"] | "");
  updated.birdsongUrl.trim();
  updated.apiKey = String(doc["birdsong"]["api_key"] | "");
  updated.apiKey.trim();
  JsonVariant recordingObj = doc["recording"];
  if (!recordingObj.isNull()) {
    if (recordingObj["quality"].is<const char*>()) {
      updated.recordQuality = sanitizeRecordQuality(String(recordingObj["quality"].as<const char*>()));
    }
    if (recordingObj["interval_sec"].is<uint32_t>()) {
      updated.recordIntervalSec = clampRecordInterval(recordingObj["interval_sec"].as<uint32_t>());
    }
    if (recordingObj["length_sec"].is<uint32_t>()) {
      updated.recordLengthSec = recordingObj["length_sec"].as<uint32_t>();
    }
  }
  updated.mdnsHost = sanitizeHostname(String(doc["device"]["mdns"] | updated.mdnsHost));
  updated.locationName = String(doc["device"]["location_name"] | updated.locationName);
  updated.locationName.trim();
  updated.latitude = doc["device"]["latitude"] | updated.latitude;
  updated.longitude = doc["device"]["longitude"] | updated.longitude;

  if (updated.recordLengthSec == 0) {
    updated.recordLengthSec = 5;
  }
  if (updated.recordIntervalSec < updated.recordLengthSec) {
    updated.recordIntervalSec = updated.recordLengthSec;
  }
  if (updated.latitude < -90.0) updated.latitude = -90.0;
  if (updated.latitude > 90.0) updated.latitude = 90.0;
  if (updated.longitude < -180.0) updated.longitude = -180.0;
  if (updated.longitude > 180.0) updated.longitude = 180.0;

  if (updated.birdsongUrl.isEmpty()) {
    sendJsonError(400, "BirdSong URL cannot be empty.");
    return;
  }

  applyDefaultDeviceSettings(&updated);
  if (!saveDeviceSettings(updated)) {
    sendJsonError(500, "Failed to persist settings.");
    return;
  }

  *settings_ = updated;
  if (settingsChangedCallback_) {
    settingsChangedCallback_(*settings_);
  }
  markSetupComplete();

  JsonDocument response;
  response["ok"] = true;
  response["setup_complete"] = setupComplete_;
  sendJsonResponse(200, response);
}

void WifiProvisioner::handleApiWifiPost() {
  if (!server.hasArg("plain")) {
    sendJsonError(400, "Missing body");
    return;
  }
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, server.arg("plain"));
  if (err) {
    sendJsonError(400, "Invalid JSON");
    return;
  }

  String ssid = String(doc["ssid"] | "");
  const String password = String(doc["password"] | "");
  ssid.trim();
  if (ssid.isEmpty()) {
    sendJsonError(400, "SSID cannot be empty.");
    return;
  }

  ssid_ = ssid;
  password_ = password;
  hasCredentials_ = true;
  storeCredentials(ssid_, password_);
  connectionRequested_ = true;

  JsonDocument response;
  response["ok"] = true;
  response["connecting"] = true;
  sendJsonResponse(200, response);
}

void WifiProvisioner::handleSpaRequest() {
  const String path = server.uri();
  if (path.startsWith("/api/")) {
    sendJsonError(404, "Not found");
    return;
  }

  if (!ensureLittleFs()) {
    server.send(404, "text/plain", "Not found");
    return;
  }

  String assetPath = path;
  if (assetPath.isEmpty() || assetPath == "/") {
    assetPath = "/index.html";
  }
  if (assetPath.endsWith("/")) {
    assetPath += "index.html";
  }

  if (!LittleFS.exists(assetPath)) {
    if (assetPath.indexOf('.') == -1) {
      assetPath = "/index.html";
    }
  }

  if (!LittleFS.exists(assetPath)) {
    server.send(404, "text/plain", "Not found");
    return;
  }

  File file = LittleFS.open(assetPath, "r");
  if (!file) {
    server.send(500, "text/plain", "Failed to read asset");
    return;
  }

  server.streamFile(file, contentTypeForPath(assetPath));
  file.close();
}

void WifiProvisioner::markSetupComplete() {
  if (setupComplete_) {
    return;
  }
  setupComplete_ = true;
  if (prefsOpen) {
    prefs.putBool(kPrefsKeySetupComplete, true);
  }
}
