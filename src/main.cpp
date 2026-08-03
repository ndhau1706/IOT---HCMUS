#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>

// ============================================================
// CAU HINH CHE DO CHAY
// ============================================================
// 1: Chay tren Wokwi bang mang Wokwi-GUEST.
// 0: Chay tren san pham that va dung WiFiManager theo ID 5.
#ifndef RUNNING_ON_WOKWI
#define RUNNING_ON_WOKWI 0
#endif

#if !RUNNING_ON_WOKWI
#include <WiFiManager.h>
#endif

// ============================================================
// CAU HINH CHUNG CUA PROJECT
// ============================================================
const char *WOKWI_SSID = "Wokwi-GUEST";
const char *WOKWI_PASSWORD = "";

const char *MQTT_SERVER = "broker.hivemq.com";
const uint16_t MQTT_PORT = 1883;

// Giu nguyen tien to topic trong code cu de khong lam hong flow Node-RED hien tai.
const char *TOPIC_SOIL_PERCENT = "doan_vuon/doam_dat";
const char *TOPIC_SOIL_RAW = "doan_vuon/doam_dat/raw";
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

// ============================================================
// SO DO CHAN ESP32 DEVKIT V1
// ============================================================
const uint8_t SOIL_PIN = 34;    // ID 1 - ADC1
const uint8_t RELAY_PIN = 5;    // ID 2
const uint8_t DHT_PIN = 15;     // ID 3
const uint8_t BUTTON_PIN = 14;  // ID 4
const uint8_t LED_PIN = 23;     // ID 4 - giu theo code cu
const uint8_t BUZZER_PIN = 18;  // ID 8
const uint8_t LDR_PIN = 4;      // ID 11 - ADC1, thay GPIO4 de doc duoc khi dang bat WiFi

#define DHT_TYPE DHT11
DHT dht(DHT_PIN, DHT_TYPE);

// Phan lon relay 5V mot kenh la active LOW. Neu relay cua ban active HIGH,
// doi RELAY_ACTIVE_LEVEL thanh HIGH.
const uint8_t RELAY_ACTIVE_LEVEL = LOW;
const uint8_t RELAY_INACTIVE_LEVEL = HIGH;

// Nut nhan dang dung INPUT + dien tro keo xuong ngoai, bam nut se len HIGH.
const uint8_t BUTTON_ACTIVE_LEVEL = HIGH;

// Coi active buzzer tren san pham that thuong bat bang muc HIGH.
const uint8_t BUZZER_ACTIVE_LEVEL = HIGH;
const uint8_t BUZZER_INACTIVE_LEVEL = LOW;

// Hieu chinh cam bien do am dat tren san pham that.
// Dat cam bien trong nuoc/dao am de lay SOIL_WET_RAW.
// De cam bien kho de lay SOIL_DRY_RAW.
const int SOIL_WET_RAW = 1300;
const int SOIL_DRY_RAW = 3200;

// Nguong chi de publish them chu "Troi dang nang"/"Troi mat".
// Node-RED van co the tu xu ly nguong theo ID 11.
const int LIGHT_SUNNY_THRESHOLD = 2200;
const bool LIGHT_HIGH_VALUE_IS_SUNNY = true;

const unsigned long SENSOR_PUBLISH_INTERVAL_MS = 5000;
const unsigned long MQTT_RECONNECT_INTERVAL_MS = 3000;
const unsigned long WIFI_RECONNECT_INTERVAL_MS = 5000;
const unsigned long BUTTON_DEBOUNCE_MS = 40;
const unsigned long BUZZER_DURATION_MS = 5000;
const uint16_t WOKWI_BUZZER_FREQUENCY = 2000;

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

bool pumpIsOn = false;
bool buzzerIsOn = false;
uint32_t pumpActivationCount = 0;

int lastButtonReading = LOW;
int stableButtonState = LOW;
unsigned long lastButtonChangeAt = 0;

unsigned long buzzerStartedAt = 0;
unsigned long lastSensorPublishAt = 0;
unsigned long lastMqttReconnectAt = 0;
unsigned long lastWifiReconnectAt = 0;

int latestSoilRaw = 0;
int latestSoilPercent = 0;
int latestLightRaw = 0;
float latestTemperature = NAN;
float latestAirHumidity = NAN;

