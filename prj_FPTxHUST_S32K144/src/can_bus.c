/*
 * can_bus.c - FlexCAN0 theo lưu đồ CAN_Init() và CAN_SendStatus()
 *
 * Clock CAN: SOSCDIV2 = 8 MHz (CLKSRC = 0)
 * CTRL1 = 0x00DB0006: PRESDIV 0, RJW 3, PSEG1 3, PSEG2 3, PROPSEG 6
 *   1 bit = SYNC 1 + PROP 7 + PSEG1 4 + PSEG2 4 = 16 tq
 *   8 MHz / 16 = 500 kbit/s, điểm lấy mẫu 75 %
 * MCR = 0x5000001F: FRZ = 1, HALT = 1, MAXMB = 31 (32 message buffer)
 *
 * Cần Timer_Init() chạy trước CAN_Init() (dùng cho các timeout).
 */
#include <stdbool.h>
#include "board.h"
#include "timer_us.h"
#include "can_bus.h"
#include "can_frames.h"

#if APP_USE_CAN

#define TX_MB                0U
#define MB_WORDS             4U            /* 4 word / MB (payload 8 byte)  */
#define MB_CODE_TX_INACTIVE  0x8UL
#define MB_CODE_TX_DATA      0xCUL
#define CS_CODE(x)           (((uint32_t)(x) & 0xFUL) << 24)
#define CS_GET_CODE(cs)      (((cs) >> 24) & 0xFUL)
#define CS_SRR               (1UL << 22)
#define CS_DLC(x)            (((uint32_t)(x) & 0xFUL) << 16)

#define CAN_MCR_VALUE        0x5000001FUL
#define CAN_CTRL1_VALUE      0x00DB0006UL

#define FRZ_TIMEOUT_US       1000U         /* lưu đồ: >= 360 us             */
#define TX_TIMEOUT_US        5000U         /* lưu đồ: chờ tối đa 5 ms       */

static uint8_t s_alive_cnt = 0U;
static uint8_t s_last_alive = 0U;

/* Chờ (CAN0->MCR & mask) == value, tối đa timeout_us. */
static bool wait_mcr(uint32_t mask, uint32_t value, uint32_t timeout_us)
{
    uint32_t start = Timer_Now();
    while ((CAN0->MCR & mask) != value) {
        if ((Timer_Now() - start) > (timeout_us * TIMER_TICKS_PER_US)) {
            return false;
        }
    }
    return true;
}

CAN_Status_t CAN_Init(void)
{
    uint32_t i;

    /* 1. Chân CAN0: bật clock PORTE, PTE4 = CAN0_RX, PTE5 = CAN0_TX (ALT5) */
    PCC->PCCn[CAN_PCC_PORT_INDEX] |= PCC_PCCn_CGC_MASK;
    CAN_PORT->PCR[CAN_RX_PIN] = PORT_PCR_MUX(CAN_PIN_MUX);
    CAN_PORT->PCR[CAN_TX_PIN] = PORT_PCR_MUX(CAN_PIN_MUX);

    /* 2. Cấp clock, chọn nguồn: MDIS = 1 rồi CLKSRC = 0 (SOSC 8 MHz) */
    PCC->PCCn[PCC_FlexCAN0_INDEX] |= PCC_PCCn_CGC_MASK;
    CAN0->MCR |= CAN_MCR_MDIS_MASK;
    CAN0->CTRL1 &= ~CAN_CTRL1_CLKSRC_MASK;

    /* 3. Bật module, yêu cầu vào freeze: FRZ = 1, HALT = 1, MDIS = 0 */
    CAN0->MCR = (CAN0->MCR | CAN_MCR_FRZ_MASK | CAN_MCR_HALT_MASK) & ~CAN_MCR_MDIS_MASK;

    /* 4. Chờ FRZACK = 1 */
    if (!wait_mcr(CAN_MCR_FRZACK_MASK, CAN_MCR_FRZACK_MASK, FRZ_TIMEOUT_US)) {
        return CAN_ERR_INIT;
    }

    /* 5. MCR = 0x5000001F: FRZ, HALT, 32 MB */
    CAN0->MCR = CAN_MCR_VALUE;

    /* 6. CTRL1 = 0x00DB0006: 500 kbit/s, 16 tq mỗi bit */
    CAN0->CTRL1 = CAN_CTRL1_VALUE;

    /* 7. Xoá RAM message buffer, MB0 làm TX: CODE = INACTIVE */
    for (i = 0U; i < CAN_RAMn_COUNT; i++) {
        CAN0->RAMn[i] = 0U;
    }
    for (i = 0U; i < CAN_RXIMR_COUNT; i++) {
        CAN0->RXIMR[i] = 0xFFFFFFFFUL;
    }
    CAN0->RXMGMASK = 0x1FFFFFFFUL;
    CAN0->RAMn[TX_MB * MB_WORDS] = CS_CODE(MB_CODE_TX_INACTIVE);

    /* 8. Thoát freeze: HALT = 0, FRZ = 0 */
    CAN0->MCR &= ~(CAN_MCR_HALT_MASK | CAN_MCR_FRZ_MASK);

    /* 9. Chờ FRZACK = 0 và NOTRDY = 0 */
    if (!wait_mcr(CAN_MCR_FRZACK_MASK | CAN_MCR_NOTRDY_MASK, 0U, FRZ_TIMEOUT_US)) {
        return CAN_ERR_INIT;
    }
    return CAN_OK;
}

