"use client";

import { useState } from "react";
import Link from "next/link";
import { usePathname } from "next/navigation";
import { Bell, ChevronDown, Cpu, LayoutDashboard, Menu, Settings, Sprout, X } from "lucide-react";
import { useIrrigation } from "@/lib/irrigation-context";

const NAV = [
  { group: "MAIN MENU", items: [
    { href: "/", label: "Dashboard", icon: LayoutDashboard },
    { href: "/devices", label: "Devices", icon: Cpu },
  ] },
  { group: "SYSTEM", items: [
    { href: "/settings", label: "Configuration", icon: Settings },
  ] },
];

function NavList({ onNavigate }: { onNavigate?: () => void }) {
  const pathname = usePathname();
  return (
    <>
      {NAV.map((section, i) => (
        <div key={section.group}>
          <p className={`mb-3 px-3 text-[10px] font-bold tracking-[2px] text-slate-500 ${i > 0 ? "mt-9" : ""}`}>{section.group}</p>
          <nav className="space-y-1">
            {section.items.map(({ href, label, icon: Icon }) => {
              const active = href === "/" ? pathname === "/" : pathname.startsWith(href);
              return (
                <Link
                  key={href}
                  href={href}
                  onClick={onNavigate}
                  aria-current={active ? "page" : undefined}
                  className={`flex items-center gap-3 rounded-lg px-3 py-3 text-[13px] font-medium transition ${active ? "bg-blue-600 text-white shadow-lg shadow-blue-950/20" : "text-slate-400 hover:bg-white/5 hover:text-white"}`}
                >
                  <Icon size={18} />
                  {label}
                </Link>
              );
            })}
          </nav>
        </div>
      ))}
    </>
  );
}

function Brand() {
  return (
    <div className="flex items-center gap-3">
      <div className="flex h-10 w-10 items-center justify-center rounded-xl bg-blue-500">
        <Sprout size={23} className="text-white" />
      </div>
      <div>
        <h1 className="text-[15px] font-bold tracking-wide">SMART IRRIGATION</h1>
        <p className="mt-1 text-[10px] tracking-[2px] text-slate-400">CONTROL SYSTEM</p>
      </div>
    </div>
  );
}

function MqttCard() {
  const { mqttConnected, deviceOnline } = useIrrigation();
  return (
    <div className="rounded-xl border border-white/10 bg-[#1A2A40] p-4">
      <div className="flex items-center gap-2">
        <span className={`h-2 w-2 rounded-full ${mqttConnected ? "bg-emerald-400" : "bg-amber-400"}`} />
        <p className="text-xs font-semibold text-slate-200">{mqttConnected ? "Live MQTT Mode" : "Connecting MQTT"}</p>
      </div>
      <p className="mt-2 text-[11px] leading-relaxed text-slate-400">
        {!mqttConnected
          ? "Menunggu koneksi ke broker EMQX Cloud."
          : deviceOnline
            ? "ESP32 online dan mengirim data."
            : "Broker terhubung, ESP32 belum mengirim data."}
      </p>
    </div>
  );
}

