#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include "DHT.h"

// 1. Cấu hình mạng mô phỏng Wokwi
const char* ssid = "Wokwi-GUEST";
const char* password = "";

// 2. Cấu hình MQTT Broker công cộng 
const char* mqtt_server = "broker.hivemq.com";
const char* topic_nhietdo = "doan_vuon/nhietdo_khongkhi"; // Topic dành riêng cho bạn
const char* topic_doam = "doan_vuon/doam_khongkhi"; 
const char* topic_anhsang = "doan_vuon/anhsang"; 

WiFiClient espClient;
PubSubClient client(espClient);

// Cấu hình Cảm biến DHT
// Sử dụng define để tiết kiệm bộ nhớ Ram, tốc độ thực thi
#define DHTPIN 15     // Chân nối với tín hiệu của DHT
#define DHTTYPE DHT22 // TRẢ VỀ NHƯ CŨ, KHÔNG DÙNG string
#define LDRPIN 4// Trên Wokwi dùng DHT22, ra thực tế đổi chữ này thành DHT11

DHT dht(DHTPIN, DHTTYPE);


void setup_wifi() {
  Serial.print("Đang kết nối WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println(" Thành công!");
}

void reconnect() {
  while (!client.connected()) {
    Serial.print("Đang kết nối MQTT...");
    String clientId = "ESP32Client-NhietDo-";
    clientId += String(random(0xffff), HEX);
    if (client.connect(clientId.c_str())) {
      Serial.println(" Đã kết nối MQTT!");
    } else {
      Serial.print(" Thất bại, mã lỗi: ");
      Serial.print(client.state());
      delay(2000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  dht.begin();
  pinMode(LDRPIN, INPUT);
  setup_wifi();
  client.setServer(mqtt_server, 1883);
}

void loop() {
  if (!client.connected()) {
    reconnect();
  }
  client.loop();

  // Đọc nhiệt độ (độ C) và độ ẩm (%)
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  // Đọc độ sáng
  int value = analogRead(LDRPIN);

  // Kiểm tra xem cảm biến có đọc lỗi không
  if (isnan(h) || isnan(t)) {
    Serial.println("Lỗi: Không đọc được dữ liệu từ cảm biến DHT!");
    delay(2000);
    return;
  }

  // Gửi (Publish) dữ liệu lên MQTT topic
  client.publish(topic_nhietdo,String(t).c_str() );
  client.publish(topic_doam, String(h).c_str());
  client.publish(topic_anhsang, String(value).c_str());
  
  Serial.print(F("Độ ẩm: "));
  Serial.print(h);
  Serial.print(F("%  |  "));
  Serial.print(F("Nhiệt độ: "));
  Serial.print(t);
  Serial.println(F("°C"));

  Serial.print("Độ sáng hiện tại: ");
  Serial.println(value);
  
  delay(2000); // Đợi 2 giây giữa mỗi lần đo
}