// ============================================================
// HAM DUNG CHUNG
// ============================================================
String normalizePayload(const byte *payload, unsigned int length) {
  String message;
  message.reserve(length);

  for (unsigned int i = 0; i < length; ++i) {
    message += static_cast<char>(payload[i]);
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

  for (uint8_t i = 0; i < sampleCount; ++i) {
    total += analogRead(pin);
    delay(2);
  }

  return static_cast<int>(total / sampleCount);
}

void publishRetained(const char *topic, const String &payload) {
  if (mqttClient.connected()) {
    mqttClient.publish(topic, payload.c_str(), true);
  }
}

void publishNonRetained(const char *topic, const String &payload) {
  if (mqttClient.connected()) {
    mqttClient.publish(topic, payload.c_str(), false);
  }
}

// ============================================================
// ID 1 - CAM BIEN DO AM DAT
// Cam bien -> ESP32 ADC -> % -> MQTT -> Node-RED -> Dashboard
// ============================================================
int convertSoilRawToPercent(int rawValue) {
  long percent = map(rawValue, SOIL_DRY_RAW, SOIL_WET_RAW, 0, 100);
  return constrain(static_cast<int>(percent), 0, 100);
}

void readAndPublishSoilMoisture() {
  latestSoilRaw = readAnalogAverage(SOIL_PIN);
  latestSoilPercent = convertSoilRawToPercent(latestSoilRaw);

  publishRetained(TOPIC_SOIL_PERCENT, String(latestSoilPercent));
  publishRetained(TOPIC_SOIL_RAW, String(latestSoilRaw));

  Serial.print("[ID 1] Do am dat raw=");
  Serial.print(latestSoilRaw);
  Serial.print(" | percent=");
  Serial.print(latestSoilPercent);
  Serial.println("%");
}

// ============================================================
// ID 2 - MAY BOM NUOC + RELAY
// Web -> Node-RED -> MQTT pump/set -> ESP32 -> Relay -> May bom
// ============================================================
void writeRelay(bool turnOn) {
  digitalWrite(RELAY_PIN, turnOn ? RELAY_ACTIVE_LEVEL : RELAY_INACTIVE_LEVEL);
}

void publishPumpState() {
  publishRetained(TOPIC_PUMP_STATE, pumpIsOn ? "ON" : "OFF");
  publishRetained(TOPIC_PUMP_COUNT, String(pumpActivationCount));
}

void setPump(bool turnOn, const char *reason) {
  if (pumpIsOn == turnOn) {
    publishPumpState();
    return;
  }

  pumpIsOn = turnOn;
  writeRelay(pumpIsOn);

  if (pumpIsOn) {
    ++pumpActivationCount;
    // ID 6: Node-RED co the dung event nay de dem so lan tuoi trong ngay.
    publishNonRetained(TOPIC_PUMP_EVENT, "ON");
  }

  publishPumpState();

  Serial.print("[ID 2] May bom ");
  Serial.print(pumpIsOn ? "BAT" : "TAT");
  Serial.print(" - ");
  Serial.println(reason);
}

void handlePumpCommand(const String &message) {
  if (isOnCommand(message)) {
    setPump(true, "nhan lenh MQTT");
  } else if (isOffCommand(message)) {
    setPump(false, "nhan lenh MQTT");
  } else {
    Serial.println("[ID 2] Lenh may bom khong hop le. Dung ON hoac OFF.");
  }
}

// ============================================================
// ID 3 - CAM BIEN DHT11
// DHT11 -> ESP32 -> MQTT -> Node-RED -> Dashboard
// ============================================================
void readAndPublishDht11() {
  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  if (isnan(temperature) || isnan(humidity)) {
    Serial.println("[ID 3] Loi doc DHT11. Kiem tra day DATA/VCC/GND.");
    return;
  }

  latestTemperature = temperature;
  latestAirHumidity = humidity;

  publishRetained(TOPIC_TEMPERATURE, String(latestTemperature, 1));
  publishRetained(TOPIC_AIR_HUMIDITY, String(latestAirHumidity, 1));

  Serial.print("[ID 3] Nhiet do=");
  Serial.print(latestTemperature, 1);
  Serial.print(" C | Do am khong khi=");
  Serial.print(latestAirHumidity, 1);
  Serial.println("%");
}

// ============================================================
// ID 4 - NUT NHAN VAT LY + DEN LED
// Nhan giu nut -> LED sang; tha nut -> LED tat. Khong qua MQTT.
// ============================================================
void handlePhysicalButtonAndLed() {
  int reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonReading) {
    lastButtonChangeAt = millis();
  }

  if (millis() - lastButtonChangeAt >= BUTTON_DEBOUNCE_MS &&
      reading != stableButtonState) {
    stableButtonState = reading;
    bool buttonIsPressed = stableButtonState == BUTTON_ACTIVE_LEVEL;
    digitalWrite(LED_PIN, buttonIsPressed ? HIGH : LOW);

    Serial.print("[ID 4] Nut ");
    Serial.print(buttonIsPressed ? "DANG DUOC NHAN" : "DA THA");
    Serial.print(" -> LED ");
    Serial.println(buttonIsPressed ? "SANG" : "TAT");
  }

  lastButtonReading = reading;
}

