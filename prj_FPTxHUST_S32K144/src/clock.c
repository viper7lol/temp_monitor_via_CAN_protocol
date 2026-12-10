/*
 * clock.c - Khởi tạo clock S32K144 (theo NXP S32K144 cookbook)
 *   SOSC   = 8 MHz (thạch anh ngoài), SOSCDIV1 = SOSCDIV2 = 8 MHz
 *   SPLL   = 8 MHz * 40 / 2 = 160 MHz
 *   SPLLDIV1 = 80 MHz, SPLLDIV2 = 40 MHz
 *   RUN:   CORE = 80 MHz, BUS = 40 MHz, SLOW = 26.67 MHz
 */
#include "board.h"
#include "clock.h"

static void SOSC_Init_8MHz(void)
{
    SCG->SOSCDIV = SCG_SOSCDIV_SOSCDIV1(1) | SCG_SOSCDIV_SOSCDIV2(1); /* /1 */
    SCG->SOSCCFG = SCG_SOSCCFG_RANGE(2)        /* 1-8 MHz: medium range   */
                 | SCG_SOSCCFG_EREFS_MASK;      /* dùng thạch anh          */
    while (SCG->SOSCCSR & SCG_SOSCCSR_LK_MASK) { }
    SCG->SOSCCSR = SCG_SOSCCSR_SOSCEN_MASK;
    while (!(SCG->SOSCCSR & SCG_SOSCCSR_SOSCVLD_MASK)) { }
}

static void SPLL_Init_160MHz(void)
{
    while (SCG->SPLLCSR & SCG_SPLLCSR_LK_MASK) { }
    SCG->SPLLCSR &= ~SCG_SPLLCSR_SPLLEN_MASK;
    SCG->SPLLDIV = SCG_SPLLDIV_SPLLDIV1(2)      /* /2 -> 80 MHz            */
                 | SCG_SPLLDIV_SPLLDIV2(3);     /* /4 -> 40 MHz            */
    SCG->SPLLCFG = SCG_SPLLCFG_PREDIV(0)        /* /1                      */
                 | SCG_SPLLCFG_MULT(24);        /* x40 -> VCO 320, SPLL 160 */
    while (SCG->SPLLCSR & SCG_SPLLCSR_LK_MASK) { }
    SCG->SPLLCSR |= SCG_SPLLCSR_SPLLEN_MASK;
    while (!(SCG->SPLLCSR & SCG_SPLLCSR_SPLLVLD_MASK)) { }
}

static void RunMode_80MHz(void)
{
    SCG->RCCR = SCG_RCCR_SCS(6)                 /* nguồn: SPLL             */
              | SCG_RCCR_DIVCORE(1)             /* 160/2 = 80 MHz          */
              | SCG_RCCR_DIVBUS(1)              /* 80/2  = 40 MHz          */
              | SCG_RCCR_DIVSLOW(2);            /* 80/3  = 26.67 MHz       */
    while (((SCG->CSR & SCG_CSR_SCS_MASK) >> SCG_CSR_SCS_SHIFT) != 6U) { }
}

void Clock_Init(void)
{
    SOSC_Init_8MHz();
    SPLL_Init_160MHz();
    RunMode_80MHz();
}
