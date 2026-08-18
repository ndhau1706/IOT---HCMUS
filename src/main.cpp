#include <Arduino.h>
#include <DHT.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <WiFi.h>

#ifndef RUNNING_ON_WOKWI
#define RUNNING_ON_WOKWI 0
#endif

#if !RUNNING_ON_WOKWI
#include <WiFiManager.h>
#endif

// ============================================================
// CORE - CONFIGURATION
// ============================================================
const char *FIRMWARE_VERSION = "2.0.0";
const char *WOKWI_SSID = "Wokwi-GUEST";
const char *WOKWI_PASSWORD = "";
const char *WIFI_CONFIG_AP_NAME = "ESP32_VuonThongMinh_Nhom17";

const char *MQTT_SERVER = "broker.hivemq.com";
const uint16_t MQTT_PORT = 1883;

const char *TOPIC_SOIL_PERCENT = "doan_vuon/doam_dat";
const char *TOPIC_TEMPERATURE = "doan_vuon/nhietdo_khongkhi";
const char *TOPIC_AIR_HUMIDITY = "doan_vuon/doam_khongkhi";
const char *TOPIC_LIGHT_RAW = "doan_vuon/anhsang";
const char *TOPIC_LIGHT_STATUS = "doan_vuon/anhsang/trangthai";
const char *TOPIC_PUMP_SET = "doan_vuon/pump/set";
const char *TOPIC_PUMP_STATE = "doan_vuon/pump/state";
const char *TOPIC_PUMP_EVENT = "doan_vuon/pump/event";
const char *TOPIC_PUMP_COUNT = "doan_vuon/pump/count";
const char *TOPIC_BUZZER_SET = "doan_vuon/buzzer/set";
const char *TOPIC_BUZZER_LEGACY = "doan_vuon/coi";
const char *TOPIC_BUZZER_STATE = "doan_vuon/buzzer/state";
const char *TOPIC_WIFI_STATUS = "doan_vuon/status/wifi";
const char *TOPIC_SYSTEM_STATUS = "doan_vuon/status/system";
const char *TOPIC_TELEMETRY = "doan_vuon/telemetry";

const unsigned long SENSOR_PUBLISH_INTERVAL_MS = 5000;
const unsigned long MQTT_RECONNECT_INTERVAL_MS = 3000;
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 5000;

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);
Preferences preferences;

unsigned long lastSensorPublishAt = 0;
unsigned long lastMqttReconnectAt = 0;

bool publishMessage(const char *topic, const String &payload, bool retained) {
  if (!mqttClient.connected()) {
    return false;
  }

  bool published = mqttClient.publish(topic, payload.c_str(), retained);
  if (!published) {
    Serial.printf("[MQTT] Publish failed: %s\n", topic);
  }
  return published;
}

bool publishRetained(const char *topic, const String &payload) {
  return publishMessage(topic, payload, true);
}

bool publishNonRetained(const char *topic, const String &payload) {
  return publishMessage(topic, payload, false);
}

String normalizePayload(const byte *payload, unsigned int length) {
  String message;
  message.reserve(length);
  for (unsigned int index = 0; index < length; ++index) {
    message += static_cast<char>(payload[index]);
  }
  message.trim();
  message.toUpperCase();
  return message;
}

bool isOnCommand(const String &message) {
  return message == "ON" || message == "1" || message == "BAT" ||
         message == "START" || message == "TRUE" || message == "KEU";
}

bool isOffCommand(const String &message) {
  return message == "OFF" || message == "0" || message == "TAT" ||
         message == "STOP" || message == "FALSE";
}

int readAnalogAverage(uint8_t pin, uint8_t sampleCount = 10) {
  uint32_t total = 0;
  for (uint8_t index = 0; index < sampleCount; ++index) {
    total += analogRead(pin);
    delay(2);
  }
  return static_cast<int>(total / sampleCount);
}

