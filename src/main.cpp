#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "DHT.h"

const char* ssid = "Wokwi-GUEST";
const char* password = "";

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

const char* topic_doam_dat = "doan_vuon/doam_dat";
const char* topic_nhietdo = "doan_vuon/nhietdo_khongkhi";
const char* topic_doam_khongkhi = "doan_vuon/doam_khongkhi";
const char* topic_anhsang = "doan_vuon/anhsang";
const char* topic_coi = "doan_vuon/coi";

WiFiClient espClient;
PubSubClient client(espClient);

const int SOIL_PIN = 34;
const int BUTTON_PIN = 14;
const int LED_PIN = 12;
const int BUZZER_PIN = 18;

#define DHTPIN 15
#define DHTTYPE DHT22
#define LDRPIN 4

DHT dht(DHTPIN, DHTTYPE);

bool ledState = false;
int lastButtonReading = LOW;
int stableButtonState = LOW;
unsigned long lastDebounceTime = 0;
const unsigned long debounceDelay = 50;

bool buzzerActive = false;
unsigned long buzzerStartedAt = 0;
const unsigned int buzzerFrequency = 2000;
const unsigned long buzzerDuration = 2000;

unsigned long lastPublishTime = 0;
const unsigned long publishInterval = 2000;

unsigned long lastMqttReconnectTime = 0;
const unsigned long mqttReconnectInterval = 3000;

String chuanHoaPayload(const byte* payload, unsigned int length) {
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
  tone(BUZZER_PIN, buzzerFrequency);
  buzzerActive = true;
  buzzerStartedAt = millis();
  Serial.println("Nhan lenh KEU -> coi bao dong bat");
}

void tatCoiBaoDong(const char* reason) {
  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);

  if (buzzerActive) {
    Serial.print("Coi bao dong tat - ");
    Serial.println(reason);
  }

  buzzerActive = false;
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String topicName(topic);
  String message = chuanHoaPayload(payload, length);

  Serial.print("MQTT nhan topic=");
  Serial.print(topicName);
  Serial.print(" payload=");
  Serial.println(message);

  if (topicName != topic_coi) {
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
  Serial.println("Ket noi WiFi thanh cong!");
  Serial.print("Dia chi IP: ");
  Serial.println(WiFi.localIP());
}

void reconnectMQTT() {
  if (WiFi.status() != WL_CONNECTED || client.connected()) {
    return;
  }

  unsigned long currentTime = millis();
  if (lastMqttReconnectTime != 0 &&
      currentTime - lastMqttReconnectTime < mqttReconnectInterval) {
    return;
  }

  lastMqttReconnectTime = currentTime;

  Serial.print("Dang ket noi MQTT...");

  String clientId = "ESP32Client-Vuon-";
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

void xuLyNutNhanVaLed() {
  int reading = digitalRead(BUTTON_PIN);

  if (reading != lastButtonReading) {
    lastDebounceTime = millis();
  }

  if ((millis() - lastDebounceTime) > debounceDelay) {
    if (reading != stableButtonState) {
      stableButtonState = reading;

      if (stableButtonState == HIGH) {
        ledState = !ledState;
        digitalWrite(LED_PIN, ledState ? HIGH : LOW);

        if (ledState) {
          Serial.println("Nut duoc bam -> LED da bat");
        } else {
          Serial.println("Nut duoc bam -> LED da tat");
        }
      }
    }
  }

  lastButtonReading = reading;
}

void guiDoAmDatLenMQTT() {
  int analogValue = analogRead(SOIL_PIN);
  int do_am_phan_tram = map(analogValue, 0, 4095, 0, 100);
  do_am_phan_tram = constrain(do_am_phan_tram, 0, 100);

  String payload = String(do_am_phan_tram);

  if (client.connected()) {
    client.publish(topic_doam_dat, payload.c_str());
  }

  Serial.print("Gia tri do am dat: ");
  Serial.print(analogValue);
  Serial.print(" | Da gui: ");
  Serial.print(payload);
  Serial.println("%");
}

void guiKhongKhiVaAnhSangLenMQTT() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  int lightValue = analogRead(LDRPIN);

  if (isnan(h) || isnan(t)) {
    Serial.println("Loi: Khong doc duoc du lieu tu cam bien DHT!");
    return;
  }

  if (client.connected()) {
    client.publish(topic_nhietdo, String(t).c_str());
    client.publish(topic_doam_khongkhi, String(h).c_str());
    client.publish(topic_anhsang, String(lightValue).c_str());
  }

  Serial.print("Do am khong khi: ");
  Serial.print(h);
  Serial.print("% | Nhiet do: ");
  Serial.print(t);
  Serial.print(" C | Anh sang: ");
  Serial.println(lightValue);
}

void setup() {
  Serial.begin(115200);

  pinMode(SOIL_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LDRPIN, INPUT);

  digitalWrite(LED_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);

  randomSeed(micros());
  dht.begin();

  setup_wifi();

  client.setServer(mqtt_server, mqtt_port);
  client.setCallback(mqttCallback);
}

void loop() {
  reconnectMQTT();
  client.loop();

  xuLyNutNhanVaLed();

  if (buzzerActive && millis() - buzzerStartedAt >= buzzerDuration) {
    tatCoiBaoDong("het thoi gian bao dong");
  }

  unsigned long currentTime = millis();
  if (currentTime - lastPublishTime >= publishInterval) {
    lastPublishTime = currentTime;
    guiDoAmDatLenMQTT();
    guiKhongKhiVaAnhSangLenMQTT();
  }
}
