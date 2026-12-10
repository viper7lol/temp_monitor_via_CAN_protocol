/*
 * main.c - Hệ thống giám sát nhiệt độ động cơ
 * NXP S32K144: đọc DHT11 mỗi 2 s, gửi nhiệt độ, độ ẩm, trạng thái qua CAN.
 * Đọc đúng: gửi khung 0x100 tới ESP32-S3. Lỗi 3 lần liên tiếp trở lên:
 * gửi khung 0x100 với B2 = mã lỗi. Lỗi 1-2 lần: không gửi (theo lưu đồ).
 *
 * APP_USE_UART = 1 (board.h): in kết quả ra terminal, 115200 8N1.
 * APP_USE_CAN  = 1 (board.h): gửi CAN 500 kbit/s qua PTE4/PTE5.
 *
 * Watchdog: SystemInit() trong system_S32K144.c của S32DS đã tắt WDOG
 * (DISABLE_WDOG = 1 mặc định), nên ở đây không động tới WDOG.
 */
#include <stdint.h>
#include <stdbool.h>
#include "board.h"
#include "clock.h"
#include "timer_us.h"
#include "led.h"
#include "dht11.h"
#include "can_bus.h"
#include "can_frames.h"
#include "uart.h"

#define READ_PERIOD_MS     2000U
#define DHT_SETTLE_MS      1000U
#define ERR_THRESHOLD      3U     /* số lần lỗi liên tiếp trước khi báo lỗi */

/* Kết quả mới nhất, để xem trong debugger */
volatile uint8_t      g_temp_c      = 0U;   /* nhiệt độ (°C)              */
volatile uint8_t      g_temp_dec    = 0U;
volatile uint8_t      g_hum_rh      = 0U;   /* độ ẩm (%RH)                */
volatile uint8_t      g_hum_dec     = 0U;
volatile DHT_Status_t g_last_status = DHT_OK;
volatile uint8_t      g_err_cnt     = 0U;   /* số lần lỗi liên tiếp       */
volatile uint32_t     g_read_count  = 0U;   /* số lần đọc thành công      */

#if APP_USE_CAN || APP_USE_UART
/* Nhiệt độ vượt ngưỡng? So sánh theo 0.1 °C để tính cả phần thập phân */
static bool temp_is_high(void)
{
    uint32_t t_x10 = (uint32_t)g_temp_c * 10U + g_temp_dec;
    return t_x10 > TEMP_WARN_X10;
}
#endif

static void update_leds(bool read_ok, bool sensor_fault, bool can_ok)
{
    static bool s_blink = false;
    s_blink = !s_blink;

    if (sensor_fault) {
        LED_Set(LED_GREEN_PIN, false);
        LED_Set(LED_BLUE_PIN, false);
        LED_Set(LED_RED_PIN, s_blink);
    } else if (temp_is_high()) {
        LED_Set(LED_GREEN_PIN, false);
        LED_Set(LED_BLUE_PIN, false);
        LED_Set(LED_RED_PIN, true);
    } else {
        LED_Set(LED_RED_PIN, false);
        if (read_ok) {
            LED_Toggle(LED_GREEN_PIN);
        }
        if (can_ok) {
            LED_Toggle(LED_BLUE_PIN);
        } else {
            LED_Set(LED_BLUE_PIN, false);
        }
    }
}

#if APP_USE_CAN
volatile CAN_Status_t g_can_status  = CAN_OK;  /* kết quả gửi CAN gần nhất */
volatile uint32_t     g_can_tx_ok   = 0U;      /* số khung gửi thành công   */
volatile uint32_t     g_can_tx_fail = 0U;      /* số khung gửi thất bại     */

#if APP_USE_UART
static void put_hex2(uint8_t v)
{
    static const char hx[] = "0123456789ABCDEF";
    UART_PutChar(hx[v >> 4]);
    UART_PutChar(hx[v & 0xFU]);
}
#endif

/* Gửi khung 0x100 tới ESP32-S3. Khi DHT11 lỗi, B0/B1 giữ giá trị đúng gần nhất.
 * In kết quả ra terminal:
 *   CAN TX OK  ID=0x100 [1C 36 00 00 0E 09 00] alive=14 | ok=15 loi=0
 *   CAN TX LOI: khong co nut nao ACK ... | TEC=8 REC=0 ACK_ERR=1 trang thai=error active | ok=15 loi=1
 * Khung gửi thành công nghĩa là đã có ít nhất một nút (ESP32-S3) ACK. */
