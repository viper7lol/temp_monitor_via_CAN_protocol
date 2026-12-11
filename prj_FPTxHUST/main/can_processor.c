#include "can_processor.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "app_config.h"

/* Chi co 2 trang thai: Binh thuong (NORMAL) va Canh bao (WARNING) */
typedef enum {
    ST_NORMAL  = 0,
    ST_WARNING = 1
} local_engine_state_t;

static struct {
    SemaphoreHandle_t    lock;
    int                  last_alive;
    uint32_t             sequence;
    uint32_t             lost_frames;
    float                filter_buf[TEMP_FILTER_WINDOW];
    uint8_t              filter_count;
    uint8_t              filter_idx;
    float                last_temp_avg;
    uint8_t              last_dht_status;
    local_engine_state_t prev_state;
    float                warn_c;
} s_proc;

const char *can_processor_dht_status_str(uint8_t code)
{
    switch (code) {
    case 0U:
        return "OK";
    case 1U:
        return "NO_RESPONSE";
    case 2U:
        return "TIMEOUT";
    case 3U:
        return "CHECKSUM_ERROR";
    default:
        return "UNKNOWN";
    }
}

static const char *state_to_str(local_engine_state_t st)
{
    return (st == ST_WARNING) ? "WARNING" : "NORMAL";
}

static local_engine_state_t evaluate_state_with_hysteresis(float temp_c, uint8_t dht_status)
{
    if (dht_status != 0U) {
        return ST_WARNING;
    }
    if (temp_c >= s_proc.warn_c) {
        return ST_WARNING;
    }
    if (s_proc.prev_state == ST_WARNING && temp_c > (s_proc.warn_c - TEMP_HYST_C)) {
        return ST_WARNING;
    }
    return ST_NORMAL;
}

static float push_moving_average(float value)
{
    s_proc.filter_buf[s_proc.filter_idx] = value;
    s_proc.filter_idx = (uint8_t)((s_proc.filter_idx + 1U) % TEMP_FILTER_WINDOW);
    if (s_proc.filter_count < TEMP_FILTER_WINDOW) {
        s_proc.filter_count++;
    }

    float sum = 0.0f;
    for (uint8_t i = 0U; i < s_proc.filter_count; i++) {
        sum += s_proc.filter_buf[i];
    }
    s_proc.last_temp_avg = sum / (float)s_proc.filter_count;
    return s_proc.last_temp_avg;
}

void can_processor_init(void)
{
    memset(&s_proc, 0, sizeof(s_proc));
    s_proc.lock       = xSemaphoreCreateMutex();
    s_proc.last_alive = -1;
    s_proc.prev_state = ST_NORMAL;
    s_proc.warn_c     = TEMP_WARN_DEFAULT_C;
}

