#ifndef CLOCK_H
#define CLOCK_H

/* SOSC 8 MHz -> SPLL 160 MHz -> core 80 MHz, bus 40 MHz, flash 26.67 MHz */
void Clock_Init(void);

#endif
