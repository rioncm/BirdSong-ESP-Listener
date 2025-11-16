import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import { fetchStatus, StatusResponse } from "../lib/api";
import { readJson, writeJson } from "../lib/storage";

type Options = {
  intervalMs?: number;
  enabled?: boolean;
  storageKey?: string;
};

export function useStatusPoller({ intervalMs = 5000, enabled = true, storageKey }: Options = {}) {
  const initialData = useMemo(() => (storageKey ? readJson<StatusResponse>(storageKey) : null), [storageKey]);
  const [data, setData] = useState<StatusResponse | null>(initialData);
  const [loading, setLoading] = useState(() => !initialData);
  const [error, setError] = useState<string | null>(null);
  const intervalRef = useRef<number | null>(null);

  const fetchOnce = useCallback(
    async (opts?: { suppressLoading?: boolean }) => {
      if (!enabled) {
        return;
      }
      if (!opts?.suppressLoading) {
        setLoading(true);
      }
      setError(null);
      try {
        const status = await fetchStatus();
        setData(status);
        if (storageKey) {
          writeJson(storageKey, status);
        }
      } catch (err) {
        const message = err instanceof Error ? err.message : "Unable to load status.";
        setError(message);
      } finally {
        setLoading(false);
      }
    },
    [enabled, storageKey]
  );

  useEffect(() => {
    if (!enabled) {
      setLoading(false);
      return;
    }
    fetchOnce({ suppressLoading: false });
  }, [enabled, fetchOnce]);

  useEffect(() => {
    if (!enabled) {
      if (intervalRef.current) {
        window.clearInterval(intervalRef.current);
        intervalRef.current = null;
      }
      return;
    }

    const tick = () => {
      if (document.visibilityState === "visible") {
        fetchOnce({ suppressLoading: true });
      }
    };

    intervalRef.current = window.setInterval(tick, intervalMs);

    const handleVisibility = () => {
      if (document.visibilityState === "visible") {
        fetchOnce({ suppressLoading: true });
      }
    };
    document.addEventListener("visibilitychange", handleVisibility);

    return () => {
      if (intervalRef.current) {
        window.clearInterval(intervalRef.current);
        intervalRef.current = null;
      }
      document.removeEventListener("visibilitychange", handleVisibility);
    };
  }, [enabled, fetchOnce, intervalMs]);

  return {
    data,
    loading,
    error,
    refresh: () => fetchOnce({ suppressLoading: false }),
  };
}
