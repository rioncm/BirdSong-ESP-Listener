# BirdSongEar Recording Flexibility Plan

This document captures the upcoming changes that will make recording quality and capture cadence more flexible across different ESP32-class targets (ESP32-C3, ESP32-S3, WROVER, etc.).

## Goals

1. **User-facing quality controls**: replace the free-form “record length” input with a set of curated quality profiles (e.g., Standard/Extended/Long Reach). Each profile maps to specific sample rates / bit depths so users pick the trade-off they want instead of a raw second count.
2. **Automatic duration sizing**: at runtime, compute the longest safe capture window based on available heap, with a hard cap of 30 s. Persist the actual duration so both firmware logs and the web UI confirm what will be recorded.
3. **Predictable scheduling**: constrain the “record frequency” to 30–120 s in 15 s increments so the schedule reflects the BirdSong backend expectations and keeps power use bounded.
4. **Better status reporting**: surface the derived duration, quality profile, and any adjustments in `/api/status` and the dashboard—users should see “Configured Standard (16 kHz) • actual capture 3.5 s” instead of a misleading “15 s”.
5. **Clean up UI Issues** There are several artifacts in the UI which are not functioning optimaly. Chiefly in the initial configuration process and the after configuration process. 

## Proposed Changes

### Settings schema / firmware

- Extend `DeviceSettings.recordLengthSec` semantics: treat it as “computed duration” instead of input; add a new enum field (e.g., `recordQuality`) that stores the user’s chosen quality profile.
- When applying settings:
  - Map `recordQuality` to `(sampleRate, bitDepth)`; maintain existing constants for Standard (16 kHz/16-bit). Consider Extended (12 kHz/16-bit) and Low Power (8 kHz/16-bit) profiles.
  - Request `ensureRecorderBuffer` with the maximum allowed duration (30 s) for the selected quality.
  - Store the actual number of samples allocated, convert to seconds, and update `recordLengthSec` so status/API consumers know the final value.
  - Clamp `recordIntervalSec` to `[30, 120]` with 15 s steps. Log and correct out-of-range values.
- Update I²S init / upload logic to respect the dynamically selected sample rate / bytes-per-sample.

### Web UI (ListenerUI)

- Replace the “Recording Length” and generic “Frequency” inputs with:
  - A dropdown for quality profiles with helper text (“Standard – best accuracy, ~3–15 s depending on hardware”, etc.).
  - A slider or select input for “Recording interval” limited to 30–120 s (15 s steps).
  - A read-only pill showing “Actual capture: X s (auto-calculated)”.
- Update `/api/settings` payloads to send/receive `recordQuality`, and present the derived duration in the dashboard/System Information card.
- Show a warning in the settings panel if the firmware had to downsize the duration (e.g., “Device limited to 3.5 s due to available memory”). Pull this from the status endpoint.

### Status API / portal

- Include the selected quality profile and actual duration in `/api/status` so third-party integrators can observe telemetry.
- Expand the log messages to be user-friendly (e.g., “Recorder: Standard quality selected; memory limited capture to 3.52 s”).

## Migration / Compatibility

- Handle missing `recordQuality` in stored settings by defaulting to Standard and re-computing the duration on boot.
- Maintain backward compatibility with earlier firmware by continuing to accept raw `recordLengthSec` from the API, but immediately convert it to the nearest supported profile and document the change.

## UI Cleanup
1. Following the initial configuration of the WIFI network the redirect to dashboard is immediate and to the existing IP address.
    **Fixes**
    - On Submit, Show modal with 15 second countdown and then redirect to http://HOSTNAME.local
2. In secendary/ongoing configuration the API key, if set, does not load into the UI requiring the user to enter it each time or hault the recording
    **Fixes**
    - If set, load the api key from settings into the configuration page.
3. When the user clicks apply in the secondary configuration screen the settigns are applied as noted in a toast but the next toast is a failed to load error. The user remains on the settings screen and must manually navigate to the dashboard. 
    **Fixes** 
    - If the settings are applied successfully the user should be redirected to the "/" page after confirmation is received. The dashboard page is at "/". 

## Open Questions / Follow-ups

- Exact profile definitions (sample rate, bit depth, optional filters).
    - A: show three choices -- Good (8kHz, 8 Bit, CALC), Better (12kHz, 12 Bit, CALC), Best(ETC) 
- How to present the quality trade-offs in the UI copy (needs UX review).
    - A: Tooltip changes to "Lower recording quality increase the length of the recording at the expense of capturing higher frequenzies of birg songs. "
- Should we expose an “advanced mode” to type an arbitrary length for users with PSRAM boards?
    - A: Not at this time. 
- How do we surface when the device is PSRAM-capable so the UI can set expectations?
    - A: In the selector the CALC should show how long the recording may be based on the hardward i.e. ~5 Sec. If the user has advanced hardware this will expose access to higher quality. 

This plan will be refined with additional issues during review, then implemented across the firmware and the Listener UI. 
