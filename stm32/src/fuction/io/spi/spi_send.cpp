#include "spi.h"
#include <string.h>
#include "FreeRTOS.h"

/* ponytail: static req 避栈溢出，vSpiSendTask 串行消费队列无竞态 */
SpiStatus_t SPI_SendData(const uint8_t *data, uint16_t len, SpiCallback_t callback)
{
    if (data == NULL || len == 0 || len > SPI_BUF_SIZE)
        return SPI_STATUS_ERR_TIMEOUT;

    static SpiRequest_t req;
    memset(&req, 0, sizeof(req));
    req.len         = len;
    req.role        = SPI_ROLE_MASTER_RX;
    req.rx_callback = callback;
    memcpy(req.tx_data, data, len);

    return SPI_SendAsync(&req, pdMS_TO_TICKS(100));
}
