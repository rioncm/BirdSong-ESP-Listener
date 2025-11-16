# BirdSongEar V1 Development Plan

## Purpose
Provide a structured path to deliver the first production-ready remote microphone that captures audio and posts recordings to the on-network BirdSong Analyzer instance.

## Scope
- Covers firmware, device configuration UX, and network integration needed for continuous USB-powered operation.
- Assumes hardware matches details in `docs/hardware.md`; any hardware deviations must be revalidated.
- Excludes future off-grid power and cellular backhaul (tracked under future versions).

## Success Criteria
- Device boots reliably, records at configured intervals, and uploads audio clips to the configured BirdSong endpoint.
- Wi-Fi credentials and recorder settings can be provisioned and updated from the built-in web interface.
- Health endpoint exposes device status for remote monitoring.
- Automated checks verify audio capture quality, uptime, and connectivity before deployment.

## Constraints & Dependencies
- Always-on USB power availability at deployment site.
- Stable 2.4 GHz Wi-Fi with local network reachability to BirdSong Analyzer.
- ESP32 firmware toolchain (see PlatformIO configuration in `platformio.ini`).
- BirdSong Analyzer API availability on the target network; confirm endpoint contract.

## System Overview
- **Hardware:** Follow component selection and wiring from `docs/hardware.md` (ESP32 MCU, microphone, power regulation).
- **Firmware Modules:**
  - Audio capture pipeline (I2S configuration, buffering, WAV/RAW formatting).
  - Recording scheduler respecting configurable record length/frequency.
  - Configuration store (non-volatile flash) with sane defaults and migration support.
  - Wi-Fi onboarding via captive portal and secure credential storage.
  - HTTP client for posting recordings and handling responses/retries.
  - Health/status service exposing uptime, firmware version, Wi-Fi signal, queue backlog.
- **Services:** BirdSong Analyzer hosted on LAN; optional logging/metrics aggregation endpoint.

## Development Milestones
1. **Environment & Hardware Bring-Up**
   - Validate hardware assembly per `docs/hardware.md`.
   - Confirm PlatformIO toolchain, board definitions, and flash workflow.
   - Smoke-test microphone input with sample firmware (capture and play back locally).
2. **Core Firmware Foundation**
   - Implement boot sequence, logging, and persistent settings framework.
   - Integrate audio capture pipeline with configurable sample rate/bit depth.
   - Add basic scheduler to record and store clips locally (SPIFFS/SD if used).
3. **Network & Configuration UX**
   - Build Wi-Fi provisioning flow (captive portal + fallback AP mode).
   - Develop settings web interface for BirdSong URL, record length, record frequency.
   - Persist settings and validate user input (URL reachability, bounds on timing).
4. **Upload & Health Services**
   - Implement HTTP upload client with retry/back-off and success verification.
   - Expose `/health` endpoint (JSON status) and system metrics logging.
   - Add watchdog/resilience features (auto-reboot on critical failure, OTA hooks if planned).
5. **Integration & Verification**
   - Execute end-to-end tests with BirdSong Analyzer (verify accepted audio formats).
   - Measure audio quality/noise levels; adjust gain/filters as needed.
   - Create automated regression tests (unit + integration) and manual test checklist.
6. **Field Trial & Feedback Loop**
   - Deploy pilot units, monitor health endpoint, gather performance data.
   - Document deployment steps, troubleshooting, and known issues.
   - Feed learnings into backlog for V1 stabilization and future versions.

## Implementation Notes
- Prefer non-blocking architectures (event loop or FreeRTOS tasks) to maintain responsiveness during uploads.
- Securely store credentials; avoid exposing them via health endpoint.
- Consider minimal local buffering strategy to handle temporary network outages.
- Log meaningful telemetry to aid remote debugging (enable toggles via config UI).

## Testing Strategy
- **Unit Tests:** Module-level tests for configuration storage, scheduler timing, HTTP client logic.
- **Hardware-in-the-Loop:** Automated scripts to validate microphone gain and upload latency.
- **Manual QA:** Wi-Fi onboarding workflow, settings updates, and BirdSong Analyzer ingestion checks.
- **Continuous Monitoring:** Use health endpoint and optional logging to verify uptime post-deployment.

## Deliverables
- Firmware source with configuration documentation.
- User- facing setup guide (Wi-Fi provisioning, health endpoint usage).
- Test reports for audio quality and network reliability.
- Release notes summarizing known limitations and next steps toward future versions.

## Open Questions
- Confirm audio format and metadata requirements expected by the BirdSong Analyzer endpoint.
- Determine acceptable latency between recording completion and upload confirmation.
- Clarify need for OTA update pipeline in V1 or defer to later versions.
- Identify privacy/security requirements for recordings stored or transmitted on the LAN.
