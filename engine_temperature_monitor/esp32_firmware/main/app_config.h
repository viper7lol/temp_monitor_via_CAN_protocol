#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include "driver/gpio.h"

/* =========================================================================
 *  CAU HINH WI-FI & FASTAPI SERVER (CAN CHINH SUA TRUOC KHI NAP CODE)
 * ========================================================================= */
#define APP_WIFI_SSID          "TEN_WIFI_CUA_BAN"
#define APP_WIFI_PASSWORD      "MAT_KHAU_WIFI"

/* IP may tinh dang chay FastAPI (chay `ipconfig` tren Windows de xem IPv4) */
#define APP_SERVER_HOST        "192.168.1.100"
#define APP_SERVER_PORT        8000

#define APP_DEVICE_ID          "S32K144_NODE_01"
#define APP_ESP32_ID           "ESP32S3_GW_01"
#define APP_FIRMWARE_VERSION   "1.2.0-idf6.1"

/* =========================================================================
 *  CAU HINH CAN BUS (TWAI) - KHOP VOI S32K144
 * ========================================================================= */
#define TWAI_TX_GPIO           GPIO_NUM_4
#define TWAI_RX_GPIO           GPIO_NUM_5
#define CAN_BITRATE            500000
#define ID_STATUS              0x100U
#define RX_TIMEOUT_MS          5000U     /* S32K144 gui moi 2s; qua 5s -> TIMEOUT */
#define HEARTBEAT_INTERVAL_MS  5000U     /* Gui heartbeat khi CAN mat ket noi */

/* =========================================================================
 *  NGUONG CANH BAO DUY NHAT (2 TRANG THAI: NORMAL < 30 C, WARNING >= 30 C)
 *  Se tu dong dong bo tu FastAPI Server qua truong "warning_threshold"
 * ========================================================================= */
#define TEMP_WARN_DEFAULT_C    30.0f
#define TEMP_HYST_C            0.5f

/* Bo loc trung binh truot (so mau) */
#define TEMP_FILTER_WINDOW     4U

#endif /* APP_CONFIG_H */
