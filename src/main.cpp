#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>

/*
  DỰ ÁN: VƯỜN THÔNG MINH IOT

  Chức năng đang có:
  1. Đọc độ ẩm đất từ biến trở/cảm biến ở chân GPIO34
  2. Gửi dữ liệu độ ẩm lên MQTT
  3. Yêu cầu nâng cao 1:
     Nút nhấn vật lý -> ESP32 -> Đèn LED

  Cải tiến:
  - Nhấn nút lần 1: LED bật
  - Nhấn nút lần 2: LED tắt
  - Giống công tắc đèn thực tế hơn
*/

// =======================
// 1. Cấu hình WiFi
// =======================

const char* ssid = "Wokwi-GUEST";
const char* password = "";

// =======================
// 2. Cấu hình MQTT
// =======================

const char* mqtt_server = "broker.hivemq.com";
const char* topic_doam = "doan_vuon/doam_dat";

// Tạo WiFi client và MQTT client
WiFiClient espClient;
PubSubClient client(espClient);

// =======================
// 3. Khai báo chân linh kiện
// =======================

// Chân đọc độ ẩm đất
// Trong Wokwi bạn đang dùng biến trở thay cho cảm biến độ ẩm
const int SOIL_PIN = 34;

// Chân nút nhấn
// Dùng GPIO4, tương ứng D4 trên một số sơ đồ
const int BUTTON_PIN = 14;

// Chân đèn LED
// Bạn đang dùng chân 12 trong code cũ
const int LED_PIN = 12;

// =======================
// 4. Biến xử lý nút nhấn dạng công tắc
// =======================

// Lưu trạng thái hiện tại của LED
// false = tắt, true = bật
bool ledState = false;

// Lưu giá trị đọc nút ở lần đọc trước
int lastButtonReading = LOW;

// Lưu trạng thái nút đã ổn định sau chống dội
int stableButtonState = LOW;

// Thời điểm gần nhất nút thay đổi trạng thái
unsigned long lastDebounceTime = 0;

// Thời gian chống dội nút, đơn vị mili giây
const unsigned long debounceDelay = 50;

// =======================
// 5. Biến gửi MQTT theo chu kỳ
// =======================

// Lưu thời điểm gửi dữ liệu gần nhất
unsigned long lastPublishTime = 0;

// Chu kỳ gửi độ ẩm lên MQTT: 2000 ms = 2 giây
const unsigned long publishInterval = 2000;

// Lưu thời điểm thử kết nối MQTT gần nhất
unsigned long lastMqttReconnectTime = 0;

// Chu kỳ thử kết nối lại MQTT
const unsigned long mqttReconnectInterval = 3000;

// =======================
// 6. Hàm kết nối WiFi
// =======================

