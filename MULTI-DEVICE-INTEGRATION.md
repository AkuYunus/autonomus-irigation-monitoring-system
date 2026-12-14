# Smart Irrigation – Multi Pompa & Multi Sensor

Firmware: `firmware/SmartIrrigation_MultiPump/` (buka `.ino`; `portal_html.h` harus satu folder).

## Konsep
- Maks. 6 sensor kelembapan (ADC1: GPIO 32/33/34/35/36/39) dan 4 pompa/relay (GPIO 13,14,16,17,18,19,21,22,23,25,26,27).
- **MANUAL**: ON/OFF (tombol, suara, MQTT) berlaku untuk semua pompa.
- **AUTO**: tiap pompa mengikuti sensor yang dipilih di pengaturan pompa itu (sensor paling kering menentukan), dengan batas nyala/mati, durasi maksimum, dan jeda sendiri. Pompa tanpa sensor tidak jalan otomatis.
- Jadwal harian (WIB) berlaku untuk semua pompa.
- Konfigurasi disimpan di flash ESP32. Bisa diubah dari portal lokal `http://192.168.4.1` atau dari website (menu Devices & Configuration); keduanya memakai fungsi validasi yang sama.

## Menu website
| Menu | Isi |
|---|---|
| Dashboard | Rata-rata & per-sensor, grafik, status tiap pompa, mode, ON/OFF semua pompa, kontrol suara |
| Devices | Daftar sensor & pompa aktif (pin, kalibrasi, aturan AUTO, status langsung) |
| Configuration | Tambah/ubah/hapus sensor & pompa, kalibrasi dengan ADC langsung, jadwal AUTO |

Website tidak lagi memakai Supabase / API server; ESP32 adalah sumber kebenaran dan mempublikasikan isinya (retained). Dokumen lama dipindah ke `docs-lama/`.

## Topic MQTT
Lama (tetap): `SmartIrr/status/pompa1` (AUTO|MANUAL|ON|OFF), `SmartIrr/stat/pompa1` (rata-rata %), `SmartIrr/Conn/Pompa1` (ada pompa menyala), `SmartIrr/status/mode1`.

Telemetri (n = slot, mulai 1): `SmartIrr/stat/sensor/<n>` (%), `SmartIrr/stat/adc/<n>` (ADC mentah, tiap 3 dtk), `SmartIrr/Conn/pump/<n>` (1/0, retained).

Konfigurasi aktif (retained JSON, payload kosong = slot kosong): `SmartIrr/info/sensor/<n>`, `SmartIrr/info/pump/<n>`, `SmartIrr/info/schedule`, `SmartIrr/info/rev`.

Perintah dari website (tidak retained, QoS 1):
- `SmartIrr/cmd/sensor/<n>` → `nama|pin|dry|wet` atau `DELETE`
- `SmartIrr/cmd/pump/<n>` → `nama|pin|activeLow|start|stop|maxRun|interval|mask` atau `DELETE` (mask: bit n = sensor slot n)
- `SmartIrr/cmd/schedule` → `enabled|HH:MM|HH:MM`

Hasil tiap perintah: `SmartIrr/info/result` → `OK|pesan` / `ERR|pesan`.

Topic `SmartIrr/config/pompa1` (9 kolom, berlaku ke semua perangkat) masih dibaca firmware demi kompatibilitas, tetapi website tidak mengirimnya lagi. Bila di broker masih ada pesan retained lama di topic itu, hapus (publish payload kosong, retain) agar tidak menimpa pengaturan per perangkat setelah flash pertama.

## Catatan
- ACL EMQX: user website harus boleh publish `SmartIrr/cmd/#` dan subscribe `SmartIrr/stat/#`, `SmartIrr/Conn/#`, `SmartIrr/info/#`, `SmartIrr/status/#`; user ESP32 kebalikannya.
- Kredensial MQTT/ThingSpeak di firmware sebaiknya diganti (rotate) sebelum dibagikan atau di-commit.
- `.env.local` hanya butuh `NEXT_PUBLIC_MQTT_*`; `EMQX_*` dan `SUPABASE_*` tidak dipakai lagi.

## Pasang sebagai aplikasi (PWA)
1. Deploy website (mis. Vercel) dengan HTTPS dan isi `NEXT_PUBLIC_MQTT_*` di pengaturan environment hosting.
2. Buka URL di **Chrome Android** → menu ⋮ → **Install app** / **Add to Home screen**. Ikon muncul di layar utama, berjalan layar penuh tanpa address bar.
3. Perintah suara tetap berfungsi (memakai Chrome); izinkan akses mikrofon.
- Service worker (`public/sw.js`) hanya mem-cache aset statis dan kerangka halaman; data MQTT tidak pernah di-cache. Aktif hanya pada build produksi (`npm run build && npm start`), bukan `next dev`.
- Setelah deploy ulang dengan perubahan besar, bila tampilan lama masih muncul: tutup aplikasi sepenuhnya lalu buka lagi, atau naikkan `VERSION` di `public/sw.js`.
- Browser yang tidak mendukung pemasangan (mis. HTTP biasa tanpa HTTPS) tetap bisa membuka website seperti biasa.
