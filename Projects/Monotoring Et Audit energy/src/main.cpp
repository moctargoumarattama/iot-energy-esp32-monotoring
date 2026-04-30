#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <DHT.h>

// WIFI
const char* WIFI_SSID = "iPhone de Moctar";
const char* WIFI_PASSWORD = "forlife19x";
// Ton Flask visible dans ton terminal VS Code
const char* SERVER_BASE = "http://172.20.10.8:5000";
const char* API_TOKEN = "esp32_maison_2024";
const char* DEVICE_ID = "esp32-1";

// Attention securite:
// Les premiers tests doivent rester en basse tension uniquement.
// Ne pas connecter de charge 220V tant que le firmware, les relais et les commandes
// n'ont pas ete valides sans charge secteur.
constexpr uint8_t DHT_PIN = 14;
constexpr uint8_t PIR_PIN = 27;
constexpr uint8_t PZEM_RX2_PIN = 16;
constexpr uint8_t PZEM_TX2_PIN = 17;
constexpr uint8_t RELAY_LAMP_PIN = 26;
constexpr uint8_t RELAY_FAN_PIN = 25;
constexpr uint8_t LED_LAMP_PIN = 23;
constexpr uint8_t LED_FAN_PIN = 19;
constexpr uint8_t LED_ALERT_PIN = 18;
constexpr uint8_t BUZZER_PIN = 5;
constexpr uint8_t RESET_BUTTON_PIN = 33;
constexpr uint8_t LCD_SDA_PIN = 21;
constexpr uint8_t LCD_SCL_PIN = 22;

constexpr bool RELAY_ACTIVE_HIGH = true;
constexpr bool BUZZER_ACTIVE_HIGH = true;
constexpr unsigned long WIFI_RECONNECT_INTERVAL_MS = 10000UL;
constexpr unsigned long DEFAULT_SEND_PERIOD_MS = 5000UL;
constexpr unsigned long MIN_SEND_PERIOD_MS = 2000UL;
constexpr unsigned long MAX_SEND_PERIOD_MS = 60000UL;
constexpr unsigned long RESET_HOLD_MS = 3000UL;
constexpr unsigned long HTTP_TIMEOUT_MS = 4000UL;

constexpr float FALLBACK_POWER_W = 250.0f;
constexpr float FALLBACK_CURRENT_A = 1.1f;
constexpr float FALLBACK_ENERGY_TOTAL_KWH = 0.0f;
constexpr float FALLBACK_COST_MAD = 0.0f;

const bool WINDOW_OPEN = false; // Pas de capteur fenetre pour l'instant : valeur forcee a false

DHT dht(DHT_PIN, DHT22);

struct TelemetrySnapshot {
  bool presence;
  bool windowOpen;
  bool tempOk;
  float tempC;
  float currentA;
  float powerW;
  float energyTotalKwh;
  float costMad;
  bool lampOn;
  bool fanOn;
  bool anomalyDhtFail;
  int alerts;
  bool remoteEnabled;
};

bool lampState = false;
bool fanState = false;
bool fanAutoMode = false;
bool remoteEnabled = true;
bool restartRequested = false;
String restartReason;

unsigned long sendPeriodMs = DEFAULT_SEND_PERIOD_MS;
unsigned long lastCycleMs = 0;
unsigned long lastWiFiReconnectAttemptMs = 0;
unsigned long resetButtonPressedAtMs = 0;
bool resetButtonHandled = false;

const char* boolToJson(bool value) {
  return value ? "true" : "false";
}

void logInfo(const char* scope, const String& message) {
  Serial.print("[");
  Serial.print(scope);
  Serial.print("] ");
  Serial.println(message);
}

void writeControlledOutput(uint8_t pin, bool enabled, bool activeHigh) {
  digitalWrite(pin, (enabled == activeHigh) ? HIGH : LOW);
}

void setLampState(bool enabled) {
  lampState = enabled;
  writeControlledOutput(RELAY_LAMP_PIN, enabled, RELAY_ACTIVE_HIGH);
  digitalWrite(LED_LAMP_PIN, enabled ? HIGH : LOW);
}

