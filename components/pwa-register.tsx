"use client";

import { useEffect } from "react";

// Mendaftarkan service worker agar website bisa dipasang sebagai aplikasi (PWA).
// Hanya aktif pada build produksi supaya tidak mengganggu `next dev`.
export default function PwaRegister() {
  useEffect(() => {
    if (process.env.NODE_ENV !== "production" || !("serviceWorker" in navigator)) return;
    navigator.serviceWorker.register("/sw.js", { scope: "/" }).catch(() => {
      /* pemasangan tetap bisa lewat browser tanpa service worker */
    });
  }, []);

  return null;
}
