"use client";

import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from "react";
import mqtt, { type MqttClient } from "mqtt";
import {
  MAX_PUMPS,
  MAX_SENSORS,
  TOPICS,
  parseMoisture,
  parseOnOff,
  parsePumpInfo,
  parseScheduleInfo,
  parseSensorInfo,
  type PumpInfo,
  type ScheduleInfo,
  type SensorInfo,
} from "./irrigation";

export type HistoryPoint = { time: string; avg: number; [key: string]: number | string | null };

export type SensorSlot = { info: SensorInfo | null; moisture: number | null; adc: number | null };
export type PumpSlot = { info: PumpInfo | null; on: boolean | null };

export type ConfigResult = { seq: number; ok: boolean; text: string };

export type IrrigationSnapshot = {
  mqttConfigured: boolean;
  mqttConnected: boolean;
  mqttError: string;
  deviceOnline: boolean;
  avg: number | null;
  anyPumpOn: boolean | null;
  mode: "AUTO" | "MANUAL";
  modeSynced: boolean;
  sensors: SensorSlot[];
  pumps: PumpSlot[];
  schedule: ScheduleInfo | null;
  infoRev: string | null;
  history: HistoryPoint[];
  lastUpdate: string;
  result: ConfigResult | null;
};

type IrrigationContextValue = IrrigationSnapshot & {
  /** Kirim AUTO | MANUAL | ON | OFF (berlaku untuk seluruh pompa). */
  publishCommand: (command: "AUTO" | "MANUAL" | "ON" | "OFF") => boolean;
  /** Kirim konfigurasi ke ESP32. payload "DELETE" menghapus slot. */
  sendConfig: (target: "sensor" | "pump" | "schedule", slot: number, payload: string) => boolean;
};

const mqttHost = process.env.NEXT_PUBLIC_MQTT_HOST;
const mqttPort = process.env.NEXT_PUBLIC_MQTT_PORT || "8084";
const mqttPath = process.env.NEXT_PUBLIC_MQTT_PATH || "/mqtt";
const mqttUsername = process.env.NEXT_PUBLIC_MQTT_USERNAME;
const mqttPassword = process.env.NEXT_PUBLIC_MQTT_PASSWORD;
const mqttConfigured = Boolean(mqttHost && mqttUsername && mqttPassword);

const HISTORY_LIMIT = 60;
const ONLINE_WINDOW_MS = 5_000;

export function formatClock(date: Date) {
  return date.toLocaleTimeString("id-ID", { hour: "2-digit", minute: "2-digit", second: "2-digit" });
}

const emptySensors = (): SensorSlot[] =>
  Array.from({ length: MAX_SENSORS }, () => ({ info: null, moisture: null, adc: null }));
const emptyPumps = (): PumpSlot[] => Array.from({ length: MAX_PUMPS }, () => ({ info: null, on: null }));

function slotFromTopic(topic: string, base: string, max: number): number | null {
  if (!topic.startsWith(`${base}/`)) return null;
  const n = Number(topic.slice(base.length + 1));
  if (!Number.isInteger(n) || n < 1 || n > max) return null;
  return n - 1;
}

const IrrigationContext = createContext<IrrigationContextValue | null>(null);

