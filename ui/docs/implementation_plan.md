# Listener UI Implementation Plan

## Phase 1 – Provisioning Experience (current sprint)
1. **Settings hydration**
   - Fetch `GET /api/settings` on load.
   - Prefill the setup form with persisted values and display a friendly loading/empty state.
   - Surface any API error inline with retry affordance.
2. **Form submission UX**
   - Reuse the fetched payload to determine `setupComplete`.
   - After a successful `POST /api/settings`, re-poll the settings endpoint so the UI reflects sanitized values from firmware.
   - Gate navigation so the dashboard only appears once `setupComplete` is true.

## Phase 2 – Dashboard wiring
1. Implement a shared `useStatusPoller` hook that hits `GET /api/status` every 5 s while the dashboard is visible.
2. Replace placeholder cards in `MainContent` with live metrics (RSSI, heap, last upload age, recorder backlog, battery placeholder).
3. Populate system information with runtime data + stored settings, and drive the Configure button to the Setup route.

## Phase 3 – Polish and resilience
1. Add toast/snackbar feedback for API failures and successes.
2. Cache the latest status/settings in `localStorage` so the UI shows something instantly while the ESP32 responds.
3. Add lightweight integration tests (Vitest) for the API helpers and hooks to prevent regressions.
