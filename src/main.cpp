#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>

const char* ssid = "Wokwi-GUEST";
const char* password = "";

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;
const char* topic_coi = "doan_vuon/coi";

const int buzzer_pin = 18;
const unsigned int buzzer_frequency = 2000;
const unsigned long buzzer_duration = 2000;
const unsigned long mqtt_reconnect_interval = 3000;

WiFiClient espClient;
PubSubClient client(espClient);

bool buzzerActive = false;
unsigned long buzzerStartedAt = 0;
unsigned long lastMqttReconnectAt = 0;

String normalizePayload(const byte* payload, unsigned int length) {
  // Chuyển payload MQTT từ dạng byte sang chữ để dễ so sánh lệnh.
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
  tone(buzzer_pin, buzzer_frequency);
  buzzerActive = true;
  buzzerStartedAt = millis();
  Serial.println("Nhan lenh KEU -> coi bao dong bat");
}

void tatCoiBaoDong(const char* reason) {
  noTone(buzzer_pin);
  digitalWrite(buzzer_pin, LOW);

  if (buzzerActive) {
    Serial.print("Coi bao dong tat - ");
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

  if (topicName != topic_coi) {
    return;
  }

  // Node-RED gửi "KEU" khi bấm nút Báo Động trên dashboard.
  if (message == "KEU" || message == "ON" || message == "1" || message == "BAT") {
    batCoiBaoDong();
    return;
  }

  if (message == "TAT" || message == "OFF" || message == "0" || message == "STOP") {
    tatCoiBaoDong("nhan lenh tat");
    return;
  }

  Serial.println("Payload khong hop le, can KEU hoac TAT");
}

void setup_wifi() {
  Serial.print("Dang ket noi WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi da ket noi");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());
}

void reconnect_mqtt() {
  if (WiFi.status() != WL_CONNECTED || client.connected()) {
    return;
  }

  unsigned long now = millis();
  if (now - lastMqttReconnectAt < mqtt_reconnect_interval) {
    return;
  }
  lastMqttReconnectAt = now;

  Serial.print("Dang ket noi MQTT...");

  String clientId = "ESP32Client-Buzzer-";
  clientId += String(random(0xffff), HEX);

  if (client.connect(clientId.c_str())) {
    Serial.println(" da ket noi");
    client.subscribe(topic_coi);
    Serial.print("Da subscribe topic: ");
    Serial.println(topic_coi);
  } else {
    Serial.print(" that bai, ma loi: ");
    Serial.println(client.state());
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(buzzer_pin, OUTPUT);
  digitalWrite(buzzer_pin, LOW);
  randomSeed(micros());

  setup_wifi();

  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(mqttCallback);

  Serial.println("San sang nhan lenh coi tu Node-RED");
}

void loop() {
  reconnect_mqtt();
  client.loop();

  // Tự tắt còi sau một khoảng ngắn để tránh kêu liên tục.
  if (buzzerActive && millis() - buzzerStartedAt >= buzzer_duration) {
    tatCoiBaoDong("het thoi gian bao dong");
  }
}
