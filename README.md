# Vườn thông minh IoT – Nhóm 17

Đây là project vườn thông minh sử dụng ESP32 để thu thập dữ liệu từ các cảm
biến và điều khiển máy bơm, đèn LED, còi. Dữ liệu được gửi qua MQTT và hiển thị
trên dashboard Node-RED, cho phép người dùng theo dõi và điều khiển hệ thống từ
trình duyệt.

Project gồm hai repository:

- [Firmware ESP32 và mô phỏng Wokwi](https://github.com/ndhau1706/IOT---HCMUS)
- [Flow và dashboard Node-RED](https://github.com/Bloan0908/smart-garden-node-red)

## Yêu cầu

Trước khi chạy project, cần cài đặt:

- [Git](https://git-scm.com/downloads)
- [Node.js](https://nodejs.org/) phiên bản 18 trở lên (đã bao gồm `npm`)
- [Visual Studio Code](https://code.visualstudio.com/) và extension
  [PlatformIO IDE](https://platformio.org/install/ide?install=vscode), hoặc
  [PlatformIO Core](https://platformio.org/install/cli)
- Extension [Wokwi for VS Code](https://marketplace.visualstudio.com/items?itemName=wokwi.wokwi-vscode)
  nếu muốn chạy mô phỏng

## Tải mã nguồn

Mở terminal và clone cả hai repository vào cùng một thư mục:

```bash
mkdir smart-garden
cd smart-garden
git clone https://github.com/ndhau1706/IOT---HCMUS.git
git clone https://github.com/Bloan0908/smart-garden-node-red.git
```

Sau khi tải xong, cấu trúc thư mục sẽ như sau:

```text
smart-garden/
├── IOT---HCMUS/              # Firmware ESP32
└── smart-garden-node-red/    # Flow và dashboard Node-RED
```

Nếu không sử dụng Git, mở từng đường link GitHub ở trên, chọn **Code** →
**Download ZIP**, sau đó giải nén hai file đã tải về.

## Chạy Node-RED

Từ thư mục `smart-garden` đã tạo ở trên, chạy:

```bash
cd smart-garden-node-red
npm install node-red@4 @flowfuse/node-red-dashboard node-red-dashboard \
  node-red-node-email node-red-contrib-google-sheets-advance bcryptjs
npx node-red --userDir . flows.json
```

Khi terminal hiển thị `Server now running`, mở trình duyệt:

- Node-RED Editor: <http://localhost:1880>
- Dashboard mới: <http://localhost:1880/dashboard>
- Dashboard cũ: <http://localhost:1880/ui>

Giữ terminal này hoạt động trong thời gian sử dụng dashboard. Nhấn `Ctrl + C`
để dừng Node-RED.

Các thông tin đăng nhập Google Sheets và email không được chia sẻ trong mã
nguồn. Nếu Node-RED cảnh báo thiếu credentials ở lần chạy đầu tiên, mở Editor,
cấu hình lại các node tương ứng rồi nhấn **Deploy**. Phần MQTT và dashboard vẫn
có thể dùng độc lập với các dịch vụ này.

## Chạy firmware ESP32

### Cách 1: Chạy trên ESP32 thật

Kết nối ESP32 với máy tính bằng cáp USB, sau đó mở terminal mới tại thư mục
`smart-garden` và chạy:

```bash
cd IOT---HCMUS
pio run -e esp32dev
pio run -e esp32dev --target upload
pio device monitor --baud 115200
```

Nếu dùng PlatformIO IDE, mở thư mục `IOT---HCMUS` bằng VS Code rồi sử dụng các
nút **Build**, **Upload** và **Serial Monitor** trên thanh công cụ PlatformIO.

Ở lần chạy đầu tiên, ESP32 tạo điểm truy cập Wi-Fi có tên
`ESP32_VuonThongMinh_Nhom17`. Kết nối vào mạng này và nhập thông tin Wi-Fi cần
sử dụng. Sau khi kết nối thành công, ESP32 sẽ gửi dữ liệu lên MQTT và dashboard
Node-RED sẽ bắt đầu hiển thị dữ liệu.

### Cách 2: Chạy mô phỏng bằng Wokwi

Mở terminal mới tại thư mục `smart-garden` và build firmware dành cho Wokwi:

```bash
cd IOT---HCMUS
pio run -e wokwi
```

Sau đó nhấn `F1`, chọn **Wokwi: Start Simulator**. File `wokwi.toml` đã được cấu
hình để Wokwi sử dụng firmware vừa build.

## Kết nối phần cứng

| Thiết bị | GPIO |
|---|---:|
| Cảm biến độ ẩm đất | 34 |
| Relay máy bơm | 32 |
| DHT11 | 15 |
| Nút nhấn vật lý | 14 |
| LED | 23 |
| Buzzer | 18 |
| Cảm biến ánh sáng LDR | 35 |

Nút nhấn cần điện trở kéo xuống ngoài. Buzzer 5 V cần mạch điều khiển bằng
transistor/MOSFET. Máy bơm cần nguồn riêng đủ dòng và diode dập xung ngược.

## Cấu hình MQTT

Broker mặc định: `broker.hivemq.com:1883`.

| Hướng truyền | Topic |
|---|---|
| ESP32 → Node-RED | `doan_vuon/doam_dat` |
| ESP32 → Node-RED | `doan_vuon/nhietdo_khongkhi` |
| ESP32 → Node-RED | `doan_vuon/doam_khongkhi` |
| ESP32 → Node-RED | `doan_vuon/anhsang` |
| Node-RED → ESP32 | `doan_vuon/pump/set` |
| ESP32 → Node-RED | `doan_vuon/pump/state` |
| ESP32 → Node-RED | `doan_vuon/pump/event` |
| ESP32 → Node-RED | `doan_vuon/pump/count` |
| Node-RED → ESP32 | `doan_vuon/buzzer/set` |
| Node-RED → ESP32 (tương thích flow cũ) | `doan_vuon/coi` |
| ESP32 → Node-RED | `doan_vuon/buzzer/state` |
| ESP32 → Node-RED | `doan_vuon/status/wifi` |
| ESP32 → Node-RED | `doan_vuon/status/system` |
| ESP32 → Node-RED | `doan_vuon/telemetry` |

Broker public chỉ phù hợp cho mục đích học tập và demo. Không nên vận hành máy
bơm lâu dài qua broker public không có xác thực.