// ============================================================
// ID 1 - SOIL MOISTURE (LOAN)
// analogRead() -> map() -> constrain() -> MQTT publish
// ============================================================
const uint8_t SOIL_PIN = 34;
const int SOIL_WET_RAW = 1300;
const int SOIL_DRY_RAW = 3200;

int latestSoilRaw = 0;
int latestSoilPercent = 0;
bool latestSoilValid = false;

void readAndPublishSoilMoisture() {
  // 1. Đọc trực tiếp giá trị ADC từ cảm biến độ ẩm đất
  latestSoilRaw = analogRead(SOIL_PIN);

  // 2. Chuyển giá trị ADC đã hiệu chuẩn sang phần trăm độ ẩm
  latestSoilPercent =
      map(latestSoilRaw, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100);

  // 3. Giới hạn kết quả trong khoảng 0 - 100%
  latestSoilPercent = constrain(latestSoilPercent, 0, 100);

  // Giữ biến valid vì phần telemetry chung của nhóm đang sử dụng
  latestSoilValid = latestSoilRaw > 0 && latestSoilRaw < 4095;

  // 4. Chỉ gửi phần trăm độ ẩm lên topic riêng của ID1 để Node-RED hiển thị
  publishRetained(TOPIC_SOIL_PERCENT, String(latestSoilPercent));

  // latestSoilRaw vẫn được giữ để hiệu chuẩn/debug và dùng trong telemetry chung.

  Serial.print("[ID 1 - Loan] Soil raw=");
  Serial.print(latestSoilRaw);
  Serial.print(" percent=");
  Serial.print(latestSoilPercent);
  Serial.println("%");
}

// ============================================================
// ID 2 - WATER PUMP
// ============================================================
const uint8_t RELAY_PIN = 32;
const uint8_t RELAY_ACTIVE_LEVEL = HIGH;
const uint8_t RELAY_INACTIVE_LEVEL = LOW;
const unsigned long PUMP_MAX_RUNTIME_MS = 30000;

bool pumpIsOn = false;
bool pumpCountStorageReady = false;
uint32_t pumpActivationCount = 0;
unsigned long pumpStartedAt = 0;

void writeRelay(bool turnOn) {
  digitalWrite(RELAY_PIN, turnOn ? RELAY_ACTIVE_LEVEL : RELAY_INACTIVE_LEVEL);
}

void publishPumpState() {
  publishRetained(TOPIC_PUMP_STATE, pumpIsOn ? "ON" : "OFF");
  publishRetained(TOPIC_PUMP_COUNT, String(pumpActivationCount));
}

void savePumpCount() {
  if (pumpCountStorageReady &&
      preferences.putUInt("pump_count", pumpActivationCount) == 0) {
    Serial.println("[ID 2] Failed to save pump count");
  }
}

void setPump(bool turnOn, const char *reason) {
  if (pumpIsOn == turnOn) {
    publishPumpState();
    return;
  }

  pumpIsOn = turnOn;
  writeRelay(pumpIsOn);

  if (pumpIsOn) {
    pumpStartedAt = millis();
    ++pumpActivationCount;
    savePumpCount();
    publishNonRetained(TOPIC_PUMP_EVENT, "ON");
  }

  publishPumpState();
  Serial.printf("[ID 2] Pump=%s reason=%s\n", pumpIsOn ? "ON" : "OFF",
                reason);
}

void handlePumpCommand(const String &message) {
  if (isOnCommand(message)) {
    setPump(true, "MQTT command");
  } else if (isOffCommand(message)) {
    setPump(false, "MQTT command");
  } else if (!message.isEmpty()) {
    Serial.println("[ID 2] Invalid pump command");
  }
}

void maintainPumpSafety() {
  if (pumpIsOn && millis() - pumpStartedAt >= PUMP_MAX_RUNTIME_MS) {
    setPump(false, "safety timeout");
  }
}

// ============================================================
// ID 3 - DHT11
// ============================================================
const uint8_t DHT_PIN = 15;
#define DHT_TYPE DHT11

DHT dht(DHT_PIN, DHT_TYPE);
float latestTemperature = NAN;
float latestAirHumidity = NAN;
bool latestDhtValid = false;

