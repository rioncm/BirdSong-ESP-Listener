import React from "react";
import { SettingsResponse, StatusResponse } from "../lib/api";

type Props = {
  status: StatusResponse | null;
  statusLoading: boolean;
  statusError: string | null;
  onRefresh: () => void;
  onConfigure: () => void;
  settings: SettingsResponse | null;
};

const formatNumber = (value?: number | null, opts?: { suffix?: string; digits?: number }) => {
  if (value === null || value === undefined || Number.isNaN(value)) {
    return "—";
  }
  const { suffix = "", digits = 0 } = opts ?? {};
  const formatted = digits > 0 ? value.toFixed(digits) : Math.round(value).toString();
  return `${formatted}${suffix}`;
};

const formatSeconds = (value?: number | null) => {
  if (value === null || value === undefined || Number.isNaN(value)) {
    return "—";
  }
  if (value < 60) {
    return `${value}s`;
  }
  const minutes = Math.floor(value / 60);
  const seconds = value % 60;
  if (minutes < 60) {
    return seconds ? `${minutes}m ${seconds}s` : `${minutes}m`;
  }
  const hours = Math.floor(minutes / 60);
  const remainingMinutes = minutes % 60;
  return remainingMinutes ? `${hours}h ${remainingMinutes}m` : `${hours}h`;
};

const describeBattery = (status: StatusResponse | null, loading: boolean) => {
  if (loading) {
    return "Loading…";
  }
  const battery = status?.battery;
  if (!battery || battery.status === "unavailable") {
    return "Awaiting hardware";
  }

  const parts: string[] = [];
  if (battery.percent != null) {
    parts.push(`${battery.percent}%`);
  } else {
    parts.push("—");
  }
  if (typeof battery.voltage === "number" && !Number.isNaN(battery.voltage)) {
    parts.push(`${battery.voltage.toFixed(2)} V`);
  }
  if (battery.status && battery.status !== "ok") {
    const statusLabel = battery.status.charAt(0).toUpperCase() + battery.status.slice(1);
    parts.push(statusLabel);
  }
  return parts.join(" • ");
};

