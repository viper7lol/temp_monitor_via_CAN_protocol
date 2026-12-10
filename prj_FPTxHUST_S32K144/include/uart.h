#ifndef UART_H
#define UART_H

#include <stdint.h>

/* LPUART1 qua cổng USB OpenSDA của S32K144EVB: 115200 baud, 8N1 */
void UART_Init(void);
void UART_PutChar(char c);
void UART_PutString(const char *s);
void UART_PutUint(uint32_t v);      /* in số nguyên không dấu, hệ 10 */

#endif