CAN_Status_t CAN_SendStatus(uint8_t temp_c, uint8_t temp_dec,
                            uint8_t hum_rh, uint8_t hum_dec,
                            uint8_t status, uint8_t warning)
{
    volatile uint32_t *mb = &CAN0->RAMn[TX_MB * MB_WORDS];

    /* 1. Đóng gói 7 byte (5 byte theo lưu đồ + 2 byte phần thập phân) */
    uint8_t d[CAN_DLC_STATUS];
    d[0] = temp_c;
    d[1] = hum_rh;
    d[2] = status;
    d[3] = warning;
    d[4] = s_alive_cnt++;
    s_last_alive = d[4];
    d[5] = temp_dec;
    d[6] = hum_dec;

    /* 2. MB0 rảnh? (CODE = INACTIVE) */
    if (CS_GET_CODE(mb[0]) != MB_CODE_TX_INACTIVE) {
        return CAN_BUSY;
    }

    /* 3. Xoá cờ IFLAG1 bit 0 (ghi 1 để xoá) */
    CAN0->IFLAG1 = 1UL << TX_MB;

    /* 4. Word 1: ID chuẩn 0x100 << 18 */
    mb[1] = ((uint32_t)CAN_ID_STATUS & 0x7FFUL) << 18;

    /* 5. Word 2, 3: dữ liệu, byte 0 ở bit 31-24 */
    mb[2] = ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16)
          | ((uint32_t)d[2] << 8)  |  (uint32_t)d[3];
    mb[3] = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16)
          | ((uint32_t)d[6] << 8);

    /* 6. Word 0 ghi sau cùng: CODE = 0xC, DLC = 7 -> kích hoạt gửi */
    mb[0] = CS_CODE(MB_CODE_TX_DATA) | CS_SRR | CS_DLC(CAN_DLC_STATUS);

    /* 7. Chờ IFLAG1 bit 0 = 1, tối đa 5 ms */
    uint32_t start = Timer_Now();
    while (!(CAN0->IFLAG1 & (1UL << TX_MB))) {
        if ((Timer_Now() - start) > (TX_TIMEOUT_US * TIMER_TICKS_PER_US)) {
            /* Không nút nào ACK: huỷ khung (MCR.AEN = 0 nên ghi thẳng INACTIVE) */
            mb[0] = CS_CODE(MB_CODE_TX_INACTIVE);
            return CAN_ERR_TX;
        }
    }

    /* 8. Xoá cờ IFLAG1 bit 0 */
    CAN0->IFLAG1 = 1UL << TX_MB;
    return CAN_OK;
}

void CAN_GetDiag(CAN_Diag_t *d)
{
    uint32_t ecr  = CAN0->ECR;
    uint32_t esr1 = CAN0->ESR1;          /* đọc ESR1 xoá các bit lỗi */

    d->last_alive = s_last_alive;
    d->tec        = (uint8_t)((ecr & CAN_ECR_TXERRCNT_MASK) >> CAN_ECR_TXERRCNT_SHIFT);
    d->rec        = (uint8_t)((ecr & CAN_ECR_RXERRCNT_MASK) >> CAN_ECR_RXERRCNT_SHIFT);
    d->fltconf    = (uint8_t)((esr1 & CAN_ESR1_FLTCONF_MASK) >> CAN_ESR1_FLTCONF_SHIFT);
    d->ack_err    = (esr1 & CAN_ESR1_ACKERR_MASK) ? 1U : 0U;
}

#endif /* APP_USE_CAN */