void readAndPublishDht11() {
  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  latestDhtValid = !isnan(temperature) && !isnan(humidity);
  if (!latestDhtValid) {
    latestTemperature = NAN;
    latestAirHumidity = NAN;
    Serial.println("[ID 3] DHT11 read failed");
    return;
  }

  latestTemperature = temperature;
  latestAirHumidity = humidity;
  publishRetained(TOPIC_TEMPERATURE, String(latestTemperature, 1));
  publishRetained(TOPIC_AIR_HUMIDITY, String(latestAirHumidity, 1));

  Serial.printf("[ID 3] Temperature=%.1f humidity=%.1f\n", latestTemperature,
                latestAirHumidity);
}

// ============================================================
// ID 4 - PHYSICAL BUTTON AND LED
// ============================================================
const uint8_t BUTTON_PIN = 14;
const uint8_t LED_PIN = 23;
const uint8_t BUTTON_ACTIVE_LEVEL = HIGH;
const unsigned long BUTTON_DEBOUNCE_MS = 40;

int lastButtonReading = LOW;
int stableButtonState = LOW;
unsigned long lastButtonChangeAt = 0;

void handlePhysicalButtonAndLed() {
  int reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonReading) {
    lastButtonChangeAt = millis();
  }

  if (millis() - lastButtonChangeAt >= BUTTON_DEBOUNCE_MS &&
      reading != stableButtonState) {
    stableButtonState = reading;
    bool pressed = stableButtonState == BUTTON_ACTIVE_LEVEL;
    digitalWrite(LED_PIN, pressed ? HIGH : LOW);
    Serial.printf("[ID 4] Button=%s LED=%s\n", pressed ? "PRESSED" : "RELEASED",
                  pressed ? "ON" : "OFF");
  }

  lastButtonReading = reading;
}

// ============================================================
// ID 5 - WIFI MANAGER AND CONNECTION STATUS
// ============================================================
const unsigned long WIFI_PORTAL_START_DELAY_MS = 30000;
const unsigned long WIFI_PORTAL_RUNTIME_MS = 180000;

unsigned long lastWifiReconnectAt = 0;
unsigned long wifiDisconnectedAt = 0;

#if !RUNNING_ON_WOKWI
WiFiManager wifiManager;
bool wifiPortalActive = false;
unsigned long wifiPortalStartedAt = 0;
#endif

void connectWifiAtStartup() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

#if RUNNING_ON_WOKWI
  WiFi.begin(WOKWI_SSID, WOKWI_PASSWORD);
  unsigned long startedAt = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startedAt < 30000) {
    delay(250);
  }
  if (WiFi.status() != WL_CONNECTED) {
    ESP.restart();
  }
#else
  wifiManager.setConnectTimeout(20);
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setConfigPortalBlocking(true);
  if (!wifiManager.autoConnect(WIFI_CONFIG_AP_NAME)) {
    delay(1000);
    ESP.restart();
  }
#endif

  Serial.printf("[ID 5] WiFi connected IP=%s RSSI=%d\n",
                WiFi.localIP().toString().c_str(), WiFi.RSSI());
}

#if !RUNNING_ON_WOKWI
void startRuntimeWifiPortal() {
  wifiManager.setConfigPortalBlocking(false);
  wifiManager.startConfigPortal(WIFI_CONFIG_AP_NAME);
  wifiPortalActive = wifiManager.getConfigPortalActive();
  wifiPortalStartedAt = millis();
  Serial.println("[ID 5] WiFi configuration portal started");
}

void stopRuntimeWifiPortal() {
  if (wifiManager.getConfigPortalActive()) {
    wifiManager.stopConfigPortal();
  }
  wifiManager.setConfigPortalBlocking(true);
  wifiPortalActive = false;
}
#endif

