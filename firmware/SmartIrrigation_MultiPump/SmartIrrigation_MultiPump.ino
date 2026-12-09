// ============================================================
// SMART IRRIGATION - ESP32  (MULTI POMPA & MULTI SENSOR)
// AP + STA + MQTT TLS + ThingSpeak + NTP (jadwal WIB)
// NON-BLOCKING WEB SERVER ARCHITECTURE
//
// Ringkasan konsep:
//  - Hingga MAX_SENSORS sensor kelembapan & MAX_PUMPS pompa,
//    dapat ditambah / diubah / dihapus dari portal http://192.168.4.1
//  - MODE MANUAL : perintah ON/OFF berlaku untuk SEMUA pompa.
//  - MODE AUTO   : tiap pompa mengikuti sensor yang dipilih untuk
//                  pompa tersebut (memakai sensor TERKERING).
//  - Perintah suara/dashboard (MQTT AUTO/MANUAL/ON/OFF) tetap
//    memakai topic lama dan berlaku untuk seluruh pompa.
//  - Website dashboard (menu Devices & Configuration) dapat
//    menambah / mengubah / menghapus sensor, pompa, dan jadwal
//    lewat MQTT (topic SmartIrr/cmd/...). Isi konfigurasi aktif
//    dipublikasikan kembali (retained) di SmartIrr/info/...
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

// ===================== BATAS PERANGKAT =====================
#define MAX_SENSORS  6
#define MAX_PUMPS    4
#define NAME_LEN     21

// Sensor analog HARUS memakai ADC1 (ADC2 tidak bisa dipakai saat Wi-Fi aktif).
const uint8_t SENSOR_PINS[] = {32, 33, 34, 35, 36, 39};
// GPIO output aman untuk relay (tanpa pin strapping / flash / input-only).
const uint8_t PUMP_PINS[]   = {13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27};

// Zona waktu WIB (UTC+7) untuk jadwal harian.
#define GMT_OFFSET_SECONDS      (7 * 3600)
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

// Topic lama (tetap dipakai dashboard & perintah suara).
const char* TOPIC_CONTROL  = "SmartIrr/status/pompa1";   // AUTO | MANUAL | ON | OFF (semua pompa)
const char* TOPIC_MOISTURE = "SmartIrr/stat/pompa1";     // rata-rata kelembapan semua sensor
const char* TOPIC_STATUS   = "SmartIrr/Conn/Pompa1";     // "1" bila ada pompa menyala
const char* TOPIC_MODE     = "SmartIrr/status/mode1";    // AUTO | MANUAL
const char* TOPIC_CONFIG   = "SmartIrr/config/pompa1";   // konfigurasi dashboard (9 kolom)

// Topic baru per perangkat (nomor = slot + 1).
//   SmartIrr/stat/sensor/<n>   -> kelembapan sensor n (%)
//   SmartIrr/Conn/pump/<n>     -> "1"/"0" status pompa n (retained)
const char* TOPIC_SENSOR_BASE = "SmartIrr/stat/sensor";
const char* TOPIC_PUMP_BASE   = "SmartIrr/Conn/pump";
const char* TOPIC_ADC_BASE    = "SmartIrr/stat/adc";        // nilai ADC mentah sensor n

// Perintah konfigurasi dari website (tidak retained). <n> = nomor slot (mulai 1).
//   SmartIrr/cmd/sensor/<n> : "nama|pin|dry|wet"                                  atau "DELETE"
//   SmartIrr/cmd/pump/<n>   : "nama|pin|activeLow|start|stop|maxRun|interval|mask" atau "DELETE"
//   SmartIrr/cmd/schedule   : "enabled|HH:MM|HH:MM"
const char* TOPIC_CMD_PREFIX  = "SmartIrr/cmd/";
const char* TOPIC_CMD_WILDCARD = "SmartIrr/cmd/#";

// Konfigurasi aktif (retained, JSON). Slot kosong = payload kosong.
const char* TOPIC_INFO_SENSOR   = "SmartIrr/info/sensor";    // /<n>
const char* TOPIC_INFO_PUMP     = "SmartIrr/info/pump";      // /<n>
const char* TOPIC_INFO_SCHEDULE = "SmartIrr/info/schedule";
const char* TOPIC_INFO_REV      = "SmartIrr/info/rev";       // naik tiap konfigurasi berubah
const char* TOPIC_INFO_RESULT   = "SmartIrr/info/result";    // "OK|pesan" / "ERR|pesan" (tidak retained)

// ===================== THINGSPEAK =====================
// Field 1 = rata-rata, Field 2..7 = sensor 1..6, Field 8 = jumlah pompa menyala.
unsigned long channelID = 3407542;
const char* writeAPIKey = "IL7MPYKGJO7A4P2G";

// ===================== INTERVAL =====================
const unsigned long SENSOR_INTERVAL = 1000UL;
const unsigned long TELEMETRY_INTERVAL = 1000UL;
const unsigned long THINGSPEAK_INTERVAL = 20000UL;
const unsigned long ADC_PUBLISH_INTERVAL = 3000UL;

const unsigned long WIFI_CONNECT_TIMEOUT = 20000UL;
const unsigned long WIFI_RETRY_INTERVAL = 5000UL;

const unsigned long MQTT_RETRY_INITIAL = 5000UL;
const unsigned long MQTT_RETRY_MAX = 60000UL;

// ===================== OBJECT =====================
WebServer server(80);
Preferences preferences;   // namespace "wifi-config" (Wi-Fi + data konfigurasi lama)
Preferences irrPrefs;      // namespace "irr-config"  (sensor, pompa, jadwal)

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

volatile ControlMode controlMode = MODE_AUTO;

// ===================== KONFIGURASI PERANGKAT =====================
struct SensorCfg {
  bool used;
  char name[NAME_LEN];
  uint8_t pin;
  uint16_t dryAdc;      // ADC saat tanah kering (nilai lebih besar)
  uint16_t wetAdc;      // ADC saat tanah basah
};

struct PumpCfg {
  bool used;
  char name[NAME_LEN];
  uint8_t pin;
  bool activeLow;       // true: relay menyala saat pin LOW (umum)
  uint8_t startPct;     // AUTO: nyala bila kelembapan <= nilai ini
  uint8_t stopPct;      // AUTO: mati bila kelembapan >= nilai ini
  uint16_t maxRunSec;   // AUTO: batas maksimal pompa menyala (detik)
  uint32_t intervalSec; // AUTO: jeda minimum setelah siklus selesai (detik)
  uint8_t sensorMask;   // bit n = sensor slot n mengontrol pompa ini
};

struct GlobalCfg {
  bool scheduleEnabled;
  char scheduleStart[6];
  char scheduleEnd[6];
};

SensorCfg sensors[MAX_SENSORS];
PumpCfg pumps[MAX_PUMPS];
GlobalCfg globalCfg;

volatile uint32_t configRev = 1;  // naik setiap konfigurasi berubah

// ===================== STATE RUNTIME =====================
int sensorAdc[MAX_SENSORS] = {0};
volatile int sensorMoisture[MAX_SENSORS] = {0};
volatile int averageMoisture = 0;

volatile bool pumpOn[MAX_PUMPS] = {false};
volatile bool anyPumpOn = false;