export function IrrigationProvider({ children }: { children: React.ReactNode }) {
  const clientRef = useRef<MqttClient | null>(null);
  const seqRef = useRef(0);

  // Data diterima beberapa belas pesan per detik; disimpan di ref lalu
  // dipindahkan ke state paling cepat tiap 250 ms agar render tetap ringan.
  const store = useRef<IrrigationSnapshot>({
    mqttConfigured,
    mqttConnected: false,
    mqttError: mqttConfigured ? "" : "Konfigurasi MQTT belum lengkap. Periksa variabel NEXT_PUBLIC_MQTT_* di .env.local.",
    deviceOnline: false,
    avg: null,
    anyPumpOn: null,
    mode: "AUTO",
    modeSynced: false,
    sensors: emptySensors(),
    pumps: emptyPumps(),
    schedule: null,
    infoRev: null,
    history: [],
    lastUpdate: "Belum ada data",
    result: null,
  });
  const lastTelemetryAt = useRef<number | null>(null);
  const flushTimer = useRef<number | null>(null);
  const [snapshot, setSnapshot] = useState<IrrigationSnapshot>(store.current);

  const flush = useCallback(() => {
    if (flushTimer.current !== null) return;
    flushTimer.current = window.setTimeout(() => {
      flushTimer.current = null;
      const s = store.current;
      setSnapshot({ ...s, sensors: s.sensors.map((x) => ({ ...x })), pumps: s.pumps.map((x) => ({ ...x })) });
    }, 250);
  }, []);

  useEffect(() => {
    if (!mqttConfigured) return;

    const client = mqtt.connect(`wss://${mqttHost}:${mqttPort}${mqttPath}`, {
      username: mqttUsername,
      password: mqttPassword,
      clientId: `smart-irrigation-web-${Math.random().toString(16).slice(2, 10)}`,
      clean: true,
      connectTimeout: 10_000,
      reconnectPeriod: 3_000,
      keepalive: 30,
    });
    clientRef.current = client;

    client.on("connect", () => {
      store.current.mqttConnected = true;
      store.current.mqttError = "";
      flush();

      client.subscribe(
        [
          TOPICS.average,
          TOPICS.anyPump,
          TOPICS.mode,
          `${TOPICS.sensorBase}/+`,
          `${TOPICS.adcBase}/+`,
          `${TOPICS.pumpBase}/+`,
          `${TOPICS.infoSensorBase}/+`,
          `${TOPICS.infoPumpBase}/+`,
          TOPICS.infoSchedule,
          TOPICS.infoRev,
          TOPICS.infoResult,
        ],
        { qos: 0 },
        (error) => {
          if (error) {
            store.current.mqttError = `Gagal subscribe topic: ${error.message}`;
            flush();
          }
        }
      );
    });

    const down = () => {
      store.current.mqttConnected = false;
      flush();
    };
    client.on("reconnect", down);
    client.on("offline", down);
    client.on("close", down);
    client.on("error", (error) => {
      store.current.mqttConnected = false;
      store.current.mqttError = error.message || "Koneksi MQTT mengalami kesalahan.";
      flush();
    });

    client.on("message", (topic, message) => {
      const payload = message.toString().trim();
      const s = store.current;

      if (topic === TOPICS.average) {
        const value = parseMoisture(payload);
        if (value !== null) {
          s.avg = value;
          s.lastUpdate = formatClock(new Date());
          lastTelemetryAt.current = Date.now();
          s.deviceOnline = true;
        }
      } else if (topic === TOPICS.anyPump) {
        const on = parseOnOff(payload);
        if (on !== null) s.anyPumpOn = on;
      } else if (topic === TOPICS.mode) {
        const m = payload.toUpperCase();
        if (m === "AUTO" || m === "MANUAL") {
          s.mode = m;
          s.modeSynced = true;
        }
      } else if (topic === TOPICS.infoSchedule) {
        s.schedule = parseScheduleInfo(payload);
      } else if (topic === TOPICS.infoRev) {
        s.infoRev = payload || null;
      } else if (topic === TOPICS.infoResult) {
        const [status, ...rest] = payload.split("|");
        if (status === "OK" || status === "ERR") {
          seqRef.current += 1;
          s.result = { seq: seqRef.current, ok: status === "OK", text: rest.join("|") };
        }
      } else {
        let slot = slotFromTopic(topic, TOPICS.sensorBase, MAX_SENSORS);
        if (slot !== null) {
          const v = parseMoisture(payload);
          if (v !== null) s.sensors[slot].moisture = v;
        } else if ((slot = slotFromTopic(topic, TOPICS.adcBase, MAX_SENSORS)) !== null) {
          const v = Number(payload);
          if (payload !== "" && Number.isFinite(v)) s.sensors[slot].adc = v;
        } else if ((slot = slotFromTopic(topic, TOPICS.infoSensorBase, MAX_SENSORS)) !== null) {
          const info = payload ? parseSensorInfo(payload) : null;
          s.sensors[slot].info = info;
          if (!info) {
            s.sensors[slot].moisture = null;
            s.sensors[slot].adc = null;
          }
        } else if ((slot = slotFromTopic(topic, TOPICS.pumpBase, MAX_PUMPS)) !== null) {
          const on = parseOnOff(payload);
          if (on !== null) s.pumps[slot].on = on;
        } else if ((slot = slotFromTopic(topic, TOPICS.infoPumpBase, MAX_PUMPS)) !== null) {
          const info = payload ? parsePumpInfo(payload) : null;
          s.pumps[slot].info = info;
          if (!info) s.pumps[slot].on = null;
        }
      }

      flush();
    });

    return () => {
      client.end(true);
      clientRef.current = null;
    };
  }, [flush]);

  // ESP32 dianggap online bila rata-rata kelembapan diterima dalam 5 detik terakhir.
  // Titik riwayat grafik diambil tiap 2 detik.
  useEffect(() => {
    const online = window.setInterval(() => {
      const s = store.current;
      const next = lastTelemetryAt.current !== null && Date.now() - lastTelemetryAt.current < ONLINE_WINDOW_MS;
      if (next !== s.deviceOnline) {
        s.deviceOnline = next;
        flush();
      }
    }, 1_000);

    const history = window.setInterval(() => {
      const s = store.current;
      if (s.avg === null || !s.deviceOnline) return;
      const point: HistoryPoint = { time: formatClock(new Date()), avg: s.avg };
      s.sensors.forEach((slot, i) => {
        point[`s${i}`] = slot.info && slot.moisture !== null ? slot.moisture : null;
      });
      s.history = [...s.history, point].slice(-HISTORY_LIMIT);
      flush();
    }, 2_000);

    return () => {
      window.clearInterval(online);
      window.clearInterval(history);
      if (flushTimer.current !== null) window.clearTimeout(flushTimer.current);
      flushTimer.current = null;
    };
  }, [flush]);

  const publish = useCallback(
    (topic: string, payload: string, qos: 0 | 1) => {
      const client = clientRef.current;
      if (!client || !client.connected) {
        store.current.mqttError = "Website belum terhubung ke broker MQTT.";
        flush();
        return false;
      }
      client.publish(topic, payload, { qos, retain: false }, (error) => {
        if (error) {
          store.current.mqttError = `Perintah gagal dikirim: ${error.message}`;
          flush();
        }
      });
      return true;
    },
    [flush]
  );

  const publishCommand = useCallback(
    (command: "AUTO" | "MANUAL" | "ON" | "OFF") => publish(TOPICS.control, command, 0),
    [publish]
  );

  const sendConfig = useCallback(
    (target: "sensor" | "pump" | "schedule", slot: number, payload: string) => {
      const topic =
        target === "schedule"
          ? TOPICS.cmdSchedule
          : `${target === "sensor" ? TOPICS.cmdSensorBase : TOPICS.cmdPumpBase}/${slot + 1}`;
      return publish(topic, payload, 1);
    },
    [publish]
  );

  const value = useMemo<IrrigationContextValue>(
    () => ({ ...snapshot, publishCommand, sendConfig }),
    [snapshot, publishCommand, sendConfig]
  );

  return <IrrigationContext.Provider value={value}>{children}</IrrigationContext.Provider>;
}

export function useIrrigation(): IrrigationContextValue {
  const ctx = useContext(IrrigationContext);
  if (!ctx) throw new Error("useIrrigation harus dipakai di dalam IrrigationProvider.");
  return ctx;
}

// ---------- Turunan yang dipakai banyak halaman ----------
export function activeSensors(s: IrrigationSnapshot) {
  return s.sensors
    .map((slot, index) => ({ ...slot, index }))
    .filter((x): x is SensorSlot & { info: SensorInfo; index: number } => x.info !== null);
}

export function activePumps(s: IrrigationSnapshot) {
  return s.pumps
    .map((slot, index) => ({ ...slot, index }))
    .filter((x): x is PumpSlot & { info: PumpInfo; index: number } => x.info !== null);
}