static void send_status(DHT_Status_t st)
{
    uint8_t warn = temp_is_high() ? WARN_TEMP_HIGH : WARN_NONE;
    g_can_status = CAN_SendStatus(g_temp_c, g_temp_dec, g_hum_rh, g_hum_dec,
                                  (uint8_t)st, warn);

    if (g_can_status == CAN_OK) {
        g_can_tx_ok++;
        LED_Toggle(LED_BLUE_PIN);                /* nháy xanh dương: CAN OK */
    } else {
        g_can_tx_fail++;
        LED_Set(LED_BLUE_PIN, false);
    }

#if APP_USE_UART
    CAN_Diag_t dg;
    CAN_GetDiag(&dg);

    if (g_can_status == CAN_OK) {
        const uint8_t b[CAN_DLC_STATUS] = { g_temp_c, g_hum_rh, (uint8_t)st, warn,
                                            dg.last_alive, g_temp_dec, g_hum_dec };
        UART_PutString("CAN TX OK  ID=0x100 [");
        for (uint32_t i = 0U; i < CAN_DLC_STATUS; i++) {
            put_hex2(b[i]);
            if (i < (CAN_DLC_STATUS - 1U)) { UART_PutChar(' '); }
        }
        UART_PutString("] alive=");
        UART_PutUint(dg.last_alive);
    } else {
        static const char *const msg[] = {
            "OK", "khoi tao loi", "MB0 dang ban (khung truoc chua gui xong)",
            "khong co nut nao ACK (ESP32 chua chay? sai toc do? day CANH/CANL?)"
        };
        static const char *const fc[] = { "error active", "error passive", "bus off", "bus off" };
        UART_PutString("CAN TX LOI: ");
        UART_PutString(msg[g_can_status]);
        UART_PutString(" | TEC=");
        UART_PutUint(dg.tec);
        UART_PutString(" REC=");
        UART_PutUint(dg.rec);
        UART_PutString(" ACK_ERR=");
        UART_PutUint(dg.ack_err);
        UART_PutString(" trang thai=");
        UART_PutString(fc[dg.fltconf & 3U]);
    }
    UART_PutString(" | ok=");
    UART_PutUint(g_can_tx_ok);
    UART_PutString(" loi=");
    UART_PutUint(g_can_tx_fail);
    UART_PutString("\r\n");
#endif
}
#endif /* APP_USE_CAN */

#if APP_USE_UART
/* Ví dụ: "Nhiet do: 27.0 C | Do am: 61 %" */
static void print_reading(const DHT11_Data_t *d)
{
    UART_PutString("Nhiet do: ");
    UART_PutUint(d->temp_int);
    UART_PutChar('.');
    UART_PutUint(d->temp_dec);
    UART_PutString(" C | Do am: ");
    UART_PutUint(d->hum_int);
    UART_PutChar('.');
    UART_PutUint(d->hum_dec);
    UART_PutString(" %");
    if (temp_is_high()) {
        UART_PutString(" | CANH BAO: nhiet do > 30.0 C");
    }
    UART_PutString("\r\n");
}

/* Ví dụ: "LOI: Khong doc duoc DHT11 - cam bien khong phan hoi (kiem tra day noi, nguon, dien tro keo len) [lan 2]" */
static void print_error(DHT_Status_t st, uint8_t err_cnt)
{
    static const char *const msg[] = {
        "OK",
        "cam bien khong phan hoi (kiem tra day noi, nguon, dien tro keo len)",
        "mat tin hieu khi dang doc du lieu (day long hoac nhieu)",
        "du lieu sai checksum (nhieu tren duong day)"
    };

    UART_PutString("LOI: Khong doc duoc DHT11 - ");
    UART_PutString(((uint32_t)st < 4U) ? msg[st] : "loi khong xac dinh");
    UART_PutString(" [lan ");
    UART_PutUint(err_cnt);
    UART_PutString("]\r\n");
}
#endif /* APP_USE_UART */

int main(void)
{
    DHT11_Data_t data;
    DHT_Status_t st;
    uint8_t      err_cnt = 0U;

    /* Khởi tạo hệ thống: Clock, GPIO, timer us, LED, FlexCAN */
    Clock_Init();
    Timer_Init();
    LED_Init();
    DHT11_Init();
#if APP_USE_UART
    UART_Init();
    UART_PutString("\r\n=== S32K144 - DHT11 ===\r\n");
#endif
#if APP_USE_CAN
    g_can_status = CAN_Init();
    if (g_can_status != CAN_OK) {
        /* Không vào/ra được freeze: báo lỗi và dừng (LED đỏ) */
        LED_Set(LED_RED_PIN, true);
#if APP_USE_UART
        UART_PutString("LOI CAN: khoi tao FlexCAN that bai\r\n");
#endif
        for (;;) { }
    }
#endif

    /* Chờ DHT11 ổn định sau khi cấp nguồn */
    Timer_DelayMs(DHT_SETTLE_MS);

    for (;;) {
    	bool can_ok = false;
        st = DHT11_Read(&data);
        g_last_status = st;

        if (st == DHT_OK) {
            err_cnt = 0U;
            g_temp_c   = data.temp_int;
            g_temp_dec = data.temp_dec;
            g_hum_rh   = data.hum_int;
            g_hum_dec  = data.hum_dec;
            g_read_count++;
#if APP_USE_UART
            print_reading(&data);
#endif
#if APP_USE_CAN
            send_status(DHT_OK);
#endif
            LED_Set(LED_RED_PIN, false);
            LED_Toggle(LED_GREEN_PIN);           /* nháy xanh: đang chạy tốt */
        } else {
            if (err_cnt < 255U) {
                err_cnt++;
            }
#if APP_USE_UART
            print_error(st, err_cnt);
#endif
            if (err_cnt >= ERR_THRESHOLD) {
#if APP_USE_CAN
                send_status(st);                 /* gửi mã lỗi qua CAN */
#endif
                LED_Set(LED_GREEN_PIN, false);
                LED_Set(LED_RED_PIN, true);      /* đỏ: cảm biến lỗi */
            }
        }

        g_err_cnt = err_cnt;
        update_leds(st == DHT_OK, err_cnt >= ERR_THRESHOLD, can_ok);
        Timer_DelayMs(READ_PERIOD_MS);
    }
}
