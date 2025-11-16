import React, { useCallback, useEffect, useMemo, useState } from "react";
import { fetchSettings, postSettings, postWifi, SettingsResponse } from "../lib/api";

type Props = {
  onSetupComplete?: () => void;
  onNotify?: (toast: { type: "success" | "error"; message: string }) => void;
};

const DEFAULT_BIRDSONG_URL = "https://api.birdsong.diy/remote/upload";

const InitialSetup: React.FC<Props> = ({ onSetupComplete, onNotify }) => {
  const [form, setForm] = useState({ wifiSsid: "", wifiPassword: "", hostName: "" });
  const [loading, setLoading] = useState(true);
  const [error, setError] = useState<string | null>(null);
  const [settingsSnapshot, setSettingsSnapshot] = useState<SettingsResponse | null>(null);
  const [submitting, setSubmitting] = useState(false);
  const [redirectCountdown, setRedirectCountdown] = useState<number | null>(null);

  const normalizedSettings = useMemo(() => {
    const birdsong = settingsSnapshot?.birdsong ?? {};
    const recording = settingsSnapshot?.recording ?? {};
    const device = settingsSnapshot?.device ?? {};
    return {
      birdsongUrl: birdsong.url ?? DEFAULT_BIRDSONG_URL,
      birdsongApiKey: birdsong.api_key ?? "",
      recordQuality: recording.quality ?? "best",
      recordInterval: recording.interval_sec ?? 60,
      locationName: device.location_name ?? "",
      latitude: device.latitude ?? 0,
      longitude: device.longitude ?? 0,
    };
  }, [settingsSnapshot]);

  const handleChange =
    (field: "wifiSsid" | "wifiPassword" | "hostName") =>
    (event: React.ChangeEvent<HTMLInputElement>) => {
      const value = event.target.value;
      setForm((prev) => ({ ...prev, [field]: value }));
    };

  const loadSettings = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      const data = await fetchSettings();
      setSettingsSnapshot(data);
      const host = data.device?.mdns ?? "";
      setForm((prev) => ({ ...prev, hostName: host }));
    } catch (err) {
      const message = err instanceof Error ? err.message : "Unable to load settings.";
      setError(message);
      onNotify?.({ type: "error", message });
    } finally {
      setLoading(false);
    }
  }, [onNotify]);

  useEffect(() => {
    loadSettings();
  }, [loadSettings]);

  const handleSubmit = async (event: React.FormEvent<HTMLFormElement>) => {
    event.preventDefault();
    if (!settingsSnapshot) {
      return;
    }
    setSubmitting(true);
    setError(null);

    try {
      const payload = {
        birdsong: { url: normalizedSettings.birdsongUrl, api_key: normalizedSettings.birdsongApiKey },
        recording: {
          quality: normalizedSettings.recordQuality,
          interval_sec: normalizedSettings.recordInterval,
        },
        device: {
          mdns: form.hostName.trim(),
          location_name: normalizedSettings.locationName,
          latitude: normalizedSettings.latitude,
          longitude: normalizedSettings.longitude,
        },
      };

      await postSettings(payload);
      if (form.wifiSsid.trim().length > 0) {
        await postWifi({ ssid: form.wifiSsid.trim(), password: form.wifiPassword });
      }

      onNotify?.({ type: "success", message: "Initial setup saved. Device will reboot shortly." });
      onSetupComplete?.();
      setRedirectCountdown(15);
    } catch (err) {
      const message = err instanceof Error ? err.message : "Unable to save settings.";
      setError(message);
      onNotify?.({ type: "error", message });
    } finally {
      setSubmitting(false);
    }
  };

  useEffect(() => {
    if (redirectCountdown === null) {
      return;
    }
    if (redirectCountdown <= 0) {
      const host = form.hostName.trim();
      if (host.length > 0) {
        window.location.href = `http://${host}.local/`;
      } else {
        window.location.reload();
      }
      return;
    }

    const timer = window.setTimeout(() => {
      setRedirectCountdown((prev) => (prev === null ? null : prev - 1));
    }, 1000);
    return () => window.clearTimeout(timer);
  }, [redirectCountdown, form.hostName]);

  return (
    <main className="mx-auto flex-1 px-4 py-10 sm:px-6 lg:px-8 max-w-3xl">
      <section className="rounded-2xl bg-white p-8 shadow dark:bg-gray-900">
        <div className="mb-6">
          <h1 className="text-3xl font-bold text-gray-900 dark:text-white">Welcome to BirdSong Ear</h1>
          <p className="mt-2 text-sm text-gray-500 dark:text-gray-400">
            Connect the device to your Wi-Fi network and pick a host name. You can adjust advanced settings later from the
            Settings page.
          </p>
        </div>

        {loading ? (
          <p className="text-sm text-gray-500 dark:text-gray-400">Loading current configuration…</p>
        ) : (
          <form onSubmit={handleSubmit} className="space-y-6">
            {error && (
              <div className="rounded border border-red-200 bg-red-50 px-3 py-2 text-sm text-red-700 dark:border-red-800 dark:bg-red-900/40 dark:text-red-100">
                {error}
              </div>
            )}

            <div>
              <label className="mb-2 block text-sm font-semibold text-gray-900 dark:text-white" htmlFor="wifi-ssid-initial">
                Wi-Fi Network <span className="text-red-500">*</span>
              </label>
              <input
                id="wifi-ssid-initial"
                className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-800 dark:text-white"
                value={form.wifiSsid}
                onChange={handleChange("wifiSsid")}
                required
                disabled={submitting || redirectCountdown !== null}
              />
            </div>

            <div>
              <label className="mb-2 block text-sm font-semibold text-gray-900 dark:text-white" htmlFor="wifi-pass-initial">
                Wi-Fi Password <span className="text-red-500">*</span>
              </label>
              <input
                id="wifi-pass-initial"
                type="password"
                className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-800 dark:text-white"
                value={form.wifiPassword}
                onChange={handleChange("wifiPassword")}
                required
                disabled={submitting || redirectCountdown !== null}
              />
            </div>

            <div>
              <label className="mb-2 block text-sm font-semibold text-gray-900 dark:text-white" htmlFor="host-name">
                Device Host Name <span className="text-red-500">*</span>
              </label>
              <p className="mb-2 text-xs text-gray-500 dark:text-gray-400">
                This becomes the mDNS address. You’ll visit <code>http://&lt;host&gt;.local</code> after setup.
              </p>
              <input
                id="host-name"
                className="w-full rounded-lg border border-gray-300 bg-white px-3 py-2 text-gray-900 focus:border-transparent focus:ring-2 focus:ring-blue-500 dark:border-gray-600 dark:bg-gray-800 dark:text-white"
                value={form.hostName}
                onChange={handleChange("hostName")}
                required
                disabled={submitting || redirectCountdown !== null}
              />
            </div>

            <button
              type="submit"
              className="w-full rounded-lg bg-blue-600 px-4 py-2 font-semibold text-white hover:bg-blue-700 disabled:opacity-70"
              disabled={submitting || redirectCountdown !== null}
            >
              {submitting ? "Saving…" : "Save & Connect"}
            </button>
          </form>
        )}
      </section>

      {redirectCountdown !== null && (
        <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/70 p-6">
          <div className="w-full max-w-sm rounded-2xl bg-white p-6 text-center shadow-2xl dark:bg-gray-900">
            <p className="text-2xl font-semibold text-gray-900 dark:text-white">Setup Complete</p>
            <p className="mt-2 text-sm text-gray-600 dark:text-gray-300">
              Redirecting to <span className="font-mono text-gray-900 dark:text-gray-100">http://{form.hostName}.local</span>
            </p>
            <p className="mt-4 text-sm text-gray-500 dark:text-gray-400">Please keep this window open.</p>
            <p className="mt-2 text-xl font-bold text-blue-600 dark:text-blue-300">{redirectCountdown}s</p>
          </div>
        </div>
      )}
    </main>
  );
};

export default InitialSetup;