export default function AppShell({
  crumb,
  title,
  description,
  aside,
  children,
}: {
  crumb: string;
  title: string;
  description?: string;
  aside?: React.ReactNode;
  children: React.ReactNode;
}) {
  const [menuOpen, setMenuOpen] = useState(false);
  const { mqttConnected, mqttError } = useIrrigation();

  return (
    <main className="min-h-screen bg-[#F1F4F8] text-slate-800">
      <aside className="fixed inset-y-0 left-0 z-30 hidden w-[250px] flex-col border-r border-[#26364B] bg-[#101C2D] text-white lg:flex">
        <div className="flex h-[82px] items-center border-b border-white/10 px-6"><Brand /></div>
        <div className="px-5 pt-8"><NavList /></div>
        <div className="mt-auto p-5">
          <MqttCard />
          <p className="mt-5 text-center text-[10px] text-slate-600">SMART IRRIGATION © 2026</p>
        </div>
      </aside>

      {menuOpen && (
        <div className="fixed inset-0 z-50 lg:hidden" role="dialog" aria-modal="true" aria-label="Navigasi utama">
          <button aria-label="Tutup menu" onClick={() => setMenuOpen(false)} className="absolute inset-0 bg-slate-950/60 backdrop-blur-[2px]" />
          <aside className="relative flex h-full w-[min(82vw,300px)] flex-col border-r border-[#26364B] bg-[#101C2D] text-white shadow-2xl">
            <div className="flex h-[76px] items-center justify-between border-b border-white/10 px-5">
              <Brand />
              <button onClick={() => setMenuOpen(false)} aria-label="Tutup menu" className="rounded-lg p-2 text-slate-300 hover:bg-white/10"><X size={20} /></button>
            </div>
            <div className="px-5 pt-7"><NavList onNavigate={() => setMenuOpen(false)} /></div>
            <div className="mt-auto p-5"><MqttCard /></div>
          </aside>
        </div>
      )}

      <div className="min-h-screen lg:ml-[250px]">
        <header className="sticky top-0 z-20 flex h-[76px] items-center justify-between border-b border-slate-200 bg-white/95 px-4 backdrop-blur md:px-8">
          <div className="flex min-w-0 items-center gap-3">
            <button type="button" onClick={() => setMenuOpen(true)} aria-label="Buka menu navigasi" aria-expanded={menuOpen} className="shrink-0 rounded-lg border border-slate-200 p-2 text-slate-600 transition hover:bg-slate-50 lg:hidden"><Menu size={20} /></button>
            <div className="min-w-0">
              <p className="truncate text-[11px] font-medium text-slate-400">AGRICULTURE / IOT PLATFORM</p>
              <p className="mt-1 truncate text-sm font-bold text-slate-700">Irrigation Management</p>
            </div>
          </div>
          <div className="flex shrink-0 items-center gap-2 md:gap-5">
            <div className={`hidden items-center gap-2 rounded-lg border px-3 py-2 sm:flex ${mqttConnected ? "border-emerald-200 bg-emerald-50" : "border-amber-200 bg-amber-50"}`}>
              <span className={`h-2 w-2 rounded-full ${mqttConnected ? "bg-emerald-500" : "bg-amber-500"}`} />
              <span className={`text-[11px] font-semibold ${mqttConnected ? "text-emerald-700" : "text-amber-700"}`}>{mqttConnected ? "MQTT CONNECTED" : "MQTT OFFLINE"}</span>
            </div>
            <button aria-label="Notifications" className="relative rounded-lg border border-slate-200 p-2.5 text-slate-500 hover:bg-slate-50"><Bell size={18} /></button>
            <div className="hidden items-center gap-2 border-l border-slate-200 pl-4 sm:flex">
              <div className="flex h-9 w-9 items-center justify-center rounded-full bg-blue-100 text-sm font-bold text-blue-700">IR</div>
              <div><p className="text-xs font-bold">Administrator</p><p className="text-[10px] text-slate-400">System Manager</p></div>
              <ChevronDown size={14} className="text-slate-400" />
            </div>
          </div>
        </header>

        <div className="p-5 md:p-8">
          <section className="mb-7 flex flex-wrap items-end justify-between gap-4">
            <div>
              <div className="mb-2 flex items-center gap-2 text-xs text-slate-400">
                <Link href="/" className="hover:text-blue-600">Dashboard</Link>
                {crumb !== "Dashboard" && (<><span>/</span><span className="font-medium text-blue-600">{crumb}</span></>)}
              </div>
              <h2 className="text-2xl font-bold tracking-tight text-[#17263A] md:text-[28px]">{title}</h2>
              {description && <p className="mt-2 max-w-2xl text-sm text-slate-500">{description}</p>}
            </div>
            {aside}
          </section>

          {mqttError && (
            <div className="mb-5 rounded-xl border border-amber-200 bg-amber-50 px-4 py-3 text-xs text-amber-800">{mqttError}</div>
          )}

          {children}

          <footer className="mt-8 flex flex-wrap justify-between gap-2 border-t border-slate-200 pt-5 text-[10px] text-slate-400">
            <p>Smart Irrigation Management System</p>
            <p>Multi Pump &amp; Multi Sensor · MQTT Live</p>
          </footer>
        </div>
      </div>
    </main>
  );
}
