"use client";

import { useState } from "react";
import { TriangleAlert, Check, Clock3, Droplets, Gauge, LoaderCircle, Pencil, Plus, Radio, Save, Trash2, X } from "lucide-react";
import AppShell from "@/components/app-shell";
import { activePumps, activeSensors, useIrrigation } from "@/lib/irrigation-context";
import {
  DEFAULT_PUMP, DEFAULT_SENSOR, MAX_PUMPS, MAX_SENSORS, PUMP_PINS, SENSOR_PINS,
  cleanName, defaultPumpName, defaultSensorName, formatDuration, pumpPayload, schedulePayload,
  sensorPayload, validatePump, validateSchedule, validateSensor, type ScheduleInfo,
} from "@/lib/irrigation";

const inputClass = "w-full rounded-lg border border-slate-200 bg-white px-3.5 py-3 text-sm font-medium text-slate-800 outline-none transition placeholder:text-slate-400 focus:border-blue-500 focus:ring-3 focus:ring-blue-100 disabled:cursor-not-allowed disabled:bg-slate-100 disabled:text-slate-400";
const labelClass = "mb-2 block text-xs font-semibold text-slate-600";
const ghostBtn = "rounded-lg border border-slate-200 bg-white px-4 py-2.5 text-xs font-bold text-slate-600 transition hover:bg-slate-50 disabled:cursor-not-allowed disabled:opacity-40";
const primaryBtn = "inline-flex items-center justify-center gap-2 rounded-lg bg-blue-600 px-5 py-2.5 text-xs font-bold text-white shadow-sm transition hover:bg-blue-700 disabled:cursor-not-allowed disabled:opacity-50";

type SensorDraft = { slot: number; isNew: boolean; name: string; pin: string; dry: string; wet: string };
type PumpDraft = {
  slot: number; isNew: boolean; name: string; pin: string; activeLow: boolean;
  start: string; stop: string; maxRun: string; interval: string; mask: number;
};
type DeleteTarget = { type: "sensor" | "pump"; slot: number; name: string; note: string };
type Waiting = { id: number; seq: number; label: string; timedOut: boolean };

function Modal({ title, subtitle, onClose, children }: { title: string; subtitle?: string; onClose: () => void; children: React.ReactNode }) {
  return (
    <div className="fixed inset-0 z-50 flex items-end justify-center sm:items-center" role="dialog" aria-modal="true" aria-label={title}>
      <button aria-label="Tutup" onClick={onClose} className="absolute inset-0 bg-slate-950/55 backdrop-blur-[2px]" />
      <div className="relative max-h-[92vh] w-full max-w-xl overflow-y-auto rounded-t-2xl bg-white p-5 shadow-2xl sm:rounded-2xl md:p-6">
        <div className="mb-4 flex items-start justify-between gap-3">
          <div>
            <h3 className="text-base font-bold text-slate-800">{title}</h3>
            {subtitle && <p className="mt-1 text-xs text-slate-400">{subtitle}</p>}
          </div>
          <button onClick={onClose} aria-label="Tutup" className="rounded-lg p-2 text-slate-400 hover:bg-slate-100"><X size={18} /></button>
        </div>
        {children}
      </div>
    </div>
  );
}

