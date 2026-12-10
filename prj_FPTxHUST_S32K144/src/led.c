/* led.c - LED RGB trên S32K144EVB (tích cực mức thấp: 0 = sáng) */
#include "board.h"
#include "led.h"

void LED_Init(void)
{
    PCC->PCCn[LED_PCC_INDEX] |= PCC_PCCn_CGC_MASK;

    LED_PORT->PCR[LED_RED_PIN]   = PORT_PCR_MUX(1);   /* GPIO */
    LED_PORT->PCR[LED_GREEN_PIN] = PORT_PCR_MUX(1);
    LED_PORT->PCR[LED_BLUE_PIN]  = PORT_PCR_MUX(1);

    uint32_t mask = (1UL << LED_RED_PIN) | (1UL << LED_GREEN_PIN) | (1UL << LED_BLUE_PIN);
    LED_GPIO->PSOR  = mask;                           /* tắt hết trước */
    LED_GPIO->PDDR |= mask;                           /* output        */
}

void LED_Set(uint32_t pin, bool on)
{
    if (on) {
        LED_GPIO->PCOR = 1UL << pin;
    } else {
        LED_GPIO->PSOR = 1UL << pin;
    }
}

void LED_Toggle(uint32_t pin)
{
    LED_GPIO->PTOR = 1UL << pin;
}
