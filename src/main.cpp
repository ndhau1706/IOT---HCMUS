#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>

/*
  YCNC 3 - Thanh vien B: Web dieu khien coi buzzer.

  Luong yeu cau:
  Node-RED Dashboard ui_button -> MQTT topic "vuon/coi" payload "KEU"
  -> ESP32 -> buzzer o chan GPIO18.
*/

const char* WIFI_SSID = "Wokwi-GUEST";
const char* WIFI_PASSWORD = "";

const char* MQTT_SERVER = "broker.hivemq.com";
const int MQTT_PORT = 1883;
const char* TOPIC_COI = "vuon/coi";

const int BUZZER_PIN = 18;
const unsigned int BUZZER_FREQUENCY_HZ = 2000;
const unsigned long BUZZER_DURATION_MS = 2000;
const unsigned long MQTT_RECONNECT_INTERVAL_MS = 3000;

WiFiClient espClient;
PubSubClient client(espClient);

bool buzzerActive = false;
unsigned long buzzerStartedAt = 0;
unsigned long lastMqttReconnectAt = 0;

String normalizePayload(const byte* payload, unsigned int length) {
  String message;
  message.reserve(length);

  for (unsigned int i = 0; i < length; i++) {
    message += static_cast<char>(payload[i]);
  }

  message.trim();
  message.toUpperCase();
  return message;
}

void batCoiBaoDong() {
  tone(BUZZER_PIN, BUZZER_FREQUENCY_HZ);
  buzzerActive = true;
  buzzerStartedAt = millis();
  Serial.println("YCNC3: Nhan lenh KEU -> buzzer BAT");
}

void tatCoiBaoDong(const char* reason) {
  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);

  if (buzzerActive) {
    Serial.print("YCNC3: buzzer TAT - ");
    Serial.println(reason);
  }

  buzzerActive = false;
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String topicName(topic);
  String message = normalizePayload(payload, length);

  Serial.print("MQTT nhan topic=");
  Serial.print(topicName);
  Serial.print(" payload=");
  Serial.println(message);

  if (topicName != TOPIC_COI) {
    return;
  }

  if (message == "KEU" || message == "ON" || message == "1" || message == "BAT") {
    batCoiBaoDong();
    return;
  }

  if (message == "TAT" || message == "OFF" || message == "0" || message == "STOP") {
    tatCoiBaoDong("nhan lenh tat");
    return;
  }

  Serial.println("YCNC3: Payload khong hop le, can KEU/TAT");
}

void setupWifi() {
  Serial.print("Dang ket noi WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi da ket noi");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());
}

void reconnectMqtt() {
  if (WiFi.status() != WL_CONNECTED || client.connected()) {
    return;
  }

  unsigned long now = millis();
  if (now - lastMqttReconnectAt < MQTT_RECONNECT_INTERVAL_MS) {
    return;
  }
  lastMqttReconnectAt = now;

  Serial.print("Dang ket noi MQTT...");

  String clientId = "ESP32Client-Buzzer-";
  clientId += String(random(0xffff), HEX);

  if (client.connect(clientId.c_str())) {
    Serial.println(" da ket noi");
    client.subscribe(TOPIC_COI);
    Serial.print("Da subscribe topic: ");
    Serial.println(TOPIC_COI);
  } else {
    Serial.print(" that bai, ma loi: ");
    Serial.println(client.state());
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  randomSeed(micros());

  setupWifi();

  client.setServer(MQTT_SERVER, MQTT_PORT);
  client.setCallback(mqttCallback);

  Serial.println("San sang YCNC3: Web/Node-RED gui KEU vao topic vuon/coi");
}

void loop() {
  reconnectMqtt();
  client.loop();

  if (buzzerActive && millis() - buzzerStartedAt >= BUZZER_DURATION_MS) {
    tatCoiBaoDong("het thoi gian bao dong");
  }
}
