import React, { useCallback, useEffect, useMemo, useState } from "react";
import { fetchSettings, postSettings, postWifi, SettingsResponse } from "../lib/api";
import { readJson, writeJson } from "../lib/storage";

type SetupForm = {
  wifiSsid: string;
  wifiPassword: string;
  birdsongUrl: string;
  birdsongApiKey: string;
  recordQuality: string;
  recordIntervalSec: string;
  stationName: string;
  installLocation: string;
  latitude: string;
  longitude: string;
  actualLengthSec: number;
};

const defaultForm: SetupForm = {
  wifiSsid: "",
  wifiPassword: "",
  birdsongUrl: "https://api.birdsong.diy/remote/upload",
  birdsongApiKey: "",
  recordQuality: "best",
  recordIntervalSec: "60",
  stationName: "",
  installLocation: "",
  latitude: "",
  longitude: "",
  actualLengthSec: 0,
};

const WIFI_PASSWORD_CACHE_KEY = "bse_wifi_password";

const helpSections = [
  {
    title: "Wi-Fi Settings",
    content: [
      "Set the name (SSID) and password of your local network. Credentials are case-sensitive.",
      "If you change Wi-Fi details later, the setup portal will re-open automatically.",
    ],
  },
  {
    title: "BirdSong Installation",
    content: [
      "Provide the BirdSong host URL (include protocol and port if non-standard).",
      "Use the API key configured for this listener to enable authenticated uploads.",
    ],
  },
  {
    title: "Recording Parameters",
    content: [
      "Recording quality controls sample rate and bit depth; lower quality captures more time per clip.",
      "Recording interval controls how often the recorder fires (30–120 seconds, 15 second increments).",
    ],
  },
  {
    title: "Station Identity",
    content: [
      "Station name becomes the mDNS hostname (`<name>.local`). Stick to letters, numbers, and dashes.",
      "Location data helps identify the device in BirdSong timelines and future maps.",
    ],
  },
];

const intervalOptions = ["30", "45", "60", "75", "90", "105", "120"];
const qualityOptions = [
  { value: "best", label: "Best (16 kHz / 16-bit)" },
  { value: "better", label: "Better (12 kHz / 12-bit)" },
  { value: "good", label: "Good (8 kHz / 8-bit)" },
];

const settingsResponseToForm = (data: SettingsResponse): SetupForm => {
  const fallbackInterval = Number(defaultForm.recordIntervalSec);
  const actualLength = data.recording?.actual_length_sec ?? data.recording?.length_sec ?? 0;
  return {
    wifiSsid: data.wifi?.ssid ?? defaultForm.wifiSsid,
    wifiPassword: "",
    birdsongUrl: data.birdsong?.url ?? defaultForm.birdsongUrl,
    birdsongApiKey: data.birdsong?.api_key ?? "",
    recordQuality: data.recording?.quality ?? defaultForm.recordQuality,
    recordIntervalSec: String(data.recording?.interval_sec ?? fallbackInterval),
    stationName: data.device?.mdns ?? defaultForm.stationName,
    installLocation: data.device?.location_name ?? defaultForm.installLocation,
    latitude: data.device?.latitude != null ? String(data.device.latitude) : "",
    longitude: data.device?.longitude != null ? String(data.device.longitude) : "",
    actualLengthSec: actualLength,
  };
};

type Props = {
  onSetupCompleteChange?: (complete: boolean) => void;
  onSettingsUpdated?: (settings: SettingsResponse) => void;
  onNotify?: (toast: { type: "success" | "error"; message: string }) => void;
  onExitToDashboard?: () => void;
};

