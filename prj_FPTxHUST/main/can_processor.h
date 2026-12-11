#ifndef CAN_PROCESSOR_H
#define CAN_PROCESSOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool        is_heartbeat;
    float       temp_c;
    uint8_t     hum_rh;
    float       temp_avg;
    uint8_t     dht_status;
    const char *dht_status_text;
    uint8_t     s32k_warning;
    uint8_t     alive_cnt;
    uint32_t    sequence;
    uint32_t    lost_frames;
    uint32_t    rx_err_count;
    const char *engine_status;   /* Chi 2 trang thai: "NORMAL" hoac "WARNING" */
    bool        alert_status;
    const char *can_status;
    const char *bus_state;
} can_telemetry_t;

void can_processor_init(void);

void can_processor_set_threshold(float warn_c);

const char *can_processor_dht_status_str(uint8_t code);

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
