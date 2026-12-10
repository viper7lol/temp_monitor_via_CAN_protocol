#ifndef DHT11_H
#define DHT11_H

#include <stdint.h>

typedef enum {
    DHT_OK           = 0,
    DHT_ERR_RESPONSE = 1,   /* cảm biến không phản hồi tín hiệu start      */
    DHT_ERR_TIMEOUT  = 2,   /* mất đồng bộ khi đọc 40 bit                  */
    DHT_ERR_CHECKSUM = 3    /* byte 4 != tổng 4 byte đầu                    */
} DHT_Status_t;

typedef struct {
    uint8_t hum_int;        /* data[0]: độ ẩm phần nguyên (%RH)            */
    uint8_t hum_dec;        /* data[1]: độ ẩm phần thập phân (thường 0)    */
    uint8_t temp_int;       /* data[2]: nhiệt độ phần nguyên (°C)          */
    uint8_t temp_dec;       /* data[3]: nhiệt độ phần thập phân            */
} DHT11_Data_t;

void         DHT11_Init(void);
DHT_Status_t DHT11_Read(DHT11_Data_t *out);

#endif