const SetupMainContent: React.FC<Props> = ({ onSetupCompleteChange, onSettingsUpdated, onNotify, onExitToDashboard }) => {
  const [form, setForm] = useState<SetupForm>(defaultForm);
  const [showHelp, setShowHelp] = useState(false);
  const [showWifiPassword, setShowWifiPassword] = useState(false);
  const [showApiKey, setShowApiKey] = useState(false);
  const [submitting, setSubmitting] = useState(false);
  const [status, setStatus] = useState<{ type: "success" | "error"; message: string } | null>(null);
  const [hydrating, setHydrating] = useState(true);
  const [syncing, setSyncing] = useState(false);
  const [loadError, setLoadError] = useState<string | null>(null);
  const [setupComplete, setSetupComplete] = useState(true);

  const recordingWarning = useMemo(() => {
    const actual = Number(form.actualLengthSec);
    if (!Number.isFinite(actual) || actual <= 0) {
      return null;
    }
    if (actual < 25) {
      return `Device currently captures ~${actual.toFixed(1)} seconds at this quality due to memory limits. Choose a lower quality profile or upgrade hardware for longer clips.`;
    }
    return null;
  }, [form.actualLengthSec, form.recordQuality]);

  const handleChange =
    (field: keyof SetupForm) =>
    (event: React.ChangeEvent<HTMLInputElement | HTMLSelectElement>) => {
      const value = event.target.value;
      setForm((prev) => ({
        ...prev,
        [field]: value,
        ...(field === "recordQuality" ? { actualLengthSec: 0 } : {}),
      }));
    };

  const handleReset = () => {
    setForm(defaultForm);
    setStatus(null);
  };

  const reloadSettings = useCallback(
    async (options?: { silent?: boolean }) => {
      const silent = options?.silent ?? false;
      setLoadError(null);
      if (silent) {
        setSyncing(true);
      } else {
        setHydrating(true);
      }
      try {
        const data = await fetchSettings();
        const baseForm = settingsResponseToForm(data);
        const cachedPassword = readJson<string | null>(WIFI_PASSWORD_CACHE_KEY) ?? "";
        const wifiPassword = data.wifi?.password ?? cachedPassword;
        setForm({ ...baseForm, wifiPassword });
        const complete = Boolean(data.setup_complete);
        setSetupComplete(complete);
        onSettingsUpdated?.(data);
      } catch (error) {
        const message = error instanceof Error ? error.message : "Unable to load settings.";
        setLoadError(message);
        onNotify?.({ type: "error", message });
      } finally {
        if (silent) {
          setSyncing(false);
        } else {
          setHydrating(false);
        }
      }
    },
    [onSettingsUpdated, onNotify]
  );

  useEffect(() => {
    reloadSettings();
  }, [reloadSettings]);

  const handleSubmit = async (event: React.FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    setSubmitting(true);
    setStatus(null);
    try {
      const intervalSec = Number(form.recordIntervalSec) || 30;
      const settingsPayload = {
        birdsong: { url: form.birdsongUrl.trim(), api_key: form.birdsongApiKey },
        recording: {
          quality: form.recordQuality,
          interval_sec: intervalSec,
          length_sec: form.actualLengthSec ? Number(form.actualLengthSec) : undefined,
        },
        device: {
          mdns: form.stationName.trim(),
          location_name: form.installLocation.trim(),
          latitude: form.latitude === "" ? null : Number(form.latitude),
          longitude: form.longitude === "" ? null : Number(form.longitude),
        },
      };

      await postSettings(settingsPayload);

      if (form.wifiSsid.trim().length > 0) {
        await postWifi({ ssid: form.wifiSsid.trim(), password: form.wifiPassword });
        writeJson(WIFI_PASSWORD_CACHE_KEY, form.wifiPassword);
      }

      const successMsg = "Settings saved. The listener will reconnect shortly.";
      setStatus({ type: "success", message: successMsg });
      onNotify?.({ type: "success", message: successMsg });
      await reloadSettings({ silent: true });
      onExitToDashboard?.();
    } catch (error) {
      const message = error instanceof Error ? error.message : "Unable to save settings.";
      setStatus({ type: "error", message });
      onNotify?.({ type: "error", message });
    } finally {
      setSubmitting(false);
    }
  };

  const inputsDisabled = hydrating || submitting;

  useEffect(() => {
    if (onSetupCompleteChange) {
      onSetupCompleteChange(setupComplete);
    }
  }, [onSetupCompleteChange, setupComplete]);

  return (
    <main className="mx-auto w-full max-w-7xl flex-1 px-4 py-8 sm:px-6 lg:px-8">
      <div className="mb-8">
        <div className="mb-6 flex items-center justify-between">
          <p className="text-3xl font-bold text-gray-900 dark:text-white">Setup</p>
          <button
            type="button"
            className="text-gray-600 hover:text-gray-900 dark:text-gray-400 dark:hover:text-white"
            onClick={() => setShowHelp(true)}
          >
            <span className="flex h-6 w-6 items-center justify-center">
              <svg className="h-full w-full" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                <path
                  strokeLinecap="round"
                  strokeLinejoin="round"
                  strokeWidth={2}
                  d="M8.228 9c.549-1.165 2.03-2 3.772-2 2.21 0 4 1.343 4 3 0 1.4-1.278 2.575-3.006 2.907-.542.104-.994.54-.994 1.093m0 3h.01M21 12a9 9 0 11-18 0 9 9 0 0118 0z"
                />
              </svg>
            </span>
          </button>
        </div>

        {showHelp && (
          <div className="fixed inset-0 z-50 flex items-start justify-center overflow-y-auto bg-gray-900 bg-opacity-60 p-4">
            <div className="relative top-10 w-full max-w-2xl rounded-md border bg-white p-5 shadow-lg dark:bg-gray-800">
              <div className="mb-4 flex items-center justify-between">
                <p className="text-2xl font-bold text-gray-900 dark:text-white">Help &amp; FAQ</p>
                <button
                  type="button"
                  className="text-gray-400 hover:text-gray-600 dark:hover:text-gray-200"
                  onClick={() => setShowHelp(false)}
                >
                  <span className="flex h-6 w-6 items-center justify-center">
                    <svg className="h-full w-full" fill="none" stroke="currentColor" viewBox="0 0 24 24">
                      <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M6 18L18 6M6 6l12 12" />
                    </svg>
                  </span>
                </button>
              </div>
              <div className="space-y-6">
                {helpSections.map((section) => (
                  <div key={section.title} className="border-b border-gray-200 pb-4 last:border-b-0 dark:border-gray-700">
                    <p className="mb-3 text-lg font-semibold text-gray-900 dark:text-white">{section.title}</p>
                    <div className="space-y-2 text-gray-700 dark:text-gray-300">
                      {section.content.map((line) => (
                        <p key={line} className="text-sm">
                          {line}
                        </p>
                      ))}
                    </div>
                  </div>
                ))}
              </div>
            </div>
          </div>
        )}

        <div className="rounded-lg bg-white p-6 shadow dark:bg-gray-800">
          <form onSubmit={handleSubmit} onReset={handleReset}>
            {hydrating && (
              <div className="mb-4 rounded border border-blue-200 bg-blue-50 px-3 py-2 text-sm text-blue-800 dark:border-blue-700 dark:bg-blue-900/40 dark:text-blue-100">
                Loading saved settings...
              </div>
            )}
            {syncing && !hydrating && (
              <div className="mb-4 rounded border border-amber-200 bg-amber-50 px-3 py-2 text-sm text-amber-800 dark:border-amber-700 dark:bg-amber-900/40 dark:text-amber-100">
                Syncing saved settings…
              </div>
            )}
            {loadError && (
              <div className="mb-4 rounded border border-red-200 bg-red-50 px-3 py-2 text-sm text-red-800 dark:border-red-700 dark:bg-red-900/40 dark:text-red-100">
                <p>Failed to load settings: {loadError}</p>
                <button
                  type="button"
                  className="mt-2 text-sm font-medium text-red-700 underline hover:text-red-900 dark:text-red-200"
                  onClick={() => reloadSettings()}
                >
                  Retry
                </button>
              </div>
            )}
            <section className="mb-8">
              <p className="mb-6 text-xl font-semibold text-gray-900 dark:text-white">Wi-Fi Settings</p>
              <div className="space-y-4">
                <div>
                  <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="wifi-ssid">
                    Wi-Fi Network <span className="text-red-500">*</span>
                    <span title="Enter the name of the Wi-Fi network" className="ml-1 cursor-help text-gray-500">
                      ⓘ
                    </span>
                  </label>
                  <input
                    id="wifi-ssid"
                    name="wifi-ssid"
                    value={form.wifiSsid}
                    onChange={handleChange("wifiSsid")}
                    className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                    required
                    disabled={inputsDisabled}
                  />
                </div>
                <div>
                  <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="wifi-password">
                    Network Password <span className="text-red-500">*</span>
                    <span title="Enter the Wi-Fi password" className="ml-1 cursor-help text-gray-500">
                      ⓘ
                    </span>
                  </label>
                  <div className="relative">
                    <input
                      id="wifi-password"
                      name="wifi-password"
                      value={form.wifiPassword}
                      onChange={handleChange("wifiPassword")}
                      type={showWifiPassword ? "text" : "password"}
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      required
                      disabled={inputsDisabled}
                    />
                    <button
                      type="button"
                      className="absolute right-3 top-1/2 -translate-y-1/2 text-sm text-blue-600 hover:underline dark:text-blue-400"
                      onClick={() => setShowWifiPassword((value) => !value)}
                    >
                      {showWifiPassword ? "Hide" : "Show"}
                    </button>
                  </div>
                </div>
              </div>
            </section>

            <section className="mb-8 space-y-6">
              <div>
                <p className="mb-4 text-lg font-semibold text-gray-900 dark:text-white">BirdSong Installation</p>
                <div className="space-y-4">
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="birdsong-url">
                      BirdSong Host <span className="text-red-500">*</span>
                      <span title="Hostname or IP address of the BirdSong server" className="ml-1 cursor-help text-gray-500">
                        ⓘ
                      </span>
                    </label>
                    <input
                      id="birdsong-url"
                      name="birdsong-url"
                      value={form.birdsongUrl}
                      onChange={handleChange("birdsongUrl")}
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      required
                      disabled={inputsDisabled}
                    />
                  </div>
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="birdsong-key">
                      BirdSong API Key
                      <span title="The key assigned in the BirdSong config" className="ml-1 cursor-help text-gray-500">
                        ⓘ
                      </span>
                    </label>
                    <div className="relative">
                      <input
                        id="birdsong-key"
                        name="birdsong-key"
                        value={form.birdsongApiKey}
                        onChange={handleChange("birdsongApiKey")}
                        type={showApiKey ? "text" : "password"}
                        className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                        disabled={inputsDisabled}
                      />
                      <button
                        type="button"
                        className="absolute right-3 top-1/2 -translate-y-1/2 text-sm text-blue-600 hover:underline dark:text-blue-400"
                        onClick={() => setShowApiKey((value) => !value)}
                      >
                        {showApiKey ? "Hide" : "Show"}
                      </button>
                    </div>
                  </div>
                </div>
              </div>

              <div>
                <p className="mb-4 text-lg font-semibold text-gray-900 dark:text-white">Recording Settings</p>
                <div className="space-y-4">
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="record-quality">
                      Recording Quality
                      <span title="Lower quality extends capture length by reducing sample rate/bit depth." className="ml-1 cursor-help text-gray-500">
                        ⓘ
                      </span>
                    </label>
                    <select
                      id="record-quality"
                      name="record-quality"
                      value={form.recordQuality}
                      onChange={handleChange("recordQuality")}
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      disabled={inputsDisabled}
                    >
                      {qualityOptions.map((option) => (
                        <option key={option.value} value={option.value}>
                          {option.label}
                        </option>
                      ))}
                    </select>
                    <p className="mt-2 text-sm text-gray-600 dark:text-gray-400">
                      Actual capture length: <span className="font-semibold text-gray-900 dark:text-white">{form.actualLengthSec ? `${Number(form.actualLengthSec).toFixed(1)} s` : "Calculating…"}</span>
                    </p>
                    {recordingWarning && <p className="mt-2 text-sm text-yellow-600 dark:text-yellow-400">{recordingWarning}</p>}
                  </div>
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="record-frequency">
                      Recording Interval
                      <span title="How often to capture audio (30–120 seconds)." className="ml-1 cursor-help text-gray-500">
                        ⓘ
                      </span>
                    </label>
                    <select
                      id="record-frequency"
                      name="record-frequency"
                      value={form.recordIntervalSec}
                      onChange={handleChange("recordIntervalSec")}
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      disabled={inputsDisabled}
                    >
                      {intervalOptions.map((value) => (
                        <option key={value} value={value}>
                          {value} seconds
                        </option>
                      ))}
                    </select>
                  </div>
                </div>
              </div>

              <div>
                <p className="mb-4 text-lg font-semibold text-gray-900 dark:text-white">Station ID</p>
                <div className="space-y-4">
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="station-name">
                      Station Name <span className="text-red-500">*</span>
                      <span title="mDNS name such as backyard-station" className="ml-1 cursor-help text-gray-500">
                        ⓘ
                      </span>
                    </label>
                    <input
                      id="station-name"
                      name="station-name"
                      value={form.stationName}
                      onChange={handleChange("stationName")}
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      required
                      disabled={inputsDisabled}
                    />
                  </div>
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="install-location">
                      Installed Location <span className="text-red-500">*</span>
                      <span title="Helpful label for BirdSong timelines" className="ml-1 cursor-help text-gray-500">
                        ⓘ
                      </span>
                    </label>
                    <input
                      id="install-location"
                      name="install-location"
                      value={form.installLocation}
                      onChange={handleChange("installLocation")}
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      required
                      disabled={inputsDisabled}
                    />
                  </div>
                </div>
              </div>

              <div>
                <p className="mb-4 text-lg font-semibold text-gray-900 dark:text-white">Location Details</p>
                <div className="space-y-4">
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="latitude">
                      Latitude
                      <span className="ml-1 cursor-help text-gray-500" title="Optional. Example: 47.6205">
                        ⓘ
                      </span>
                    </label>
                    <input
                      id="latitude"
                      name="latitude"
                      value={form.latitude}
                      onChange={handleChange("latitude")}
                      inputMode="decimal"
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      placeholder="47.6205"
                      disabled={inputsDisabled}
                    />
                  </div>
                  <div>
                    <label className="mb-1 block text-sm font-medium text-gray-900 dark:text-white" htmlFor="longitude">
                      Longitude
                      <span className="ml-1 cursor-help text-gray-500" title="Optional. Example: -122.3493">
                        ⓘ
                      </span>
                    </label>
                    <input
                      id="longitude"
                      name="longitude"
                      value={form.longitude}
                      onChange={handleChange("longitude")}
                      inputMode="decimal"
                      className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-700 dark:text-white"
                      placeholder="-122.3493"
                      disabled={inputsDisabled}
                    />
                  </div>
                </div>
              </div>
            </section>

            <div className="flex flex-col gap-4 border-t border-gray-200 pt-4 dark:border-gray-700 sm:flex-row sm:justify-between sm:gap-6">
              <div aria-live="polite" className="text-sm">
                {status && (
                  <span className={status.type === "success" ? "text-green-600 dark:text-green-400" : "text-red-600 dark:text-red-400"}>
                    {status.message}
                  </span>
                )}
                <div className="text-xs text-gray-600 dark:text-gray-400">
                  Setup status: {setupComplete ? "complete" : "needs configuration"}
                </div>
              </div>
              <div className="flex gap-4">
                <button
                  type="reset"
                  className="rounded-lg border border-gray-300 bg-white px-6 py-2 font-medium text-gray-900 hover:bg-gray-50 dark:border-gray-600 dark:bg-gray-700 dark:text-white dark:hover:bg-gray-600"
                  disabled={submitting || hydrating}
                >
                  Reset
                </button>
                <button
                  type="submit"
                  className="rounded-lg bg-blue-600 px-6 py-2 font-medium text-white hover:bg-blue-700 disabled:cursor-not-allowed disabled:opacity-70"
                  disabled={submitting || hydrating}
                >
                  {submitting ? "Applying..." : "Apply"}
                </button>
              </div>
            </div>
          </form>
        </div>
      </div>
    </main>
  );
};

export default SetupMainContent;
