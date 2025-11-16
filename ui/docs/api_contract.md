# Device API Contract

All routes are served from the ESP32 listener at `http://<mdns-host>.local`. JSON responses use lowercase snake case keys unless noted.

## Status
- `GET /api/status`
  - Returns live runtime info.
  - Example payload:
    ```json
    {
      "wifi": {"connected": true, "ssid": "HomeNet", "rssi_dbm": -48, "ap_name": "BirdSongEar-Setup-AB12"},
      "recorder": {"last_upload_secs": 12, "queue_depth": 0},
      "resources": {"free_heap_bytes": 178432, "flash_used_pct": 42},
      "system": {"uptime_secs": 8451, "firmware": "1.0.0-20250301", "ip": "192.168.1.123", "mac": "A4:CF:12:34:56:78"},
      "battery": {"status": "unavailable", "percent": null, "voltage": null}
    }
    ```
  - Used by the dashboard every 5 s while visible.

## Settings
- `GET /api/settings`
  - Returns persisted `DeviceSettings` plus `setup_complete`.
  - Example payload:
    ```json
    {
      "setup_complete": true,
      "wifi": {"ssid": "HomeNet"},
      "birdsong": {"url": "http://birdsong.local/upload", "api_key": "•••"},
      "recording": {"length_sec": 5, "interval_sec": 60},
      "device": {"mdns": "birdsongear-ab12", "location_name": "Backyard", "latitude": 47.6205, "longitude": -122.3493}
    }
    ```
- `POST /api/settings`
  - Accepts the same structure (sans read-only fields). Validation mirrors `applyDefaultDeviceSettings`.
  - Response `{ "ok": true, "setup_complete": true }`.

## Wi-Fi Credentials
- `POST /api/wifi`
  - Body: `{ "ssid": "HomeNet", "password": "..." }`.
  - Firmware persists credentials, attempts to connect, and returns `{ "ok": true, "connecting": true }`.

All endpoints respond with HTTP 400 for validation errors (`{ "ok": false, "error": "..." }`) and 500 if persistence fails.
