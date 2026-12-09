import mqtt from "mqtt";

const CONFIG_TOPIC = "SmartIrr/config/pompa1";
const SUPABASE_TABLE = "irrigation_config";

type IrrigationConfig = {
  scheduleEnabled: boolean;
  scheduleStart: string;
  scheduleEnd: string;
  intervalSeconds: number;
  durationSeconds: number;
  dryAdc: number;
  wetAdc: number;
  startMoisture: number;
  stopMoisture: number;
};

function isTime(value: unknown): value is string {
  return typeof value === "string" && /^([01]\d|2[0-3]):[0-5]\d$/.test(value);
}

function validateConfig(value: unknown): value is IrrigationConfig {
  if (!value || typeof value !== "object") return false;
  const config = value as Record<string, unknown>;
  return (
    typeof config.scheduleEnabled === "boolean" &&
    isTime(config.scheduleStart) && isTime(config.scheduleEnd) &&
    Number.isInteger(config.intervalSeconds) && Number(config.intervalSeconds) >= 1 && Number(config.intervalSeconds) <= 604800 &&
    Number.isInteger(config.durationSeconds) && Number(config.durationSeconds) >= 1 && Number(config.durationSeconds) <= 600 &&
    Number.isInteger(config.dryAdc) && Number(config.dryAdc) >= 1 && Number(config.dryAdc) <= 4095 &&
    Number.isInteger(config.wetAdc) && Number(config.wetAdc) >= 0 && Number(config.wetAdc) <= 4094 &&
    Number(config.wetAdc) < Number(config.dryAdc) &&
    Number.isInteger(config.startMoisture) && Number(config.startMoisture) >= 0 && Number(config.startMoisture) <= 99 &&
    Number.isInteger(config.stopMoisture) && Number(config.stopMoisture) >= 1 && Number(config.stopMoisture) <= 100 &&
    Number(config.startMoisture) < Number(config.stopMoisture) &&
    (!config.scheduleEnabled || config.scheduleStart !== config.scheduleEnd)
  );
}

function getSupabaseConfig() {
  const url = process.env.SUPABASE_URL?.trim().replace(/\/$/, "");
  const key = process.env.SUPABASE_SERVICE_ROLE_KEY?.trim();
  if (!url || !key) throw new Error("Konfigurasi Supabase server belum lengkap. Periksa SUPABASE_URL dan SUPABASE_SERVICE_ROLE_KEY.");
  return { url, key };
}

async function supabaseRequest(path: string, init: RequestInit = {}) {
  const { url, key } = getSupabaseConfig();
  const headers = new Headers(init.headers);
  headers.set("apikey", key);
  headers.set("Authorization", `Bearer ${key}`);
  headers.set("Content-Type", "application/json");
  const response = await fetch(`${url}/rest/v1/${path}`, {
    ...init,
    cache: "no-store",
    signal: AbortSignal.timeout(10_000),
    headers,
  });
  const raw = await response.text();
  let data: unknown = null;
  if (raw) {
    try { data = JSON.parse(raw); } catch { throw new Error("Supabase mengirim respons yang tidak valid."); }
  }
  if (!response.ok) {
    const message = data && typeof data === "object" && "message" in data && typeof data.message === "string"
      ? data.message : `Supabase mengembalikan HTTP ${response.status}.`;
    throw new Error(message);
  }
  return data;
}

function parseStoredConfig(data: unknown): IrrigationConfig | null {
  if (!Array.isArray(data) || data.length === 0) return null;
  const row = data[0] as { config?: unknown };
  if (!row?.config || typeof row.config !== "object") return null;
  const stored = row.config as Record<string, unknown>;
  // Migrasi otomatis: konfigurasi lama yang menyimpan intervalMinutes dikonversi ke detik.
  const normalized = "intervalSeconds" in stored
    ? stored
    : Number.isInteger(stored.intervalMinutes)
      ? { ...stored, intervalSeconds: Number(stored.intervalMinutes) * 60 }
      : null;
  if (!normalized) return null;
  const cleanConfig = { ...(normalized as Record<string, unknown>) };
  delete cleanConfig.intervalMinutes;
  return validateConfig(cleanConfig) ? cleanConfig : null;
}