void setFanState(bool enabled) {
  fanState = enabled;
  writeControlledOutput(RELAY_FAN_PIN, enabled, RELAY_ACTIVE_HIGH);
  digitalWrite(LED_FAN_PIN, enabled ? HIGH : LOW);
}

void setAlertOutputs(bool enabled) {
  digitalWrite(LED_ALERT_PIN, enabled ? HIGH : LOW);
  writeControlledOutput(BUZZER_PIN, enabled, BUZZER_ACTIVE_HIGH);
}

void requestRestart(const String& reason) {
  restartRequested = true;
  restartReason = reason;
}

void performPendingRestart() {
  if (!restartRequested) {
    return;
  }

  logInfo("SYS", "Redemarrage demande: " + restartReason);
  delay(250);
  ESP.restart();
}

void configurePins() {
  pinMode(PIR_PIN, INPUT);
  pinMode(RELAY_LAMP_PIN, OUTPUT);
  pinMode(RELAY_FAN_PIN, OUTPUT);
  pinMode(LED_LAMP_PIN, OUTPUT);
  pinMode(LED_FAN_PIN, OUTPUT);
  pinMode(LED_ALERT_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RESET_BUTTON_PIN, INPUT_PULLUP);

  setLampState(false);
  setFanState(false);
  setAlertOutputs(false);

  logInfo("GPIO", "Sorties initialisees. PZEM reserve sur UART2 GPIO16/GPIO17.");
  logInfo("GPIO", "LCD I2C reserve sur GPIO21/GPIO22.");
}

void connectWiFiBlocking() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);

  logInfo("WIFI", "Connexion au reseau WiFi...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  logInfo("WIFI", "WiFi connecte.");
  Serial.print("[WIFI] IP ESP32: ");
  Serial.println(WiFi.localIP());
}

