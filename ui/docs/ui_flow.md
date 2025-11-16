# UI Implementation

## Main Menu
Can be shortened to Dashboard and Settings which will be the only pages in this version

## Footer
Leave as is. Links will be added later for the various items shown. 

## Initial Setup
The UI should detect if the settings have been customized by the user. The device will expose an explicit `setupComplete` flag (in `/api/settings`) that flips to `true` after the first successful POST that persists Wi-Fi + BirdSong settings. Until that flag is true, the app renders `SetupMainContent`. Once it becomes true, the dashboard is shown by default, but users can always navigate back to Setup via the header menu.

When in setup the SetupMainContent is displayed. After completion the MainContent(Dashboard) is displayed.

### Help modal
Ensure the in page help modal is wired up. 

## Dashboard
### Key Stats Section
The dashboard should be populated with data on each refresh from the content on the listener. Metrics to ship first:
- Wi-Fi RSSI (dBm) – quick signal-health indicator.
- Free heap (kB) – ensures we are not running out of RAM.
- Last upload age (seconds since BirdSong post) – confirms recordings are flowing.
- Recorder queue backlog (count of pending recordings) – highlights stalls.

Battery level will display once hardware exposes it; for now a placeholder field is returned by the API (value `null` with `status: "unavailable"`). Polling cadence: 5 seconds while the dashboard is visible, pausing when the tab/window is hidden to minimize load.

### System Information
Like the key stats this is generally placeholders. Information should be populated from the settings and other available information on the devices. In practice we will show:
- Firmware build (version + build date).
- Device uptime.
- IP + MAC addresses.
- mDNS hostname + configured location info (from `DeviceSettings`).
- Flash/LittleFS usage summary.

The configure button takes a user to the setup page populated with the current configured settings 

### Quick actions
To be wired up in a later version. Can skip implementation at this time. 

## Notes
- Setup completion is driven by the `setupComplete` flag provided by the firmware.
- Key stats poll every 5 s via `/api/status` (subject to backoff if Wi-Fi is down).
- System information combines persisted settings and live `/api/status` fields.
- Battery support is scaffolded now (placeholder values) so future firmware only needs to supply real numbers.
