# Smart Irrigation – Configuration Integration

## Website

- Open `/settings` from the existing **Configuration** sidebar item.
- The page publishes configuration to `SmartIrr/config/pompa1` using the server-side Next.js route `/api/irrigation-config`.
- The API uses `EMQX_HOST`, `EMQX_USERNAME`, and `EMQX_PASSWORD` on the server. Do not rename these to `NEXT_PUBLIC_*`.
- Configuration API saat ini tidak memakai kunci akses sesuai tahap pengembangan sekarang. Endpoint dapat digunakan tanpa login; batasi akses melalui jaringan/hosting sampai fitur autentikasi ditambahkan.
- Keep the existing `NEXT_PUBLIC_MQTT_*` variables for the dashboard's existing browser MQTT connection.

## MQTT configuration payload

The retained MQTT payload is a pipe-separated string:

`enabled|start|end|intervalSeconds|maxPumpSeconds|dryAdc|wetAdc|startMoisture|stopMoisture`

Example:

`0|06:00|18:00|60|600|4095|1500|42|50`

Topic: `SmartIrr/config/pompa1` (QoS 1, retained).

The ESP32 subscribes to this topic, validates the payload, saves valid values in Preferences namespace `wifi-config`, and applies them. A retained configuration is delivered again when the ESP32 reconnects.

## Operating behavior in AUTO mode

1. When schedule is enabled, a new automatic watering cycle may start only inside the configured daily time window (WIB / UTC+7). A time window crossing midnight is supported. NTP time must be available while schedule is enabled.
2. If schedule is disabled, the schedule time check is bypassed.
3. A cycle starts when calculated moisture is less than or equal to `startMoisture`.
4. The pump stops when moisture is greater than or equal to `stopMoisture`, or when `durationSeconds` is reached (maximum safety duration).
5. `intervalSeconds` is the minimum waiting period after an automatic watering cycle finishes before another cycle can start. The allowed range is 1–604800 seconds (up to 7 days).
6. The settings apply to AUTO logic. Manual MQTT pump commands remain available as before.

## Sensor calibration

`dryAdc` is the measured ADC value in dry soil and `wetAdc` is the measured ADC value in wet soil. This firmware expects `dryAdc > wetAdc`, matching the current sensor behavior. Moisture percentage is linearly interpolated between those two values and constrained to 0–100%.

## Firmware credentials

Initial values: schedule disabled, moisture start/stop levels 42%/50%, cooldown 60 seconds, and maximum pump runtime ten minutes. Review these values against the actual water flow and field conditions before unattended operation.

The delivered firmware uses placeholders for MQTT and ThingSpeak credentials. The credentials included in the uploaded source should be treated as exposed and rotated before use. Replace these placeholders with newly rotated credentials before flashing:

- `MQTT_USERNAME`
- `MQTT_PASSWORD`
- `writeAPIKey`

Do not commit credentials to a public repository. The firmware's MQTT TLS connection currently uses `setInsecure()` as the existing source did; this encrypts traffic but does not verify the broker certificate. For production, configure the broker CA certificate.

## Environment setup

Copy `.env.example` to `.env.local`, then fill in the actual MQTT values locally. Add the same environment variables to the hosting provider (for example Vercel). Do not upload `.env.local` or commit it to Git.

## Migrasi dari firmware sebelumnya

Firmware baru membaca nilai Preferences lama `interval` (menit), mengonversinya ke detik, lalu menyimpannya pada `intervalSec`. Setelah firmware di-flash, buka halaman konfigurasi dashboard dan simpan konfigurasi sekali untuk memperbarui retained MQTT payload menjadi format detik. Format payload tetap memiliki 9 kolom; hanya satuan kolom interval yang berubah.