void setup_wifi() {
  Serial.print("Đang kết nối WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  // Chờ WiFi kết nối
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("Kết nối WiFi thành công!");
  Serial.print("Địa chỉ IP: ");
  Serial.println(WiFi.localIP());
}

// =======================
// 7. Hàm kết nối MQTT
// =======================

void reconnectMQTT() {
  // Nếu WiFi chưa kết nối thì không kết nối MQTT được
  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  // Nếu MQTT đã kết nối rồi thì không cần làm gì nữa
  if (client.connected()) {
    return;
  }

  // Không thử kết nối liên tục, chỉ thử lại sau mỗi 3 giây
  unsigned long currentTime = millis();

  if (currentTime - lastMqttReconnectTime < mqttReconnectInterval) {
    return;
  }

  lastMqttReconnectTime = currentTime;

  Serial.print("Đang kết nối MQTT...");

  // Tạo client ID ngẫu nhiên để tránh trùng với thiết bị khác
  String clientId = "ESP32Client-";
  clientId += String(random(0xffff), HEX);

  if (client.connect(clientId.c_str())) {
    Serial.println(" Đã kết nối MQTT!");
  } else {
    Serial.print(" Thất bại, mã lỗi: ");
    Serial.println(client.state());
  }
}

// =======================
// 8. Hàm xử lý nút nhấn và LED
// =======================

void xuLyNutNhanVaLed() {
  /*
    Mạch nút nhấn đang giả định kiểu PULL-DOWN:

    - Một chân nút nối 3.3V
    - Chân còn lại nối GPIO4
    - Từ GPIO4 có điện trở kéo xuống GND

    Khi chưa bấm nút: GPIO4 đọc LOW
    Khi bấm nút: GPIO4 đọc HIGH
  */

  int reading = digitalRead(BUTTON_PIN);

  // Nếu trạng thái đọc được thay đổi,
  // bắt đầu tính thời gian chống dội nút
  if (reading != lastButtonReading) {
    lastDebounceTime = millis();
  }

  // Chỉ xử lý khi tín hiệu đã ổn định đủ lâu
  if ((millis() - lastDebounceTime) > debounceDelay) {

    // Nếu trạng thái ổn định hiện tại khác trạng thái cũ
    if (reading != stableButtonState) {
      stableButtonState = reading;

      // Chỉ đảo trạng thái LED tại thời điểm nút vừa được bấm xuống
      // Tức là khi tín hiệu chuyển sang HIGH
      if (stableButtonState == HIGH) {

        // Đảo trạng thái LED
        // Nếu đang tắt thì bật, nếu đang bật thì tắt
        ledState = !ledState;

        // Xuất tín hiệu ra chân LED
        digitalWrite(LED_PIN, ledState ? HIGH : LOW);

        // In ra Serial để dễ quan sát khi demo
        if (ledState) {
          Serial.println("Nút được bấm -> LED ĐÃ BẬT");
        } else {
          Serial.println("Nút được bấm -> LED ĐÃ TẮT");
        }
      }
    }
  }

  // Cập nhật giá trị đọc nút lần trước
  lastButtonReading = reading;
}

// =======================
// 9. Hàm đọc độ ẩm và gửi lên MQTT
// =======================

void guiDoAmLenMQTT() {
  // Đọc giá trị analog từ biến trở/cảm biến độ ẩm
  int analogValue = analogRead(SOIL_PIN);

  // Chuyển giá trị analog 0 - 4095 thành phần trăm 0 - 100
  int do_am_phan_tram = map(analogValue, 0, 4095, 0, 100);

  // Giới hạn giá trị trong khoảng 0 - 100 cho an toàn
  do_am_phan_tram = constrain(do_am_phan_tram, 0, 100);

  // Chuyển số thành chuỗi để gửi MQTT
  String payload = String(do_am_phan_tram);

  // Chỉ publish khi MQTT đã kết nối
  if (client.connected()) {
    client.publish(topic_doam, payload.c_str());
  }

  // In ra Serial Monitor để kiểm tra
  Serial.print("Giá trị analog: ");
  Serial.print(analogValue);
  Serial.print(" | Độ ẩm đã gửi: ");
  Serial.print(payload);
  Serial.println("%");
}

// =======================
// 10. Hàm setup
// =======================

void setup() {
  Serial.begin(115200);

  // Khởi tạo chân cảm biến độ ẩm
  pinMode(SOIL_PIN, INPUT);

  // Khởi tạo chân nút nhấn
  // Vì đang dùng điện trở kéo xuống GND bên ngoài nên dùng INPUT
  pinMode(BUTTON_PIN, INPUT);

  // Khởi tạo chân LED
  pinMode(LED_PIN, OUTPUT);

  // Ban đầu cho LED tắt
  digitalWrite(LED_PIN, LOW);

  // Tạo seed ngẫu nhiên cho clientId MQTT
  randomSeed(micros());

  // Kết nối WiFi
  setup_wifi();

  // Cấu hình MQTT Broker
  client.setServer(mqtt_server, 1883);
}

// =======================
// 11. Hàm loop
// =======================

void loop() {
  // Kết nối lại MQTT nếu bị mất kết nối
  reconnectMQTT();

  // Duy trì hoạt động MQTT
  client.loop();

  // Xử lý yêu cầu nâng cao 1:
  // Nút nhấn vật lý -> ESP32 -> LED
  xuLyNutNhanVaLed();

  // Gửi độ ẩm lên MQTT mỗi 2 giây
  // Không dùng delay để nút nhấn phản hồi nhanh
  unsigned long currentTime = millis();

  if (currentTime - lastPublishTime >= publishInterval) {
    lastPublishTime = currentTime;
    guiDoAmLenMQTT();
  }
}