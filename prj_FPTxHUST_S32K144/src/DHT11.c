
#include <stdbool.h>
#include "board.h"
#include "timer_us.h"
#include "DHT11.h"

/* Thời gian (us) */
#define DHT_START_LOW_MS          20U   /* host kéo LOW >= 18 ms           */
#define DHT_RESP_TIMEOUT_US      100U   /* mỗi pha phản hồi ~80 us         */
#define DHT_BIT_LOW_TIMEOUT_US    80U   /* LOW đầu mỗi bit ~50 us          */
#define DHT_BIT_SAMPLE_US         40U   /* '0' HIGH 26-28 us, '1' HIGH 70 us */
#define DHT_BIT1_TIMEOUT_US       60U   /* phần HIGH còn lại của bit '1'   */

#define DHT_MASK                  (1UL << DHT_PIN)

static inline uint32_t pin_read(void)
{
    return (DHT_GPIO->PDIR >> DHT_PIN) & 1UL;
}

static inline void pin_drive_low(void)
{
    DHT_GPIO->PCOR  = DHT_MASK;
    DHT_GPIO->PDDR |= DHT_MASK;
}

static inline void pin_release(void)
{
    /* Về INPUT: điện trở kéo lên đưa đường dây lên HIGH. Không chủ động
       đẩy HIGH để tránh xung đột khi DHT11 kéo LOW sau 20-40 us. */
    DHT_GPIO->PDDR &= ~DHT_MASK;
}

/* Chờ chân đạt mức 'level'. Trả về false nếu quá timeout_us. */
static bool wait_level(uint32_t level, uint32_t timeout_us)
{
    uint32_t start = Timer_Now();
    uint32_t limit = timeout_us * TIMER_TICKS_PER_US;

    while (pin_read() != level) {
        if ((Timer_Now() - start) > limit) {
            return false;
        }
    }
    return true;
}

static inline uint32_t irq_save_disable(void)
{
    uint32_t primask;
    __asm volatile ("mrs %0, primask\n\tcpsid i" : "=r"(primask) : : "memory");
    return primask;
}

static inline void irq_restore(uint32_t primask)
{
    __asm volatile ("msr primask, %0" : : "r"(primask) : "memory");
}

void DHT11_Init(void)
{
    PCC->PCCn[DHT_PCC_INDEX] |= PCC_PCCn_CGC_MASK;
    DHT_PORT->PCR[DHT_PIN] = PORT_PCR_MUX(1)       /* GPIO                   */
                           | PORT_PCR_PE_MASK      /* bật pull...            */
                           | PORT_PCR_PS_MASK;     /* ...lên (dự phòng)      */
    pin_release();                                 /* nghỉ ở mức HIGH        */
}

DHT_Status_t DHT11_Read(DHT11_Data_t *out)
{
    uint8_t  data[5] = {0, 0, 0, 0, 0};
    uint32_t primask;
    uint32_t i;

    /* 1. Tín hiệu start: kéo LOW 18-20 ms */
    pin_drive_low();
    Timer_DelayMs(DHT_START_LOW_MS);

    /* 2. Nhả chân, chuyển sang INPUT. Từ đây cần định thời chính xác. */
    primask = irq_save_disable();
    pin_release();

    /* 3. Phản hồi: DHT11 kéo LOW (sau 20-40 us), giữ ~80 us */
    if (!wait_level(0U, DHT_RESP_TIMEOUT_US)) { irq_restore(primask); return DHT_ERR_RESPONSE; }
    /* 4. DHT11 kéo HIGH ~80 us */
    if (!wait_level(1U, DHT_RESP_TIMEOUT_US)) { irq_restore(primask); return DHT_ERR_RESPONSE; }
    /* 5. [SỬA] Chờ về LOW: bắt đầu bit đầu tiên */
    if (!wait_level(0U, DHT_RESP_TIMEOUT_US)) { irq_restore(primask); return DHT_ERR_RESPONSE; }

    /* 6. Đọc 40 bit, MSB trước */
    for (i = 0U; i < 40U; i++) {
        /* Chờ hết pha LOW ~50 us */
        if (!wait_level(1U, DHT_BIT_LOW_TIMEOUT_US)) {
            irq_restore(primask);
            return DHT_ERR_TIMEOUT;
        }

        /* Lấy mẫu 40 us sau sườn lên: '0' đã về LOW, '1' vẫn HIGH */
        Timer_DelayUs(DHT_BIT_SAMPLE_US);
        uint32_t bit = pin_read();

        if (bit != 0U) {
            /* [SỬA] chờ bit '1' về LOW có timeout */
            if (!wait_level(0U, DHT_BIT1_TIMEOUT_US)) {
                irq_restore(primask);
                return DHT_ERR_TIMEOUT;
            }
        }

        data[i / 8U] = (uint8_t)((data[i / 8U] << 1) | bit);
    }

    irq_restore(primask);

    /* 7. Checksum: byte 4 = tổng 4 byte đầu (lấy 8 bit thấp) */
    uint8_t sum = (uint8_t)(data[0] + data[1] + data[2] + data[3]);
    if (sum != data[4]) {
        return DHT_ERR_CHECKSUM;
    }

    out->hum_int  = data[0];
    out->hum_dec  = data[1];
    out->temp_int = data[2];
    out->temp_dec = data[3];
    return DHT_OK;
}
