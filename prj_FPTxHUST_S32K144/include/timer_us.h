#ifndef TIMER_US_H
#define TIMER_US_H

#include <stdint.h>

/* LPIT0 kênh 0 chạy tự do ở 40 MHz: 40 tick = 1 us, tràn sau ~107 s */
#define TIMER_TICKS_PER_US   40UL

void     Timer_Init(void);
uint32_t Timer_Now(void);                 /* tick, đếm lên, tự quay vòng */
void     Timer_DelayUs(uint32_t us);
void     Timer_DelayMs(uint32_t ms);

#endif
