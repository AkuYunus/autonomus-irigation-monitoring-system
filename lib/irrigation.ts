// Definisi bersama website <-> firmware multi pompa & multi sensor.
// Nilai batas dan aturan validasi HARUS sama dengan firmware
// (SmartIrrigation_MultiPump.ino), karena firmware memvalidasi ulang.

export const MAX_SENSORS = 6;
export const MAX_PUMPS = 4;
export const NAME_MAX = 20;

// Sensor analog wajib ADC1; relay memakai GPIO output yang aman.
export const SENSOR_PINS = [32, 33, 34, 35, 36, 39];
export const PUMP_PINS = [13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27];

export const TOPICS = {
  // Topic lama (perintah suara/dashboard untuk SEMUA pompa)
  control: "SmartIrr/status/pompa1",
  average: "SmartIrr/stat/pompa1",
  anyPump: "SmartIrr/Conn/Pompa1",
  mode: "SmartIrr/status/mode1",
  // Telemetri per perangkat (nomor = slot + 1)
  sensorBase: "SmartIrr/stat/sensor",
  adcBase: "SmartIrr/stat/adc",
  pumpBase: "SmartIrr/Conn/pump",
  // Konfigurasi aktif dari ESP32 (retained)
  infoSensorBase: "SmartIrr/info/sensor",
  infoPumpBase: "SmartIrr/info/pump",
  infoSchedule: "SmartIrr/info/schedule",
  infoRev: "SmartIrr/info/rev",
  infoResult: "SmartIrr/info/result",
  // Perintah konfigurasi ke ESP32
  cmdSensorBase: "SmartIrr/cmd/sensor",
  cmdPumpBase: "SmartIrr/cmd/pump",
  cmdSchedule: "SmartIrr/cmd/schedule",
} as const;

export type SensorInfo = { name: string; pin: number; dry: number; wet: number };

export type PumpInfo = {
  name: string;
  pin: number;
  activeLow: boolean;
  start: number;
  stop: number;
  maxRun: number;
  interval: number;
  mask: number;
};

export type ScheduleInfo = { enabled: boolean; start: string; end: string };

export type SensorState = { info: SensorInfo; moisture: number | null; adc: number | null };
export type PumpState = { info: PumpInfo; on: boolean | null };

export const DEFAULT_SENSOR: Omit<SensorInfo, "name" | "pin"> = { dry: 4095, wet: 1500 };
export const DEFAULT_PUMP = { start: 42, stop: 50, maxRun: 600, interval: 60 };

// ---------- Parsing ----------
export function parseMoisture(payload: string): number | null {
  const trimmed = payload.trim();
  const value = Number(trimmed);
  if (trimmed !== "" && Number.isFinite(value)) return Math.min(100, Math.max(0, value));
  return null;
}

export function parseOnOff(payload: string): boolean | null {
  const v = payload.trim().toUpperCase();
  if (["1", "ON", "TRUE"].includes(v)) return true;
  if (["0", "OFF", "FALSE"].includes(v)) return false;
  return null;
}

function isRecord(v: unknown): v is Record<string, unknown> {
  return typeof v === "object" && v !== null;
}

export function parseSensorInfo(payload: string): SensorInfo | null {
  try {
    const j: unknown = JSON.parse(payload);
    if (!isRecord(j)) return null;
    const { name, pin, dry, wet } = j;
    if (typeof name !== "string" || typeof pin !== "number" || typeof dry !== "number" || typeof wet !== "number") return null;
    return { name, pin, dry, wet };
  } catch {
    return null;
  }
}

export function parsePumpInfo(payload: string): PumpInfo | null {
  try {
    const j: unknown = JSON.parse(payload);
    if (!isRecord(j)) return null;
    const { name, pin, activeLow, start, stop, maxRun, interval, mask } = j;
    if (
      typeof name !== "string" || typeof pin !== "number" || typeof start !== "number" ||
      typeof stop !== "number" || typeof maxRun !== "number" || typeof interval !== "number" ||
      typeof mask !== "number"
    ) return null;
    return { name, pin, activeLow: Number(activeLow) === 1, start, stop, maxRun, interval, mask };
  } catch {
    return null;
  }
}

