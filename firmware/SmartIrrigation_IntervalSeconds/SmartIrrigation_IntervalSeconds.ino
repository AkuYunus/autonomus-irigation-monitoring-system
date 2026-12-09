// ============================================================
// SMART IRRIGATION - ESP32
// AP + STA + MQTT TLS + ThingSpeak
// NON-BLOCKING WEB SERVER ARCHITECTURE
// ============================================================

// ===================== LIBRARY =====================
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ThingSpeak.h>
#include <WebServer.h>
#include <Preferences.h>
#include <time.h>
#include <ctype.h>
#include <stdio.h>

// ===================== PIN =====================
#define RELAY_PIN       25
#define DIGITAL_PIN     4
#define ANALOG_PIN      32

#define RELAY_ON_LEVEL  LOW
#define RELAY_OFF_LEVEL HIGH

#define MOISTURE_ON_THRESHOLD   3000
#define MOISTURE_OFF_THRESHOLD  2800  // Dipertahankan sebagai referensi kompatibilitas lama.

// Zona waktu WIB (UTC+7) untuk jadwal harian.
#define GMT_OFFSET_SECONDS  (7 * 3600)
#define DAYLIGHT_OFFSET_SECONDS 0

// ===================== ACCESS POINT =====================
const char* AP_SSID = "SetUpSmrtIrr";
const char* AP_PASSWORD = "GantiPasswordESP";
const uint8_t AP_CHANNEL = 1;

// ===================== MQTT =====================
const char* MQTT_SERVER = "k90d88ce.ala.asia-southeast1.emqxsl.com";
const uint16_t MQTT_PORT = 8883;

const char* MQTT_USERNAME = "smartirrigation-host";
const char* MQTT_PASSWORD = "fbc8d4d3Y74[fU526BWb8c%be87ae3bJ";

const char* TOPIC_CONTROL  = "SmartIrr/status/pompa1";
const char* TOPIC_MOISTURE = "SmartIrr/stat/pompa1";
const char* TOPIC_STATUS   = "SmartIrr/Conn/Pompa1";
const char* TOPIC_CONFIG   = "SmartIrr/config/pompa1";

// ===================== THINGSPEAK =====================
unsigned long channelID = 3407542;
const char* writeAPIKey = "IL7MPYKGJO7A4P2G";

// ===================== INTERVAL =====================
const unsigned long SENSOR_INTERVAL = 1000UL;
const unsigned long TELEMETRY_INTERVAL = 1000UL;
const unsigned long THINGSPEAK_INTERVAL = 20000UL;

const unsigned long WIFI_CONNECT_TIMEOUT = 20000UL;
const unsigned long WIFI_RETRY_INTERVAL = 5000UL;

const unsigned long MQTT_RETRY_INITIAL = 5000UL;
const unsigned long MQTT_RETRY_MAX = 60000UL;

// ===================== OBJECT =====================
WebServer server(80);
Preferences preferences;

WiFiClientSecure mqttSecureClient;
PubSubClient mqttClient(mqttSecureClient);

WiFiClient thingSpeakClient;

// ===================== CONTROL MODE =====================
enum ControlMode {
  MODE_AUTO,
  MODE_MANUAL
};

enum PendingCommand {
  CMD_NONE = -1,
  CMD_AUTO = 0,
  CMD_MANUAL = 1,
  CMD_ON = 2,
  CMD_OFF = 3
};

ControlMode controlMode = MODE_AUTO;

// ===================== SHARED STATE =====================
volatile bool pumpState = false;
volatile int latestMoisture = 0;

volatile bool pumpStatusPending = false;
volatile bool mqttConnectedSnapshot = false;

volatile bool staDisconnectedEvent = false;
volatile bool staGotIPEvent = false;

volatile uint8_t lastWifiDisconnectReason = 0;

// ===================== QUEUE =====================
struct WiFiConfigMessage {
  char ssid[33];
  char password[65];
};

struct IrrigationConfig {
  bool scheduleEnabled;
  char scheduleStart[6];
  char scheduleEnd[6];
  uint32_t intervalSeconds;
  uint16_t durationSeconds;
  uint16_t dryAdc;
  uint16_t wetAdc;
  uint8_t startMoisture;
  uint8_t stopMoisture;
};

QueueHandle_t wifiConfigQueue = nullptr;
QueueHandle_t commandQueue = nullptr;
QueueHandle_t irrigationConfigQueue = nullptr;

IrrigationConfig irrigationConfig = {
  false, "06:00", "18:00", 60, 600, 4095, 1500, 42, 50
};

unsigned long pumpStartedAt = 0;
unsigned long lastAutoWateringFinished = 0;
bool hasCompletedAutoCycle = false;

// ===================== WIFI STATUS =====================
char configuredSSID[33] = "";

portMUX_TYPE configMux = portMUX_INITIALIZER_UNLOCKED;

// ===================== SENSOR STATE =====================
int latestADC = 0;
int latestDigital = HIGH;

// ===================== TIMER =====================
unsigned long lastSensorRead = 0;

// ===================== HELPER =====================
String modeText() {
  return controlMode == MODE_AUTO ? "AUTO" : "MANUAL";
}

String pumpText() {
  return pumpState ? "ON" : "OFF";
}

int adcToMoisture(int adc) {
  IrrigationConfig config;
  portENTER_CRITICAL(&configMux);
  config = irrigationConfig;
  portEXIT_CRITICAL(&configMux);

  int denominator = (int)config.dryAdc - (int)config.wetAdc;
  if (denominator <= 0) return 0;

  long value = ((long)config.dryAdc - adc) * 100L / denominator;
  return constrain((int)value, 0, 100);
}