void maintainWifiConnection() {
  if (WiFi.status() == WL_CONNECTED) {
    wifiDisconnectedAt = 0;
#if !RUNNING_ON_WOKWI
    if (wifiPortalActive) {
      stopRuntimeWifiPortal();
      Serial.println("[ID 5] WiFi reconfigured successfully");
    }
#endif
    return;
  }

  if (pumpIsOn) {
    setPump(false, "WiFi disconnected");
  }

  unsigned long now = millis();
  if (wifiDisconnectedAt == 0) {
    wifiDisconnectedAt = now;
    Serial.println("[ID 5] WiFi disconnected");
  }

#if !RUNNING_ON_WOKWI
  if (wifiPortalActive) {
    wifiManager.process();
    if (now - wifiPortalStartedAt >= WIFI_PORTAL_RUNTIME_MS) {
      stopRuntimeWifiPortal();
      wifiDisconnectedAt = now;
      Serial.println("[ID 5] WiFi configuration portal stopped");
    }
    return;
  }
#endif

  if (now - lastWifiReconnectAt >= WIFI_RECONNECT_INTERVAL_MS) {
    lastWifiReconnectAt = now;
    WiFi.reconnect();
  }

#if !RUNNING_ON_WOKWI
  if (now - wifiDisconnectedAt >= WIFI_PORTAL_START_DELAY_MS) {
    startRuntimeWifiPortal();
  }
#endif
}

// ============================================================
// ID 8 - WEB-CONTROLLED BUZZER
// ============================================================
const uint8_t BUZZER_PIN = 18;
const uint8_t BUZZER_ACTIVE_LEVEL = HIGH;
const uint8_t BUZZER_INACTIVE_LEVEL = LOW;
const unsigned long BUZZER_DURATION_MS = 5000;
const uint16_t WOKWI_BUZZER_FREQUENCY = 2000;

bool buzzerIsOn = false;
unsigned long buzzerStartedAt = 0;

void buzzerHardwareOn() {
#if RUNNING_ON_WOKWI
  tone(BUZZER_PIN, WOKWI_BUZZER_FREQUENCY);
#else
  digitalWrite(BUZZER_PIN, BUZZER_ACTIVE_LEVEL);
#endif
}

void buzzerHardwareOff() {
#if RUNNING_ON_WOKWI
  noTone(BUZZER_PIN);
#endif
  digitalWrite(BUZZER_PIN, BUZZER_INACTIVE_LEVEL);
}

void publishBuzzerState() {
  publishRetained(TOPIC_BUZZER_STATE, buzzerIsOn ? "ON" : "OFF");
}

void startBuzzer() {
  buzzerHardwareOn();
  buzzerIsOn = true;
  buzzerStartedAt = millis();
  publishBuzzerState();
  Serial.println("[ID 8] Buzzer=ON");
}

void stopBuzzer(const char *reason) {
  buzzerHardwareOff();
  bool wasOn = buzzerIsOn;
  buzzerIsOn = false;
  publishBuzzerState();
  if (wasOn) {
    Serial.printf("[ID 8] Buzzer=OFF reason=%s\n", reason);
  }
}

void handleBuzzerCommand(const String &message) {
  if (isOnCommand(message)) {
    startBuzzer();
  } else if (isOffCommand(message)) {
    stopBuzzer("MQTT command");
  } else if (!message.isEmpty()) {
    Serial.println("[ID 8] Invalid buzzer command");
  }
}

void maintainBuzzerTimer() {
  if (buzzerIsOn && millis() - buzzerStartedAt >= BUZZER_DURATION_MS) {
    stopBuzzer("timer completed");
  }
}

// ============================================================
// ID 11 - LIGHT SENSOR
// ============================================================
const uint8_t LDR_PIN = 35;
const int LIGHT_SUNNY_THRESHOLD = 2200;
const bool LIGHT_HIGH_VALUE_IS_SUNNY = true;

int latestLightRaw = 0;
bool latestLightValid = false;

bool isSunnyFromRaw(int rawValue) {
  return LIGHT_HIGH_VALUE_IS_SUNNY ? rawValue >= LIGHT_SUNNY_THRESHOLD
                                   : rawValue <= LIGHT_SUNNY_THRESHOLD;
}

