/*
 * ESP32-S3 nhan khung trang thai tu S32K144 qua CAN (TWAI), xu ly du lieu,
 * va day JSON qua Wi-Fi len FastAPI Web Dashboard.
 *
 * Driver TWAI MOI (esp_twai.h / esp_twai_onchip.h), ESP-IDF v5.5 / v6.x.
 *
 * Khung CAN: ID 0x100, DLC 7, 500 kbit/s
 *   B0 nhiet do phan nguyen (C), B1 do am phan nguyen (%RH), B2 trang thai DHT11,
 *   B3 canh bao S32K144 (1 = nhiet do cao), B4 alive_cnt,
 *   B5 nhiet do phan thap phan, B6 do am phan thap phan
 * Van nhan khung 5 byte cua firmware S32K144 cu (khi do phan thap phan = 0).
 *
 * Phan cung: GPIO4 = TWAI_TX -> CTX module TJA1051 (noi thang),
 *            GPIO5 = TWAI_RX <- CRX module qua chia ap 1 k / 2 k.
 * Module: VCC = 5 V, S = GND, co san 120 Ohm dau cuoi.
 * CRX ra 5 V (module khong co VIO): KHONG noi thang vao GPIO5.
 *
 * Luong chay:
 *   ngat on_rx_done -> s_rx_queue -> app_main (xu ly, log)
 *                   -> s_upload_queue -> http_upload_task -> FastAPI qua Wi-Fi
 * Mat khung CAN qua RX_TIMEOUT_MS -> gui heartbeat bao TIMEOUT / BUS_OFF.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"

#include "app_config.h"
#include "can_processor.h"
#include "wifi_http_client.h"

static const char *TAG = "CAN_GW";

typedef struct {
    uint32_t id;
    uint8_t  dlc;
    uint8_t  data[8];
} rx_msg_t;

static QueueHandle_t s_rx_queue     = NULL;
static QueueHandle_t s_upload_queue = NULL;

/* Chay trong ngat: doc khung CAN va day vao hang doi FreeRTOS */
static bool on_rx_done(
    twai_node_handle_t node,
    const twai_rx_done_event_data_t *edata,
    void *user_ctx)
{
    uint8_t buf[8] = {0};
    twai_frame_t frame = {
        .buffer     = buf,
        .buffer_len = sizeof(buf),
    };
    BaseType_t woken = pdFALSE;
    (void)edata;
    (void)user_ctx;

    if (twai_node_receive_from_isr(node, &frame) == ESP_OK && !frame.header.rtr) {
        rx_msg_t msg = {
            .id  = frame.header.id,
            .dlc = (uint8_t)frame.header.dlc,
        };
        memcpy(msg.data, buf, sizeof(buf));
        xQueueSendFromISR(s_rx_queue, &msg, &woken);
    }
    return woken == pdTRUE;
}

static const char *bus_state_code(twai_error_state_t s)
{
    switch (s) {
    case TWAI_ERROR_ACTIVE:
        return "ACTIVE";
    case TWAI_ERROR_WARNING:
        return "WARNING";
    case TWAI_ERROR_PASSIVE:
        return "PASSIVE";
    case TWAI_ERROR_BUS_OFF:
        return "BUS_OFF";
    default:
        return "UNKNOWN";
    }
}

static void enqueue_telemetry(const can_telemetry_t *item)
{
    if (s_upload_queue == NULL || item == NULL) {
        return;
    }
    /* Neu mang cham va queue day, bo mau cu nhat de CAN RX khong bao gio bi block */
    if (xQueueSend(s_upload_queue, item, 0) != pdTRUE) {
        can_telemetry_t dropped;
        (void)xQueueReceive(s_upload_queue, &dropped, 0);
        (void)xQueueSend(s_upload_queue, item, 0);
    }
}

