#ifndef CAN_PROCESSOR_H
#define CAN_PROCESSOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool        is_heartbeat;
    uint8_t     temp_c;        /* phan nguyen nhiet do (C) - byte 0 */
    uint8_t     hum_rh;        /* phan nguyen do am (%RH)  - byte 1 */
    uint8_t     temp_dec;      /* phan thap phan nhiet do  - byte 5 (0 neu khung 5 byte) */
    uint8_t     hum_dec;       /* phan thap phan do am     - byte 6 (0 neu khung 5 byte) */
    float       temperature;   /* nhiet do day du, vd 27.4 */
    float       humidity;      /* do am day du, vd 61.0 */
    float       temp_avg;
    uint8_t     dht_status;
    const char *dht_status_text;
    uint8_t     s32k_warning;
    uint8_t     alive_cnt;
    uint32_t    sequence;
    uint32_t    lost_frames;
    uint32_t    rx_err_count;
    const char *engine_status;
    bool        alert_status;
    const char *can_status;
    const char *bus_state;
} can_telemetry_t;

void can_processor_init(void);

void can_processor_set_thresholds(float warn_c, float crit_c, float emerg_c);

/* Ma trang thai DHT11 dang ma (gui len server): "OK", "NO_RESPONSE", ... */
const char *can_processor_dht_status_str(uint8_t code);

/* Mo ta trang thai DHT11 bang tieng Viet (dung cho log) */
const char *can_processor_dht_status_desc(uint8_t code);

bool can_processor_handle_frame(
    uint32_t id,
    uint8_t dlc,
    const uint8_t data[8],
    uint32_t rx_err_count,
    const char *bus_state,
    can_telemetry_t *out);

void can_processor_build_timeout_heartbeat(
    uint32_t rx_err_count,
    const char *can_status,
    const char *bus_state,
    can_telemetry_t *out);

int can_processor_format_json(
    const can_telemetry_t *t,
    int rssi,
    uint32_t uptime_s,
    char *buf,
    size_t buf_len);

#endif /* CAN_PROCESSOR_H */