void readAndPublishLight() {
  latestLightRaw = readAnalogAverage(LDR_PIN);
  latestLightValid = latestLightRaw > 0 && latestLightRaw < 4095;
  bool sunny = isSunnyFromRaw(latestLightRaw);

  publishRetained(TOPIC_LIGHT_RAW, String(latestLightRaw));
  publishRetained(TOPIC_LIGHT_STATUS,
                  sunny ? "☀️ Trời đang nắng" : "☁️ Trời mát");

  Serial.printf("[ID 11] Light raw=%d status=%s valid=%s\n", latestLightRaw,
                sunny ? "SUNNY" : "COOL",
                latestLightValid ? "true" : "false");
}

// ============================================================
// CORE - TELEMETRY AND MQTT
// ============================================================
uint32_t sampleSequence = 0;
unsigned long lastSensorSampleAt = 0;

void appendNullableFloat(String &payload, const char *name, float value,
                         bool valid) {
  payload += ",\"" + String(name) + "\":";
  payload += valid ? String(value, 1) : "null";
}

void publishTelemetrySnapshot() {
  if (!mqttClient.connected() || sampleSequence == 0) {
    return;
  }

  String payload;
  payload.reserve(480);
  payload = "{\"firmware\":\"" + String(FIRMWARE_VERSION) + "\"";
  payload += ",\"sequence\":" + String(sampleSequence);
  payload += ",\"sample_age_ms\":" + String(millis() - lastSensorSampleAt);
  payload += ",\"soil_percent\":" + String(latestSoilPercent);
  payload += ",\"soil_raw\":" + String(latestSoilRaw);
  payload += ",\"soil_valid\":" + String(latestSoilValid ? "true" : "false");
  appendNullableFloat(payload, "temperature", latestTemperature, latestDhtValid);
  appendNullableFloat(payload, "air_humidity", latestAirHumidity, latestDhtValid);
  payload += ",\"dht_valid\":" + String(latestDhtValid ? "true" : "false");
  payload += ",\"light_raw\":" + String(latestLightRaw);
  payload += ",\"light_valid\":" + String(latestLightValid ? "true" : "false");
  payload += ",\"pump\":\"" + String(pumpIsOn ? "ON" : "OFF") + "\"";
  payload += ",\"pump_count\":" + String(pumpActivationCount);
  payload += ",\"buzzer\":\"" + String(buzzerIsOn ? "ON" : "OFF") + "\"";
  payload += ",\"wifi_rssi\":" + String(WiFi.RSSI());
  payload += ",\"uptime_ms\":" + String(millis());
  payload += "}";

  publishRetained(TOPIC_TELEMETRY, payload);
}

void publishSystemStatus() {
  if (!mqttClient.connected()) {
    return;
  }

  String payload;
  payload.reserve(180);
  payload = "{\"firmware\":\"" + String(FIRMWARE_VERSION) + "\"";
  payload += ",\"wifi\":\"CONNECTED\"";
  payload += ",\"ip\":\"" + WiFi.localIP().toString() + "\"";
  payload += ",\"rssi\":" + String(WiFi.RSSI());
  payload += ",\"mqtt\":\"CONNECTED\"}";

  publishRetained(TOPIC_WIFI_STATUS, "DA_KET_NOI_WIFI");
  publishRetained(TOPIC_SYSTEM_STATUS, payload);
}

void mqttCallback(char *topic, byte *payload, unsigned int length) {
  String topicName(topic);
  String message = normalizePayload(payload, length);
  Serial.printf("[MQTT] Received topic=%s payload=%s\n", topic,
                message.c_str());

  if (topicName == TOPIC_PUMP_SET) {
    handlePumpCommand(message);
  } else if (topicName == TOPIC_BUZZER_SET ||
             topicName == TOPIC_BUZZER_LEGACY) {
    handleBuzzerCommand(message);
  }
}