bool mqttCredentialsConfigured() {
  return strlen(MQTT_USERNAME) > 0 &&
         strlen(MQTT_PASSWORD) > 0 &&
         strcmp(MQTT_USERNAME, "GANTI_USERNAME_EMQX") != 0 &&
         strcmp(MQTT_PASSWORD, "GANTI_PASSWORD_EMQX") != 0;
}

bool thingSpeakConfigured() {
  return strlen(writeAPIKey) > 0 &&
         strcmp(writeAPIKey, "GANTI_THINGSPEAK_WRITE_API_KEY") != 0;
}

// Escape karakter untuk JSON.
String jsonEscape(const String& input) {
  String output;

  for (unsigned int i = 0; i < input.length(); i++) {
    char c = input.charAt(i);

    if (c == '"' || c == '\\') {
      output += '\\';
      output += c;
    }
    else if (c == '\n') {
      output += "\\n";
    }
    else if (c == '\r') {
      output += "\\r";
    }
    else if ((uint8_t)c >= 32) {
      output += c;
    }
  }

  return output;
}

// ===================== IRRIGATION CONFIG =====================
bool validClockText(const char* value) {
  if (strlen(value) != 5 || value[2] != ':') return false;
  if (!isdigit(value[0]) || !isdigit(value[1]) ||
      !isdigit(value[3]) || !isdigit(value[4])) return false;
  int hour = (value[0] - '0') * 10 + (value[1] - '0');
  int minute = (value[3] - '0') * 10 + (value[4] - '0');
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

bool parseIrrigationConfig(const char* payload, IrrigationConfig& output) {
  int enabled, interval, duration, dry, wet, startMoisture, stopMoisture;
  char start[6] = {0};
  char end[6] = {0};

  int count = sscanf(
    payload,
    "%d|%5[^|]|%5[^|]|%d|%d|%d|%d|%d|%d",
    &enabled, start, end, &interval, &duration,
    &dry, &wet, &startMoisture, &stopMoisture
  );

  if (count != 9) return false;
  if (enabled < 0 || enabled > 1) return false;
  if (!validClockText(start) || !validClockText(end)) return false;
  if (enabled == 1 && strcmp(start, end) == 0) return false;
  if (interval < 1 || interval > 604800) return false;
  if (duration < 1 || duration > 600) return false;
  if (dry < 1 || dry > 4095 || wet < 0 || wet > 4094 || wet >= dry) return false;
  if (startMoisture < 0 || startMoisture > 99) return false;
  if (stopMoisture < 1 || stopMoisture > 100 || startMoisture >= stopMoisture) return false;

  output.scheduleEnabled = enabled == 1;
  strncpy(output.scheduleStart, start, sizeof(output.scheduleStart) - 1);
  strncpy(output.scheduleEnd, end, sizeof(output.scheduleEnd) - 1);
  output.intervalSeconds = (uint32_t)interval;
  output.durationSeconds = (uint16_t)duration;
  output.dryAdc = (uint16_t)dry;
  output.wetAdc = (uint16_t)wet;
  output.startMoisture = (uint8_t)startMoisture;
  output.stopMoisture = (uint8_t)stopMoisture;
  return true;
}

void saveIrrigationConfig(const IrrigationConfig& config) {
  preferences.putBool("schEnable", config.scheduleEnabled);
  preferences.putString("schStart", config.scheduleStart);
  preferences.putString("schEnd", config.scheduleEnd);
  preferences.putUInt("intervalSec", config.intervalSeconds);
  preferences.putUShort("maxDuration", config.durationSeconds);
  preferences.putUShort("dryAdc", config.dryAdc);
  preferences.putUShort("wetAdc", config.wetAdc);
  preferences.putUChar("startPct", config.startMoisture);
  preferences.putUChar("stopPct", config.stopMoisture);
}

void loadIrrigationConfig() {
  IrrigationConfig loaded = irrigationConfig;
  loaded.scheduleEnabled = preferences.getBool("schEnable", loaded.scheduleEnabled);
  String start = preferences.getString("schStart", loaded.scheduleStart);
  String end = preferences.getString("schEnd", loaded.scheduleEnd);
  strncpy(loaded.scheduleStart, start.c_str(), sizeof(loaded.scheduleStart) - 1);
  strncpy(loaded.scheduleEnd, end.c_str(), sizeof(loaded.scheduleEnd) - 1);
  // Baca format baru (detik). Jika hanya ada data lama dalam menit,
  // konversikan satu kali saat boot agar konfigurasi lama tetap setara.
  if (preferences.isKey("intervalSec")) {
    loaded.intervalSeconds = preferences.getUInt("intervalSec", loaded.intervalSeconds);
  } else if (preferences.isKey("interval")) {
    uint32_t legacyMinutes = preferences.getUShort("interval", 1);
    loaded.intervalSeconds = legacyMinutes * 60UL;
    preferences.putUInt("intervalSec", loaded.intervalSeconds);
  }
  loaded.durationSeconds = preferences.getUShort("maxDuration", loaded.durationSeconds);
  loaded.dryAdc = preferences.getUShort("dryAdc", loaded.dryAdc);
  loaded.wetAdc = preferences.getUShort("wetAdc", loaded.wetAdc);
  loaded.startMoisture = preferences.getUChar("startPct", loaded.startMoisture);
  loaded.stopMoisture = preferences.getUChar("stopPct", loaded.stopMoisture);

  if (validClockText(loaded.scheduleStart) && validClockText(loaded.scheduleEnd) &&
      loaded.intervalSeconds >= 1 && loaded.intervalSeconds <= 604800 && loaded.durationSeconds >= 1 &&
      loaded.dryAdc > loaded.wetAdc && loaded.startMoisture < loaded.stopMoisture) {
    portENTER_CRITICAL(&configMux);
    irrigationConfig = loaded;
    portEXIT_CRITICAL(&configMux);
  }

  Serial.println("[CONFIG] Konfigurasi irigasi dimuat dari Preferences.");
}

int clockToMinutes(const char* value) {
  return ((value[0] - '0') * 10 + (value[1] - '0')) * 60 +
         ((value[3] - '0') * 10 + (value[4] - '0'));
}

bool isScheduleAllowed(const IrrigationConfig& config) {
  if (!config.scheduleEnabled) return true;

  struct tm timeInfo;
  if (!getLocalTime(&timeInfo, 10)) return false; // Tunggu sinkronisasi NTP.

  int current = timeInfo.tm_hour * 60 + timeInfo.tm_min;
  int start = clockToMinutes(config.scheduleStart);
  int end = clockToMinutes(config.scheduleEnd);

  if (start < end) return current >= start && current < end;
  return current >= start || current < end; // Mendukung jadwal lintas tengah malam.
}

void processPendingIrrigationConfig() {
  if (irrigationConfigQueue == nullptr) return;

  IrrigationConfig incoming;
  if (xQueueReceive(irrigationConfigQueue, &incoming, 0) != pdTRUE) return;

  portENTER_CRITICAL(&configMux);
  irrigationConfig = incoming;
  portEXIT_CRITICAL(&configMux);

  saveIrrigationConfig(incoming);

  Serial.println("[CONFIG] Konfigurasi baru diterapkan dan disimpan.");
  Serial.printf(
    "[CONFIG] Schedule:%s %s-%s | Interval:%lu detik | Durasi maks:%u detik | ADC dry/wet:%u/%u | Start/Stop:%u/%u%%\n",
    incoming.scheduleEnabled ? "ON" : "OFF",
    incoming.scheduleStart,
    incoming.scheduleEnd,
    (unsigned long)incoming.intervalSeconds,
    incoming.durationSeconds,
    incoming.dryAdc,
    incoming.wetAdc,
    incoming.startMoisture,
    incoming.stopMoisture
  );
}

// ===================== PUMP =====================
void applyPump(bool on) {
  bool previousState = pumpState;

  pumpState = on;
  if (on && !previousState) pumpStartedAt = millis();

  digitalWrite(
    RELAY_PIN,
    on ? RELAY_ON_LEVEL : RELAY_OFF_LEVEL
  );

  if (previousState != on) {
    Serial.printf(
      "[POMPA] Status berubah: %s\n",
      on ? "ON" : "OFF"
    );

    pumpStatusPending = true;
  }
}

void setMode(ControlMode newMode) {
  if (controlMode == newMode) return;

  controlMode = newMode;

  Serial.printf(
    "[MODE] Berubah menjadi %s\n",
    modeText().c_str()
  );
}

// ===================== WIFI EVENT =====================
void WiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {

    case ARDUINO_EVENT_WIFI_AP_START:
      Serial.println("[EVENT] AP START");
      break;

    case ARDUINO_EVENT_WIFI_AP_STOP:
      Serial.println("[EVENT] AP STOP");
      break;

    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
      Serial.println("[EVENT] HP terhubung ke AP");
      break;

    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
      Serial.println("[EVENT] HP terputus dari AP");
      break;

    case ARDUINO_EVENT_WIFI_STA_START:
      Serial.println("[EVENT] STA START");
      break;

    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      Serial.println("[EVENT] STA CONNECTED");
      break;

    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      lastWifiDisconnectReason =
        info.wifi_sta_disconnected.reason;

      Serial.printf(
        "[EVENT] STA DISCONNECTED | Reason: %u\n",
        (unsigned int)lastWifiDisconnectReason
      );

      staDisconnectedEvent = true;
      break;

    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      Serial.print("[EVENT] GOT IP: ");
      Serial.println(WiFi.localIP());

      staGotIPEvent = true;
      break;

    default:
      break;
  }
}

