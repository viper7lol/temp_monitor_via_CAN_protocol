/*
 * can_frames.h - Khung CAN S32K144 -> ESP32-S3 (theo lưu đồ CAN_SendStatus)
 *
 * ID 0x100 (chuẩn 11 bit), DLC 7, gửi mỗi 2 s, 500 kbit/s
 *   B0  nhiệt độ phần nguyên (°C)
 *   B1  độ ẩm phần nguyên (%RH)
 *   B2  trạng thái đọc DHT11: 0 OK, 1 không phản hồi, 2 timeout, 3 sai checksum
 *   B3  cảnh báo: 0 bình thường, 1 nhiệt độ > 30.0 °C (TEMP_WARN_X10)
 *   B4  alive_cnt: tăng 1 mỗi khung (0..255), ESP32 dùng để phát hiện mất khung
 *   B5  nhiệt độ phần thập phân (0..9): 28.9 °C -> B0 = 28, B5 = 9
 *   B6  độ ẩm phần thập phân (DHT11 thường = 0)
 * B0-B4 giữ đúng như lưu đồ (5 byte); B5, B6 thêm vào cuối để hiện số lẻ.
 *
 * GIẢ ĐỊNH (lưu đồ chưa nói rõ): khi DHT11 lỗi, B0/B1 giữ giá trị đọc đúng
 * gần nhất, B2 mang mã lỗi. ESP32 phải kiểm tra B2 trước khi dùng B0/B1.
 */
#ifndef CAN_FRAMES_H
#define CAN_FRAMES_H

#define CAN_ID_STATUS        0x100U
#define CAN_DLC_STATUS       7U

#define WARN_NONE            0x00U
#define WARN_TEMP_HIGH       0x01U

/* Ngưỡng cảnh báo, đơn vị 0.1 °C: cảnh báo khi nhiệt độ VƯỢT QUÁ 30.0 °C
   (30.0 không cảnh báo, 30.1 trở lên cảnh báo) */
#define TEMP_WARN_X10        300U

#endif
