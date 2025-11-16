import React, { useCallback, useEffect, useMemo, useRef, useState } from "react";

import Footer from "@/Footer";
import Header from "@/Header";
import InitialSetup from "@/InitialSetup";
import MainContent from "@/MainContent";
import SetupMainContent from "@/SetupMainContent";
import { fetchSettings, SettingsResponse } from "../lib/api";
import { useStatusPoller } from "../hooks/useStatusPoller";
import { readJson, writeJson } from "../lib/storage";

type View = "dashboard" | "settings";

const SETTINGS_CACHE_KEY = "bse_settings_cache_v1";
const STATUS_CACHE_KEY = "bse_status_cache_v1";

const IndexPage: React.FC = () => {
  const cachedSettings = useMemo(() => readJson<SettingsResponse>(SETTINGS_CACHE_KEY), []);
  const [setupComplete, setSetupComplete] = useState(() => Boolean(cachedSettings?.setup_complete));
  const [view, setView] = useState<View>("dashboard");
  const [settingsSnapshot, setSettingsSnapshot] = useState<SettingsResponse | null>(cachedSettings);
  const [settingsError, setSettingsError] = useState<string | null>(null);
  const [toast, setToast] = useState<{ id: number; type: "success" | "error"; message: string } | null>(null);
  const toastTimer = useRef<number | null>(null);
  const lastStatusErrorRef = useRef<string | null>(null);

  const showToast = useCallback((payload: { type: "success" | "error"; message: string }) => {
    if (toastTimer.current) {
      window.clearTimeout(toastTimer.current);
      toastTimer.current = null;
    }
    setToast({ ...payload, id: Date.now() });
    toastTimer.current = window.setTimeout(() => {
      setToast(null);
      toastTimer.current = null;
    }, 4000);
  }, []);

  const dismissToast = useCallback(() => {
    if (toastTimer.current) {
      window.clearTimeout(toastTimer.current);
      toastTimer.current = null;
    }
    setToast(null);
  }, []);

  const loadSettingsSnapshot = useCallback(async () => {
    setSettingsError(null);
    try {
      const data = await fetchSettings();
      setSettingsSnapshot(data);
      writeJson(SETTINGS_CACHE_KEY, data);
      const complete = Boolean(data.setup_complete);
      setSetupComplete(complete);
      if (!complete) {
        setView("dashboard");
      }
    } catch (error) {
      const message = error instanceof Error ? error.message : "Unable to load settings.";
      setSettingsError(message);
    }
  }, []);

  useEffect(() => {
    loadSettingsSnapshot();
  }, [loadSettingsSnapshot]);

  const { data: statusData, loading: statusLoading, error: statusError, refresh: refreshStatus } = useStatusPoller({
    enabled: setupComplete && view === "dashboard",
    storageKey: STATUS_CACHE_KEY,
  });

  useEffect(() => {
    if (statusError && statusError !== lastStatusErrorRef.current) {
      showToast({ type: "error", message: statusError });
    }
    lastStatusErrorRef.current = statusError;
  }, [statusError, showToast]);

  useEffect(() => {
    return () => {
      if (toastTimer.current) {
        window.clearTimeout(toastTimer.current);
      }
    };
  }, []);

  const handleNavigate = (target: View) => {
    if (!setupComplete) {
      return;
    }
    setView(target);
  };

  const handleSettingsUpdated = useCallback((data: SettingsResponse) => {
    setSettingsSnapshot(data);
    writeJson(SETTINGS_CACHE_KEY, data);
    const complete = Boolean(data.setup_complete);
    setSetupComplete(complete);
  }, []);

  const handleSetupCompleteChange = useCallback((complete: boolean) => {
    setSetupComplete(complete);
  }, []);

  const handleInitialSetupComplete = useCallback(() => {
    setSetupComplete(true);
    setView("dashboard");
    loadSettingsSnapshot();
  }, [loadSettingsSnapshot]);

  return (
    <div className="flex min-h-screen flex-col bg-gradient-to-br from-blue-50 via-green-50 to-orange-50 dark:bg-gray-900">
      <Header activeView={setupComplete ? view : "dashboard"} setupComplete={setupComplete} onNavigate={handleNavigate} />

      {toast && (
        <div
          className={`fixed right-4 top-20 z-50 max-w-sm rounded-md px-4 py-3 text-sm shadow-lg ${
            toast.type === "success"
              ? "border border-green-200 bg-green-50 text-green-800 dark:border-green-700 dark:bg-green-900/40 dark:text-green-100"
              : "border border-red-200 bg-red-50 text-red-800 dark:border-red-700 dark:bg-red-900/40 dark:text-red-100"
          }`}
        >
          <div className="flex items-start justify-between gap-4">
            <span>{toast.message}</span>
            <button type="button" aria-label="Dismiss" className="text-lg leading-none text-current hover:opacity-70" onClick={dismissToast}>
              ×
            </button>
          </div>
        </div>
      )}

      <div className="mx-auto w-full max-w-4xl px-4 pt-4 text-sm">
        {settingsError && (
          <div className="mb-4 rounded border border-red-200 bg-red-50 px-3 py-2 text-red-700 dark:border-red-800 dark:bg-red-900/40 dark:text-red-100">
            <p>Failed to load settings snapshot: {settingsError}</p>
            <button type="button" className="mt-2 underline hover:text-red-900" onClick={loadSettingsSnapshot}>
              Retry
            </button>
          </div>
        )}
      </div>

      {!setupComplete ? (
        <InitialSetup onSetupComplete={handleInitialSetupComplete} onNotify={showToast} />
      ) : view === "dashboard" ? (
        <MainContent
          status={statusData}
          statusLoading={statusLoading}
          statusError={statusError}
          onRefresh={refreshStatus}
          onConfigure={() => setView("settings")}
          settings={settingsSnapshot}
        />
      ) : (
        <SetupMainContent
          onSetupCompleteChange={handleSetupCompleteChange}
          onSettingsUpdated={handleSettingsUpdated}
          onNotify={showToast}
          onExitToDashboard={() => setView("dashboard")}
        />
      )}
      <Footer />
    </div>
  );
};

export default IndexPage;
