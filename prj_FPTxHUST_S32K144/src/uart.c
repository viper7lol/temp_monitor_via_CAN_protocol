/*
 * uart.c - LPUART1, chỉ phát (TX), dùng polling.
 *
 * Trên S32K144EVB: PTC6 = LPUART1_RX, PTC7 = LPUART1_TX (ALT2), nối sẵn
 * tới chip OpenSDA -> hiện ra cổng COM ảo trên máy tính khi cắm USB.
 *
 * Clock LPUART = SPLLDIV2 = 40 MHz
 * Baud = 40 MHz / ((OSR+1) * SBR) = 40e6 / (29 * 12) = 114 943  (sai số -0.22 %)
 */
#include "board.h"
#include "uart.h"

#define UART_OSR   28U     /* lấy mẫu x29 */
#define UART_SBR   12U

void UART_Init(void)
{
    PCC->PCCn[UART_PCC_PORT_INDEX] |= PCC_PCCn_CGC_MASK;
    UART_PORT->PCR[UART_RX_PIN] = PORT_PCR_MUX(UART_PIN_MUX);
    UART_PORT->PCR[UART_TX_PIN] = PORT_PCR_MUX(UART_PIN_MUX);

    /* Chọn nguồn SPLLDIV2 khi CGC = 0, sau đó mới bật clock */
    PCC->PCCn[PCC_LPUART1_INDEX] &= ~PCC_PCCn_CGC_MASK;
    PCC->PCCn[PCC_LPUART1_INDEX] = PCC_PCCn_PCS(6);
    PCC->PCCn[PCC_LPUART1_INDEX] |= PCC_PCCn_CGC_MASK;

    LPUART1->CTRL = 0U;                                   /* tắt TX/RX khi cấu hình */
    LPUART1->BAUD = LPUART_BAUD_OSR(UART_OSR)
                  | LPUART_BAUD_SBR(UART_SBR);            /* 1 stop bit       */
    LPUART1->CTRL = LPUART_CTRL_TE_MASK;                  /* 8 bit, không parity, bật TX */
}

void UART_PutChar(char c)
{
    while (!(LPUART1->STAT & LPUART_STAT_TDRE_MASK)) { }
    LPUART1->DATA = (uint8_t)c;
}

void UART_PutString(const char *s)
{
    while (*s != '\0') {
        UART_PutChar(*s++);
    }
}

void UART_PutUint(uint32_t v)
{
    char buf[10];
    uint32_t n = 0U;

    do {
        buf[n++] = (char)('0' + (v % 10U));
        v /= 10U;
    } while (v != 0U);

    while (n > 0U) {
        UART_PutChar(buf[--n]);
    }
}