const MainContent: React.FC<Props> = ({ status, statusLoading, statusError, onRefresh, onConfigure, settings }) => {
  const stats = [
    {
      label: "Wi-Fi RSSI",
      value: statusLoading ? "Loading…" : formatNumber(status?.wifi?.rssi_dbm, { suffix: " dBm" }),
      iconBg: "bg-blue-100 dark:bg-blue-900",
      iconColor: "text-blue-600 dark:text-blue-400",
      icon: (
        <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M7 8c1.5-1.5 3.5-2.5 5-2.5s3.5 1 5 2.5m-8 4c.8-.8 2-1.5 3-1.5s2.2.7 3 1.5M12 17h.01M5 3a17 17 0 0114 0c4.3 2.3 4.3 6.7 0 9a17 17 0 01-14 0c-4.3-2.3-4.3-6.7 0-9z" />
      ),
    },
    {
      label: "Free Heap",
      value: statusLoading ? "Loading…" : formatNumber((status?.resources?.free_heap_bytes ?? 0) / 1024, { suffix: " kB" }),
      iconBg: "bg-green-100 dark:bg-green-900",
      iconColor: "text-green-600 dark:text-green-400",
      icon: (
        <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M4 7v10c0 2.21 3.582 4 8 4s8-1.79 8-4V7M4 7c0 2.21 3.582 4 8 4s8-1.79 8-4M4 7c0-2.21 3.582-4 8-4s8 1.79 8 4" />
      ),
    },
    {
      label: "Last Upload",
      value: statusLoading ? "Loading…" : formatSeconds(status?.recorder?.last_upload_secs),
      iconBg: "bg-purple-100 dark:bg-purple-900",
      iconColor: "text-purple-600 dark:text-purple-400",
      icon: <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M12 8v4l3 3m6-3a9 9 0 11-18 0 9 9 0 0118 0z" />,
    },
    {
      label: "Recorder Queue",
      value: statusLoading ? "Loading…" : formatNumber(status?.recorder?.queue_depth),
      iconBg: "bg-orange-100 dark:bg-orange-900",
      iconColor: "text-orange-600 dark:text-orange-400",
      icon: <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M4 4v6h16V4M4 14v6h16v-6" />,
    },
    {
      label: "Battery",
      value: describeBattery(status, statusLoading),
      iconBg: "bg-yellow-100 dark:bg-yellow-900",
      iconColor: "text-yellow-600 dark:text-yellow-400",
      icon: <path strokeLinecap="round" strokeLinejoin="round" strokeWidth={2} d="M13 10V3L4 14h7v7l9-11h-7z" />,
    },
  ];

  const actualLengthSec =
      status?.recorder?.actual_secs ??
      settings?.recording?.actual_length_sec ??
      settings?.recording?.length_sec;
  const systemInfo = [
    { label: "Device Name", value: settings?.device?.mdns ?? "—" },
    { label: "Location", value: settings?.device?.location_name ?? "—" },
    { label: "Recording Quality", value: status?.recorder?.quality ?? settings?.recording?.quality ?? "best" },
    { label: "Capture Length", value: formatSeconds(actualLengthSec) },
    { label: "Recording Interval", value: formatSeconds(settings?.recording?.interval_sec) },
    { label: "Firmware", value: status?.system?.firmware ?? "—" },
    { label: "IP Address", value: status?.system?.ip ?? "—" },
    { label: "MAC Address", value: status?.system?.mac ?? "—" },
    { label: "Wi-Fi SSID", value: status?.wifi?.ssid ?? "—" },
    { label: "Uptime", value: formatSeconds(status?.system?.uptime_secs) },
    { label: "Flash Used", value: formatNumber(status?.resources?.flash_used_pct, { suffix: "%", digits: 1 }) },
  ];

  return (
    <main className="mx-auto flex w-full max-w-7xl flex-1 flex-col px-4 py-8 sm:px-6 lg:px-8">
      <div className="mb-8">
        <div className="mb-6 flex flex-wrap items-center justify-between gap-4">
          <p className="text-3xl font-bold text-gray-900 dark:text-white">Dashboard</p>
          <div className="flex items-center gap-3 text-sm">
            {statusError && (
              <span className="rounded border border-red-200 bg-red-50 px-3 py-1 text-red-700 dark:border-red-800 dark:bg-red-900/40 dark:text-red-200">
                {statusError}
              </span>
            )}
            <button
              type="button"
              onClick={onRefresh}
              className="rounded-md border border-white/40 px-3 py-1 text-white hover:bg-white/20"
              disabled={statusLoading}
            >
              {statusLoading ? "Refreshing…" : "Refresh"}
            </button>
          </div>
        </div>

        <div className="grid grid-cols-1 gap-6 md:grid-cols-2 lg:grid-cols-5">
          {stats.map((stat) => (
            <div key={stat.label} className="rounded-lg bg-white p-6 shadow dark:bg-gray-800">
              <div className="flex items-center justify-between">
                <div>
                  <p className="text-sm font-medium text-gray-600 dark:text-gray-400">{stat.label}</p>
                  <p className="mt-2 text-2xl font-bold text-gray-900 dark:text-white">{stat.value}</p>
                </div>
                <div className={`rounded-full p-3 ${stat.iconBg}`}>
                  <svg className={`h-6 w-6 ${stat.iconColor}`} fill="none" stroke="currentColor" viewBox="0 0 24 24">
                    {stat.icon}
                  </svg>
                </div>
              </div>
            </div>
          ))}
        </div>
      </div>

      <div className="mb-8 rounded-lg bg-white p-6 shadow dark:bg-gray-800">
        <div className="mb-4 flex items-center justify-between">
          <p className="text-xl font-semibold text-gray-900 dark:text-white">System Information</p>
          <button
            type="button"
            onClick={onConfigure}
            className="flex items-center gap-2 rounded-md bg-gradient-to-r from-blue-500 to-green-500 px-4 py-2 text-sm font-medium text-white shadow hover:opacity-90"
          >
            Configure
          </button>
        </div>
        <div className="grid grid-cols-1 gap-4 md:grid-cols-2">
          {systemInfo.map((item) => (
            <div key={item.label} className="border-b border-gray-200 pb-3 dark:border-gray-700">
              <p className="text-sm text-gray-600 dark:text-gray-400">{item.label}</p>
              <p className="mt-1 text-base font-medium text-gray-900 dark:text-white">{item.value}</p>
            </div>
          ))}
        </div>
      </div>

      <div className="rounded-lg bg-white p-6 shadow dark:bg-gray-800">
        <p className="mb-4 text-xl font-semibold text-gray-900 dark:text-white">Quick Actions</p>
        <div className="grid grid-cols-1 gap-4 sm:grid-cols-2 lg:grid-cols-3">
          {["Restart", "Update", "Export Logs"].map((label) => (
            <button
              key={label}
              type="button"
              className="flex items-center justify-center gap-2 rounded-lg border border-gray-300 px-4 py-3 text-sm font-medium text-gray-700 hover:bg-gray-50 disabled:cursor-not-allowed disabled:opacity-60 dark:border-gray-600 dark:text-gray-300 dark:hover:bg-gray-700"
              disabled
            >
              <span>{label}</span>
              <span className="text-xs text-gray-400">(coming soon)</span>
            </button>
          ))}
        </div>
      </div>
    </main>
  );
};

export default MainContent;