// ============================================================
// ID 5 - CAU HINH WIFI TU DONG BANG WIFIMANAGER
// San pham that: autoConnect, neu chua co WiFi se tao AP cau hinh.
// Wokwi: dung Wokwi-GUEST de co the mo phong truc tiep.
// ============================================================
void connectWifiAtStartup() {
  WiFi.mode(WIFI_STA);

#if RUNNING_ON_WOKWI
  Serial.print("[ID 5] Dang ket noi Wokwi-GUEST");
  WiFi.begin(WOKWI_SSID, WOKWI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
#else
  WiFiManager wifiManager;
  wifiManager.setConnectTimeout(20);
  wifiManager.setConfigPortalTimeout(180);

  Serial.println("[ID 5] Dang thu WiFi da luu hoac mo cong cau hinh...");
  bool connected = wifiManager.autoConnect("ESP32_VuonThongMinh_Nhom17");

  if (!connected) {
    Serial.println("[ID 5] Het thoi gian cau hinh WiFi. ESP32 khoi dong lai.");
    delay(2000);
    ESP.restart();
  }
#endif

  Serial.println();
  Serial.println("[ID 5] Ket noi WiFi thanh cong.");
  Serial.print("[ID 5] IP: ");
  Serial.println(WiFi.localIP());
}

void maintainWifiConnection() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  unsigned long now = millis();
  if (now - lastWifiReconnectAt < WIFI_RECONNECT_INTERVAL_MS) {
    return;
  }

  lastWifiReconnectAt = now;
  Serial.println("[ID 5] WiFi bi mat, dang thu ket noi lai...");
  WiFi.reconnect();
}

// ============================================================
// ID 8 - COI BUZZER DIEU KHIEN TU WEB
// Web -> Node-RED -> MQTT buzzer/set -> ESP32 -> coi keu 5 giay
// ============================================================
void buzzerHardwareOn() {
#if RUNNING_ON_WOKWI
  // Wokwi thuong mo phong bang passive buzzer.
  tone(BUZZER_PIN, WOKWI_BUZZER_FREQUENCY);
#else
  // San pham that trong proposal dung active buzzer.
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
  Serial.println("[ID 8] Coi bat, se tu tat sau 5000 ms.");
}

void stopBuzzer(const char *reason) {
  buzzerHardwareOff();

  if (buzzerIsOn) {
    Serial.print("[ID 8] Coi tat - ");
    Serial.println(reason);
  }

  buzzerIsOn = false;
  publishBuzzerState();
}

void handleBuzzerCommand(const String &message) {
  if (isOnCommand(message)) {
    startBuzzer();
  } else if (isOffCommand(message)) {
    stopBuzzer("nhan lenh MQTT");
  } else {
    Serial.println("[ID 8] Lenh coi khong hop le. Dung KEU/ON hoac TAT/OFF.");
  }
}

void maintainBuzzerTimer() {
  if (buzzerIsOn && millis() - buzzerStartedAt >= BUZZER_DURATION_MS) {
    stopBuzzer("het 5 giay");
  }
}

// ============================================================
// ID 11 - CAM BIEN ANH SANG LDR
// LDR -> ESP32 ADC1 -> MQTT -> Node-RED -> Dashboard
// ============================================================
bool isSunnyFromRaw(int rawValue) {
  if (LIGHT_HIGH_VALUE_IS_SUNNY) {
    return rawValue >= LIGHT_SUNNY_THRESHOLD;
  }

  return rawValue <= LIGHT_SUNNY_THRESHOLD;
}

void readAndPublishLight() {
  latestLightRaw = readAnalogAverage(LDR_PIN);
  bool sunny = isSunnyFromRaw(latestLightRaw);

  publishRetained(TOPIC_LIGHT_RAW, String(latestLightRaw));
  publishRetained(TOPIC_LIGHT_STATUS, sunny ? "Troi dang nang" : "Troi mat");

  Serial.print("[ID 11] Anh sang raw=");
  Serial.print(latestLightRaw);
  Serial.print(" | Trang thai=");
  Serial.println(sunny ? "Troi dang nang" : "Troi mat");
}

