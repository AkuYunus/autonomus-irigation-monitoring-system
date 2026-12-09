# Integrasi Supabase untuk Smart Irrigation

## Alur
- GET `/api/irrigation-config`: membaca konfigurasi terakhir dari tabel Supabase.
- POST `/api/irrigation-config`: memvalidasi konfigurasi, menyimpannya ke Supabase, lalu menerbitkan payload ke `SmartIrr/config/pompa1` melalui MQTT. Jeda antarpenyiraman menggunakan detik (`intervalSeconds`).
- Jika penyimpanan database berhasil tetapi MQTT gagal, API mengembalikan `saved: true` dan `published: false`. Konfigurasi tetap tersimpan di Supabase.

## 1. Buat tabel
Di Supabase Dashboard, buka SQL Editor dan jalankan isi `supabase-setup.sql`.

## 2. Environment Variables di Vercel
Tambahkan variabel berikut pada Project Settings > Environment Variables:
- `SUPABASE_URL`: Project URL dari Supabase > Project Settings > API.
- `SUPABASE_SERVICE_ROLE_KEY`: service_role/secret key dari Supabase > Project Settings > API Keys.
- `EMQX_HOST`, `EMQX_USERNAME`, `EMQX_PASSWORD`: kredensial MQTT server yang sudah digunakan sebelumnya.

Jangan beri prefix `NEXT_PUBLIC_` pada `SUPABASE_SERVICE_ROLE_KEY`. Jangan menaruh key ini di frontend atau membagikannya.

## 3. Deploy ulang
Setelah menambahkan variabel, lakukan redeploy di Vercel. Uji halaman konfigurasi dengan menyimpan pengaturan lalu muat ulang halaman untuk memastikan nilai dibaca kembali dari Supabase.

Catatan keamanan: endpoint konfigurasi saat ini belum memakai login, sesuai tahap proyek yang disepakati. Service role key tetap aman di server, tetapi endpoint publik masih dapat dipanggil orang lain. Tambahkan autentikasi sebelum penggunaan publik/produksi.

## Perubahan satuan interval

- Field konfigurasi baru adalah `intervalSeconds` dengan rentang 1–604800 detik.
- Data Supabase lama yang masih memiliki `intervalMinutes` dibaca dengan konversi otomatis menit × 60. Setelah konfigurasi disimpan kembali dari dashboard, record akan menggunakan `intervalSeconds`.
- Setelah firmware baru dipasang, buka halaman konfigurasi dan tekan Simpan sekali agar retained MQTT lama (format menit) ditimpa payload baru (detik).
