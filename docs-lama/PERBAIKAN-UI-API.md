# Catatan Perbaikan Smart Irrigation

## UI mobile
- Sidebar desktop tetap tampil pada layar besar.
- Pada layar kecil, tombol menu ditampilkan di topbar.
- Tombol menu membuka drawer navigasi; drawer dapat ditutup melalui tombol X atau area gelap di luar menu.
- Perbaikan diterapkan pada Dashboard dan Configuration.

## API konfigurasi
- Route API menggunakan Next.js Route Handler di `app/api/irrigation-config/route.ts` dengan handler `GET` dan `POST`.
- Route dijalankan pada runtime Node.js karena menggunakan MQTT/TLS dari server.
- Route dibuat dinamis agar tidak diperlakukan sebagai halaman statis.
- File kosong `route.tsx` yang berpotensi membingungkan struktur route dihapus.
- Frontend membaca respons sebagai teks terlebih dahulu agar respons kosong/non-JSON menghasilkan pesan yang lebih informatif.

## Penting saat deploy
HTTP 405 dari hosting biasanya berarti deployment yang sedang aktif tidak menyajikan Route Handler `POST` terbaru (misalnya deployment lama atau situs dipublikasikan sebagai static export). Setelah mengganti kode, lakukan redeploy dari commit/folder ini. Untuk Vercel, gunakan Framework Preset **Next.js**, Build Command `npm run build`, dan biarkan Output Directory menggunakan default Next.js (jangan arahkan ke folder `out`/static export). Pastikan `EMQX_HOST`, `EMQX_USERNAME`, dan `EMQX_PASSWORD` disetel sebagai Environment Variables server-side di hosting, lalu redeploy ulang.

Endpoint yang diharapkan:
- `GET /api/irrigation-config` — membaca konfigurasi retained dari MQTT.
- `POST /api/irrigation-config` — menerbitkan konfigurasi ke MQTT.

File `.env.local` sengaja tidak disertakan dalam ZIP. Simpan file lokal tersebut secara terpisah dan jangan unggah kredensial ke repository.