unsigned long pumpStartedAt[MAX_PUMPS] = {0};
unsigned long lastAutoFinished[MAX_PUMPS] = {0};
bool hasCompletedCycle[MAX_PUMPS] = {false};

volatile bool pumpStatusPending = false;
volatile bool modePending = false;
volatile bool mqttConnectedSnapshot = false;

volatile bool staDisconnectedEvent = false;
volatile bool staGotIPEvent = false;
volatile uint8_t lastWifiDisconnectReason = 0;

// ===================== QUEUE =====================
struct WiFiConfigMessage {
  char ssid[33];
  char password[65];
};

// Konfigurasi lama dari dashboard (payload 9 kolom).
struct LegacyConfig {
  bool enabled;
  char start[6];
  char end[6];
  uint32_t intervalSec;
  uint16_t durationSec;
  uint16_t dryAdc;
  uint16_t wetAdc;
  uint8_t startPct;
  uint8_t stopPct;
  char raw[96];
};

// Perintah konfigurasi perangkat dari website (MQTT).
#define CMD_PAYLOAD_LEN 120
#define RESULT_TEXT_LEN 160

enum DeviceKind {
  DEV_SENSOR = 1,
  DEV_PUMP = 2,
  DEV_SCHEDULE = 3
};

struct DeviceCommand {
  uint8_t kind;
  int8_t slot;                    // 0-based; -1 bila nomor slot tidak valid
  char payload[CMD_PAYLOAD_LEN];
};

QueueHandle_t wifiConfigQueue = nullptr;
QueueHandle_t commandQueue = nullptr;
QueueHandle_t legacyConfigQueue = nullptr;
QueueHandle_t deviceCmdQueue = nullptr;   // perintah sensor/pompa/jadwal dari MQTT
QueueHandle_t resultQueue = nullptr;      // hasil perintah -> dipublikasikan network task

// ===================== WIFI STATUS =====================
char configuredSSID[33] = "";
portMUX_TYPE configMux = portMUX_INITIALIZER_UNLOCKED;

// ===================== TIMER =====================
unsigned long lastSensorRead = 0;

// ===================== HELPER =====================
String modeText() {
  return controlMode == MODE_AUTO ? "AUTO" : "MANUAL";
}

bool inList(int value, const uint8_t* list, size_t count) {
  for (size_t i = 0; i < count; i++) {
    if (list[i] == value) return true;
  }
  return false;
}