bool subscribeControlTopics() {
  bool pumpSubscribed = mqttClient.subscribe(TOPIC_PUMP_SET, 1);
  bool buzzerSubscribed = mqttClient.subscribe(TOPIC_BUZZER_SET, 1);
  bool legacySubscribed = mqttClient.subscribe(TOPIC_BUZZER_LEGACY, 1);
  bool subscribed = pumpSubscribed && buzzerSubscribed && legacySubscribed;
  Serial.printf("[MQTT] Control subscriptions=%s\n",
                subscribed ? "OK" : "FAILED");
  return subscribed;
}

void clearRetainedControlCommands() {
  publishMessage(TOPIC_PUMP_SET, "", true);
  publishMessage(TOPIC_BUZZER_SET, "", true);
  publishMessage(TOPIC_BUZZER_LEGACY, "", true);
}

void reconnectMqtt() {
  if (WiFi.status() != WL_CONNECTED || mqttClient.connected()) {
    return;
  }

  unsigned long now = millis();
  if (lastMqttReconnectAt != 0 &&
      now - lastMqttReconnectAt < MQTT_RECONNECT_INTERVAL_MS) {
    return;
  }
  lastMqttReconnectAt = now;

  uint64_t chipId = ESP.getEfuseMac();
  char clientId[48];
  snprintf(clientId, sizeof(clientId), "VuonNhom17-%04X%08X",
           static_cast<uint16_t>(chipId >> 32),
           static_cast<uint32_t>(chipId));

  bool connected = mqttClient.connect(clientId, nullptr, nullptr,
                                      TOPIC_WIFI_STATUS, 1, true,
                                      "MAT_KET_NOI_WIFI");
  if (!connected) {
    Serial.printf("[MQTT] Connection failed state=%d\n", mqttClient.state());
    return;
  }

  clearRetainedControlCommands();
  subscribeControlTopics();
  publishSystemStatus();
  publishPumpState();
  publishBuzzerState();
  publishTelemetrySnapshot();
  Serial.println("[MQTT] Connected");
}

void publishAllSensorData() {
  ++sampleSequence;
  lastSensorSampleAt = millis();
  readAndPublishSoilMoisture();
  readAndPublishDht11();
  readAndPublishLight();
  publishTelemetrySnapshot();
}

// ============================================================
// CORE - ARDUINO LIFECYCLE
// ============================================================
void setup() {
  digitalWrite(RELAY_PIN, RELAY_INACTIVE_LEVEL);
  pinMode(RELAY_PIN, OUTPUT);

  Serial.begin(115200);
  delay(200);

  pinMode(SOIL_PIN, INPUT);
  pinMode(DHT_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT);

  writeRelay(false);
  digitalWrite(LED_PIN, LOW);
  buzzerHardwareOff();

  lastButtonReading = digitalRead(BUTTON_PIN);
  stableButtonState = lastButtonReading;
  digitalWrite(LED_PIN,
               stableButtonState == BUTTON_ACTIVE_LEVEL ? HIGH : LOW);

  analogReadResolution(12);
  dht.begin();

  pumpCountStorageReady = preferences.begin("garden17", false);
  if (pumpCountStorageReady) {
    pumpActivationCount = preferences.getUInt("pump_count", 0);
  } else {
    Serial.println("[ID 2] Pump count storage unavailable");
  }

  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(512);
  mqttClient.setKeepAlive(30);
  mqttClient.setSocketTimeout(5);

  connectWifiAtStartup();
  reconnectMqtt();
  publishAllSensorData();
  lastSensorPublishAt = millis();
}

void loop() {
  maintainWifiConnection();

  if (WiFi.status() == WL_CONNECTED && !mqttClient.connected() && pumpIsOn) {
    setPump(false, "MQTT disconnected");
  }

  reconnectMqtt();
  if (mqttClient.connected()) {
    mqttClient.loop();
  }

  handlePhysicalButtonAndLed();
  maintainPumpSafety();
  maintainBuzzerTimer();

  unsigned long now = millis();
  if (now - lastSensorPublishAt >= SENSOR_PUBLISH_INTERVAL_MS) {
    lastSensorPublishAt = now;
    publishAllSensorData();
  }
}
