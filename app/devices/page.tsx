"use client";

import Link from "next/link";
import { Clock3, Cpu, Droplets, Gauge, Power, Settings, Sprout } from "lucide-react";
import AppShell from "@/components/app-shell";
import { activePumps, activeSensors, useIrrigation } from "@/lib/irrigation-context";
import { MAX_PUMPS, MAX_SENSORS, formatDuration } from "@/lib/irrigation";

function Row({ label, value }: { label: string; value: React.ReactNode }) {
  return (
    <div className="flex items-center justify-between gap-3 border-b border-slate-100 py-2.5 last:border-0">
      <span className="text-xs text-slate-400">{label}</span>
      <span className="text-right text-xs font-semibold text-slate-700">{value}</span>
    </div>
  );
}

export default function DevicesPage() {
  const irrigation = useIrrigation();
  const { mqttConnected, deviceOnline, mode, schedule, infoRev } = irrigation;
  const sensors = activeSensors(irrigation);
  const pumps = activePumps(irrigation);

  return (
    <AppShell
      crumb="Devices"
      title="Devices"
      description="Sensor kelembapan dan pompa yang sedang terdaftar di ESP32, lengkap dengan status langsung."
      aside={
        <Link href="/settings" className="inline-flex items-center gap-2 rounded-lg bg-blue-600 px-4 py-2.5 text-xs font-bold text-white shadow-sm transition hover:bg-blue-700">
          <Settings size={15} /> Tambah / ubah perangkat
        </Link>
      }
    >
      {/* RINGKASAN */}
      <section className="grid grid-cols-1 gap-4 sm:grid-cols-3">
        <div className="rounded-xl border border-slate-200 bg-white p-5">
          <div className="flex items-center gap-3">
            <div className="rounded-xl bg-blue-50 p-3 text-blue-600"><Cpu size={20} /></div>
            <div>
              <p className="text-[10px] font-bold tracking-[1.2px] text-slate-400">ESP32</p>
              <p className="mt-1 flex items-center gap-2 text-sm font-bold text-slate-800">
                <span className={`h-2 w-2 rounded-full ${deviceOnline ? "bg-emerald-500" : "bg-slate-400"}`} />
                {deviceOnline ? "Online" : mqttConnected ? "Tidak mengirim data" : "Broker terputus"}
              </p>
            </div>
          </div>
        </div>
        <div className="rounded-xl border border-slate-200 bg-white p-5">
          <div className="flex items-center gap-3">
            <div className="rounded-xl bg-violet-50 p-3 text-violet-600"><Sprout size={20} /></div>
            <div>
              <p className="text-[10px] font-bold tracking-[1.2px] text-slate-400">SENSOR</p>
              <p className="mt-1 text-sm font-bold text-slate-800">{sensors.length} dari {MAX_SENSORS} slot</p>
            </div>
          </div>
        </div>
        <div className="rounded-xl border border-slate-200 bg-white p-5">
          <div className="flex items-center gap-3">
            <div className="rounded-xl bg-emerald-50 p-3 text-emerald-600"><Power size={20} /></div>
            <div>
              <p className="text-[10px] font-bold tracking-[1.2px] text-slate-400">POMPA</p>
              <p className="mt-1 text-sm font-bold text-slate-800">{pumps.length} dari {MAX_PUMPS} slot</p>
            </div>
          </div>
        </div>
      </section>

      {/* SENSOR */}
      <section className="mt-6">
        <h3 className="mb-3 text-sm font-bold text-slate-800">Sensor Kelembapan</h3>
        {sensors.length === 0 ? (
          <div className="rounded-xl border border-dashed border-slate-300 bg-white p-8 text-center">
            <Gauge className="mx-auto mb-2 text-slate-300" size={28} />
            <p className="text-sm font-semibold text-slate-500">Belum ada sensor terdaftar</p>
            <p className="mt-1 text-xs text-slate-400">Jika ESP32 sudah online, sensor akan muncul otomatis. Tambahkan sensor baru di menu Configuration.</p>
          </div>
        ) : (
          <div className="grid grid-cols-1 gap-4 md:grid-cols-2 xl:grid-cols-3">
            {sensors.map((s) => {
              const moisture = s.moisture;
              const linked = pumps.filter((p) => p.info.mask & (1 << s.index));
              return (
                <div key={s.index} className="rounded-xl border border-slate-200 bg-white p-5">
                  <div className="flex items-start justify-between gap-3">
                    <div className="min-w-0">
                      <p className="truncate text-sm font-bold text-slate-800">{s.info.name}</p>
                      <span className="mt-1 inline-block rounded-full bg-blue-50 px-2.5 py-0.5 text-[10px] font-bold text-blue-700">Slot {s.index + 1} · GPIO {s.info.pin}</span>
                    </div>
                    <p className="text-3xl font-bold tabular-nums text-[#17263A]">{moisture === null ? "--" : `${moisture}%`}</p>
                  </div>
                  <div className="mt-3 h-2 overflow-hidden rounded-full bg-slate-200">
                    <div className="h-full rounded-full bg-blue-500 transition-all" style={{ width: `${moisture ?? 0}%` }} />
                  </div>
                  <div className="mt-4">
                    <Row label="ADC saat ini" value={s.adc === null ? "--" : s.adc.toLocaleString("en-US")} />
                    <Row label="Kalibrasi kering → 0%" value={`${s.info.dry} ADC`} />
                    <Row label="Kalibrasi basah → 100%" value={`${s.info.wet} ADC`} />
                    <Row label="Mengontrol pompa" value={linked.length ? linked.map((p) => p.info.name).join(", ") : "Belum ada"} />
                  </div>
                </div>
              );
            })}
          </div>
        )}
      </section>

      {/* POMPA */}
      <section className="mt-6">
        <h3 className="mb-3 text-sm font-bold text-slate-800">Pompa / Relay</h3>
        {pumps.length === 0 ? (
          <div className="rounded-xl border border-dashed border-slate-300 bg-white p-8 text-center">
            <Droplets className="mx-auto mb-2 text-slate-300" size={28} />
            <p className="text-sm font-semibold text-slate-500">Belum ada pompa terdaftar</p>
            <p className="mt-1 text-xs text-slate-400">Tambahkan pompa di menu Configuration.</p>
          </div>
        ) : (
          <div className="grid grid-cols-1 gap-4 md:grid-cols-2">
            {pumps.map((p) => {
              const linked = sensors.filter((s) => p.info.mask & (1 << s.index));
              return (
                <div key={p.index} className="rounded-xl border border-slate-200 bg-white p-5">
                  <div className="flex items-start justify-between gap-3">
                    <div className="min-w-0">
                      <p className="truncate text-sm font-bold text-slate-800">{p.info.name}</p>
                      <span className="mt-1 inline-block rounded-full bg-blue-50 px-2.5 py-0.5 text-[10px] font-bold text-blue-700">Slot {p.index + 1} · GPIO {p.info.pin}</span>
                    </div>
                    <span className={`rounded-full px-3 py-1 text-[11px] font-bold ${p.on ? "bg-emerald-100 text-emerald-700" : "bg-slate-100 text-slate-500"}`}>
                      {p.on === null ? "--" : p.on ? "MENYALA" : "MATI"}
                    </span>
                  </div>
                  <div className="mt-4">
                    <Row label="Relay" value={p.info.activeLow ? "Aktif LOW" : "Aktif HIGH"} />
                    <Row label="Nyala saat kelembapan ≤" value={`${p.info.start}%`} />
                    <Row label="Mati saat kelembapan ≥" value={`${p.info.stop}%`} />
                    <Row label="Durasi maksimum" value={formatDuration(p.info.maxRun)} />
                    <Row label="Jeda antar siklus" value={p.info.interval === 0 ? "Tanpa jeda" : formatDuration(p.info.interval)} />
                    <Row
                      label="Sensor pengontrol (AUTO)"
                      value={linked.length ? linked.map((s) => s.info.name).join(", ") : <span className="text-amber-600">Belum dipilih — hanya manual</span>}
                    />
                  </div>
                </div>
              );
            })}
          </div>
        )}
      </section>

      {/* SISTEM */}
      <section className="mt-6 rounded-xl border border-slate-200 bg-white p-5">
        <div className="flex items-center gap-2">
          <Clock3 size={16} className="text-blue-500" />
          <h3 className="text-sm font-bold text-slate-800">Mode &amp; Jadwal</h3>
        </div>
        <div className="mt-3">
          <Row label="Mode operasi" value={mode} />
          <Row
            label="Jadwal harian AUTO (WIB)"
            value={schedule === null ? "Menunggu data ESP32" : schedule.enabled ? `${schedule.start} – ${schedule.end}` : "Nonaktif (sepanjang hari)"}
          />
          <Row label="Revisi konfigurasi" value={infoRev ?? "--"} />
        </div>
        <p className="mt-3 text-[11px] leading-relaxed text-slate-400">
          Mode MANUAL menyalakan/mematikan seluruh pompa sekaligus. Mode AUTO membuat setiap pompa mengikuti sensor yang dipilihnya (memakai sensor paling kering).
        </p>
      </section>
    </AppShell>
  );
}