int adcToMoisture(int adc, uint16_t dry, uint16_t wet) {
  int denominator = (int)dry - (int)wet;
  if (denominator <= 0) return 0;

  long value = ((long)dry - adc) * 100L / denominator;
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

// Nama perangkat: hanya ASCII yang aman, panjang dibatasi.
void makeName(const String& input, const char* prefix, int slot, char* out) {
  String clean;

  for (unsigned int i = 0; i < input.length() && clean.length() < NAME_LEN - 1; i++) {
    char c = input.charAt(i);
    if (c >= 32 && c <= 126 && c != '"' && c != '\\' &&
        c != '<' && c != '>' && c != '&' && c != '\'' && c != '|') {
      clean += c;
    }
  }

  clean.trim();

  if (clean.length() == 0) {
    snprintf(out, NAME_LEN, "%s %d", prefix, slot + 1);
  } else {
    strncpy(out, clean.c_str(), NAME_LEN - 1);
    out[NAME_LEN - 1] = '\0';
  }
}

// ===================== VALIDASI JAM =====================
bool validClockText(const char* value) {
  if (strlen(value) != 5 || value[2] != ':') return false;
  if (!isdigit(value[0]) || !isdigit(value[1]) ||
      !isdigit(value[3]) || !isdigit(value[4])) return false;
  int hour = (value[0] - '0') * 10 + (value[1] - '0');
  int minute = (value[3] - '0') * 10 + (value[4] - '0');
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59;
}

int clockToMinutes(const char* value) {
  return ((value[0] - '0') * 10 + (value[1] - '0')) * 60 +
         ((value[3] - '0') * 10 + (value[4] - '0'));
}

bool isScheduleAllowed() {
  if (!globalCfg.scheduleEnabled) return true;

  struct tm timeInfo;
  if (!getLocalTime(&timeInfo, 10)) return false;  // tunggu sinkronisasi NTP

  int current = timeInfo.tm_hour * 60 + timeInfo.tm_min;
  int start = clockToMinutes(globalCfg.scheduleStart);
  int end = clockToMinutes(globalCfg.scheduleEnd);

  if (start < end) return current >= start && current < end;
  return current >= start || current < end;  // lintas tengah malam
}

// ===================== PENYIMPANAN KONFIGURASI =====================
void persistConfig() {
  irrPrefs.putBytes("global", &globalCfg, sizeof(globalCfg));
  irrPrefs.putBytes("sensors", sensors, sizeof(sensors));
  irrPrefs.putBytes("pumps", pumps, sizeof(pumps));
}

void commitConfigChange() {
  persistConfig();
  configRev = configRev + 1;
}

// Konfigurasi awal. Bila ada data firmware lama (satu pompa), nilainya dimigrasikan.
void setDefaultConfig() {
  memset(&globalCfg, 0, sizeof(globalCfg));
  memset(sensors, 0, sizeof(sensors));
  memset(pumps, 0, sizeof(pumps));

  strcpy(globalCfg.scheduleStart, "06:00");
  strcpy(globalCfg.scheduleEnd, "18:00");

  bool scheduleEnabled = preferences.getBool("schEnable", false);
  String start = preferences.getString("schStart", "06:00");
  String end = preferences.getString("schEnd", "18:00");

  if (validClockText(start.c_str()) && validClockText(end.c_str()) &&
      (!scheduleEnabled || start != end)) {
    globalCfg.scheduleEnabled = scheduleEnabled;
    strncpy(globalCfg.scheduleStart, start.c_str(), 5);
    strncpy(globalCfg.scheduleEnd, end.c_str(), 5);
  }

  uint32_t interval = 60;
  if (preferences.isKey("intervalSec")) {
    interval = preferences.getUInt("intervalSec", 60);
  } else if (preferences.isKey("interval")) {
    interval = (uint32_t)preferences.getUShort("interval", 1) * 60UL;
  }

  uint16_t duration = preferences.getUShort("maxDuration", 600);
  uint16_t dry = preferences.getUShort("dryAdc", 4095);
  uint16_t wet = preferences.getUShort("wetAdc", 1500);
  uint8_t startPct = preferences.getUChar("startPct", 42);
  uint8_t stopPct = preferences.getUChar("stopPct", 50);

  if (interval > 604800UL) interval = 60;
  if (duration < 1 || duration > 3600) duration = 600;
  if (dry < 1 || dry > 4095 || wet >= dry) { dry = 4095; wet = 1500; }
  if (startPct > 99 || stopPct < 1 || stopPct > 100 || startPct >= stopPct) {
    startPct = 42;
    stopPct = 50;
  }

  // Sensor 1 (pin lama 32) dan Pompa 1 (pin lama 25).
  sensors[0].used = true;
  strcpy(sensors[0].name, "Sensor 1");
  sensors[0].pin = 32;
  sensors[0].dryAdc = dry;
  sensors[0].wetAdc = wet;

  pumps[0].used = true;
  strcpy(pumps[0].name, "Pompa 1");
  pumps[0].pin = 25;
  pumps[0].activeLow = true;
  pumps[0].startPct = startPct;
  pumps[0].stopPct = stopPct;
  pumps[0].maxRunSec = duration;
  pumps[0].intervalSec = interval;
  pumps[0].sensorMask = 0x01;
}

void sanitizeLoadedConfig() {
  if (!validClockText(globalCfg.scheduleStart)) strcpy(globalCfg.scheduleStart, "06:00");
  if (!validClockText(globalCfg.scheduleEnd)) strcpy(globalCfg.scheduleEnd, "18:00");

  for (int i = 0; i < MAX_SENSORS; i++) {
    sensors[i].name[NAME_LEN - 1] = '\0';
  }

  for (int i = 0; i < MAX_PUMPS; i++) {
    pumps[i].name[NAME_LEN - 1] = '\0';
  }
}

void loadIrrigationConfig() {
  irrPrefs.begin("irr-config", false);

  bool valid =
    irrPrefs.getBytesLength("global") == sizeof(globalCfg) &&
    irrPrefs.getBytesLength("sensors") == sizeof(sensors) &&
    irrPrefs.getBytesLength("pumps") == sizeof(pumps);

  if (valid) {
    irrPrefs.getBytes("global", &globalCfg, sizeof(globalCfg));
    irrPrefs.getBytes("sensors", sensors, sizeof(sensors));
    irrPrefs.getBytes("pumps", pumps, sizeof(pumps));
    sanitizeLoadedConfig();
    Serial.println("[CONFIG] Konfigurasi sensor & pompa dimuat.");
  }
  else {
    setDefaultConfig();
    persistConfig();
    Serial.println("[CONFIG] Konfigurasi awal dibuat (Sensor 1 + Pompa 1).");
  }
}

// ===================== PIN & POMPA =====================
int relayLevel(int pump, bool on) {
  bool activeLow = pumps[pump].activeLow;
  if (on) return activeLow ? LOW : HIGH;
  return activeLow ? HIGH : LOW;
}

void updateAnyPump() {
  bool any = false;

  for (int i = 0; i < MAX_PUMPS; i++) {
    if (pumps[i].used && pumpOn[i]) any = true;
  }

  anyPumpOn = any;
}

void applyPump(int pump, bool on) {
  if (pump < 0 || pump >= MAX_PUMPS || !pumps[pump].used) return;

  bool previous = pumpOn[pump];

  pumpOn[pump] = on;

  if (on && !previous) pumpStartedAt[pump] = millis();

  digitalWrite(pumps[pump].pin, relayLevel(pump, on));

  if (previous != on) {
    Serial.printf(
      "[POMPA] %s: %s\n",
      pumps[pump].name,
      on ? "ON" : "OFF"
    );

    pumpStatusPending = true;
  }

  updateAnyPump();
}

void applyAllPumps(bool on) {
  for (int i = 0; i < MAX_PUMPS; i++) {
    if (pumps[i].used) applyPump(i, on);
  }
}

void initHardware() {
  for (int i = 0; i < MAX_SENSORS; i++) {
    if (sensors[i].used) pinMode(sensors[i].pin, INPUT);
  }

  for (int i = 0; i < MAX_PUMPS; i++) {
    pumpOn[i] = false;

    if (pumps[i].used) {
      pinMode(pumps[i].pin, OUTPUT);
      digitalWrite(pumps[i].pin, relayLevel(i, false));
    }
  }

  updateAnyPump();
}

void setMode(ControlMode newMode) {
  if (controlMode == newMode) return;

  controlMode = newMode;
  modePending = true;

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
      lastWifiDisconnectReason = info.wifi_sta_disconnected.reason;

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

// ===================== SENSOR & LOGIKA OTOMATIS =====================
int readAdcAveraged(uint8_t pin) {
  long sum = 0;

  for (int i = 0; i < 8; i++) {
    sum += analogRead(pin);
  }

  return (int)(sum / 8);
}

void sampleSensors() {
  int total = 0;
  int count = 0;

  for (int i = 0; i < MAX_SENSORS; i++) {
    if (!sensors[i].used) {
      sensorMoisture[i] = 0;
      continue;
    }

    sensorAdc[i] = readAdcAveraged(sensors[i].pin);

    int moisture = adcToMoisture(
      sensorAdc[i],
      sensors[i].dryAdc,
      sensors[i].wetAdc
    );

    sensorMoisture[i] = moisture;

    total += moisture;
    count++;
  }

  averageMoisture = count > 0 ? total / count : 0;
}

// Kelembapan terendah dari sensor yang dipilih pompa. Return false bila tidak ada sensor.
bool pumpDriestMoisture(int pump, int& result) {
  bool found = false;
  int lowest = 101;

  for (int s = 0; s < MAX_SENSORS; s++) {
    if (!sensors[s].used) continue;
    if (!(pumps[pump].sensorMask & (1 << s))) continue;

    if (sensorMoisture[s] < lowest) lowest = sensorMoisture[s];
    found = true;
  }

  result = lowest;
  return found;
}

void runAutoLogic() {
  unsigned long now = millis();
  bool scheduleAllowed = isScheduleAllowed();

  for (int p = 0; p < MAX_PUMPS; p++) {
    if (!pumps[p].used) continue;

    int moisture = 0;

    // Pompa tanpa sensor tidak dioperasikan otomatis (fail-safe).
    if (!pumpDriestMoisture(p, moisture)) {
      if (pumpOn[p]) {
        Serial.printf("[AUTO] %s tidak punya sensor: OFF.\n", pumps[p].name);
        applyPump(p, false);
      }
      continue;
    }

    if (pumpOn[p]) {
      bool reached = moisture >= pumps[p].stopPct;
      bool timeout =
        now - pumpStartedAt[p] >= (unsigned long)pumps[p].maxRunSec * 1000UL;

      if (reached || timeout) {
        Serial.printf(
          reached ? "[AUTO] %s: target tercapai, OFF.\n"
                  : "[AUTO] %s: durasi maksimum, OFF.\n",
          pumps[p].name
        );

        applyPump(p, false);
        lastAutoFinished[p] = now;
        hasCompletedCycle[p] = true;
      }
    }
    else {
      unsigned long intervalMs = (unsigned long)pumps[p].intervalSec * 1000UL;
      bool intervalAllowed =
        !hasCompletedCycle[p] || (now - lastAutoFinished[p] >= intervalMs);

      if (moisture <= pumps[p].startPct && intervalAllowed && scheduleAllowed) {
        Serial.printf("[AUTO] %s: tanah kering, ON.\n", pumps[p].name);
        applyPump(p, true);
      }
    }
  }
}

void readSensors() {
  sampleSensors();

  if (controlMode == MODE_AUTO) {
    runAutoLogic();
  }

  Serial.print("[SENSOR]");

  for (int i = 0; i < MAX_SENSORS; i++) {
    if (sensors[i].used) {
      Serial.printf(" S%d:%d%%(%d)", i + 1, (int)sensorMoisture[i], sensorAdc[i]);
    }
  }

  Serial.printf(" | Avg:%d%% | Mode:%s |", (int)averageMoisture, modeText().c_str());

  for (int i = 0; i < MAX_PUMPS; i++) {
    if (pumps[i].used) {
      Serial.printf(" P%d:%s", i + 1, pumpOn[i] ? "ON" : "OFF");
    }
  }

  Serial.println();
}

// ===================== PERINTAH =====================
void executeCommand(int command) {
  switch (command) {
    case CMD_AUTO:
      setMode(MODE_AUTO);
      break;

    case CMD_MANUAL:
      setMode(MODE_MANUAL);
      break;

    case CMD_ON:
      setMode(MODE_MANUAL);
      applyAllPumps(true);
      break;

    case CMD_OFF:
      setMode(MODE_MANUAL);
      applyAllPumps(false);
      break;

    default:
      break;
  }
}

void processPendingCommand() {
  if (commandQueue == nullptr) return;

  int command = CMD_NONE;

  if (xQueueReceive(commandQueue, &command, 0) != pdTRUE) return;

  executeCommand(command);
}

// Konfigurasi 9 kolom dari dashboard lama:
// enabled|start|end|intervalSec|durationSec|dryAdc|wetAdc|startPct|stopPct
// Diterapkan ke jadwal & SEMUA pompa/sensor hanya jika payload BERBEDA dari
// yang terakhir diterapkan (retained message tidak menimpa pengaturan portal
// setiap ESP32 reconnect).
void processPendingLegacyConfig() {
  if (legacyConfigQueue == nullptr) return;

  LegacyConfig incoming;

  if (xQueueReceive(legacyConfigQueue, &incoming, 0) != pdTRUE) return;

  String last = irrPrefs.getString("lastCfg", "");

  if (last == String(incoming.raw)) return;

  globalCfg.scheduleEnabled = incoming.enabled;
  strncpy(globalCfg.scheduleStart, incoming.start, 5);
  globalCfg.scheduleStart[5] = '\0';
  strncpy(globalCfg.scheduleEnd, incoming.end, 5);
  globalCfg.scheduleEnd[5] = '\0';

  for (int i = 0; i < MAX_SENSORS; i++) {
    if (!sensors[i].used) continue;
    sensors[i].dryAdc = incoming.dryAdc;
    sensors[i].wetAdc = incoming.wetAdc;
  }

  for (int i = 0; i < MAX_PUMPS; i++) {
    if (!pumps[i].used) continue;
    pumps[i].intervalSec = incoming.intervalSec;
    pumps[i].maxRunSec = incoming.durationSec;
    pumps[i].startPct = incoming.startPct;
    pumps[i].stopPct = incoming.stopPct;
  }

  irrPrefs.putString("lastCfg", incoming.raw);
  commitConfigChange();

  Serial.println("[CONFIG] Konfigurasi dashboard diterapkan ke semua perangkat.");
}

bool parseLegacyConfig(const char* payload, LegacyConfig& output) {
  int enabled, interval, duration, dry, wet, startPct, stopPct;
  char start[6] = {0};
  char end[6] = {0};

  int count = sscanf(
    payload,
    "%d|%5[^|]|%5[^|]|%d|%d|%d|%d|%d|%d",
    &enabled, start, end, &interval, &duration,
    &dry, &wet, &startPct, &stopPct
  );

  if (count != 9) return false;
  if (enabled < 0 || enabled > 1) return false;
  if (!validClockText(start) || !validClockText(end)) return false;
  if (enabled == 1 && strcmp(start, end) == 0) return false;
  if (interval < 1 || interval > 604800) return false;
  if (duration < 1 || duration > 3600) return false;
  if (dry < 1 || dry > 4095 || wet < 0 || wet > 4094 || wet >= dry) return false;
  if (startPct < 0 || startPct > 99) return false;
  if (stopPct < 1 || stopPct > 100 || startPct >= stopPct) return false;

  memset(&output, 0, sizeof(output));

  output.enabled = enabled == 1;
  strncpy(output.start, start, 5);
  strncpy(output.end, end, 5);
  output.intervalSec = (uint32_t)interval;
  output.durationSec = (uint16_t)duration;
  output.dryAdc = (uint16_t)dry;
  output.wetAdc = (uint16_t)wet;
  output.startPct = (uint8_t)startPct;
  output.stopPct = (uint8_t)stopPct;
  strncpy(output.raw, payload, sizeof(output.raw) - 1);

  return true;
}

// ===================== MQTT: PERINTAH PERANGKAT =====================
// Hanya memasukkan perintah ke antrean; eksekusi dilakukan di loop() utama
// (processPendingDeviceCommand) agar konfigurasi tidak diubah dari dua task.
void queueDeviceCommand(const char* topic, const byte* payload, unsigned int length) {
  if (deviceCmdQueue == nullptr || length == 0 || length >= CMD_PAYLOAD_LEN) return;

  DeviceCommand cmd;
  memset(&cmd, 0, sizeof(cmd));

  const char* rest = topic + strlen(TOPIC_CMD_PREFIX);

  if (strncmp(rest, "sensor/", 7) == 0) {
    cmd.kind = DEV_SENSOR;
    cmd.slot = (int8_t)(atoi(rest + 7) - 1);
  }
  else if (strncmp(rest, "pump/", 5) == 0) {
    cmd.kind = DEV_PUMP;
    cmd.slot = (int8_t)(atoi(rest + 5) - 1);
  }
  else if (strcmp(rest, "schedule") == 0) {
    cmd.kind = DEV_SCHEDULE;
    cmd.slot = 0;
  }
  else {
    return;
  }

  memcpy(cmd.payload, payload, length);

  if (xQueueSend(deviceCmdQueue, &cmd, 0) != pdTRUE) {
    Serial.println("[MQTT] Antrean perintah perangkat penuh; perintah dibuang.");
  }
}

// ===================== MQTT CALLBACK =====================
void mqttCallback(
  char* topic,
  byte* payload,
  unsigned int length
) {
  if (strcmp(topic, TOPIC_CONFIG) == 0) {
    if (length == 0 || length >= 96 || legacyConfigQueue == nullptr) return;

    char configPayload[96] = {0};
    memcpy(configPayload, payload, length);

    LegacyConfig parsed;

    if (parseLegacyConfig(configPayload, parsed)) {
      xQueueOverwrite(legacyConfigQueue, &parsed);
      Serial.println("[MQTT] Konfigurasi dashboard diterima.");
    }
    else {
      Serial.println("[MQTT] Payload konfigurasi tidak valid; diabaikan.");
    }

    return;
  }

  if (strncmp(topic, TOPIC_CMD_PREFIX, strlen(TOPIC_CMD_PREFIX)) == 0) {
    queueDeviceCommand(topic, payload, length);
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

  if (strcmp(message, "AUTO") == 0) command = CMD_AUTO;
  else if (strcmp(message, "MANUAL") == 0) command = CMD_MANUAL;
  else if (strcmp(message, "ON") == 0) command = CMD_ON;
  else if (strcmp(message, "OFF") == 0) command = CMD_OFF;

  if (command != CMD_NONE && commandQueue != nullptr) {
    xQueueOverwrite(commandQueue, &command);

    Serial.printf("[MQTT] Perintah diterima: %s\n", message);
  }
}

// ===================== WEB PORTAL (HALAMAN) =====================
// Halaman portal ada di portal_html.h (PORTAL_HTML).
#include "portal_html.h"

// ===================== WEB HANDLER =====================
void sendOk() {
  server.send(200, "application/json", "{\"ok\":true}");
}

void sendErr(const char* message) {
  String body = "{\"ok\":false,\"error\":\"";
  body += jsonEscape(message);
  body += "\"}";
  server.send(400, "application/json", body);
}

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", PORTAL_HTML);
}

bool pinUsedByOther(int pin, bool forPump, int slot) {
  for (int i = 0; i < MAX_SENSORS; i++) {
    if (!forPump && i == slot) continue;
    if (sensors[i].used && sensors[i].pin == pin) return true;
  }

  for (int i = 0; i < MAX_PUMPS; i++) {
    if (forPump && i == slot) continue;
    if (pumps[i].used && pumps[i].pin == pin) return true;
  }

  return false;
}

uint8_t usedSensorMask() {
  uint8_t mask = 0;

  for (int i = 0; i < MAX_SENSORS; i++) {
    if (sensors[i].used) mask |= (1 << i);
  }

  return mask;
}

// ===================== INTI PENGATURAN PERANGKAT =====================
// Dipakai bersama oleh portal web lokal (HTTP) dan website dashboard (MQTT),
// sehingga aturan validasinya selalu sama.
//   slot   : 0-based; -1 = pakai slot kosong pertama (perangkat baru)
//   upsert : true  = slot boleh belum terpakai (dibuat di slot itu)
//            false = slot harus sudah ada (hanya mengubah)

bool saveSensorConfig(int slot, bool upsert, const String& name,
                      int pin, int dry, int wet, String& err) {
  if (slot < 0) {
    for (int i = 0; i < MAX_SENSORS; i++) {
      if (!sensors[i].used) { slot = i; break; }
    }

    if (slot < 0) {
      err = "Jumlah sensor sudah mencapai batas.";
      return false;
    }
  }
  else if (slot >= MAX_SENSORS || (!upsert && !sensors[slot].used)) {
    err = "Sensor tidak ditemukan.";
    return false;
  }

  if (!inList(pin, SENSOR_PINS, sizeof(SENSOR_PINS))) {
    err = "Pin sensor harus ADC1: 32, 33, 34, 35, 36, atau 39.";
    return false;
  }

  if (pinUsedByOther(pin, false, slot)) {
    err = "Pin tersebut sudah dipakai perangkat lain.";
    return false;
  }

  if (dry < 1 || dry > 4095 || wet < 0 || wet >= dry || dry - wet < 100) {
    err = "Kalibrasi tidak valid: ADC kering harus lebih besar dari ADC basah (selisih minimal 100).";
    return false;
  }

  SensorCfg& s = sensors[slot];

  memset(&s, 0, sizeof(s));
  s.used = true;
  s.pin = (uint8_t)pin;
  s.dryAdc = (uint16_t)dry;
  s.wetAdc = (uint16_t)wet;
  makeName(name, "Sensor", slot, s.name);

  pinMode(s.pin, INPUT);
  sampleSensors();
  commitConfigChange();

  Serial.printf("[CONFIG] Sensor %d disimpan: %s (GPIO %d)\n", slot + 1, s.name, pin);

  return true;
}

bool savePumpConfig(int slot, bool upsert, const String& name, int pin,
                    int activeLow, int startPct, int stopPct,
                    long maxRun, long interval, int mask, String& err) {
  if (slot < 0) {
    for (int i = 0; i < MAX_PUMPS; i++) {
      if (!pumps[i].used) { slot = i; break; }
    }

    if (slot < 0) {
      err = "Jumlah pompa sudah mencapai batas.";
      return false;
    }
  }
  else if (slot >= MAX_PUMPS || (!upsert && !pumps[slot].used)) {
    err = "Pompa tidak ditemukan.";
    return false;
  }

  if (!inList(pin, PUMP_PINS, sizeof(PUMP_PINS))) {
    err = "Pin relay tidak diizinkan. Pilih dari daftar yang tersedia.";
    return false;
  }

  if (pinUsedByOther(pin, true, slot)) {
    err = "Pin tersebut sudah dipakai perangkat lain.";
    return false;
  }

  if (startPct < 0 || startPct > 99 || stopPct < 1 || stopPct > 100 || startPct >= stopPct) {
    err = "Batas kelembapan tidak valid: nilai nyala harus lebih kecil dari nilai mati.";
    return false;
  }

  if (maxRun < 1 || maxRun > 3600) {
    err = "Durasi maksimum harus 1 sampai 3600 detik.";
    return false;
  }

  if (interval < 0 || interval > 604800) {
    err = "Jeda harus 0 sampai 604800 detik.";
    return false;
  }

  // Matikan pompa lama dulu (pin lama) sebelum konfigurasi berubah.
  if (pumps[slot].used) applyPump(slot, false);

  PumpCfg& p = pumps[slot];

  memset(&p, 0, sizeof(p));
  p.used = true;
  p.pin = (uint8_t)pin;
  p.activeLow = activeLow == 1;
  p.startPct = (uint8_t)startPct;
  p.stopPct = (uint8_t)stopPct;
  p.maxRunSec = (uint16_t)maxRun;
  p.intervalSec = (uint32_t)interval;
  p.sensorMask = (uint8_t)(mask & usedSensorMask());
  makeName(name, "Pompa", slot, p.name);

  pinMode(p.pin, OUTPUT);
  digitalWrite(p.pin, relayLevel(slot, false));

  pumpOn[slot] = false;
  hasCompletedCycle[slot] = false;
  pumpStatusPending = true;
  updateAnyPump();

  commitConfigChange();

  Serial.printf("[CONFIG] Pompa %d disimpan: %s (GPIO %d)\n", slot + 1, p.name, pin);

  return true;
}

bool deleteDevice(const String& type, int slot, String& err) {
  if (type == "sensor") {
    if (slot < 0 || slot >= MAX_SENSORS || !sensors[slot].used) {
      err = "Sensor tidak ditemukan.";
      return false;
    }

    sensors[slot].used = false;
    sensorMoisture[slot] = 0;

    for (int i = 0; i < MAX_PUMPS; i++) {
      pumps[i].sensorMask &= ~(1 << slot);
    }

    sampleSensors();
  }
  else if (type == "pump") {
    if (slot < 0 || slot >= MAX_PUMPS || !pumps[slot].used) {
      err = "Pompa tidak ditemukan.";
      return false;
    }

    applyPump(slot, false);

    pumps[slot].used = false;
    pumpOn[slot] = false;
    hasCompletedCycle[slot] = false;
    pumpStatusPending = true;
    updateAnyPump();
  }
  else {
    err = "Jenis perangkat tidak dikenal.";
    return false;
  }

  commitConfigChange();

  Serial.printf("[CONFIG] %s slot %d dihapus.\n", type.c_str(), slot + 1);

  return true;
}

bool saveSchedule(bool enabled, const String& start, const String& end, String& err) {
  if (!validClockText(start.c_str()) || !validClockText(end.c_str())) {
    err = "Format jam tidak valid.";
    return false;
  }

  if (enabled && start == end) {
    err = "Jam mulai dan selesai tidak boleh sama.";
    return false;
  }

  globalCfg.scheduleEnabled = enabled;
  strncpy(globalCfg.scheduleStart, start.c_str(), 5);
  globalCfg.scheduleStart[5] = '\0';
  strncpy(globalCfg.scheduleEnd, end.c_str(), 5);
  globalCfg.scheduleEnd[5] = '\0';

  commitConfigChange();

  return true;
}

// ===================== PERINTAH PERANGKAT DARI MQTT =====================
// Memecah "a|b|c" di tempat. Mengembalikan jumlah kolom (bisa kosong).
int splitFields(char* text, char** fields, int maxFields) {
  int count = 0;
  fields[count++] = text;

  for (char* c = text; *c != '\0'; c++) {
    if (*c == '|') {
      if (count >= maxFields) return count + 1;  // kolom berlebih -> tidak valid
      *c = '\0';
      fields[count++] = c + 1;
    }
  }

  return count;
}

void publishResult(bool ok, const char* label, const String& detail,
                   const char* doneText = "tersimpan") {
  if (resultQueue == nullptr) return;

  char text[RESULT_TEXT_LEN];

  if (ok) snprintf(text, sizeof(text), "OK|%s %s.", label, doneText);
  else snprintf(text, sizeof(text), "ERR|%s: %s", label, detail.c_str());

  xQueueSend(resultQueue, text, 0);
}

void processPendingDeviceCommand() {
  if (deviceCmdQueue == nullptr) return;

  DeviceCommand cmd;

  for (int handled = 0;
       handled < 4 && xQueueReceive(deviceCmdQueue, &cmd, 0) == pdTRUE;
       handled++) {

    cmd.payload[CMD_PAYLOAD_LEN - 1] = '\0';

    String err;
    bool ok = false;
    bool deleted = false;
    char label[32];
    char* f[10];

    if (cmd.kind == DEV_SENSOR) {
      snprintf(label, sizeof(label), "Sensor %d", cmd.slot + 1);

      if (cmd.slot < 0 || cmd.slot >= MAX_SENSORS) {
        err = "Nomor slot tidak valid.";
      }
      else if (strcmp(cmd.payload, "DELETE") == 0) {
        ok = deleteDevice("sensor", cmd.slot, err);
        deleted = true;
      }
      else {
        int n = splitFields(cmd.payload, f, 4);

        if (n != 4) err = "Format perintah sensor tidak valid.";
        else ok = saveSensorConfig(cmd.slot, true, String(f[0]),
                                   atoi(f[1]), atoi(f[2]), atoi(f[3]), err);
      }
    }
    else if (cmd.kind == DEV_PUMP) {
      snprintf(label, sizeof(label), "Pompa %d", cmd.slot + 1);

      if (cmd.slot < 0 || cmd.slot >= MAX_PUMPS) {
        err = "Nomor slot tidak valid.";
      }
      else if (strcmp(cmd.payload, "DELETE") == 0) {
        ok = deleteDevice("pump", cmd.slot, err);
        deleted = true;
      }
      else {
        int n = splitFields(cmd.payload, f, 8);

        if (n != 8) err = "Format perintah pompa tidak valid.";
        else ok = savePumpConfig(cmd.slot, true, String(f[0]), atoi(f[1]),
                                 atoi(f[2]), atoi(f[3]), atoi(f[4]),
                                 atol(f[5]), atol(f[6]), atoi(f[7]), err);
      }
    }
    else {
      snprintf(label, sizeof(label), "Jadwal");

      int n = splitFields(cmd.payload, f, 3);

      if (n != 3) err = "Format perintah jadwal tidak valid.";
      else ok = saveSchedule(atoi(f[0]) == 1, String(f[1]), String(f[2]), err);
    }

    publishResult(ok, label, err, deleted ? "dihapus" : "tersimpan");
  }
}

void handleState() {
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
      wifiStatus = "Belum diatur";
      currentSSID = "-";
    }
    else {
      wifiStatus = "Belum terhubung";
    }
  }

  String timeText = "";
  struct tm timeInfo;

  if (getLocalTime(&timeInfo, 10)) {
    char buffer[8];
    snprintf(buffer, sizeof(buffer), "%02d:%02d", timeInfo.tm_hour, timeInfo.tm_min);
    timeText = buffer;
  }

  unsigned long now = millis();
  int pumpsUsed = 0;
  int pumpsRunning = 0;

  String j;
  j.reserve(2600);

  j += "{\"rev\":";
  j += String((uint32_t)configRev);

  j += ",\"mode\":\"";
  j += modeText();
  j += "\"";

  j += ",\"connected\":";
  j += connected ? "true" : "false";

  j += ",\"wifiStatus\":\"";
  j += jsonEscape(wifiStatus);
  j += "\",\"ssid\":\"";
  j += jsonEscape(currentSSID);
  j += "\",\"ip\":\"";
  j += currentIP;
  j += "\"";

  j += ",\"mqttConnected\":";
  j += mqttConnectedSnapshot ? "true" : "false";

  j += ",\"time\":\"";
  j += timeText;
  j += "\"";

  j += ",\"avg\":";
  j += String((int)averageMoisture);

  j += ",\"schedule\":{\"enabled\":";
  j += globalCfg.scheduleEnabled ? "true" : "false";
  j += ",\"start\":\"";
  j += globalCfg.scheduleStart;
  j += "\",\"end\":\"";
  j += globalCfg.scheduleEnd;
  j += "\"}";

  j += ",\"limits\":{\"maxSensors\":";
  j += String(MAX_SENSORS);
  j += ",\"maxPumps\":";
  j += String(MAX_PUMPS);

  j += ",\"sensorPins\":[";
  for (size_t i = 0; i < sizeof(SENSOR_PINS); i++) {
    if (i) j += ",";
    j += String(SENSOR_PINS[i]);
  }

  j += "],\"pumpPins\":[";
  for (size_t i = 0; i < sizeof(PUMP_PINS); i++) {
    if (i) j += ",";
    j += String(PUMP_PINS[i]);
  }
  j += "]}";

  j += ",\"sensors\":[";
  bool first = true;

  for (int i = 0; i < MAX_SENSORS; i++) {
    if (!sensors[i].used) continue;

    if (!first) j += ",";
    first = false;

    j += "{\"slot\":";
    j += String(i);
    j += ",\"name\":\"";
    j += jsonEscape(sensors[i].name);
    j += "\",\"pin\":";
    j += String(sensors[i].pin);
    j += ",\"dry\":";
    j += String(sensors[i].dryAdc);
    j += ",\"wet\":";
    j += String(sensors[i].wetAdc);
    j += ",\"adc\":";
    j += String(sensorAdc[i]);
    j += ",\"moisture\":";
    j += String((int)sensorMoisture[i]);
    j += "}";
  }

  j += "],\"pumps\":[";
  first = true;

  for (int i = 0; i < MAX_PUMPS; i++) {
    if (!pumps[i].used) continue;

    pumpsUsed++;
    if (pumpOn[i]) pumpsRunning++;

    unsigned long runSec = pumpOn[i] ? (now - pumpStartedAt[i]) / 1000UL : 0;
    unsigned long coolSec = 0;

    if (!pumpOn[i] && hasCompletedCycle[i]) {
      unsigned long elapsed = (now - lastAutoFinished[i]) / 1000UL;
      if (elapsed < pumps[i].intervalSec) coolSec = pumps[i].intervalSec - elapsed;
    }

    if (!first) j += ",";
    first = false;

    j += "{\"slot\":";
    j += String(i);
    j += ",\"name\":\"";
    j += jsonEscape(pumps[i].name);
    j += "\",\"pin\":";
    j += String(pumps[i].pin);
    j += ",\"activeLow\":";
    j += pumps[i].activeLow ? "true" : "false";
    j += ",\"start\":";
    j += String(pumps[i].startPct);
    j += ",\"stop\":";
    j += String(pumps[i].stopPct);
    j += ",\"maxRun\":";
    j += String(pumps[i].maxRunSec);
    j += ",\"interval\":";
    j += String((uint32_t)pumps[i].intervalSec);
    j += ",\"mask\":";
    j += String(pumps[i].sensorMask);
    j += ",\"on\":";
    j += pumpOn[i] ? "true" : "false";
    j += ",\"runSec\":";
    j += String((uint32_t)runSec);
    j += ",\"cool\":";
    j += String((uint32_t)coolSec);
    j += "}";
  }

  j += "],\"pumpsOn\":";
  j += String(pumpsRunning);
  j += "}";

  (void)pumpsUsed;

  server.send(200, "application/json", j);
}