function publishToMqtt(payload: string): Promise<void> {
  const host = process.env.EMQX_HOST?.trim().replace(/^mqtts?:\/\//, "").replace(/\/$/, "");
  const username = process.env.EMQX_USERNAME;
  const password = process.env.EMQX_PASSWORD;
  if (!host || !username || !password) return Promise.reject(new Error("Konfigurasi MQTT server belum lengkap. Periksa EMQX_HOST, EMQX_USERNAME, dan EMQX_PASSWORD."));

  return new Promise((resolve, reject) => {
    const client = mqtt.connect(`mqtts://${host}:8883`, {
      username, password,
      clientId: `smart-irrigation-config-${Date.now().toString(36)}`,
      clean: true, connectTimeout: 10_000, reconnectPeriod: 0, rejectUnauthorized: true,
    });
    let settled = false;
    const finish = (error?: Error) => {
      if (settled) return;
      settled = true;
      clearTimeout(timeout);
      try { client.end(true); } catch { /* cleanup */ }
      if (error) reject(error); else resolve();
    };
    const timeout = setTimeout(() => finish(new Error("Koneksi ke broker MQTT timeout.")), 12_000);
    client.once("connect", () => {
      client.publish(CONFIG_TOPIC, payload, { qos: 1, retain: true }, (error) => {
        if (error) finish(new Error("Gagal menerbitkan konfigurasi ke MQTT."));
        else finish();
      });
    });
    client.once("error", () => finish(new Error("Tidak dapat terhubung ke broker MQTT. Periksa kredensial dan koneksi server.")));
  });
}

export async function GET() {
  try {
    const data = await supabaseRequest(`${SUPABASE_TABLE}?id=eq.1&select=config,updated_at`);
    const config = parseStoredConfig(data);
    return Response.json({ config, source: "supabase" });
  } catch (error) {
    const message = error instanceof Error ? error.message : "Gagal membaca konfigurasi dari Supabase.";
    return Response.json({ config: null, error: message }, { status: 500 });
  }
}

export async function POST(request: Request) {
  let body: unknown;
  try { body = await request.json(); }
  catch { return Response.json({ error: "Format konfigurasi tidak valid." }, { status: 400 }); }

  if (!validateConfig(body)) {
    return Response.json({ error: "Periksa kembali nilai jadwal, interval, kalibrasi, dan ambang kelembapan." }, { status: 400 });
  }

  try {
    await supabaseRequest(`${SUPABASE_TABLE}?on_conflict=id`, {
      method: "POST",
      headers: { Prefer: "resolution=merge-duplicates,return=minimal" },
      body: JSON.stringify({ id: 1, config: body, updated_at: new Date().toISOString() }),
    });
  } catch (error) {
    const message = error instanceof Error ? error.message : "Gagal menyimpan konfigurasi ke Supabase.";
    return Response.json({ error: `Konfigurasi belum tersimpan di database: ${message}`, saved: false }, { status: 500 });
  }

  const payload = [
    body.scheduleEnabled ? 1 : 0, body.scheduleStart, body.scheduleEnd,
    body.intervalSeconds, body.durationSeconds, body.dryAdc, body.wetAdc,
    body.startMoisture, body.stopMoisture,
  ].join("|");

  try {
    await publishToMqtt(payload);
    return Response.json({ ok: true, saved: true, published: true, source: "supabase", topic: CONFIG_TOPIC, message: "Konfigurasi tersimpan di Supabase dan berhasil dikirim ke MQTT." });
  } catch (error) {
    const message = error instanceof Error ? error.message : "Gagal mengirim konfigurasi ke MQTT.";
    return Response.json({ ok: false, saved: true, published: false, source: "supabase", error: `Konfigurasi sudah tersimpan di Supabase, tetapi belum terkirim ke ESP32: ${message}` }, { status: 502 });
  }
}

export async function OPTIONS() {
  return new Response(null, { status: 204, headers: { Allow: "GET, POST, OPTIONS" } });
}