// ===================== WIFI CONFIGURATION =====================
void loadWiFiCredentials() {
  preferences.begin("wifi-config", false);

  String ssid = preferences.getString("ssid", "");
  String password = preferences.getString("password", "");

  portENTER_CRITICAL(&configMux);

  memset(configuredSSID, 0, sizeof(configuredSSID));
  strncpy(configuredSSID, ssid.c_str(), 32);

  portEXIT_CRITICAL(&configMux);

  Serial.println("[WIFI] Konfigurasi tersimpan dimuat.");

  if (ssid.length() > 0) {
    Serial.print("[WIFI] SSID tersimpan: ");
    Serial.println(ssid);
  }
}

void getConfiguredSSID(char* output, size_t outputSize) {
  portENTER_CRITICAL(&configMux);

  strncpy(output, configuredSSID, outputSize - 1);
  output[outputSize - 1] = '\0';

  portEXIT_CRITICAL(&configMux);
}

// ===================== WEB PORTAL =====================
String makePortalPage() {
  String page = R"HTML(
<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Smart Irrigation</title>

<style>
:root{
  color-scheme:dark;
  --bg:#0d1726;
  --panel:#14243a;
  --line:#263b56;
  --blue:#3688f5;
  --muted:#9db0c8;
}
*{box-sizing:border-box}
body{
  margin:0;
  background:var(--bg);
  color:#edf4ff;
  font:15px system-ui,Arial;
}
main{max-width:680px;margin:36px auto;padding:18px}
header{margin-bottom:22px}
.tag{color:#75b4ff;font-size:12px;letter-spacing:2px;font-weight:700}
h1{font-size:27px;margin:7px 0}
.muted{color:var(--muted);line-height:1.5}
.card{
  background:var(--panel);
  border:1px solid var(--line);
  border-radius:16px;
  padding:20px;
  margin:14px 0;
}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:12px}
.stat{
  background:#0e1b2d;
  border:1px solid var(--line);
  border-radius:12px;
  padding:13px;
  min-width:0;
}
.stat small{display:block;color:var(--muted);margin-bottom:5px}
.stat b{font-size:16px;overflow-wrap:anywhere}
label{display:block;margin:15px 0 7px;color:#c5d4e7}
input{
  width:100%;
  padding:13px;
  border-radius:9px;
  border:1px solid #39516e;
  background:#0d192a;
  color:white;
  font-size:15px;
}
button{
  margin-top:18px;
  background:var(--blue);
  border:0;
  color:white;
  padding:13px 18px;
  border-radius:9px;
  font-weight:700;
  width:100%;
  font-size:15px;
}
.note{font-size:12px;color:var(--muted);margin-top:12px}
.status{color:#7ee0ae}
.error{color:#ff9b9b}
@media(max-width:520px){
  main{margin:12px auto}
  .grid{grid-template-columns:1fr}
}
</style>
</head>

<body>
<main>

<header>
<div class="tag">ESP32 LOCAL CONFIGURATION</div>
<h1>Smart Irrigation</h1>
<div class="muted">
Portal konfigurasi lokal. Hotspot tetap aktif meskipun
koneksi internet terputus.
</div>
</header>

<section class="card">
<h2 style="margin-top:0">Connection Status</h2>

<div class="grid">

<div class="stat">
<small>Status Wi-Fi</small>
<b id="conn">Memuat...</b>
</div>

<div class="stat">
<small>SSID Router</small>
<b id="ssidStatus">-</b>
</div>

<div class="stat">
<small>IP Router</small>
<b id="ip">-</b>
</div>

<div class="stat">
<small>Status MQTT</small>
<b id="mqtt">-</b>
</div>

<div class="stat">
<small>Mode Kontrol</small>
<b id="mode">-</b>
</div>

<div class="stat">
<small>Status Pompa</small>
<b id="pump">-</b>
</div>

<div class="stat">
<small>Kelembapan</small>
<b id="moisture">-</b>
</div>

<div class="stat">
<small>Hotspot Lokal</small>
<b class="status">Aktif</b>
</div>

</div>
</section>

<section class="card">
<h2 style="margin:0 0 5px">Wi-Fi Configuration</h2>
<div class="muted">Gunakan jaringan Wi-Fi 2.4 GHz.</div>

<form method="POST" action="/save">

<label for="ssid">Wi-Fi SSID</label>
<input id="ssid" name="ssid" maxlength="32"
required autocomplete="off" placeholder="Nama jaringan">

<label for="password">Wi-Fi Password</label>
<input id="password" name="password" type="password"
maxlength="64" autocomplete="new-password"
placeholder="Password jaringan">

<button type="submit">Simpan & Hubungkan</button>

</form>

<div class="note">
Portal lokal: http://192.168.4.1
</div>

<div class="note">
Untuk jaringan tanpa password, biarkan kolom password kosong.
</div>
</section>

</main>

<script>
async function refresh(){
  try{
    const r = await fetch('/status', {cache:'no-store'});
    const s = await r.json();

    document.getElementById('conn').textContent = s.wifiStatus;
    document.getElementById('ssidStatus').textContent = s.ssid;
    document.getElementById('ip').textContent = s.ip;
    document.getElementById('mqtt').textContent = s.mqtt;
    document.getElementById('mode').textContent = s.mode;
    document.getElementById('pump').textContent = s.pump;
    document.getElementById('moisture').textContent = s.moisture + '%';

    document.getElementById('conn').className =
      s.connected ? 'status' : 'error';

    document.getElementById('mqtt').className =
      s.mqttConnected ? 'status' : 'error';

  }catch(e){
    document.getElementById('conn').textContent =
      'Gagal membaca status';
  }
}

refresh();
setInterval(refresh,3000);
</script>

</body>
</html>
)HTML";

  return page;
}

void handleRoot() {
  server.send(
    200,
    "text/html; charset=utf-8",
    makePortalPage()
  );
}

void handleStatus() {
  bool connected = WiFi.status() == WL_CONNECTED;

  String wifiStatus;
  String currentSSID;
  String currentIP = "-";

  if (connected) {
    wifiStatus = "Terhubung";
    currentSSID = WiFi.SSID();
    currentIP = WiFi.localIP().toString();
  }
  else {
    char configured[33];
    getConfiguredSSID(configured, sizeof(configured));

    currentSSID = configured;

    if (currentSSID.length() == 0) {
      wifiStatus = "Belum dikonfigurasi";
      currentSSID = "-";
    }
    else {
      wifiStatus = "Belum terhubung";
    }
  }

  bool mqttConnected = mqttConnectedSnapshot;

  String json = "{";

  json += "\"connected\":";
  json += connected ? "true" : "false";

  json += ",\"wifiStatus\":\"";
  json += jsonEscape(wifiStatus);
  json += "\"";

  json += ",\"ssid\":\"";
  json += jsonEscape(currentSSID);
  json += "\"";

  json += ",\"ip\":\"";
  json += currentIP;
  json += "\"";

  json += ",\"mqttConnected\":";
  json += mqttConnected ? "true" : "false";

  json += ",\"mqtt\":\"";
  json += mqttConnected ? "Terhubung" : "Belum terhubung";
  json += "\"";

  json += ",\"mode\":\"";
  json += modeText();
  json += "\"";

  json += ",\"pump\":\"";
  json += pumpText();
  json += "\"";

  json += ",\"moisture\":";
  json += String(latestMoisture);

  json += "}";

  server.send(200, "application/json", json);
}

void handleSave() {
  if (!server.hasArg("ssid")) {
    server.send(400, "text/plain", "SSID tidak ditemukan.");
    return;
  }

  String newSSID = server.arg("ssid");
  String newPassword = server.arg("password");

  newSSID.trim();

  if (
    newSSID.length() == 0 ||
    newSSID.length() > 32 ||
    newPassword.length() > 64
  ) {
    server.send(400, "text/plain", "SSID atau password tidak valid.");
    return;
  }

  WiFiConfigMessage config = {};

  strncpy(config.ssid, newSSID.c_str(), 32);
  strncpy(config.password, newPassword.c_str(), 64);

  // Simpan konfigurasi ke flash.
  preferences.putString("ssid", newSSID);
  preferences.putString("password", newPassword);

  // Perbarui SSID untuk tampilan portal.
  portENTER_CRITICAL(&configMux);

  memset(configuredSSID, 0, sizeof(configuredSSID));
  strncpy(configuredSSID, newSSID.c_str(), 32);

  portEXIT_CRITICAL(&configMux);

  // Kirim konfigurasi melalui Queue.
  if (wifiConfigQueue != nullptr) {
    xQueueOverwrite(wifiConfigQueue, &config);
  }

  server.send(
    200,
    "text/html; charset=utf-8",
    "<!doctype html><html><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<body style='font:16px system-ui;background:#0d1726;color:white;padding:30px'>"
    "<h2>Konfigurasi tersimpan</h2>"
    "<p>ESP32 sedang mencoba menghubungkan Wi-Fi.</p>"
    "<p>Hotspot lokal tetap aktif.</p>"
    "<a style='color:#75b4ff' href='/'>Kembali ke portal</a>"
    "</body></html>"
  );

  Serial.println("[WEB] Konfigurasi Wi-Fi disimpan.");
  Serial.print("[WEB] SSID baru: ");
  Serial.println(newSSID);
}

// ===================== WEB SERVER =====================
void startWebServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/save", HTTP_POST, handleSave);

  server.onNotFound([]() {
    server.sendHeader("Location", "/", true);
    server.send(302, "text/plain", "");
  });

  server.begin();

  Serial.println("[WEB] WebServer aktif.");
  Serial.println("[WEB] http://192.168.4.1");
}

// ===================== ACCESS POINT =====================
void startAccessPointOnce() {
  WiFi.mode(WIFI_AP_STA);

  delay(200);

  bool result = WiFi.softAP(
    AP_SSID,
    AP_PASSWORD,
    AP_CHANNEL,
    false,
    4
  );

  if (result) {
    Serial.println("[AP] Berhasil diinisialisasi.");

    Serial.print("[AP] SSID: ");
    Serial.println(AP_SSID);

    Serial.print("[AP] IP: ");
    Serial.println(WiFi.softAPIP());
  }
  else {
    Serial.println("[AP] GAGAL DIINISIALISASI!");
  }
}

// ===================== MQTT CALLBACK =====================
void mqttCallback(
  char* topic,
  byte* payload,
  unsigned int length
) {
  if (strcmp(topic, TOPIC_CONFIG) == 0) {
    if (length == 0 || length >= 160 || irrigationConfigQueue == nullptr) return;
    char configPayload[160] = {0};
    memcpy(configPayload, payload, length);

    IrrigationConfig parsed;
    if (parseIrrigationConfig(configPayload, parsed)) {
      xQueueOverwrite(irrigationConfigQueue, &parsed);
      Serial.println("[MQTT] Konfigurasi irigasi diterima.");
    } else {
      Serial.println("[MQTT] Payload konfigurasi tidak valid; diabaikan.");
    }
    return;
  }

  if (strcmp(topic, TOPIC_CONTROL) != 0) return;
  if (length == 0 || length > 16) return;

  char message[17] = {0};

  memcpy(message, payload, length);

  for (unsigned int i = 0; i < length; i++) {
    if (message[i] >= 'a' && message[i] <= 'z') {
      message[i] -= 32;
    }
  }

  int command = CMD_NONE;

  if (strcmp(message, "AUTO") == 0) {
    command = CMD_AUTO;
  }
  else if (strcmp(message, "MANUAL") == 0) {
    command = CMD_MANUAL;
  }
  else if (strcmp(message, "ON") == 0) {
    command = CMD_ON;
  }
  else if (strcmp(message, "OFF") == 0) {
    command = CMD_OFF;
  }

  if (command != CMD_NONE && commandQueue != nullptr) {
    xQueueOverwrite(commandQueue, &command);

    Serial.printf(
      "[MQTT] Perintah diterima: %s\n",
      message
    );
  }
}

// ===================== APPLY MQTT COMMAND =====================
void processPendingCommand() {
  if (commandQueue == nullptr) return;

  int command = CMD_NONE;

  if (xQueueReceive(commandQueue, &command, 0) != pdTRUE) {
    return;
  }

  switch (command) {
    case CMD_AUTO:
      setMode(MODE_AUTO);
      break;

    case CMD_MANUAL:
      setMode(MODE_MANUAL);
      break;

    case CMD_ON:
      setMode(MODE_MANUAL);
      applyPump(true);
      break;

    case CMD_OFF:
      setMode(MODE_MANUAL);
      applyPump(false);
      break;

    default:
      break;
  }
}

// ===================== SENSOR =====================
void readSensors() {
  latestDigital = digitalRead(DIGITAL_PIN);
  latestADC = analogRead(ANALOG_PIN);
  latestMoisture = adcToMoisture(latestADC);

  IrrigationConfig config;
  portENTER_CRITICAL(&configMux);
  config = irrigationConfig;
  portEXIT_CRITICAL(&configMux);

  if (controlMode == MODE_AUTO) {
    unsigned long now = millis();

    if (pumpState) {
      bool moistureReached = latestMoisture >= config.stopMoisture;
      bool maximumDurationReached =
        now - pumpStartedAt >= (unsigned long)config.durationSeconds * 1000UL;

      if (moistureReached || maximumDurationReached) {
        Serial.println(moistureReached
          ? "[AUTO] Target kelembapan tercapai: pompa OFF."
          : "[AUTO] Durasi maksimum tercapai: pompa OFF.");
        applyPump(false);
        lastAutoWateringFinished = now;
        hasCompletedAutoCycle = true;
      }
    }
    else {
      unsigned long intervalMs = (unsigned long)config.intervalSeconds * 1000UL;
      bool intervalAllowed = !hasCompletedAutoCycle ||
        (now - lastAutoWateringFinished >= intervalMs);
      bool scheduleAllowed = isScheduleAllowed(config);

      if (latestMoisture <= config.startMoisture && intervalAllowed && scheduleAllowed) {
        Serial.println("[AUTO] Tanah kering dan jadwal mengizinkan: pompa ON.");
        pumpStartedAt = now;
        applyPump(true);
      }
    }
  }

  Serial.printf(
    "[SENSOR] ADC:%d | Digital:%d | Moisture:%d%% | Mode:%s | Pump:%s\n",
    latestADC,
    latestDigital,
    (int)latestMoisture,
    modeText().c_str(),
    pumpText().c_str()
  );
}

// ===================== NETWORK TASK =====================
void networkTask(void* parameter) {

  Serial.println("[NETWORK] Task jaringan dimulai.");

  // MQTT TLS.
  // setInsecure() mengenkripsi koneksi tetapi tidak
  // memverifikasi identitas sertifikat broker.
  // Gunakan CA certificate untuk penggunaan produksi.
  mqttSecureClient.setInsecure();
  mqttSecureClient.setTimeout(3000);

  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(512);
  mqttClient.setKeepAlive(30);
  mqttClient.setSocketTimeout(3);

  ThingSpeak.begin(thingSpeakClient);

  // Kredensial dimiliki oleh Network Task.
  char targetSSID[33] = "";
  char targetPassword[65] = "";

  // Muat konfigurasi awal.
  String initialSSID = preferences.getString("ssid", "");
  String initialPassword = preferences.getString("password", "");

  strncpy(targetSSID, initialSSID.c_str(), 32);
  strncpy(targetPassword, initialPassword.c_str(), 64);

  bool staConnecting = false;
  bool wifiStartPending = false;

  unsigned long wifiStartAt = 0;
  unsigned long wifiConnectStarted = 0;
  unsigned long nextWifiAttempt = millis() + 1000;

  unsigned long lastMqttAttempt = 0;
  unsigned long mqttRetryDelay = MQTT_RETRY_INITIAL;

  unsigned long lastThingSpeak = millis();
  unsigned long lastTelemetry = 0;
  unsigned long lastDebug = 0;

  bool previousWiFiConnected = false;

  for (;;) {

    unsigned long now = millis();

    // ================================================
    // 1. TERIMA KONFIGURASI WI-FI BARU
    // ================================================
    WiFiConfigMessage newConfig;

    if (
      wifiConfigQueue != nullptr &&
      xQueueReceive(wifiConfigQueue, &newConfig, 0) == pdTRUE
    ) {

      strncpy(targetSSID, newConfig.ssid, 32);
      targetSSID[32] = '\0';

      strncpy(targetPassword, newConfig.password, 64);
      targetPassword[64] = '\0';

      Serial.println();
      Serial.println("[NETWORK] Konfigurasi Wi-Fi baru diterima.");

      Serial.print("[NETWORK] SSID tujuan: ");
      Serial.println(targetSSID);

      mqttClient.disconnect();
      mqttConnectedSnapshot = false;

      // Putuskan STA sebelumnya.
      WiFi.disconnect(false, false);

      staConnecting = false;

      // Tunda koneksi baru.
      wifiStartPending = true;
      wifiStartAt = millis() + 1000;

      // Reset retry MQTT.
      lastMqttAttempt = 0;
      mqttRetryDelay = MQTT_RETRY_INITIAL;
    }

    // ================================================
    // 2. PROSES EVENT WIFI
    // ================================================
    if (staDisconnectedEvent) {

      staDisconnectedEvent = false;

      Serial.printf(
        "[NETWORK] STA terputus. Reason: %u\n",
        (unsigned int)lastWifiDisconnectReason
      );

      mqttConnectedSnapshot = false;

      if (WiFi.status() != WL_CONNECTED) {
        staConnecting = false;

        // Jika bukan sedang menunggu koneksi baru,
        // jadwalkan percobaan ulang.
        if (!wifiStartPending) {
          nextWifiAttempt = millis() + WIFI_RETRY_INTERVAL;
        }
      }
    }

    if (staGotIPEvent) {

      staGotIPEvent = false;

      staConnecting = false;
      wifiStartPending = false;

      Serial.println("[NETWORK] Router berhasil memberikan IP.");

      Serial.print("[NETWORK] SSID: ");
      Serial.println(WiFi.SSID());

      Serial.print("[NETWORK] IP: ");
      Serial.println(WiFi.localIP());

      // MQTT dapat mencoba kembali setelah mendapat IP.
      lastMqttAttempt = 0;
      mqttRetryDelay = MQTT_RETRY_INITIAL;
    }

    // ================================================
    // 3. WIFI CONNECTION STATE MACHINE
    // ================================================
    bool wifiConnected = WiFi.status() == WL_CONNECTED;

    if (wifiConnected) {
      staConnecting = false;
      wifiStartPending = false;
    }

    // Koneksi setelah konfigurasi baru.
    if (
      !wifiConnected &&
      wifiStartPending &&
      !staConnecting &&
      (int32_t)(now - wifiStartAt) >= 0
    ) {

      wifiStartPending = false;
      staConnecting = true;
      wifiConnectStarted = now;

      Serial.println("[WIFI] Menghubungkan ke SSID baru:");
      Serial.println(targetSSID);

      WiFi.begin(
        targetSSID,
        targetPassword
      );
    }

    // Reconnect normal.
    else if (
      !wifiConnected &&
      !staConnecting &&
      !wifiStartPending &&
      strlen(targetSSID) > 0 &&
      (int32_t)(now - nextWifiAttempt) >= 0
    ) {

      staConnecting = true;
      wifiConnectStarted = now;

      Serial.println("[WIFI] Mencoba reconnect ke router.");
      Serial.println(targetSSID);

      WiFi.begin(
        targetSSID,
        targetPassword
      );
    }

    // Timeout.
    if (
      staConnecting &&
      now - wifiConnectStarted >= WIFI_CONNECT_TIMEOUT
    ) {

      Serial.println("[WIFI] Timeout koneksi STA.");

      // Putuskan percobaan STA yang macet.
      WiFi.disconnect(false, false);

      staConnecting = false;
      nextWifiAttempt = millis() + WIFI_RETRY_INTERVAL;
    }

    // ================================================
    // 4. DETEKSI PERUBAHAN WIFI
    // ================================================
    wifiConnected = WiFi.status() == WL_CONNECTED;

    if (wifiConnected && !previousWiFiConnected) {

      Serial.println("[WIFI] Koneksi router aktif.");

      Serial.print("[WIFI] SSID: ");
      Serial.println(WiFi.SSID());

      Serial.print("[WIFI] IP: ");
      Serial.println(WiFi.localIP());
    }

    if (!wifiConnected && previousWiFiConnected) {

      Serial.println("[WIFI] Koneksi router hilang.");

      mqttClient.disconnect();
      mqttConnectedSnapshot = false;
    }

    previousWiFiConnected = wifiConnected;

    // ================================================
    // 5. MQTT
    // ================================================
    if (!wifiConnected) {

      if (mqttClient.connected()) {
        mqttClient.disconnect();
      }

      mqttConnectedSnapshot = false;
    }

    else {

      if (mqttClient.connected()) {

        mqttClient.loop();

        mqttConnectedSnapshot = true;

        // Telemetri setiap 1 detik.
        if (
          now - lastTelemetry >= TELEMETRY_INTERVAL
        ) {

          lastTelemetry = now;

          char payload[12];

          snprintf(
            payload,
            sizeof(payload),
            "%d",
            (int)latestMoisture
          );

          bool sent = mqttClient.publish(
            TOPIC_MOISTURE,
            payload,
            false
          );

          if (!sent) {
            Serial.println("[MQTT] Gagal mengirim telemetri.");
          }
        }

        // Status pompa ketika berubah.
        if (pumpStatusPending) {

          bool currentPump = pumpState;

          const char* status = currentPump ? "1" : "0";

          if (
            mqttClient.publish(
              TOPIC_STATUS,
              status,
              true
            )
          ) {

            pumpStatusPending = false;

            Serial.printf(
              "[MQTT] Status pompa terkirim: %s\n",
              status
            );
          }
        }
      }

      else {

        mqttConnectedSnapshot = false;

        if (
          mqttCredentialsConfigured() &&
          now - lastMqttAttempt >= mqttRetryDelay
        ) {

          lastMqttAttempt = now;

          String clientId =
            "SmartIrr-ESP32-" +
            String((uint32_t)ESP.getEfuseMac(), HEX);

          Serial.println("[MQTT] Mencoba koneksi TLS...");

          bool connected = mqttClient.connect(
            clientId.c_str(),
            MQTT_USERNAME,
            MQTT_PASSWORD
          );

          if (connected) {

            Serial.println("[MQTT] Koneksi berhasil.");

            mqttConnectedSnapshot = true;
            mqttRetryDelay = MQTT_RETRY_INITIAL;

            bool controlSubscribed = mqttClient.subscribe(TOPIC_CONTROL);
            bool configSubscribed = mqttClient.subscribe(TOPIC_CONFIG);

            Serial.println(
              controlSubscribed && configSubscribed
                ? "[MQTT] Subscribe control dan config berhasil."
                : "[MQTT] Subscribe salah satu topic gagal."
            );

            // Sinkronisasi status pompa.
            const char* status = pumpState ? "1" : "0";

            mqttClient.publish(
              TOPIC_STATUS,
              status,
              true
            );

            pumpStatusPending = false;
          }

          else {

            Serial.printf(
              "[MQTT] Gagal. State: %d\n",
              mqttClient.state()
            );

            mqttRetryDelay *= 2;

            if (mqttRetryDelay > MQTT_RETRY_MAX) {
              mqttRetryDelay = MQTT_RETRY_MAX;
            }
          }
        }
      }
    }

    // ================================================
    // 6. THINGSPEAK
    // ================================================
    if (
      wifiConnected &&
      thingSpeakConfigured() &&
      now - lastThingSpeak >= THINGSPEAK_INTERVAL
    ) {

      lastThingSpeak = now;

      ThingSpeak.setField(
        1,
        (int)latestMoisture
      );

      int response = ThingSpeak.writeFields(
        channelID,
        writeAPIKey
      );

      if (response == 200) {
        Serial.println("[ThingSpeak] Upload berhasil.");
      }
      else {
        Serial.printf(
          "[ThingSpeak] Upload gagal: %d\n",
          response
        );
      }
    }

    // ================================================
    // 7. DEBUG WIFI
    // ================================================
    if (now - lastDebug >= 5000) {

      lastDebug = now;

      Serial.print("[DEBUG WIFI] Status: ");
      Serial.print((int)WiFi.status());

      Serial.print(" | Connecting: ");
      Serial.print(staConnecting ? "YA" : "TIDAK");

      Serial.print(" | SSID: ");
      Serial.print(
        WiFi.status() == WL_CONNECTED
          ? WiFi.SSID()
          : targetSSID
      );

      Serial.print(" | IP: ");
      Serial.println(
        WiFi.status() == WL_CONNECTED
          ? WiFi.localIP().toString()
          : "-"
      );

      Serial.print("[DEBUG MQTT] ");
      Serial.println(
        mqttClient.connected()
          ? "CONNECTED"
          : "DISCONNECTED"
      );
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ===================== SETUP =====================
void setup() {

  Serial.begin(115200);
  delay(500);

  Serial.println();
  Serial.println("================================");
  Serial.println(" SMART IRRIGATION ESP32");
  Serial.println("================================");

  // Sensor.
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  pinMode(RELAY_PIN, OUTPUT);
  pinMode(DIGITAL_PIN, INPUT);

  digitalWrite(RELAY_PIN, RELAY_OFF_LEVEL);
  pumpState = false;

  // Queue konfigurasi Wi-Fi.
  wifiConfigQueue = xQueueCreate(
    1,
    sizeof(WiFiConfigMessage)
  );

  // Queue perintah MQTT.
  commandQueue = xQueueCreate(
    1,
    sizeof(int)
  );

  // Queue konfigurasi irigasi dari MQTT.
  irrigationConfigQueue = xQueueCreate(
    1,
    sizeof(IrrigationConfig)
  );

  if (
    wifiConfigQueue == nullptr ||
    commandQueue == nullptr ||
    irrigationConfigQueue == nullptr
  ) {

    Serial.println("[ERROR] Gagal membuat Queue!");
    while (true) {
      delay(1000);
    }
  }

  // Load konfigurasi Wi-Fi dan irigasi tersimpan.
  loadWiFiCredentials();
  loadIrrigationConfig();

  // Sinkronisasi waktu WIB untuk fitur jadwal.
  configTime(GMT_OFFSET_SECONDS, DAYLIGHT_OFFSET_SECONDS,
             "pool.ntp.org", "time.google.com");

  // Konfigurasi Wi-Fi.
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(false);

  // Event Wi-Fi.
  WiFi.onEvent(WiFiEvent);

  // AP hanya diinisialisasi satu kali.
  startAccessPointOnce();

  // WebServer.
  startWebServer();

  // Network Task.
  BaseType_t taskCreated = xTaskCreate(
    networkTask,
    "NetworkTask",
    12288,
    nullptr,
    1,
    nullptr
  );

  if (taskCreated == pdPASS) {
    Serial.println("[SYSTEM] Network Task berhasil dibuat.");
  }
  else {
    Serial.println("[SYSTEM] GAGAL membuat Network Task!");
  }

  Serial.println("[SYSTEM] Setup selesai.");
  Serial.println("[SYSTEM] Portal: http://192.168.4.1");
}

// ===================== MAIN LOOP =====================
void loop() {

  // Portal selalu dilayani.
  server.handleClient();

  // Terapkan perintah MQTT dan konfigurasi di loop utama.
  processPendingCommand();
  processPendingIrrigationConfig();

  unsigned long now = millis();

  // Pembacaan sensor.
  if (now - lastSensorRead >= SENSOR_INTERVAL) {

    lastSensorRead = now;

    readSensors();
  }

  delay(2);
}