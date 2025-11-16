export type SettingsResponse = {
  setup_complete?: boolean;
  wifi?: { ssid?: string };
  birdsong?: { url?: string; api_key?: string };
  recording?: { length_sec?: number; actual_length_sec?: number; interval_sec?: number; quality?: string };
  device?: { mdns?: string; location_name?: string; latitude?: number | null; longitude?: number | null };
};

export type SettingsPayload = {
  birdsong: { url: string; api_key: string };
  recording: { quality: string; interval_sec: number; length_sec?: number };
  device: { mdns: string; location_name: string; latitude: number | null; longitude: number | null };
};

export type WifiPayload = { ssid: string; password: string };

export type StatusResponse = {
  wifi?: { connected?: boolean; ssid?: string; rssi_dbm?: number; ap_name?: string };
  recorder?: {
    last_upload_secs?: number | null;
    queue_depth?: number | null;
    quality?: string;
    actual_secs?: number;
    configured_secs?: number;
    sample_rate_hz?: number;
  };
  resources?: { free_heap_bytes?: number | null; flash_used_pct?: number | null };
  system?: { uptime_secs?: number | null; firmware?: string; ip?: string; mac?: string };
  battery?: { status?: string; percent?: number | null; voltage?: number | null };
};

export async function jsonFetch<T>(url: string, init?: RequestInit): Promise<T> {
  const response = await fetch(url, init);
  if (!response.ok) {
    let errorMessage = response.statusText || "Request failed";
    try {
      const data = await response.json();
      if (typeof data?.error === "string") {
        errorMessage = data.error;
      }
    } catch {
      // ignore non-JSON error body
    }
    throw new Error(errorMessage);
  }

  if (response.status === 204) {
    return {} as T;
  }

  try {
    return (await response.json()) as T;
  } catch {
    return {} as T;
  }
}

export const fetchSettings = () => jsonFetch<SettingsResponse>("/api/settings");

export const postSettings = (payload: SettingsPayload) =>
  jsonFetch("/api/settings", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload),
  });

export const postWifi = (payload: WifiPayload) =>
  jsonFetch("/api/wifi", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload),
  });

export const fetchStatus = () => jsonFetch<StatusResponse>("/api/status");