void ensureWiFiConnection() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  const unsigned long now = millis();
  if (now - lastWiFiReconnectAttemptMs < WIFI_RECONNECT_INTERVAL_MS) {
    return;
  }

  lastWiFiReconnectAttemptMs = now;
  logInfo("WIFI", "Connexion perdue, tentative de reconnexion...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

TelemetrySnapshot readTelemetry() {
  TelemetrySnapshot snapshot{};

  const float temp = dht.readTemperature();
  snapshot.presence = digitalRead(PIR_PIN) == HIGH;
  snapshot.windowOpen = WINDOW_OPEN;
  snapshot.tempOk = !isnan(temp);
  snapshot.tempC = snapshot.tempOk ? temp : 0.0f;
  snapshot.currentA = FALLBACK_CURRENT_A;
  snapshot.powerW = FALLBACK_POWER_W;
  snapshot.energyTotalKwh = FALLBACK_ENERGY_TOTAL_KWH;
  snapshot.costMad = FALLBACK_COST_MAD;
  snapshot.lampOn = lampState;
  snapshot.fanOn = fanState;
  snapshot.anomalyDhtFail = !snapshot.tempOk;
  snapshot.alerts = snapshot.anomalyDhtFail ? 1 : 0;
  snapshot.remoteEnabled = remoteEnabled;

  setAlertOutputs(snapshot.anomalyDhtFail);

  if (snapshot.tempOk) {
    logInfo("DHT", "Temperature lue: " + String(snapshot.tempC, 1) + " C");
  } else {
    logInfo("DHT", "Lecture invalide. temp_ok=false et anomaly_dht_fail=true.");
  }

  return snapshot;
}

String buildTelemetryPayload(const TelemetrySnapshot& snapshot) {
  String payload;
  payload.reserve(320);

  payload += "{";
  payload += "\"device_id\":\"" + String(DEVICE_ID) + "\",";
  payload += "\"presence\":" + String(boolToJson(snapshot.presence)) + ",";
  payload += "\"window_open\":" + String(boolToJson(snapshot.windowOpen)) + ",";
  payload += "\"temp_ok\":" + String(boolToJson(snapshot.tempOk)) + ",";
  payload += "\"temp_c\":" + String(snapshot.tempC, 1) + ",";
  payload += "\"current_a\":" + String(snapshot.currentA, 1) + ",";
  payload += "\"power_w\":" + String(snapshot.powerW, 1) + ",";
  payload += "\"energy_total_kwh\":" + String(snapshot.energyTotalKwh, 1) + ",";
  payload += "\"cost_mad\":" + String(snapshot.costMad, 1) + ",";
  payload += "\"lamp_on\":" + String(boolToJson(snapshot.lampOn)) + ",";
  payload += "\"fan_on\":" + String(boolToJson(snapshot.fanOn)) + ",";
  payload += "\"anomaly_dht_fail\":" + String(boolToJson(snapshot.anomalyDhtFail)) + ",";
  payload += "\"alerts\":" + String(snapshot.alerts) + ",";
  payload += "\"remote_enabled\":" + String(boolToJson(snapshot.remoteEnabled));
  payload += "}";

  return payload;
}

String extractJsonString(const String& response, const char* key) {
  const String pattern = "\"" + String(key) + "\":\"";
  const int start = response.indexOf(pattern);
  if (start < 0) {
    return "";
  }

  const int valueStart = start + pattern.length();
  const int valueEnd = response.indexOf('"', valueStart);
  if (valueEnd < 0) {
    return "";
  }

  return response.substring(valueStart, valueEnd);
}

int extractJsonInt(const String& response, const char* key, int defaultValue) {
  const String pattern = "\"" + String(key) + "\":";
  const int start = response.indexOf(pattern);
  if (start < 0) {
    return defaultValue;
  }

  int pos = start + pattern.length();
  while (pos < response.length() &&
         (response[pos] == ' ' || response[pos] == '\t' || response[pos] == '\r' ||
          response[pos] == '\n')) {
    pos++;
  }

  long value = 0;
  bool hasDigit = false;
  while (pos < response.length() && isDigit(response[pos])) {
    hasDigit = true;
    value = (value * 10L) + (response[pos] - '0');
    pos++;
  }

  return hasDigit ? static_cast<int>(value) : defaultValue;
}

unsigned long sanitizeSendPeriod(int requestedPeriodMs) {
  if (requestedPeriodMs <= 0) {
    return sendPeriodMs;
  }

  unsigned long sanitized = static_cast<unsigned long>(requestedPeriodMs);
  if (sanitized < MIN_SEND_PERIOD_MS) {
    sanitized = MIN_SEND_PERIOD_MS;
  }
  if (sanitized > MAX_SEND_PERIOD_MS) {
    sanitized = MAX_SEND_PERIOD_MS;
  }
  return sanitized;
}

void handleCommand(const String& command, int requestedPeriodMs) {
  if (command.length() == 0) {
    return;
  }

  logInfo("CMD", "Commande recue: " + command);

  if (command == "lamp_on") {
    setLampState(true);
    logInfo("ACT", "Lampe activee.");
    return;
  }

  if (command == "lamp_off") {
    setLampState(false);
    logInfo("ACT", "Lampe desactivee.");
    return;
  }

  if (command == "fan_on") {
    fanAutoMode = false;
    setFanState(true);
    logInfo("ACT", "Ventilateur active.");
    return;
  }

  if (command == "fan_off") {
    fanAutoMode = false;
    setFanState(false);
    logInfo("ACT", "Ventilateur desactive.");
    return;
  }

  if (command == "fan_auto") {
    fanAutoMode = true;
    logInfo("ACT", "Mode fan_auto recu. Etat ventilateur conserve, Flask reste le cerveau.");
    return;
  }

  if (command == "set_period") {
    if (requestedPeriodMs <= 0) {
      logInfo("CFG", "set_period ignore: payload.period_ms manquant ou invalide.");
      return;
    }

    sendPeriodMs = sanitizeSendPeriod(requestedPeriodMs);
    logInfo("CFG", "Nouvelle periode d'envoi: " + String(sendPeriodMs) + " ms.");
    return;
  }

  if (command == "reboot") {
    requestRestart("commande reboot recue depuis Flask");
    return;
  }

  logInfo("CMD", "Commande non prise en charge dans ce firmware: " + command);
}

void sendTelemetry() {
  if (WiFi.status() != WL_CONNECTED) {
    logInfo("INGEST", "WiFi deconnecte, envoi saute.");
    return;
  }

  const TelemetrySnapshot snapshot = readTelemetry();
  const String payload = buildTelemetryPayload(snapshot);

  logInfo(
      "DATA",
      "presence=" + String(snapshot.presence ? "true" : "false") +
          ", temp_ok=" + String(snapshot.tempOk ? "true" : "false") +
          ", temp_c=" + String(snapshot.tempC, 1) +
          ", lamp_on=" + String(snapshot.lampOn ? "true" : "false") +
          ", fan_on=" + String(snapshot.fanOn ? "true" : "false") +
          ", fan_auto=" + String(fanAutoMode ? "true" : "false"));
  logInfo("INGEST", "Payload JSON: " + payload);

  HTTPClient http;
  const String url = String(SERVER_BASE) + "/api/ingest";
  http.begin(url);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-API-TOKEN", API_TOKEN);

  const int code = http.POST(payload);
  logInfo("INGEST", "POST /api/ingest -> " + String(code));

  if (code > 0) {
    logInfo("INGEST", "Reponse backend: " + http.getString());
  } else {
    logInfo("INGEST", "Erreur HTTP: " + http.errorToString(code));
  }

  http.end();
}

void pullCommand() {
  if (WiFi.status() != WL_CONNECTED) {
    logInfo("CMD", "WiFi deconnecte, pull commande saute.");
    return;
  }

  HTTPClient http;
  const String url = String(SERVER_BASE) + "/api/pull_cmd?device_id=" + DEVICE_ID;
  http.begin(url);
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.addHeader("X-API-TOKEN", API_TOKEN);

  const int code = http.GET();
  logInfo("CMD", "GET /api/pull_cmd -> " + String(code));

  if (code == HTTP_CODE_OK) {
    const String response = http.getString();
    const String command = extractJsonString(response, "command");

    if (command.length() == 0) {
      logInfo("CMD", "Aucune commande en attente.");
      http.end();
      return;
    }

    logInfo("CMD", "Reponse brute: " + response);
    const int requestedPeriodMs = extractJsonInt(response, "period_ms", -1);
    handleCommand(command, requestedPeriodMs);
  } else if (code > 0) {
    logInfo("CMD", "Reponse inattendue: " + http.getString());
  } else {
    logInfo("CMD", "Erreur HTTP: " + http.errorToString(code));
  }

  http.end();
}

void handleResetButton() {
  if (digitalRead(RESET_BUTTON_PIN) == LOW) {
    if (resetButtonPressedAtMs == 0) {
      resetButtonPressedAtMs = millis();
      resetButtonHandled = false;
    } else if (!resetButtonHandled && millis() - resetButtonPressedAtMs >= RESET_HOLD_MS) {
      resetButtonHandled = true;
      requestRestart("bouton reset local maintenu 3 secondes");
    }
    return;
  }

  resetButtonPressedAtMs = 0;
  resetButtonHandled = false;
}

void setup() {
  Serial.begin(115200);
  delay(300);

  logInfo("BOOT", "Demarrage du firmware ESP32 Smart Energy.");
  logInfo("SAFE", "Tests basse tension uniquement. Aucun 220V pendant cette phase.");

  configurePins();
  dht.begin();
  delay(2000);

  connectWiFiBlocking();
  logInfo("CFG", "Periode initiale d'envoi: " + String(sendPeriodMs) + " ms.");
  logInfo("CFG", "Fallback PZEM actif: power_w=250.0, current_a=1.1, energy_total_kwh=0.0.");

  lastCycleMs = millis() - sendPeriodMs;
}

void loop() {
  ensureWiFiConnection();
  handleResetButton();
  performPendingRestart();

  const unsigned long now = millis();
  if (now - lastCycleMs < sendPeriodMs) {
    delay(20);
    return;
  }

  lastCycleMs = now;
  sendTelemetry();
  pullCommand();
  performPendingRestart();
}