void can_processor_set_threshold(float warn_c)
{
    if (!(warn_c > 0.0f && warn_c <= 200.0f)) {
        return;
    }
    if (s_proc.lock != NULL && xSemaphoreTake(s_proc.lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        s_proc.warn_c = warn_c;
        xSemaphoreGive(s_proc.lock);
    }
}

bool can_processor_handle_frame(
    uint32_t id,
    uint8_t dlc,
    const uint8_t data[8],
    uint32_t rx_err_count,
    const char *bus_state,
    can_telemetry_t *out)
{
    if (out == NULL || id != ID_STATUS || dlc < 5U) {
        return false;
    }

    uint8_t temp_int   = data[0];
    uint8_t hum_rh     = data[1];
    uint8_t dht_status = data[2];
    uint8_t s32k_warn  = (data[3] != 0U) ? 1U : 0U;
    uint8_t alive_cnt  = data[4];
    float   temp_frac  = 0.0f;
    if (dlc >= 6U) {
        temp_frac = (data[5] < 10U) ? ((float)data[5] * 0.1f) : ((float)data[5] * 0.01f);
    }
    float temp_c = (float)temp_int + temp_frac;

    if (hum_rh > 100U) {
        hum_rh = 100U;
    }

    if (s_proc.lock != NULL) {
        xSemaphoreTake(s_proc.lock, portMAX_DELAY);
    }

    if (s_proc.last_alive >= 0) {
        uint8_t expected = (uint8_t)(s_proc.last_alive + 1);
        if (alive_cnt != expected) {
            uint8_t gap = (uint8_t)(alive_cnt - expected);
            s_proc.lost_frames += gap;
        }
    }
    s_proc.last_alive      = (int)alive_cnt;
    s_proc.sequence       += 1U;
    s_proc.last_dht_status = dht_status;

    float temp_avg = (dht_status == 0U)
                         ? push_moving_average(temp_c)
                         : ((s_proc.filter_count > 0U) ? s_proc.last_temp_avg : temp_c);

    local_engine_state_t st = evaluate_state_with_hysteresis(temp_c, dht_status);
    s_proc.prev_state       = st;

    out->is_heartbeat    = false;
    out->temp_c          = temp_c;
    out->hum_rh          = hum_rh;
    out->temp_avg        = temp_avg;
    out->dht_status      = dht_status;
    out->dht_status_text = can_processor_dht_status_str(dht_status);
    out->s32k_warning    = s32k_warn;
    out->alive_cnt       = alive_cnt;
    out->sequence        = s_proc.sequence;
    out->lost_frames     = s_proc.lost_frames;
    out->rx_err_count    = rx_err_count;
    out->engine_status   = state_to_str(st);
    out->alert_status    = (st == ST_WARNING);
    out->can_status      = "CONNECTED";
    out->bus_state       = bus_state ? bus_state : "ACTIVE";

    if (s_proc.lock != NULL) {
        xSemaphoreGive(s_proc.lock);
    }
    return true;
}

void can_processor_build_timeout_heartbeat(
    uint32_t rx_err_count,
    const char *can_status,
    const char *bus_state,
    can_telemetry_t *out)
{
    if (out == NULL) {
        return;
    }

    if (s_proc.lock != NULL) {
        xSemaphoreTake(s_proc.lock, portMAX_DELAY);
    }

    memset(out, 0, sizeof(*out));
    out->is_heartbeat    = true;
    out->dht_status      = s_proc.last_dht_status;
    out->dht_status_text = can_processor_dht_status_str(s_proc.last_dht_status);
    out->lost_frames     = s_proc.lost_frames;
    out->rx_err_count    = rx_err_count;
    out->can_status      = can_status ? can_status : "TIMEOUT";
    out->bus_state       = bus_state ? bus_state : "ACTIVE";

    if (s_proc.lock != NULL) {
        xSemaphoreGive(s_proc.lock);
    }
}

int can_processor_format_json(
    const can_telemetry_t *t,
    int rssi,
    uint32_t uptime_s,
    char *buf,
    size_t buf_len)
{
    if (t == NULL || buf == NULL || buf_len == 0U) {
        return -1;
    }

    char rssi_field[24] = "";
    if (rssi >= -120 && rssi <= 0) {
        snprintf(rssi_field, sizeof(rssi_field), "\"rssi\":%d,", rssi);
    }

    if (t->is_heartbeat) {
        return snprintf(
            buf,
            buf_len,
            "{"
            "\"device_id\":\"%s\","
            "\"esp32_id\":\"%s\","
            "\"can_status\":\"%s\","
            "\"bus_state\":\"%s\","
            "\"rx_err_count\":%" PRIu32 ","
            "\"lost_frames\":%" PRIu32 ","
            "\"dht_status\":%u,"
            "%s"
            "\"firmware_version\":\"%s\","
            "\"uptime_s\":%" PRIu32
            "}",
            APP_DEVICE_ID,
            APP_ESP32_ID,
            t->can_status,
            t->bus_state,
            t->rx_err_count,
            t->lost_frames,
            (unsigned)t->dht_status,
            rssi_field,
            APP_FIRMWARE_VERSION,
            uptime_s);
    }

    return snprintf(
        buf,
        buf_len,
        "{"
        "\"device_id\":\"%s\","
        "\"esp32_id\":\"%s\","
        "\"temperature\":%.1f,"
        "\"humidity\":%u,"
        "\"temp_avg\":%.1f,"
        "\"dht_status\":%u,"
        "\"dht_status_text\":\"%s\","
        "\"s32k_warning\":%u,"
        "\"engine_status\":\"%s\","
        "\"alert_status\":%s,"
        "\"can_status\":\"%s\","
        "\"bus_state\":\"%s\","
        "\"rx_err_count\":%" PRIu32 ","
        "\"lost_frames\":%" PRIu32 ","
        "\"alive_cnt\":%u,"
        "\"sequence\":%" PRIu32 ","
        "%s"
        "\"firmware_version\":\"%s\","
        "\"uptime_s\":%" PRIu32
        "}",
        APP_DEVICE_ID,
        APP_ESP32_ID,
        (double)t->temp_c,
        (unsigned)t->hum_rh,
        (double)t->temp_avg,
        (unsigned)t->dht_status,
        t->dht_status_text,
        (unsigned)t->s32k_warning,
        t->engine_status,
        t->alert_status ? "true" : "false",
        t->can_status,
        t->bus_state,
        t->rx_err_count,
        t->lost_frames,
        (unsigned)t->alive_cnt,
        t->sequence,
        rssi_field,
        APP_FIRMWARE_VERSION,
        uptime_s);
}