void handleSensorSave() {
  int slot = (server.hasArg("slot") && server.arg("slot").length() > 0)
               ? server.arg("slot").toInt() : -1;
  String err;

  if (!saveSensorConfig(slot, false, server.arg("name"),
                        server.arg("pin").toInt(),
                        server.arg("dry").toInt(),
                        server.arg("wet").toInt(), err)) {
    sendErr(err.c_str());
    return;
  }

  sendOk();
}

void handlePumpSave() {
  int slot = (server.hasArg("slot") && server.arg("slot").length() > 0)
               ? server.arg("slot").toInt() : -1;
  String err;

  if (!savePumpConfig(slot, false, server.arg("name"),
                      server.arg("pin").toInt(),
                      server.arg("activeLow").toInt(),
                      server.arg("start").toInt(),
                      server.arg("stop").toInt(),
                      server.arg("maxRun").toInt(),
                      server.arg("interval").toInt(),
                      server.arg("mask").toInt(), err)) {
    sendErr(err.c_str());
    return;
  }

  sendOk();
}

void handleDelete() {
  String err;

  if (!deleteDevice(server.arg("type"), server.arg("slot").toInt(), err)) {
    sendErr(err.c_str());
    return;
  }

  sendOk();
}

void handleSchedule() {
  String err;

  if (!saveSchedule(server.arg("enabled").toInt() == 1,
                    server.arg("start"), server.arg("end"), err)) {
    sendErr(err.c_str());
    return;
  }

  sendOk();
}