static void http_upload_task(void *arg)
{
    (void)arg;
    can_telemetry_t item;
    char json_buf[512];

    for (;;) {
        if (xQueueReceive(s_upload_queue, &item, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if (!wifi_client_is_connected()) {
            continue;
        }

        int rssi          = wifi_client_get_rssi();
        uint32_t uptime_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
        int len           = can_processor_format_json(&item, rssi, uptime_s, json_buf, sizeof(json_buf));
        if (len <= 0 || (size_t)len >= sizeof(json_buf)) {
            ESP_LOGE(TAG, "Loi dong goi JSON (len=%d)", len);
            continue;
        }

        const char *endpoint = item.is_heartbeat ? "/api/devices/heartbeat" : "/api/temperature";
        http_client_post_json(endpoint, json_buf);
    }
}

void app_main(void)
{
    twai_node_handle_t node = NULL;

    s_rx_queue     = xQueueCreate(16, sizeof(rx_msg_t));
    s_upload_queue = xQueueCreate(8, sizeof(can_telemetry_t));

    can_processor_init();
    ESP_ERROR_CHECK(wifi_client_init_and_start());

    xTaskCreate(http_upload_task, "http_upload", 6144, NULL, 5, NULL);

    /* 1. Tao node TWAI: GPIO4 TX, GPIO5 RX, 500 kbit/s */
    twai_onchip_node_config_t cfg = {
        .io_cfg = {
            .tx                = TWAI_TX_GPIO,
            .rx                = TWAI_RX_GPIO,
            .quanta_clk_out    = -1,
            .bus_off_indicator = -1,
        },
        .bit_timing     = { .bitrate = CAN_BITRATE },
        .tx_queue_depth = 1,
    };
    ESP_ERROR_CHECK(twai_new_node_onchip(&cfg, &node));

    /* 2. Bo loc: chi nhan ID chuan 0x100 */
    twai_mask_filter_config_t filter = {
        .id     = ID_STATUS,
        .mask   = 0x7FF,
        .is_ext = false,
    };
    ESP_ERROR_CHECK(twai_node_config_mask_filter(node, 0, &filter));

    /* 3. Dang ky callback nhan khung */
    twai_event_callbacks_t cbs = { .on_rx_done = on_rx_done };
    ESP_ERROR_CHECK(twai_node_register_event_callbacks(node, &cbs, NULL));

    /* 4. Bat node CAN */
    ESP_ERROR_CHECK(twai_node_enable(node));
    ESP_LOGI(TAG, "TWAI 500 kbit/s da chay, cho khung 0x%03X...", (unsigned)ID_STATUS);

    uint32_t prev_lost = 0U;

    for (;;) {
        rx_msg_t m;
        twai_node_status_t st = {0};
        twai_node_record_t rec = {0};

        if (xQueueReceive(s_rx_queue, &m, pdMS_TO_TICKS(RX_TIMEOUT_MS)) != pdTRUE) {
            twai_node_get_info(node, &st, &rec);
            const char *bstate  = bus_state_code(st.state);
            const char *cstatus = (st.state == TWAI_ERROR_BUS_OFF) ? "BUS_OFF" : "TIMEOUT";

            ESP_LOGW(
                TAG,
                "Khong nhan duoc khung CAN trong %u s (bus=%s, rx_err=%u, bus_err=%lu)",
                (unsigned)(RX_TIMEOUT_MS / 1000U),
                bstate,
                (unsigned)st.rx_error_count,
                (unsigned long)rec.bus_err_num);

            if (st.state == TWAI_ERROR_BUS_OFF) {
                ESP_LOGW(TAG, "CAN Bus-off, dang khoi phuc...");
                twai_node_recover(node);
            }

            can_telemetry_t hb;
            can_processor_build_timeout_heartbeat(st.rx_error_count, cstatus, bstate, &hb);
            enqueue_telemetry(&hb);
            continue;
        }

        /* Cung dinh dang voi dong "CAN TX OK" ben S32K144 de so sanh truc tiep */
        if (m.id == ID_STATUS) {
            char hex[3 * 8 + 1] = "";
            int  pos = 0;
            for (int i = 0; i < m.dlc && i < 8; i++) {
                pos += snprintf(hex + pos, sizeof(hex) - pos, "%s%02X", i ? " " : "", m.data[i]);
            }
            ESP_LOGI(TAG, "CAN RX OK  ID=0x%03lX DLC=%u [%s]",
                     (unsigned long)m.id, (unsigned)m.dlc, hex);
        }

        twai_node_get_info(node, &st, &rec);
        can_telemetry_t telemetry;
        if (!can_processor_handle_frame(
                m.id, m.dlc, m.data, st.rx_error_count, bus_state_code(st.state), &telemetry)) {
            continue;
        }

        if (telemetry.lost_frames > prev_lost) {
            ESP_LOGW(TAG, "Mat %" PRIu32 " khung CAN (tong mat=%" PRIu32 ")",
                     telemetry.lost_frames - prev_lost, telemetry.lost_frames);
            prev_lost = telemetry.lost_frames;
        }

        if (telemetry.dht_status == 0U) {
            ESP_LOGI(
                TAG,
                "T=%u.%u C (TB=%.1f) | H=%u.%u %% | State=%s%s | Alive=#%u | Seq=%" PRIu32,
                (unsigned)telemetry.temp_c,
                (unsigned)telemetry.temp_dec,
                (double)telemetry.temp_avg,
                (unsigned)telemetry.hum_rh,
                (unsigned)telemetry.hum_dec,
                telemetry.engine_status,
                telemetry.s32k_warning ? " | S32K: CANH BAO NHIET DO CAO" : "",
                (unsigned)telemetry.alive_cnt,
                telemetry.sequence);
        } else {
            ESP_LOGE(
                TAG,
                "LOI DHT11 tren S32K144: %s (%s) | Gia tri cu: %u.%u C, %u.%u %% | Alive=#%u",
                can_processor_dht_status_desc(telemetry.dht_status),
                telemetry.dht_status_text,
                (unsigned)telemetry.temp_c,
                (unsigned)telemetry.temp_dec,
                (unsigned)telemetry.hum_rh,
                (unsigned)telemetry.hum_dec,
                (unsigned)telemetry.alive_cnt);
        }

        enqueue_telemetry(&telemetry);
    }
}