export function parseScheduleInfo(payload: string): ScheduleInfo | null {
  try {
    const j: unknown = JSON.parse(payload);
    if (!isRecord(j)) return null;
    const { enabled, start, end } = j;
    if (typeof start !== "string" || typeof end !== "string") return null;
    return { enabled: Number(enabled) === 1, start, end };
  } catch {
    return null;
  }
}

// ---------- Validasi (sama dengan firmware) ----------
export function cleanName(input: string): string {
  return input
    .replace(/[^\x20-\x7E]/g, "")
    .replace(/["\\<>&'|]/g, "")
    .trim()
    .slice(0, NAME_MAX);
}

const isInt = (v: number) => Number.isInteger(v);
const isTime = (v: string) => /^([01]\d|2[0-3]):[0-5]\d$/.test(v);

export function validateSensor(s: SensorInfo, usedPins: number[]): string | null {
  if (!SENSOR_PINS.includes(s.pin)) return "Pin sensor harus ADC1: 32, 33, 34, 35, 36, atau 39.";
  if (usedPins.includes(s.pin)) return "Pin tersebut sudah dipakai sensor lain.";
  if (!isInt(s.dry) || !isInt(s.wet) || s.dry < 1 || s.dry > 4095 || s.wet < 0 || s.wet >= s.dry || s.dry - s.wet < 100) {
    return "Kalibrasi tidak valid: ADC kering harus lebih besar dari ADC basah (selisih minimal 100).";
  }
  return null;
}

export function validatePump(p: PumpInfo, usedPins: number[]): string | null {
  if (!PUMP_PINS.includes(p.pin)) return "Pin relay tidak diizinkan.";
  if (usedPins.includes(p.pin)) return "Pin tersebut sudah dipakai pompa lain.";
  if (!isInt(p.start) || !isInt(p.stop) || p.start < 0 || p.start > 99 || p.stop < 1 || p.stop > 100 || p.start >= p.stop) {
    return "Batas kelembapan tidak valid: nilai nyala harus lebih kecil dari nilai mati.";
  }
  if (!isInt(p.maxRun) || p.maxRun < 1 || p.maxRun > 3600) return "Durasi maksimum harus 1 sampai 3600 detik.";
  if (!isInt(p.interval) || p.interval < 0 || p.interval > 604800) return "Jeda harus 0 sampai 604800 detik.";
  return null;
}

export function validateSchedule(s: ScheduleInfo): string | null {
  if (!isTime(s.start) || !isTime(s.end)) return "Format jam tidak valid.";
  if (s.enabled && s.start === s.end) return "Jam mulai dan selesai tidak boleh sama.";
  return null;
}

// ---------- Payload perintah ke firmware ----------
export const sensorPayload = (s: SensorInfo) => [cleanName(s.name), s.pin, s.dry, s.wet].join("|");

export const pumpPayload = (p: PumpInfo) =>
  [cleanName(p.name), p.pin, p.activeLow ? 1 : 0, p.start, p.stop, p.maxRun, p.interval, p.mask].join("|");

export const schedulePayload = (s: ScheduleInfo) => [s.enabled ? 1 : 0, s.start, s.end].join("|");

// ---------- Tampilan ----------
export function defaultSensorName(slot: number) {
  return `Sensor ${slot + 1}`;
}

export function defaultPumpName(slot: number) {
  return `Pompa ${slot + 1}`;
}

export function formatDuration(seconds: number): string {
  if (seconds < 60) return `${seconds} dtk`;
  if (seconds < 3600) return `${Math.round(seconds / 60)} mnt`;
  if (seconds < 86400) return `${Math.round(seconds / 360) / 10} jam`;
  return `${Math.round(seconds / 8640) / 10} hari`;
}

export function moistureFromAdc(adc: number, dry: number, wet: number): number {
  const range = dry - wet;
  if (range <= 0) return 0;
  return Math.max(0, Math.min(100, Math.trunc(((dry - adc) * 100) / range)));
}
