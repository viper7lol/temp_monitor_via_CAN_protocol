#ifndef LED_H
#define LED_H

#include <stdint.h>
#include <stdbool.h>

void LED_Init(void);
void LED_Set(uint32_t pin, bool on);
void LED_Toggle(uint32_t pin);

#endif
