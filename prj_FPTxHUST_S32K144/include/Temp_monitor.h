/*
 * temp_monitor.h - Danh gia trang thai nhiet do (co tre) va phat hien loi cam bien.
 * Khong phu thuoc phan cung -> test duoc tren PC.
 */
#ifndef TEMP_MONITOR_H
#define TEMP_MONITOR_H

#include <stdint.h>

/* ---------- Nguong, don vi 0.1 do C ----------
 * DHT11 chi do 0..50 do C -> nguong demo. Thoi nhe/ho may say tu xa de lam nong. */
#define TEMP_WARN_dC         350     /* 35.0 do C -> WARNING  */
#define TEMP_ALARM_dC        400     /* 40.0 do C -> OVERHEAT */
#define TEMP_HYST_dC         20      /* tre 2.0 do C (DHT11 do phan giai ~1 do C) */

/* So lan doc loi lien tiep truoc khi bao SENSOR_FAULT.
 * DHT11 thinh thoang loi 1 lan la binh thuong -> giu gia tri cu. */
#define TEMP_FAULT_COUNT     3u

typedef enum {
    TEMP_OK           = 0,
    TEMP_WARNING      = 1,
    TEMP_OVERHEAT     = 2,
    TEMP_SENSOR_FAULT = 3
} temp_status_t;

typedef struct {
    int16_t       temp_dC;      /* nhiet do hop le gan nhat, 0.1 do C  -> CAN byte 0-1 */
    uint16_t      hum_dPct;     /* do am hop le gan nhat, 0.1 %RH       -> CAN byte 2-3 */
    temp_status_t status;       /*                                      -> CAN byte 4   */
    uint8_t       err_streak;   /* so lan loi lien tiep */
    uint32_t      read_ok;      /* thong ke */
    uint32_t      read_err;
} temp_state_t;

void          temp_monitor_init(temp_state_t *s);
temp_status_t temp_monitor_update(temp_state_t *s, uint8_t read_ok,
                                  int16_t temp_dC, uint16_t hum_dPct);

#endif /* TEMP_MONITOR_H */
