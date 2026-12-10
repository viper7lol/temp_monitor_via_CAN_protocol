#ifndef CAN_BUS_H
#define CAN_BUS_H

#include <stdint.h>

/* Mã trả về của các hàm CAN (theo lưu đồ CAN_Init / CAN_SendStatus) */
typedef enum {
    CAN_OK       = 0,
    CAN_ERR_INIT = 1,   /* không vào/ra được freeze mode              */
    CAN_BUSY     = 2,   /* MB0 còn đang gửi khung trước               */
    CAN_ERR_TX   = 3    /* gửi quá 5 ms không xong (không nút nào ACK) */
} CAN_Status_t;

/* FlexCAN0, 500 kbit/s, PTE4 = RX, PTE5 = TX, MB0 dùng để gửi */
CAN_Status_t CAN_Init(void);

/* Gửi khung trạng thái ID 0x100, DLC 7 (bố cục trong can_frames.h).
   alive_cnt tự tăng bên trong mỗi lần gọi. */
CAN_Status_t CAN_SendStatus(uint8_t temp_c, uint8_t temp_dec,
                            uint8_t hum_rh, uint8_t hum_dec,
                            uint8_t status, uint8_t warning);

/* Thông tin chẩn đoán, để in ra terminal */
typedef struct {
    uint8_t  last_alive;    /* alive_cnt của khung vừa gửi                  */
    uint8_t  tec;           /* bộ đếm lỗi phát (Transmit Error Counter)     */
    uint8_t  rec;           /* bộ đếm lỗi thu                               */
    uint8_t  fltconf;       /* 0 error active, 1 error passive, 2-3 bus off */
    uint8_t  ack_err;       /* 1 = có lỗi ACK kể từ lần đọc trước           */
} CAN_Diag_t;

void CAN_GetDiag(CAN_Diag_t *d);

#endif