// ============================================================
// HO TRO ID 6, 9, 10, 12, 13 TREN NODE-RED
// ID 6: pump/event + pump/count + cac topic cam bien de tao Email.
// ID 9: cac topic cam bien/telemetry de tao prompt cho chatbot.
// ID 10: doan_vuon/doam_dat de Node-RED kiem tra nguong < 20%.
// ID 12: doan_vuon/doam_dat de ghi Google Sheets moi 5 phut.
// ID 13: Node-RED doc Google Sheets va ve Line Chart.
// ID 7 hoan toan nam o Web/Node-RED/Google Sheets, khong nam trong ESP32.
// ============================================================
void publishTelemetrySnapshot() {
  if (!mqttClient.connected()) {
    return;
  }

  String payload = "{";
  payload += "\"soil_percent\":" + String(latestSoilPercent);
  payload += ",\"soil_raw\":" + String(latestSoilRaw);

  if (isnan(latestTemperature)) {
    payload += ",\"temperature\":null";
  } else {
    payload += ",\"temperature\":" + String(latestTemperature, 1);
  }

  if (isnan(latestAirHumidity)) {
    payload += ",\"air_humidity\":null";
  } else {
    payload += ",\"air_humidity\":" + String(latestAirHumidity, 1);
  }

  payload += ",\"light_raw\":" + String(latestLightRaw);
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

  String payload = "{";
  payload += "\"wifi\":\"CONNECTED\"";
  payload += ",\"ip\":\"" + WiFi.localIP().toString() + "\"";
  payload += ",\"rssi\":" + String(WiFi.RSSI());
  payload += ",\"mqtt\":\"CONNECTED\"";
  payload += "}";

  publishRetained(TOPIC_WIFI_STATUS, "DA_KET_NOI_WIFI");
  publishRetained(TOPIC_SYSTEM_STATUS, payload);
}

// ============================================================
// MQTT - NHAN LENH CHO ID 2 VA ID 8
// ============================================================
void mqttCallback(char *topic, byte *payload, unsigned int length) {
  String topicName(topic);
  String message = normalizePayload(payload, length);

  Serial.print("[MQTT] Nhan topic=");
  Serial.print(topicName);
  Serial.print(" | payload=");
  Serial.println(message);

  if (topicName == TOPIC_PUMP_SET) {
    handlePumpCommand(message);
    return;
  }

  if (topicName == TOPIC_BUZZER_SET || topicName == TOPIC_BUZZER_LEGACY) {
    handleBuzzerCommand(message);
    return;
  }
}

void subscribeControlTopics() {
  mqttClient.subscribe(TOPIC_PUMP_SET, 1);
  mqttClient.subscribe(TOPIC_BUZZER_SET, 1);
  mqttClient.subscribe(TOPIC_BUZZER_LEGACY, 1);

  Serial.println("[MQTT] Da subscribe:");
  Serial.println(TOPIC_PUMP_SET);
  Serial.println(TOPIC_BUZZER_SET);
  Serial.println(TOPIC_BUZZER_LEGACY);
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

  Serial.print("[MQTT] Dang ket noi voi client ID: ");
  Serial.println(clientId);

  // Last Will: neu ESP32 mat WiFi/mat nguon, broker tu publish trang thai mat ket noi.
  bool connected = mqttClient.connect(
      clientId,
      nullptr,
      nullptr,
      TOPIC_WIFI_STATUS,
      1,
      true,
      "MAT_KET_NOI_WIFI");

  if (!connected) {
    Serial.print("[MQTT] Ket noi that bai, state=");
    Serial.println(mqttClient.state());
    return;
  }

  Serial.println("[MQTT] Ket noi thanh cong.");
  subscribeControlTopics();
  publishSystemStatus();
  publishPumpState();
  publishBuzzerState();
  publishTelemetrySnapshot();
}

// ============================================================
// DOC VA GUI TOAN BO CAM BIEN DINH KY
// ============================================================
void publishAllSensorData() {
  readAndPublishSoilMoisture();
  readAndPublishDht11();
  readAndPublishLight();
  publishTelemetrySnapshot();
}

void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(SOIL_PIN, INPUT);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(DHT_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LDR_PIN, INPUT);

  writeRelay(false);
  digitalWrite(LED_PIN, LOW);
  buzzerHardwareOff();

  analogReadResolution(12);
  dht.begin();

  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(512);
  mqttClient.setKeepAlive(30);

  connectWifiAtStartup();
  reconnectMqtt();

  // Gui lan dau ngay sau khi khoi dong.
  publishAllSensorData();
}

void loop() {
  maintainWifiConnection();
  reconnectMqtt();

  if (mqttClient.connected()) {
    mqttClient.loop();
  }

  handlePhysicalButtonAndLed();
  maintainBuzzerTimer();

  unsigned long now = millis();
  if (now - lastSensorPublishAt >= SENSOR_PUBLISH_INTERVAL_MS) {
    lastSensorPublishAt = now;
    publishAllSensorData();
  }
}
