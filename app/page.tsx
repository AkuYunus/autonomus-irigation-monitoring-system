"use client";

import { useCallback, useEffect, useRef, useState } from "react";
import Link from "next/link";
import {
  Activity, Clock3, Cpu, Droplets, Mic, MicOff, Power, Radio, Settings, Sprout, Volume2, Wifi,
} from "lucide-react";
import { CartesianGrid, Line, LineChart, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";
import AppShell from "@/components/app-shell";
import { activePumps, activeSensors, useIrrigation } from "@/lib/irrigation-context";
import { MAX_PUMPS, MAX_SENSORS } from "@/lib/irrigation";

type SpeechRecognitionResultLike = ArrayLike<{ transcript: string }>;
type SpeechRecognitionEventLike = { results: ArrayLike<SpeechRecognitionResultLike> };
type SpeechRecognitionLike = {
  lang: string;
  continuous: boolean;
  interimResults: boolean;
  onresult: ((event: SpeechRecognitionEventLike) => void) | null;
  onerror: ((event: { error: string }) => void) | null;
  onend: (() => void) | null;
  start: () => void;
  stop: () => void;
};
type SpeechRecognitionConstructor = new () => SpeechRecognitionLike;

const SENSOR_COLORS = ["#2878E5", "#059669", "#D97706", "#7C3AED", "#DB2777", "#0891B2"];

export default function Dashboard() {
  const irrigation = useIrrigation();
  const { mqttConnected, deviceOnline, avg, mode, modeSynced, history, lastUpdate, publishCommand } = irrigation;

  const sensors = activeSensors(irrigation);
  const pumps = activePumps(irrigation);
  const pumpsOn = pumps.filter((p) => p.on).length;
  const reporting = sensors.filter((s) => s.moisture !== null);
  const driest = reporting.length ? reporting.reduce((a, b) => ((a.moisture ?? 101) <= (b.moisture ?? 101) ? a : b)) : null;
  const hasConfig = sensors.length > 0 || pumps.length > 0;

  const [voiceListening, setVoiceListening] = useState(false);
  const [voiceMessage, setVoiceMessage] = useState("Tekan tombol mikrofon lalu ucapkan perintah.");
  const [lastVoiceCommand, setLastVoiceCommand] = useState("");
  const recognitionRef = useRef<SpeechRecognitionLike | null>(null);

  useEffect(() => {
    return () => {
      recognitionRef.current?.stop();
      if ("speechSynthesis" in window) window.speechSynthesis.cancel();
    };
  }, []);

  const changeMode = useCallback((next: "AUTO" | "MANUAL") => publishCommand(next), [publishCommand]);

  const speak = useCallback((message: string) => {
    if (!("speechSynthesis" in window)) return;
    window.speechSynthesis.cancel();
    const utterance = new SpeechSynthesisUtterance(message);
    utterance.lang = "id-ID";
    window.speechSynthesis.speak(utterance);
  }, []);

  const handleVoiceCommand = useCallback(
    (rawTranscript: string) => {
      const command = rawTranscript.toLowerCase().replace(/[.,!?]/g, " ").replace(/\s+/g, " ").trim();
      setLastVoiceCommand(rawTranscript);
      const respond = (message: string) => {
        setVoiceMessage(message);
        speak(message);
      };
      const needMqtt = () => {
        if (mqttConnected) return false;
        respond("Koneksi MQTT belum tersedia.");
        return true;
      };

      if (command.includes("status kelembapan") || command.includes("kelembapan tanah") || command.includes("cek tanah")) {
        if (avg === null) return respond("Data kelembapan belum tersedia.");
        const extra = sensors.length > 1 && driest?.moisture != null
          ? ` Sensor paling kering ${driest.info.name} ${driest.moisture} persen.` : "";
        return respond(`Rata-rata kelembapan tanah ${avg} persen.${extra}`);
      }

      if (command.includes("status pompa") || command.includes("cek pompa")) {
        if (pumps.length === 0) return respond("Belum ada pompa yang terdaftar.");
        return respond(`${pumpsOn} dari ${pumps.length} pompa sedang menyala.`);
      }

      if (command.includes("mode otomatis") || command === "otomatis" || command === "auto") {
        if (needMqtt()) return;
        changeMode("AUTO");
        return respond("Mode otomatis diaktifkan. Setiap pompa mengikuti sensornya.");
      }

      if (command.includes("mode manual") || command === "manual") {
        if (needMqtt()) return;
        changeMode("MANUAL");
        return respond("Mode manual diaktifkan.");
      }

      if (command.includes("pompa mati") || command.includes("matikan pompa") || command.includes("pompa off")) {
        if (needMqtt()) return;
        return respond(publishCommand("OFF") ? "Perintah mematikan semua pompa telah dikirim." : "Gagal mengirim perintah.");
      }

      if (
        command.includes("pompa nyala") || command.includes("pompa hidup") || command.includes("nyalakan pompa") ||
        command.includes("hidupkan pompa") || command.includes("pompa on")
      ) {
        if (needMqtt()) return;
        return respond(publishCommand("ON") ? "Perintah menyalakan semua pompa telah dikirim." : "Gagal mengirim perintah.");
      }

      respond("Perintah tidak dikenali. Silakan ulangi.");
    },
    [avg, driest, sensors.length, pumps.length, pumpsOn, mqttConnected, publishCommand, speak, changeMode]
  );

  const toggleVoiceRecognition = useCallback(() => {
    if (voiceListening) {
      recognitionRef.current?.stop();
      setVoiceListening(false);
      setVoiceMessage("Pengenalan suara dihentikan.");
      return;
    }

    const w = window as Window & {
      SpeechRecognition?: SpeechRecognitionConstructor;
      webkitSpeechRecognition?: SpeechRecognitionConstructor;
    };
    const API = w.SpeechRecognition || w.webkitSpeechRecognition;
    if (!API) {
      setVoiceMessage("Browser tidak mendukung pengenalan suara. Gunakan Chrome atau Edge.");
      return;
    }

    const recognition = new API();
    recognition.lang = "id-ID";
    recognition.continuous = false;
    recognition.interimResults = false;
    recognition.onresult = (event) => handleVoiceCommand(event.results[0]?.[0]?.transcript ?? "");
    recognition.onerror = (event) =>
      setVoiceMessage(event.error === "not-allowed" ? "Izin mikrofon ditolak. Aktifkan izin mikrofon." : `Pengenalan suara gagal: ${event.error}`);
    recognition.onend = () => setVoiceListening(false);
    recognitionRef.current = recognition;

    try {
      recognition.start();
      setVoiceListening(true);
      setVoiceMessage("Mendengarkan... silakan ucapkan perintah.");
    } catch {
      setVoiceListening(false);
      setVoiceMessage("Mikrofon gagal dimulai.");
    }
  }, [voiceListening, handleVoiceCommand]);

  const controlsDisabled = !mqttConnected || pumps.length === 0;

  return (
    <AppShell
      crumb="Dashboard"
      title="System Overview"
      description="Pantau kelembapan tanah dan kendalikan seluruh pompa irigasi."
      aside={
        <div className="flex items-center gap-2 rounded-lg border border-slate-200 bg-white px-3 py-2 text-xs text-slate-500">
          <Clock3 size={15} /> Last update: {lastUpdate}
        </div>
      }
    >
      {/* DEVICE STATUS */}
      <section className="mb-6 flex flex-wrap items-center justify-between gap-3 rounded-xl border border-slate-200 bg-white px-5 py-4">
        <div className="flex items-center gap-3">
          <div className="flex h-10 w-10 items-center justify-center rounded-lg bg-blue-50 text-blue-600"><Cpu size={21} /></div>
          <div>
            <p className="text-xs text-slate-400">Active Device</p>
            <p className="mt-1 text-sm font-bold text-slate-800">ESP32-001 · {sensors.length}/{MAX_SENSORS} sensor · {pumps.length}/{MAX_PUMPS} pompa</p>
          </div>
        </div>
        <div className="flex flex-wrap items-center gap-5">
          <div className="flex items-center gap-2">
            <Wifi size={16} className={deviceOnline ? "text-emerald-500" : "text-slate-400"} />
            <span className="text-xs font-medium text-slate-500">{deviceOnline ? "ESP32 Online" : "ESP32 Offline"}</span>
          </div>
          <div className="flex items-center gap-2">
            <Radio size={16} className={mqttConnected ? "text-emerald-500" : "text-slate-400"} />
            <span className="text-xs font-medium text-slate-500">{mqttConnected ? "EMQX Connected" : "MQTT Offline"}</span>
          </div>
        </div>
      </section>

      {!hasConfig && (
        <div className="mb-6 rounded-xl border border-blue-100 bg-blue-50 px-5 py-4 text-sm text-blue-800">
          <p className="font-semibold">Belum ada sensor atau pompa terdaftar</p>
          <p className="mt-1 text-xs leading-relaxed text-blue-700">
            Daftar perangkat diambil dari ESP32. Pastikan ESP32 online dengan firmware multi pompa, lalu tambahkan sensor dan pompa di menu{" "}
            <Link href="/settings" className="font-bold underline">Configuration</Link>.
          </p>
        </div>
      )}

      {/* METRIC CARDS */}
      <section className="grid grid-cols-1 gap-4 sm:grid-cols-2 xl:grid-cols-4">
        <MetricCard
          title="AVG SOIL MOISTURE"
          value={avg === null || sensors.length === 0 ? "--" : `${avg}%`}
          description={driest?.moisture != null && sensors.length > 1 ? `Terkering: ${driest.info.name} ${driest.moisture}%` : "Rata-rata semua sensor"}
          icon={<Droplets size={21} />} color="blue" trend={avg === null ? "WAITING" : "LIVE DATA"}
        />
        <MetricCard
          title="SENSORS"
          value={`${reporting.length}/${sensors.length}`}
          description="Sensor mengirim data"
          icon={<Sprout size={21} />} color="purple" trend={sensors.length ? "REGISTERED" : "NONE"}
        />
        <MetricCard
          title="PUMPS ACTIVE"
          value={`${pumpsOn}/${pumps.length}`}
          description="Pompa sedang menyala"
          icon={<Power size={21} />} color="green" trend={pumps.length === 0 ? "NONE" : pumpsOn > 0 ? "ACTIVE" : "STANDBY"}
        />
        <MetricCard
          title="OPERATING MODE"
          value={mode}
          description="Berlaku untuk semua pompa"
          icon={<Settings size={21} />} color="orange" trend={modeSynced ? "DEVICE CONFIRMED" : "WAITING SYNC"}
        />
      </section>

      {/* CHART + CONTROL */}
      <section className="mt-6 grid grid-cols-1 gap-5 xl:grid-cols-3">
        <div className="rounded-xl border border-slate-200 bg-white p-5 md:p-6 xl:col-span-2">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <h3 className="text-sm font-bold text-slate-800">Soil Moisture Analytics</h3>
              <p className="mt-1 text-xs text-slate-400">Setiap sensor dan rata-rata (garis putus-putus)</p>
            </div>
            <div className="flex items-center gap-2 rounded-lg border border-slate-200 px-3 py-2 text-xs font-medium text-slate-600"><Radio size={14} /> Real-time</div>
          </div>

          <div className="mt-7 h-[280px] w-full">
            {history.length > 0 ? (
              <ResponsiveContainer width="100%" height="100%">
                <LineChart data={history} margin={{ top: 10, right: 10, left: -20, bottom: 0 }}>
                  <CartesianGrid stroke="#E9EEF5" strokeDasharray="4 4" vertical={false} />
                  <XAxis dataKey="time" tick={{ fill: "#94A3B8", fontSize: 11 }} axisLine={false} tickLine={false} dy={10} minTickGap={40} />
                  <YAxis domain={[0, 100]} tick={{ fill: "#94A3B8", fontSize: 11 }} axisLine={false} tickLine={false} ticks={[0, 20, 40, 60, 80, 100]} />
                  <Tooltip contentStyle={{ borderRadius: "10px", border: "1px solid #E2E8F0", fontSize: "12px" }} formatter={(value) => [`${value}%`]} />
                  {sensors.map((s) => (
                    <Line key={s.index} type="monotone" dataKey={`s${s.index}`} name={s.info.name} stroke={SENSOR_COLORS[s.index]} strokeWidth={2.5} dot={false} connectNulls isAnimationActive={false} />
                  ))}
                  {sensors.length > 1 && (
                    <Line type="monotone" dataKey="avg" name="Rata-rata" stroke="#64748B" strokeWidth={2} strokeDasharray="6 4" dot={false} isAnimationActive={false} />
                  )}
                </LineChart>
              </ResponsiveContainer>
            ) : (
              <div className="flex h-full items-center justify-center rounded-lg border border-dashed border-slate-200 text-center">
                <div>
                  <Activity className="mx-auto mb-2 text-slate-300" size={28} />
                  <p className="text-sm font-semibold text-slate-500">Waiting for sensor data</p>
                  <p className="mt-1 text-xs text-slate-400">Data akan muncul setelah ESP32 publish ke topic MQTT.</p>
                </div>
              </div>
            )}
          </div>

          <div className="mt-5 flex flex-wrap items-center justify-between gap-3 border-t border-slate-100 pt-4">
            <div className="flex flex-wrap items-center gap-x-4 gap-y-2">
              {sensors.map((s) => (
                <div key={s.index} className="flex items-center gap-2">
                  <span className="h-2.5 w-2.5 rounded-full" style={{ background: SENSOR_COLORS[s.index] }} />
                  <span className="text-xs text-slate-500">{s.info.name}</span>
                </div>
              ))}
            </div>
            <p className="text-[11px] text-slate-400">{history.length} live samples</p>
          </div>
        </div>

        {/* PUMP CONTROL */}
        <div className="rounded-xl border border-slate-200 bg-white p-5 md:p-6">
          <div className="flex items-center justify-between">
            <div>
              <h3 className="text-sm font-bold text-slate-800">Pump Controller</h3>
              <p className="mt-1 text-xs text-slate-400">Seluruh pompa terdaftar</p>
            </div>
            <div className="rounded-lg bg-blue-50 p-2 text-blue-600"><Power size={20} /></div>
          </div>

          <div className="my-5 rounded-xl border border-slate-100 bg-[#F7F9FC] px-4 py-5">
            {pumps.length === 0 ? (
              <p className="text-center text-xs text-slate-400">Belum ada pompa. Tambahkan di menu Configuration.</p>
            ) : (
              <ul className="space-y-2.5">
                {pumps.map((p) => (
                  <li key={p.index} className="flex items-center justify-between gap-3">
                    <span className="flex min-w-0 items-center gap-2 text-sm font-semibold text-slate-700">
                      <Droplets size={16} className={p.on ? "text-blue-600" : "text-slate-400"} />
                      <span className="truncate">{p.info.name}</span>
                    </span>
                    <span className={`shrink-0 rounded-full px-3 py-1 text-[10px] font-bold ${p.on ? "bg-blue-100 text-blue-700" : "bg-slate-200 text-slate-600"}`}>
                      {p.on === null ? "--" : p.on ? "ON" : "OFF"}
                    </span>
                  </li>
                ))}
              </ul>
            )}
          </div>

          <p className="mb-2 text-xs font-bold text-slate-600">OPERATING MODE</p>
          <div className="grid grid-cols-2 gap-2">
            {(["AUTO", "MANUAL"] as const).map((m) => (
              <button
                key={m}
                onClick={() => changeMode(m)}
                disabled={!mqttConnected}
                className={`rounded-lg py-3 text-xs font-bold transition disabled:cursor-not-allowed disabled:opacity-40 ${mode === m ? "bg-blue-600 text-white shadow-sm shadow-blue-200" : "border border-slate-200 bg-white text-slate-500 hover:bg-slate-50"}`}
              >
                {m === "AUTO" ? "AUTO MODE" : "MANUAL"}
              </button>
            ))}
          </div>

          <div className="mt-3 grid grid-cols-2 gap-2">
            <button
              onClick={() => publishCommand("ON")}
              disabled={controlsDisabled}
              className="flex items-center justify-center gap-2 rounded-lg bg-[#17263A] py-3 text-xs font-bold text-white transition hover:bg-slate-700 disabled:cursor-not-allowed disabled:bg-slate-200 disabled:text-slate-400"
            >
              <Power size={15} /> ON SEMUA
            </button>
            <button
              onClick={() => publishCommand("OFF")}
              disabled={controlsDisabled}
              className="flex items-center justify-center gap-2 rounded-lg bg-red-500 py-3 text-xs font-bold text-white transition hover:bg-red-600 disabled:cursor-not-allowed disabled:bg-slate-200 disabled:text-slate-400"
            >
              <Power size={15} /> OFF SEMUA
            </button>
          </div>

          <p className="mt-3 text-center text-[10px] leading-relaxed text-slate-400">
            {!modeSynced
              ? "Menunggu konfirmasi mode dari ESP32."
              : mode === "AUTO"
                ? "AUTO: tiap pompa mengikuti sensor yang dipilih. Tombol ON/OFF otomatis beralih ke MANUAL."
                : "MANUAL: tombol ON/OFF berlaku untuk semua pompa."}
          </p>
        </div>
      </section>

      {/* SENSOR TILES */}
      {sensors.length > 0 && (
        <section className="mt-6 rounded-xl border border-slate-200 bg-white p-5 md:p-6">
          <div className="flex items-center justify-between">
            <h3 className="text-sm font-bold text-slate-800">Sensor Kelembapan</h3>
            <Link href="/devices" className="text-xs font-semibold text-blue-600 hover:underline">Lihat detail perangkat</Link>
          </div>
          <div className="mt-4 grid grid-cols-1 gap-3 sm:grid-cols-2 xl:grid-cols-3">
            {sensors.map((s) => (
              <div key={s.index} className="rounded-lg border border-slate-100 bg-[#F7F9FC] p-4">
                <div className="flex items-start justify-between gap-2">
                  <div className="min-w-0">
                    <p className="truncate text-sm font-bold text-slate-800">{s.info.name}</p>
                    <p className="mt-0.5 text-[11px] text-slate-400">GPIO {s.info.pin}</p>
                  </div>
                  <p className="text-2xl font-bold tabular-nums text-[#17263A]">{s.moisture === null ? "--" : `${s.moisture}%`}</p>
                </div>
                <div className="mt-3 h-2 overflow-hidden rounded-full bg-slate-200">
                  <div className="h-full rounded-full transition-all" style={{ width: `${s.moisture ?? 0}%`, background: SENSOR_COLORS[s.index] }} />
                </div>
              </div>
            ))}
          </div>
        </section>
      )}

      {/* VOICE CONTROL */}
      <section className="mt-6 rounded-xl border border-slate-200 bg-white p-5 md:p-6">
        <div className="flex items-center justify-between gap-3">
          <div className="flex items-center gap-3">
            <div className="flex h-11 w-11 items-center justify-center rounded-xl bg-blue-50 text-blue-600"><Mic size={22} /></div>
            <div>
              <h3 className="text-sm font-bold text-slate-800">Voice Control</h3>
              <p className="mt-1 text-xs text-slate-400">Perintah suara berlaku untuk semua pompa</p>
            </div>
          </div>
          <span className={`rounded-full px-3 py-1.5 text-[10px] font-bold ${voiceListening ? "bg-emerald-100 text-emerald-700" : "bg-slate-100 text-slate-500"}`}>
            {voiceListening ? "LISTENING" : "STANDBY"}
          </span>
        </div>

        <div className="mt-5 grid grid-cols-1 gap-4 md:grid-cols-[auto_1fr]">
          <button
            onClick={toggleVoiceRecognition}
            className={`flex items-center justify-center gap-2 rounded-xl px-6 py-4 text-sm font-bold text-white transition ${voiceListening ? "bg-red-500 hover:bg-red-600" : "bg-blue-600 hover:bg-blue-700"}`}
          >
            {voiceListening ? <MicOff size={19} /> : <Mic size={19} />}
            {voiceListening ? "STOP LISTENING" : "START VOICE CONTROL"}
          </button>
          <div className="rounded-xl border border-slate-200 bg-slate-50 px-4 py-3">
            <div className="flex items-center gap-2">
              <Volume2 size={15} className="text-blue-600" />
              <p className="text-xs font-semibold text-slate-700">Respons Sistem</p>
            </div>
            <p className="mt-2 text-xs leading-relaxed text-slate-600">{voiceMessage}</p>
            {lastVoiceCommand && <p className="mt-2 text-[10px] text-slate-400">Perintah terakhir: &quot;{lastVoiceCommand}&quot;</p>}
          </div>
        </div>

        <div className="mt-5 border-t border-slate-100 pt-4">
          <p className="mb-3 text-[10px] font-bold tracking-wider text-slate-400">CONTOH PERINTAH SUARA</p>
          <div className="flex flex-wrap gap-2">
            {["Pompa nyala", "Pompa mati", "Mode otomatis", "Mode manual", "Status pompa", "Cek tanah"].map((item) => (
              <span key={item} className="rounded-lg border border-slate-200 bg-white px-3 py-2 text-[11px] font-medium text-slate-600">&quot;{item}&quot;</span>
            ))}
          </div>
        </div>

        <p className="mt-4 text-[10px] leading-relaxed text-slate-400">
          Gunakan Chrome atau Edge dengan izin mikrofon aktif. &quot;Pompa nyala/mati&quot; menyalakan atau mematikan seluruh pompa dan otomatis memakai mode manual.
        </p>
      </section>
    </AppShell>
  );
}

function MetricCard({
  title, value, description, icon, color, trend,
}: {
  title: string; value: string; description: string; icon: React.ReactNode; color: string; trend: string;
}) {
  const styles: Record<string, string> = {
    blue: "bg-blue-50 text-blue-600",
    purple: "bg-violet-50 text-violet-600",
    green: "bg-emerald-50 text-emerald-600",
    orange: "bg-amber-50 text-amber-600",
  };
  return (
    <div className="rounded-xl border border-slate-200 bg-white p-5 transition hover:-translate-y-0.5 hover:shadow-md">
      <div className="flex items-start justify-between">
        <div>
          <p className="text-[10px] font-bold tracking-[1.2px] text-slate-400">{title}</p>
          <h3 className="mt-4 text-[29px] font-bold tracking-tight text-[#17263A]">{value}</h3>
        </div>
        <div className={`rounded-xl p-3 ${styles[color]}`}>{icon}</div>
      </div>
      <div className="mt-4 flex items-center justify-between gap-2 border-t border-slate-100 pt-3">
        <p className="min-w-0 truncate text-[10px] text-slate-400">{description}</p>
        <span className="shrink-0 text-[10px] font-bold text-slate-400">{trend}</span>
      </div>
    </div>
  );
}
