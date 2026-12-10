/*
 * temp_monitor.c - Trang thai nhiet do co tre + debounce loi cam bien.
 */
#include "Temp_monitor.h"

void temp_monitor_init(temp_state_t *s)
{
    s->temp_dC    = 0;
    s->hum_dPct   = 0u;
    s->status     = TEMP_SENSOR_FAULT;   /* chua co lan doc hop le nao */
    s->err_streak = TEMP_FAULT_COUNT;
    s->read_ok    = 0u;
    s->read_err   = 0u;
}

static temp_status_t eval_status(int16_t t, temp_status_t prev)
{
    if (t >= TEMP_ALARM_dC) { return TEMP_OVERHEAT; }
    if ((prev == TEMP_OVERHEAT) && (t > (TEMP_ALARM_dC - TEMP_HYST_dC))) { return TEMP_OVERHEAT; }
    if (t >= TEMP_WARN_dC) { return TEMP_WARNING; }
    if (((prev == TEMP_WARNING) || (prev == TEMP_OVERHEAT)) &&
        (t > (TEMP_WARN_dC - TEMP_HYST_dC))) { return TEMP_WARNING; }
    return TEMP_OK;
}

temp_status_t temp_monitor_update(temp_state_t *s, uint8_t read_ok,
                                  int16_t temp_dC, uint16_t hum_dPct)
{
    if (read_ok != 0u) {
        s->read_ok++;
        s->err_streak = 0u;
        s->temp_dC    = temp_dC;
        s->hum_dPct   = hum_dPct;
        s->status     = eval_status(temp_dC,
                                    (s->status == TEMP_SENSOR_FAULT) ? TEMP_OK : s->status);
    } else {
        s->read_err++;
        if (s->err_streak < 255u) { s->err_streak++; }
        if (s->err_streak >= TEMP_FAULT_COUNT) {
            s->status = TEMP_SENSOR_FAULT;
        }
        /* chua du so lan loi: giu nguyen gia tri va trang thai cu */
    }
    return s->status;
}
