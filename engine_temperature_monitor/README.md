# Engine Temperature Monitor (S32K144 · CAN Bus · ESP32-S3 · FastAPI)

Hệ thống giám sát nhiệt độ động cơ sử dụng **NXP S32K144** đọc cảm biến **DHT11**, truyền qua **CAN Bus (500 kbps)** tới **ESP32-S3 (ESP-IDF v6.1)**, xử lý và đẩy lên **FastAPI Backend + SQLite + Web Dashboard (WebSocket real-time)**.

## 1. Luồng dữ liệu thực tế

1. **S32K144** (`prj_FPTxHUST s32k144`): Đọc DHT11 mỗi 2 giây, gửi khung CAN ID `0x100`, `DLC = 5`:
   - `B0`: Nhiệt độ (`°C`)
   - `B1`: Độ ẩm (`%RH`)
   - `B2`: Trạng thái DHT11 (`0=OK`, `1=Không phản hồi`, `2=Timeout`, `3=Sai checksum`)
   - `B3`: Cờ cảnh báo của S32K144 (`0=Bình thường`, `1=Nhiệt độ >= 40°C`)
   - `B4`: `alive_cnt` (`0..255`)
2. **ESP32-S3** (`prj_FPTxHUST esp32`):
   - Nhận khung CAN `0x100` bằng driver TWAI mới (`esp_twai.h` / `esp_twai_onchip.h`, GPIO4 TX, GPIO5 RX).
   - Xử lý dữ liệu: phát hiện mất khung qua `alive_cnt`, lọc trung bình trượt 4 mẫu, phân loại trạng thái có trễ (hysteresis), theo dõi tình trạng bus CAN (`CONNECTED` / `TIMEOUT` / `BUS_OFF`).
   - Kết nối Wi-Fi STA và gửi JSON qua HTTP POST tới FastAPI (`/api/temperature` và `/api/devices/heartbeat`), đồng thời tự động đồng bộ lại các ngưỡng cảnh báo từ server.
3. **FastAPI + SQLite + Dashboard**:
   - Lưu trữ 6 bảng SQLite (`users`, `devices`, `temperature_records`, `alerts`, `system_settings`, `event_logs`).
   - Phát dữ liệu real-time tới giao diện web qua WebSocket (`/ws/dashboard`), cũng hỗ trợ sẵn endpoint WebSocket `/ws/esp32`.
   - Giao diện Industrial Dark UI gồm: Tổng quan (6 KPI, đồng hồ Gauge, biểu đồ live), Biểu đồ lịch sử 1h/6h/24h, Cảnh báo & Xác nhận, Lịch sử & Xuất CSV, Quản lý thiết bị & Nhật ký, Cài đặt ngưỡng & Phân quyền Admin/Viewer.

## 2. Chạy FastAPI Web Dashboard

```powershell
cd "C:\Users\X1 CarBon\.gemini\antigravity\scratch\engine_temperature_monitor"
.venv\Scripts\activate
uvicorn backend.app:app --host 0.0.0.0 --port 8000
```

Mở trình duyệt: `http://localhost:8000`
- Tài khoản **Admin** mặc định: `admin` / `admin123`
- Tài khoản **Viewer** mặc định: `viewer` / `viewer123`

## 3. Nạp Firmware ESP32-S3 (`prj_FPTxHUST esp32`)

Mở file `c:\Users\X1 CarBon\Downloads\prj_FPTxHUST esp32\main\app_config.h` và sửa:
```c
#define APP_WIFI_SSID     "TEN_WIFI_CUA_BAN"
#define APP_WIFI_PASSWORD "MAT_KHAU_WIFI"
#define APP_SERVER_HOST   "192.168.x.x"   // IP máy tính chạy FastAPI (xem bằng ipconfig)
#define APP_SERVER_PORT   8000
```

Build & flash trên máy có ESP-IDF v6.1:
```powershell
idf.py set-target esp32s3
idf.py build flash monitor
```

> Lưu ý Firewall Windows: mở cổng `8000` TCP để ESP32-S3 trong cùng mạng LAN gửi dữ liệu vào máy tính:
> `netsh advfirewall firewall add rule name="FastAPI Engine Monitor" dir=in action=allow protocol=TCP localport=8000`

## 4. Test không cần phần cứng (Simulator)

- **Cách 1 (Trong Web UI):** Đăng nhập `admin / admin123` -> mục **Cài đặt & Tài khoản** (hoặc nút Demo nhanh ở Tổng quan) -> chọn chế độ `Simulator` và bấm các kịch bản (`28°C Normal`, `40°C Warning`, `50°C Critical`, `60°C Emergency`, `Auto 5-Stage`, `CAN Timeout`, `DHT11 Fault`).
- **Cách 2 (CLI):**
  ```powershell
  python simulator/sensor_simulator.py --mode http --url http://127.0.0.1:8000
  ```