export default function SettingsPage() {
  const irrigation = useIrrigation();
  const { mqttConnected, deviceOnline, sendConfig, result, schedule } = irrigation;
  const sensors = activeSensors(irrigation);
  const pumps = activePumps(irrigation);

  const [sensorDraft, setSensorDraft] = useState<SensorDraft | null>(null);
  const [pumpDraft, setPumpDraft] = useState<PumpDraft | null>(null);
  const [deleteTarget, setDeleteTarget] = useState<DeleteTarget | null>(null);
  const [modalError, setModalError] = useState("");
  const [scheduleDraft, setScheduleDraft] = useState<ScheduleInfo | null>(null);
  const [scheduleError, setScheduleError] = useState("");
  const [waiting, setWaiting] = useState<Waiting | null>(null);

  const sched: ScheduleInfo = scheduleDraft ?? schedule ?? { enabled: false, start: "06:00", end: "18:00" };
  const canSend = mqttConnected;

  // Kirim perintah, lalu tunggu konfirmasi dari ESP32 (topic SmartIrr/info/result).
  function dispatch(target: "sensor" | "pump" | "schedule", slot: number, payload: string, label: string): boolean {
    const seq = result?.seq ?? 0;
    if (!sendConfig(target, slot, payload)) return false;
    const id = Date.now();
    setWaiting({ id, seq, label, timedOut: false });
    window.setTimeout(() => {
      setWaiting((w) => (w && w.id === id ? { ...w, timedOut: true } : w));
    }, 8_000);
    return true;
  }

  const resolved = waiting && result && result.seq > waiting.seq ? result : null;

  // ---------- Sensor ----------
  function openSensor(slot: number | null) {
    setModalError("");
    if (slot === null) {
      const free = irrigation.sensors.findIndex((s) => s.info === null);
      if (free < 0) return;
      const usedPins = sensors.map((s) => s.info.pin);
      const pin = SENSOR_PINS.find((p) => !usedPins.includes(p)) ?? SENSOR_PINS[0];
      setSensorDraft({ slot: free, isNew: true, name: "", pin: String(pin), dry: String(DEFAULT_SENSOR.dry), wet: String(DEFAULT_SENSOR.wet) });
      return;
    }
    const info = irrigation.sensors[slot].info;
    if (!info) return;
    setSensorDraft({ slot, isNew: false, name: info.name, pin: String(info.pin), dry: String(info.dry), wet: String(info.wet) });
  }

  function saveSensor() {
    if (!sensorDraft) return;
    const info = {
      name: cleanName(sensorDraft.name) || defaultSensorName(sensorDraft.slot),
      pin: Number(sensorDraft.pin),
      dry: Number(sensorDraft.dry),
      wet: Number(sensorDraft.wet),
    };
    const usedPins = sensors.filter((s) => s.index !== sensorDraft.slot).map((s) => s.info.pin);
    const error = validateSensor(info, usedPins);
    if (error) return setModalError(error);
    if (!dispatch("sensor", sensorDraft.slot, sensorPayload(info), info.name)) return setModalError("Website belum terhubung ke broker MQTT.");
    setSensorDraft(null);
  }

  // ---------- Pompa ----------
  function openPump(slot: number | null) {
    setModalError("");
    if (slot === null) {
      const free = irrigation.pumps.findIndex((p) => p.info === null);
      if (free < 0) return;
      const usedPins = pumps.map((p) => p.info.pin);
      const pin = PUMP_PINS.find((p) => !usedPins.includes(p)) ?? PUMP_PINS[0];
      setPumpDraft({
        slot: free, isNew: true, name: "", pin: String(pin), activeLow: true,
        start: String(DEFAULT_PUMP.start), stop: String(DEFAULT_PUMP.stop),
        maxRun: String(DEFAULT_PUMP.maxRun), interval: String(DEFAULT_PUMP.interval),
        mask: sensors.length === 1 ? 1 << sensors[0].index : 0,
      });
      return;
    }
    const info = irrigation.pumps[slot].info;
    if (!info) return;
    setPumpDraft({
      slot, isNew: false, name: info.name, pin: String(info.pin), activeLow: info.activeLow,
      start: String(info.start), stop: String(info.stop), maxRun: String(info.maxRun),
      interval: String(info.interval), mask: info.mask,
    });
  }

  function savePump() {
    if (!pumpDraft) return;
    const validMask = sensors.reduce((m, s) => m | (1 << s.index), 0);
    const info = {
      name: cleanName(pumpDraft.name) || defaultPumpName(pumpDraft.slot),
      pin: Number(pumpDraft.pin),
      activeLow: pumpDraft.activeLow,
      start: Number(pumpDraft.start),
      stop: Number(pumpDraft.stop),
      maxRun: Number(pumpDraft.maxRun),
      interval: Number(pumpDraft.interval),
      mask: pumpDraft.mask & validMask,
    };
    const usedPins = pumps.filter((p) => p.index !== pumpDraft.slot).map((p) => p.info.pin);
    const error = validatePump(info, usedPins);
    if (error) return setModalError(error);
    if (!dispatch("pump", pumpDraft.slot, pumpPayload(info), info.name)) return setModalError("Website belum terhubung ke broker MQTT.");
    setPumpDraft(null);
  }

  // ---------- Hapus ----------
  function askDelete(type: "sensor" | "pump", slot: number) {
    setModalError("");
    if (type === "sensor") {
      const info = irrigation.sensors[slot].info;
      if (!info) return;
      const users = pumps.filter((p) => p.info.mask & (1 << slot)).map((p) => p.info.name);
      setDeleteTarget({
        type, slot, name: info.name,
        note: users.length ? `Pompa yang memakai sensor ini (${users.join(", ")}) tidak akan lagi mengikutinya.` : "Sensor ini tidak dipakai pompa mana pun.",
      });
    } else {
      const info = irrigation.pumps[slot].info;
      if (!info) return;
      setDeleteTarget({ type, slot, name: info.name, note: "Pompa akan dimatikan dan dihapus dari ESP32." });
    }
  }

  function confirmDelete() {
    if (!deleteTarget) return;
    if (!dispatch(deleteTarget.type, deleteTarget.slot, "DELETE", deleteTarget.name)) {
      return setModalError("Website belum terhubung ke broker MQTT.");
    }
    setDeleteTarget(null);
  }

  // ---------- Jadwal ----------
  function saveSchedule() {
    const error = validateSchedule(sched);
    setScheduleError(error ?? "");
    if (error) return;
    if (!dispatch("schedule", 0, schedulePayload(sched), "Jadwal")) setScheduleError("Website belum terhubung ke broker MQTT.");
  }

  const sensorDraftUsedPins = sensors.filter((s) => s.index !== sensorDraft?.slot).map((s) => s.info.pin);
  const pumpDraftUsedPins = pumps.filter((p) => p.index !== pumpDraft?.slot).map((p) => p.info.pin);
  const liveAdc = sensorDraft && !sensorDraft.isNew ? irrigation.sensors[sensorDraft.slot].adc : null;

  return (
    <AppShell
      crumb="Configuration"
      title="Configuration"
      description="Tambah, ubah, atau hapus sensor dan pompa, serta atur jadwal otomatis. Perubahan dikirim ke ESP32 lewat MQTT dan disimpan di perangkat."
      aside={<div className="flex items-center gap-2 rounded-lg border border-slate-200 bg-white px-3 py-2 text-xs text-slate-500"><Clock3 size={15} /> Waktu perangkat: WIB (UTC+7)</div>}
    >
      <div className="mb-6 flex items-start gap-3 rounded-xl border border-blue-100 bg-blue-50 px-4 py-4 text-sm text-blue-800">
        <Radio size={19} className="mt-0.5 shrink-0 text-blue-600" />
        <div>
          <p className="font-semibold">Cara kerja</p>
          <ul className="mt-1 list-disc space-y-1 pl-4 text-xs leading-relaxed text-blue-700">
            <li><b>Mode MANUAL</b>: perintah ON/OFF (tombol maupun suara) berlaku untuk <b>semua</b> pompa.</li>
            <li><b>Mode AUTO</b>: tiap pompa mengikuti sensor yang dipilih di pengaturan pompa tersebut (sensor paling kering menentukan).</li>
            <li>Konfigurasi tersimpan di ESP32 dan juga dapat diubah dari portal lokal <b>192.168.4.1</b>; halaman ini selalu menampilkan isi perangkat sebenarnya.</li>
          </ul>
        </div>
      </div>

      {/* STATUS PENGIRIMAN */}
      {waiting && (
        <div
          role="status"
          className={`mb-5 flex items-start gap-2 rounded-xl border px-4 py-3 text-sm ${
            resolved ? (resolved.ok ? "border-emerald-200 bg-emerald-50 text-emerald-800" : "border-red-200 bg-red-50 text-red-800")
              : waiting.timedOut ? "border-amber-200 bg-amber-50 text-amber-800" : "border-blue-100 bg-blue-50 text-blue-800"
          }`}
        >
          {resolved ? (resolved.ok ? <Check size={18} className="mt-0.5 shrink-0" /> : <TriangleAlert size={18} className="mt-0.5 shrink-0" />)
            : waiting.timedOut ? <TriangleAlert size={18} className="mt-0.5 shrink-0" /> : <LoaderCircle size={18} className="mt-0.5 shrink-0 animate-spin" />}
          <span className="flex-1">
            {resolved ? resolved.text
              : waiting.timedOut ? `Belum ada konfirmasi dari ESP32 untuk "${waiting.label}". Pastikan ESP32 online dengan firmware terbaru, lalu cek daftar di bawah.`
              : `Mengirim "${waiting.label}" dan menunggu konfirmasi ESP32...`}
          </span>
          <button onClick={() => setWaiting(null)} aria-label="Tutup pesan" className="rounded p-1 hover:bg-black/5"><X size={14} /></button>
        </div>
      )}

      {!deviceOnline && (
        <div className="mb-5 rounded-xl border border-amber-200 bg-amber-50 px-4 py-3 text-xs text-amber-800">
          ESP32 belum terdeteksi online. Perintah konfigurasi tidak disimpan di broker, jadi hanya diterapkan jika ESP32 sedang tersambung.
        </div>
      )}

      <div className="grid grid-cols-1 gap-5 xl:grid-cols-2">
        {/* SENSOR */}
        <section className="rounded-xl border border-slate-200 bg-white p-5 md:p-6">
          <div className="mb-5 flex items-start justify-between gap-3">
            <div className="flex items-center gap-3">
              <div className="rounded-xl bg-violet-50 p-3 text-violet-600"><Gauge size={21} /></div>
              <div>
                <h3 className="text-sm font-bold text-slate-800">Sensor Kelembapan</h3>
                <p className="mt-1 text-xs text-slate-400">{sensors.length} dari {MAX_SENSORS} slot terpakai</p>
              </div>
            </div>
            <button className={primaryBtn} onClick={() => openSensor(null)} disabled={!canSend || sensors.length >= MAX_SENSORS}><Plus size={15} /> Tambah</button>
          </div>

          {sensors.length === 0 ? (
            <div className="rounded-lg border border-dashed border-slate-200 p-6 text-center text-xs text-slate-400">Belum ada sensor. Tekan Tambah untuk mendaftarkan sensor pertama.</div>
          ) : (
            <ul className="space-y-3">
              {sensors.map((s) => (
                <li key={s.index} className="rounded-lg border border-slate-100 bg-[#F7F9FC] p-4">
                  <div className="flex items-start justify-between gap-3">
                    <div className="min-w-0">
                      <p className="truncate text-sm font-bold text-slate-800">{s.info.name}</p>
                      <p className="mt-1 text-[11px] text-slate-400">Slot {s.index + 1} · GPIO {s.info.pin} · kering {s.info.dry} / basah {s.info.wet}</p>
                    </div>
                    <p className="text-xl font-bold tabular-nums text-[#17263A]">{s.moisture === null ? "--" : `${s.moisture}%`}</p>
                  </div>
                  <div className="mt-3 flex gap-2">
                    <button className={`${ghostBtn} flex-1`} onClick={() => openSensor(s.index)} disabled={!canSend}><Pencil size={13} className="mr-1.5 inline" />Edit / Kalibrasi</button>
                    <button className={`${ghostBtn} text-red-600`} onClick={() => askDelete("sensor", s.index)} disabled={!canSend} aria-label={`Hapus ${s.info.name}`}><Trash2 size={14} /></button>
                  </div>
                </li>
              ))}
            </ul>
          )}
        </section>

        {/* POMPA */}
        <section className="rounded-xl border border-slate-200 bg-white p-5 md:p-6">
          <div className="mb-5 flex items-start justify-between gap-3">
            <div className="flex items-center gap-3">
              <div className="rounded-xl bg-cyan-50 p-3 text-cyan-600"><Droplets size={21} /></div>
              <div>
                <h3 className="text-sm font-bold text-slate-800">Pompa / Relay</h3>
                <p className="mt-1 text-xs text-slate-400">{pumps.length} dari {MAX_PUMPS} slot terpakai</p>
              </div>
            </div>
            <button className={primaryBtn} onClick={() => openPump(null)} disabled={!canSend || pumps.length >= MAX_PUMPS}><Plus size={15} /> Tambah</button>
          </div>

          {pumps.length === 0 ? (
            <div className="rounded-lg border border-dashed border-slate-200 p-6 text-center text-xs text-slate-400">Belum ada pompa. Tekan Tambah untuk mendaftarkan relay pompa.</div>
          ) : (
            <ul className="space-y-3">
              {pumps.map((p) => {
                const linked = sensors.filter((s) => p.info.mask & (1 << s.index));
                return (
                  <li key={p.index} className="rounded-lg border border-slate-100 bg-[#F7F9FC] p-4">
                    <div className="flex items-start justify-between gap-3">
                      <div className="min-w-0">
                        <p className="truncate text-sm font-bold text-slate-800">{p.info.name}</p>
                        <p className="mt-1 text-[11px] text-slate-400">Slot {p.index + 1} · GPIO {p.info.pin} · {p.info.activeLow ? "aktif LOW" : "aktif HIGH"}</p>
                      </div>
                      <span className={`rounded-full px-2.5 py-1 text-[10px] font-bold ${p.on ? "bg-emerald-100 text-emerald-700" : "bg-slate-200 text-slate-600"}`}>{p.on === null ? "--" : p.on ? "ON" : "OFF"}</span>
                    </div>
                    <p className="mt-2 text-xs text-slate-500">
                      Nyala ≤ {p.info.start}% · mati ≥ {p.info.stop}% · maks {formatDuration(p.info.maxRun)} · jeda {formatDuration(p.info.interval)}
                    </p>
                    <p className="mt-1 text-xs text-slate-500">
                      Sensor: {linked.length ? linked.map((s) => s.info.name).join(", ") : <span className="font-semibold text-amber-600">belum dipilih (hanya manual)</span>}
                    </p>
                    <div className="mt-3 flex gap-2">
                      <button className={`${ghostBtn} flex-1`} onClick={() => openPump(p.index)} disabled={!canSend}><Pencil size={13} className="mr-1.5 inline" />Edit</button>
                      <button className={`${ghostBtn} text-red-600`} onClick={() => askDelete("pump", p.index)} disabled={!canSend} aria-label={`Hapus ${p.info.name}`}><Trash2 size={14} /></button>
                    </div>
                  </li>
                );
              })}
            </ul>
          )}
        </section>

        {/* JADWAL */}
        <section className="rounded-xl border border-slate-200 bg-white p-5 md:p-6 xl:col-span-2">
          <div className="mb-5 flex items-start justify-between gap-3">
            <div className="flex items-center gap-3">
              <div className="rounded-xl bg-blue-50 p-3 text-blue-600"><Clock3 size={21} /></div>
              <div>
                <h3 className="text-sm font-bold text-slate-800">Jadwal Harian Mode AUTO</h3>
                <p className="mt-1 text-xs text-slate-400">Berlaku untuk semua pompa</p>
              </div>
            </div>
            <label className="flex cursor-pointer items-center gap-2 text-xs font-semibold text-slate-600">
              <input type="checkbox" checked={sched.enabled} onChange={(e) => setScheduleDraft({ ...sched, enabled: e.target.checked })} className="h-4 w-4 accent-blue-600" /> Aktif
            </label>
          </div>
          <div className="grid gap-4 sm:grid-cols-2 lg:max-w-xl">
            <div><label className={labelClass}>Waktu mulai</label><input type="time" value={sched.start} disabled={!sched.enabled} onChange={(e) => setScheduleDraft({ ...sched, start: e.target.value })} className={inputClass} /></div>
            <div><label className={labelClass}>Waktu selesai</label><input type="time" value={sched.end} disabled={!sched.enabled} onChange={(e) => setScheduleDraft({ ...sched, end: e.target.value })} className={inputClass} /></div>
          </div>
          <div className="mt-4 rounded-lg bg-slate-50 p-3 text-xs leading-relaxed text-slate-500">
            {sched.enabled
              ? `Pompa mode AUTO hanya boleh mulai menyiram pukul ${sched.start}–${sched.end} WIB (rentang melewati tengah malam didukung). Pompa yang sudah menyala tetap berhenti sesuai batas kelembapannya.`
              : "Jadwal dinonaktifkan. Mode AUTO dapat bekerja sepanjang hari."}
          </div>
          {scheduleError && <p className="mt-3 text-xs font-semibold text-red-600">{scheduleError}</p>}
          <div className="mt-4 flex flex-wrap gap-2">
            <button className={primaryBtn} onClick={saveSchedule} disabled={!canSend}><Save size={15} /> Simpan jadwal</button>
            {scheduleDraft && <button className={ghostBtn} onClick={() => { setScheduleDraft(null); setScheduleError(""); }}>Muat ulang dari perangkat</button>}
          </div>
        </section>
      </div>

      {/* MODAL SENSOR */}
      {sensorDraft && (
        <Modal title={sensorDraft.isNew ? "Tambah sensor" : "Edit sensor"} subtitle={`Slot ${sensorDraft.slot + 1}`} onClose={() => setSensorDraft(null)}>
          <div className="space-y-4">
            <div>
              <label className={labelClass} htmlFor="sName">Nama sensor</label>
              <input id="sName" className={inputClass} maxLength={20} placeholder={defaultSensorName(sensorDraft.slot)} value={sensorDraft.name} onChange={(e) => setSensorDraft({ ...sensorDraft, name: e.target.value })} />
            </div>
            <div>
              <label className={labelClass} htmlFor="sPin">Pin ADC1</label>
              <select id="sPin" className={inputClass} value={sensorDraft.pin} onChange={(e) => setSensorDraft({ ...sensorDraft, pin: e.target.value })}>
                {SENSOR_PINS.map((p) => (
                  <option key={p} value={p} disabled={sensorDraftUsedPins.includes(p)}>GPIO {p}{sensorDraftUsedPins.includes(p) ? " (dipakai)" : ""}</option>
                ))}
              </select>
            </div>
            <div className="grid gap-4 sm:grid-cols-2">
              <div>
                <label className={labelClass} htmlFor="sDry">ADC tanah kering (= 0%)</label>
                <input id="sDry" type="number" min={1} max={4095} className={inputClass} value={sensorDraft.dry} onChange={(e) => setSensorDraft({ ...sensorDraft, dry: e.target.value })} />
              </div>
              <div>
                <label className={labelClass} htmlFor="sWet">ADC tanah basah (= 100%)</label>
                <input id="sWet" type="number" min={0} max={4094} className={inputClass} value={sensorDraft.wet} onChange={(e) => setSensorDraft({ ...sensorDraft, wet: e.target.value })} />
              </div>
            </div>

            {sensorDraft.isNew ? (
              <p className="rounded-lg bg-slate-50 p-3 text-xs leading-relaxed text-slate-500">Sensor baru memakai nilai awal 4095 / 1500. Setelah tersimpan dan datanya masuk, buka Edit / Kalibrasi untuk mengambil nilai ADC langsung.</p>
            ) : (
              <div className="rounded-xl border border-blue-100 bg-blue-50/70 p-4">
                <p className="text-xs text-blue-800">Bacaan ADC sensor sekarang: <b className="text-lg tabular-nums">{liveAdc === null ? "--" : liveAdc}</b></p>
                <p className="mt-1 text-[11px] leading-relaxed text-blue-700">Biarkan sensor di udara/tanah kering sampai angka stabil, tekan &ldquo;Jadikan kering&rdquo;. Ulangi di air/tanah basah untuk &ldquo;Jadikan basah&rdquo;.</p>
                <div className="mt-3 grid grid-cols-2 gap-2">
                  <button type="button" className={ghostBtn} disabled={liveAdc === null} onClick={() => liveAdc !== null && setSensorDraft({ ...sensorDraft, dry: String(liveAdc) })}>Jadikan kering</button>
                  <button type="button" className={ghostBtn} disabled={liveAdc === null} onClick={() => liveAdc !== null && setSensorDraft({ ...sensorDraft, wet: String(liveAdc) })}>Jadikan basah</button>
                </div>
              </div>
            )}

            {modalError && <p role="alert" className="rounded-lg border border-red-200 bg-red-50 px-3 py-2 text-xs text-red-700">{modalError}</p>}
            <div className="flex justify-end gap-2 pt-1">
              <button className={ghostBtn} onClick={() => setSensorDraft(null)}>Batal</button>
              <button className={primaryBtn} onClick={saveSensor}><Save size={15} /> Simpan sensor</button>
            </div>
          </div>
        </Modal>
      )}

      {/* MODAL POMPA */}
      {pumpDraft && (
        <Modal title={pumpDraft.isNew ? "Tambah pompa" : "Edit pompa"} subtitle={`Slot ${pumpDraft.slot + 1} · aturan AUTO berlaku untuk pompa ini saja`} onClose={() => setPumpDraft(null)}>
          <div className="space-y-4">
            <div>
              <label className={labelClass} htmlFor="pName">Nama pompa</label>
              <input id="pName" className={inputClass} maxLength={20} placeholder={defaultPumpName(pumpDraft.slot)} value={pumpDraft.name} onChange={(e) => setPumpDraft({ ...pumpDraft, name: e.target.value })} />
            </div>
            <div className="grid gap-4 sm:grid-cols-2">
              <div>
                <label className={labelClass} htmlFor="pPin">Pin relay</label>
                <select id="pPin" className={inputClass} value={pumpDraft.pin} onChange={(e) => setPumpDraft({ ...pumpDraft, pin: e.target.value })}>
                  {PUMP_PINS.map((p) => (
                    <option key={p} value={p} disabled={pumpDraftUsedPins.includes(p)}>GPIO {p}{pumpDraftUsedPins.includes(p) ? " (dipakai)" : ""}</option>
                  ))}
                </select>
              </div>
              <div>
                <label className={labelClass} htmlFor="pLow">Tipe relay</label>
                <select id="pLow" className={inputClass} value={pumpDraft.activeLow ? "1" : "0"} onChange={(e) => setPumpDraft({ ...pumpDraft, activeLow: e.target.value === "1" })}>
                  <option value="1">Aktif LOW (umum)</option>
                  <option value="0">Aktif HIGH</option>
                </select>
              </div>
            </div>
            <div className="grid gap-4 sm:grid-cols-2">
              <div>
                <label className={labelClass} htmlFor="pStart">Nyala saat kelembapan ≤ (%)</label>
                <input id="pStart" type="number" min={0} max={99} className={inputClass} value={pumpDraft.start} onChange={(e) => setPumpDraft({ ...pumpDraft, start: e.target.value })} />
              </div>
              <div>
                <label className={labelClass} htmlFor="pStop">Mati saat kelembapan ≥ (%)</label>
                <input id="pStop" type="number" min={1} max={100} className={inputClass} value={pumpDraft.stop} onChange={(e) => setPumpDraft({ ...pumpDraft, stop: e.target.value })} />
              </div>
              <div>
                <label className={labelClass} htmlFor="pMax">Durasi maksimum (detik)</label>
                <input id="pMax" type="number" min={1} max={3600} className={inputClass} value={pumpDraft.maxRun} onChange={(e) => setPumpDraft({ ...pumpDraft, maxRun: e.target.value })} />
                <p className="mt-1.5 text-[11px] text-slate-400">Pengaman bila target belum tercapai (1–3600).</p>
              </div>
              <div>
                <label className={labelClass} htmlFor="pInt">Jeda antar siklus (detik)</label>
                <input id="pInt" type="number" min={0} max={604800} className={inputClass} value={pumpDraft.interval} onChange={(e) => setPumpDraft({ ...pumpDraft, interval: e.target.value })} />
                <p className="mt-1.5 text-[11px] text-slate-400">Dihitung setelah pompa mati (0–604800).</p>
              </div>
            </div>
            <div>
              <p className={labelClass}>Sensor yang mengontrol pompa ini (mode AUTO)</p>
              {sensors.length === 0 ? (
                <p className="rounded-lg bg-amber-50 p-3 text-xs text-amber-800">Belum ada sensor. Tambahkan sensor dulu agar pompa dapat berjalan otomatis.</p>
              ) : (
                <div className="flex flex-wrap gap-2">
                  {sensors.map((s) => {
                    const checked = (pumpDraft.mask & (1 << s.index)) !== 0;
                    return (
                      <label key={s.index} className={`flex cursor-pointer items-center gap-2 rounded-lg border px-3 py-2.5 text-xs font-semibold transition ${checked ? "border-blue-500 bg-blue-50 text-blue-700" : "border-slate-200 text-slate-600"}`}>
                        <input type="checkbox" className="h-4 w-4 accent-blue-600" checked={checked} onChange={(e) => setPumpDraft({ ...pumpDraft, mask: e.target.checked ? pumpDraft.mask | (1 << s.index) : pumpDraft.mask & ~(1 << s.index) })} />
                        {s.info.name}
                      </label>
                    );
                  })}
                </div>
              )}
              <p className="mt-2 text-[11px] leading-relaxed text-slate-400">Jika lebih dari satu sensor dipilih, sensor paling kering yang menentukan. Tanpa sensor, pompa hanya bisa dikendalikan manual.</p>
            </div>

            {modalError && <p role="alert" className="rounded-lg border border-red-200 bg-red-50 px-3 py-2 text-xs text-red-700">{modalError}</p>}
            <div className="flex justify-end gap-2 pt-1">
              <button className={ghostBtn} onClick={() => setPumpDraft(null)}>Batal</button>
              <button className={primaryBtn} onClick={savePump}><Save size={15} /> Simpan pompa</button>
            </div>
          </div>
        </Modal>
      )}

      {/* MODAL HAPUS */}
      {deleteTarget && (
        <Modal title={`Hapus ${deleteTarget.type === "sensor" ? "sensor" : "pompa"}?`} subtitle={`"${deleteTarget.name}"`} onClose={() => setDeleteTarget(null)}>
          <p className="text-sm text-slate-600">{deleteTarget.note}</p>
          {modalError && <p role="alert" className="mt-3 rounded-lg border border-red-200 bg-red-50 px-3 py-2 text-xs text-red-700">{modalError}</p>}
          <div className="mt-5 flex justify-end gap-2">
            <button className={ghostBtn} onClick={() => setDeleteTarget(null)}>Batal</button>
            <button className="inline-flex items-center gap-2 rounded-lg bg-red-600 px-5 py-2.5 text-xs font-bold text-white transition hover:bg-red-700" onClick={confirmDelete}><Trash2 size={14} /> Ya, hapus</button>
          </div>
        </Modal>
      )}
    </AppShell>
  );
}