void handleCommand() {
  String c = server.arg("c");
  c.toUpperCase();

  int command = CMD_NONE;

  if (c == "AUTO") command = CMD_AUTO;
  else if (c == "MANUAL") command = CMD_MANUAL;
  else if (c == "ON") command = CMD_ON;
  else if (c == "OFF") command = CMD_OFF;

  if (command == CMD_NONE) {
    sendErr("Perintah tidak dikenal.");
    return;
  }

  executeCommand(command);

  sendOk();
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

  preferences.putString("ssid", newSSID);
  preferences.putString("password", newPassword);

  portENTER_CRITICAL(&configMux);

  memset(configuredSSID, 0, sizeof(configuredSSID));
  strncpy(configuredSSID, newSSID.c_str(), 32);

  portEXIT_CRITICAL(&configMux);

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
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/sensor", HTTP_POST, handleSensorSave);
  server.on("/api/pump", HTTP_POST, handlePumpSave);
  server.on("/api/delete", HTTP_POST, handleDelete);
  server.on("/api/schedule", HTTP_POST, handleSchedule);
  server.on("/cmd", HTTP_POST, handleCommand);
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

// ===================== MQTT PUBLISH HELPER =====================
bool publishInt(const char* topic, int value) {
  char payload[12];
  snprintf(payload, sizeof(payload), "%d", value);
  return mqttClient.publish(topic, payload, false);
}

// Status semua slot pompa (slot kosong dihapus dari broker) + status gabungan.
bool publishPumpStates() {
  bool ok = true;
  char topic[48];

  for (int i = 0; i < MAX_PUMPS; i++) {
    snprintf(topic, sizeof(topic), "%s/%d", TOPIC_PUMP_BASE, i + 1);

    if (pumps[i].used) {
      ok &= mqttClient.publish(topic, pumpOn[i] ? "1" : "0", true);
    }
    else {
      ok &= mqttClient.publish(topic, "", true);
    }
  }

  ok &= mqttClient.publish(TOPIC_STATUS, anyPumpOn ? "1" : "0", true);

  return ok;
}

bool publishMode() {
  return mqttClient.publish(TOPIC_MODE, modeText().c_str(), true);
}

// Konfigurasi aktif (retained) agar website selalu menampilkan isi perangkat
// yang sebenarnya. Slot kosong dikosongkan dari broker.
bool publishDeviceInfo() {
  bool ok = true;
  char topic[48];
  char body[200];

  for (int i = 0; i < MAX_SENSORS; i++) {
    snprintf(topic, sizeof(topic), "%s/%d", TOPIC_INFO_SENSOR, i + 1);

    if (sensors[i].used) {
      snprintf(body, sizeof(body),
               "{\"name\":\"%s\",\"pin\":%u,\"dry\":%u,\"wet\":%u}",
               sensors[i].name, (unsigned)sensors[i].pin,
               (unsigned)sensors[i].dryAdc, (unsigned)sensors[i].wetAdc);
      ok &= mqttClient.publish(topic, body, true);
    }
    else {
      ok &= mqttClient.publish(topic, "", true);
    }
  }

  for (int i = 0; i < MAX_PUMPS; i++) {
    snprintf(topic, sizeof(topic), "%s/%d", TOPIC_INFO_PUMP, i + 1);

    if (pumps[i].used) {
      snprintf(body, sizeof(body),
               "{\"name\":\"%s\",\"pin\":%u,\"activeLow\":%d,\"start\":%u,"
               "\"stop\":%u,\"maxRun\":%u,\"interval\":%lu,\"mask\":%u}",
               pumps[i].name, (unsigned)pumps[i].pin, pumps[i].activeLow ? 1 : 0,
               (unsigned)pumps[i].startPct, (unsigned)pumps[i].stopPct,
               (unsigned)pumps[i].maxRunSec, (unsigned long)pumps[i].intervalSec,
               (unsigned)pumps[i].sensorMask);
      ok &= mqttClient.publish(topic, body, true);
    }
    else {
      ok &= mqttClient.publish(topic, "", true);
    }
  }

  snprintf(body, sizeof(body),
           "{\"enabled\":%d,\"start\":\"%s\",\"end\":\"%s\"}",
           globalCfg.scheduleEnabled ? 1 : 0,
           globalCfg.scheduleStart, globalCfg.scheduleEnd);
  ok &= mqttClient.publish(TOPIC_INFO_SCHEDULE, body, true);

  snprintf(body, sizeof(body), "%lu", (unsigned long)configRev);
  ok &= mqttClient.publish(TOPIC_INFO_REV, body, true);

  return ok;
}

// ===================== NETWORK TASK =====================
void networkTask(void* parameter) {

  Serial.println("[NETWORK] Task jaringan dimulai.");

  // setInsecure() mengenkripsi koneksi tetapi tidak memverifikasi sertifikat
  // broker. Gunakan CA certificate untuk penggunaan produksi.
  mqttSecureClient.setInsecure();
  mqttSecureClient.setTimeout(3000);

  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(512);
  mqttClient.setKeepAlive(30);
  mqttClient.setSocketTimeout(3);

  ThingSpeak.begin(thingSpeakClient);

  char targetSSID[33] = "";
  char targetPassword[65] = "";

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
  unsigned long lastAdcPublish = 0;
  unsigned long lastDebug = 0;

  uint32_t infoPublishedRev = 0;   // 0 = belum pernah dikirim -> kirim saat terhubung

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

      WiFi.disconnect(false, false);

      staConnecting = false;

      wifiStartPending = true;
      wifiStartAt = millis() + 1000;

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

      WiFi.begin(targetSSID, targetPassword);
    }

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

      WiFi.begin(targetSSID, targetPassword);
    }

    if (
      staConnecting &&
      now - wifiConnectStarted >= WIFI_CONNECT_TIMEOUT
    ) {

      Serial.println("[WIFI] Timeout koneksi STA.");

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

        // Telemetri setiap 1 detik: rata-rata (topic lama) + tiap sensor.
        if (now - lastTelemetry >= TELEMETRY_INTERVAL) {

          lastTelemetry = now;

          if (!publishInt(TOPIC_MOISTURE, (int)averageMoisture)) {
            Serial.println("[MQTT] Gagal mengirim telemetri.");
          }

          char topic[48];

          for (int i = 0; i < MAX_SENSORS; i++) {
            if (!sensors[i].used) continue;

            snprintf(topic, sizeof(topic), "%s/%d", TOPIC_SENSOR_BASE, i + 1);
            publishInt(topic, (int)sensorMoisture[i]);
          }
        }

        // ADC mentah tiap sensor (untuk kalibrasi di website), lebih jarang.
        if (now - lastAdcPublish >= ADC_PUBLISH_INTERVAL) {

          lastAdcPublish = now;

          char adcTopic[48];

          for (int i = 0; i < MAX_SENSORS; i++) {
            if (!sensors[i].used) continue;

            snprintf(adcTopic, sizeof(adcTopic), "%s/%d", TOPIC_ADC_BASE, i + 1);
            publishInt(adcTopic, sensorAdc[i]);
          }
        }

        // Konfigurasi aktif saat berubah (sensor/pompa/jadwal).
        uint32_t currentRev = configRev;

        if (infoPublishedRev != currentRev) {
          if (publishDeviceInfo()) {
            infoPublishedRev = currentRev;
            Serial.println("[MQTT] Konfigurasi perangkat terkirim.");
          }
        }

        // Hasil perintah konfigurasi dari website.
        char resultText[RESULT_TEXT_LEN];

        while (resultQueue != nullptr &&
               xQueueReceive(resultQueue, resultText, 0) == pdTRUE) {
          mqttClient.publish(TOPIC_INFO_RESULT, resultText, false);
        }

        // Status pompa saat berubah.
        if (pumpStatusPending) {

          pumpStatusPending = false;

          if (publishPumpStates()) {
            Serial.println("[MQTT] Status pompa terkirim.");
          }
          else {
            pumpStatusPending = true;
          }
        }

        // Status mode saat berubah.
        if (modePending) {

          modePending = false;

          if (!publishMode()) {
            modePending = true;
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

            bool subscribed = mqttClient.subscribe(TOPIC_CONTROL);
            bool configSubscribed = mqttClient.subscribe(TOPIC_CONFIG, 1);
            bool cmdSubscribed = mqttClient.subscribe(TOPIC_CMD_WILDCARD, 1);

            Serial.println(
              subscribed
                ? "[MQTT] Subscribe kontrol berhasil."
                : "[MQTT] Subscribe kontrol gagal."
            );

            Serial.println(
              configSubscribed
                ? "[MQTT] Subscribe konfigurasi berhasil."
                : "[MQTT] Subscribe konfigurasi gagal."
            );

            Serial.println(
              cmdSubscribed
                ? "[MQTT] Subscribe perintah perangkat berhasil."
                : "[MQTT] Subscribe perintah perangkat gagal."
            );

            // Sinkronisasi status awal.
            publishPumpStates();
            publishMode();
            infoPublishedRev = 0;   // kirim ulang konfigurasi aktif

            pumpStatusPending = false;
            modePending = false;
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

      ThingSpeak.setField(1, (int)averageMoisture);

      int pumpsRunning = 0;

      for (int i = 0; i < MAX_SENSORS; i++) {
        if (sensors[i].used) {
          ThingSpeak.setField(2 + i, (int)sensorMoisture[i]);
        }
      }

      for (int i = 0; i < MAX_PUMPS; i++) {
        if (pumps[i].used && pumpOn[i]) pumpsRunning++;
      }

      ThingSpeak.setField(8, pumpsRunning);

      int response = ThingSpeak.writeFields(channelID, writeAPIKey);

      if (response == 200) {
        Serial.println("[ThingSpeak] Upload berhasil.");
      }
      else {
        Serial.printf("[ThingSpeak] Upload gagal: %d\n", response);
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
  Serial.println(" MULTI POMPA & MULTI SENSOR");
  Serial.println("================================");

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  wifiConfigQueue = xQueueCreate(1, sizeof(WiFiConfigMessage));
  commandQueue = xQueueCreate(1, sizeof(int));
  legacyConfigQueue = xQueueCreate(1, sizeof(LegacyConfig));
  deviceCmdQueue = xQueueCreate(8, sizeof(DeviceCommand));
  resultQueue = xQueueCreate(8, RESULT_TEXT_LEN);

  if (
    wifiConfigQueue == nullptr ||
    commandQueue == nullptr ||
    legacyConfigQueue == nullptr ||
    deviceCmdQueue == nullptr ||
    resultQueue == nullptr
  ) {

    Serial.println("[ERROR] Gagal membuat Queue!");
    while (true) {
      delay(1000);
    }
  }

  // Wi-Fi dulu (membuka namespace lama), lalu sensor/pompa/jadwal.
  loadWiFiCredentials();
  loadIrrigationConfig();

  // Semua relay dipastikan OFF saat boot.
  initHardware();
  sampleSensors();

  // Sinkronisasi waktu WIB untuk fitur jadwal.
  configTime(GMT_OFFSET_SECONDS, DAYLIGHT_OFFSET_SECONDS,
             "pool.ntp.org", "time.google.com");

  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(false);

  WiFi.onEvent(WiFiEvent);

  startAccessPointOnce();
  startWebServer();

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

  // Terapkan perintah MQTT dan konfigurasi dashboard di loop utama.
  processPendingCommand();
  processPendingLegacyConfig();
  processPendingDeviceCommand();

  unsigned long now = millis();

  if (now - lastSensorRead >= SENSOR_INTERVAL) {

    lastSensorRead = now;

    readSensors();
  }

  delay(2);
}
