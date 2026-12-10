/*
 * board.h - Cấu hình phần cứng cho S32K144
 *
 * GIẢ ĐỊNH: board S32K144EVB, thạch anh ngoài 8 MHz.
 * Đổi các macro dưới đây nếu nối dây khác.
 */
#ifndef BOARD_H
#define BOARD_H

#include "S32K144.h"

/* ---- Bật/tắt truyền CAN: 0 = chỉ đọc DHT11, 1 = đọc và gửi CAN ---- */
#define APP_USE_CAN         1

/* ---- In kết quả ra terminal qua UART: 1 = bật ---- */
#define APP_USE_UART        1

/* ---- Clock (xem clock.c) ---- */
#define CORE_CLK_HZ         80000000UL   /* SPLL 160 MHz / 2            */
#define SPLLDIV2_CLK_HZ     40000000UL   /* Nguồn clock cho LPIT        */
#define SOSCDIV2_CLK_HZ      8000000UL   /* Nguồn clock cho FlexCAN     */

/* ---- DHT11: chân DATA (GIẢ ĐỊNH PTB0, cần điện trở kéo lên 4.7k-10k) ---- */
#define DHT_PORT            PORTB
#define DHT_GPIO            PTB
#define DHT_PCC_INDEX       PCC_PORTB_INDEX
#define DHT_PIN             0U

/* ---- LED RGB trên S32K144EVB: tích cực mức thấp ---- */
#define LED_PORT            PORTD
#define LED_GPIO            PTD
#define LED_PCC_INDEX       PCC_PORTD_INDEX
#define LED_RED_PIN         15U          /* Đỏ: lỗi cảm biến             */
#define LED_GREEN_PIN       16U          /* Xanh lá: đọc thành công      */
#define LED_BLUE_PIN        0U           /* Xanh dương: nháy khi gửi CAN OK */

/* ---- FlexCAN0: PTE4 = CAN0_RX, PTE5 = CAN0_TX (ALT5) ---- */
#define CAN_PORT            PORTE
#define CAN_PCC_PORT_INDEX  PCC_PORTE_INDEX
#define CAN_RX_PIN          4U
#define CAN_TX_PIN          5U
#define CAN_PIN_MUX         5U

/* ---- LPUART1 qua OpenSDA (cổng USB của EVB): PTC6 = RX, PTC7 = TX (ALT2) ---- */
#define UART_PORT           PORTC
#define UART_PCC_PORT_INDEX PCC_PORTC_INDEX
#define UART_RX_PIN         6U
#define UART_TX_PIN         7U
#define UART_PIN_MUX        2U

#endif /* BOARD_H */
