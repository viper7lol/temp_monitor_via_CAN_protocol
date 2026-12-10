/*
 * timer_us.c - Bộ đếm micro giây dùng LPIT0 kênh 0
 * LPIT đếm xuống từ 0xFFFFFFFF; Timer_Now() đảo bit để có giá trị đếm lên,
 * nên phép trừ (now - start) luôn đúng kể cả khi tràn.
 */
#include "board.h"
#include "timer_us.h"

void Timer_Init(void)
{
    /* Chọn nguồn SPLLDIV2 (40 MHz) khi CGC = 0, sau đó mới bật clock */
    PCC->PCCn[PCC_LPIT_INDEX] = PCC_PCCn_PCS(6);
    PCC->PCCn[PCC_LPIT_INDEX] |= PCC_PCCn_CGC_MASK;

    LPIT0->MCR = LPIT_MCR_M_CEN_MASK          /* bật module                 */
               | LPIT_MCR_DBG_EN_MASK;        /* vẫn chạy khi debug dừng    */
    for (volatile int i = 0; i < 8; i++) { }  /* chờ >= 4 chu kỳ clock      */

    LPIT0->TMR[0].TVAL  = 0xFFFFFFFFUL;
    LPIT0->TMR[0].TCTRL = LPIT_TMR_TCTRL_MODE(0)   /* 32-bit periodic     */
                        | LPIT_TMR_TCTRL_T_EN_MASK;
}

uint32_t Timer_Now(void)
{
    return ~LPIT0->TMR[0].CVAL;
}

void Timer_DelayUs(uint32_t us)
{
    uint32_t start = Timer_Now();
    uint32_t ticks = us * TIMER_TICKS_PER_US;
    while ((Timer_Now() - start) < ticks) { }
}

void Timer_DelayMs(uint32_t ms)
{
    while (ms--) {
        Timer_DelayUs(1000UL);
    }
}
