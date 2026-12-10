#ifndef __SDIO_SD_H
#define __SDIO_SD_H

/**
 * @brief  SDIO SD 卡驱动头文件
 * @note   使用 STM32 HAL SD 驱动，4 位 SDIO 模式
 *         引脚映射: PC8-D0, PC9-D1, PC10-D2, PC11-D3, PC12-CK, PD2-CMD (AF12)
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* SD 卡操作返回值 */
typedef enum {
    SD_OK       = 0,
    SD_ERROR    = 1,
    SD_TIMEOUT  = 2,
    SD_BUSY     = 3
} SD_Result_t;

/* SD 卡信息 */
typedef struct {
    uint32_t CardType;          /* 卡片类型 */
    uint32_t CardVersion;       /* 卡片版本 */
    uint32_t Class;             /* 卡片类别 */
    uint32_t RelCardAdd;        /* 相对地址 RCA */
    uint32_t BlockNbr;          /* 总块数 */
    uint32_t BlockSize;         /* 块大小（字节） */
    uint32_t LogBlockNbr;       /* 逻辑块数 */
    uint32_t LogBlockSize;      /* 逻辑块大小（字节） */
} SD_CardInfo_t;

/*==========================================================================*/
/* 底层 SDIO 硬件操作                                                        */
/*==========================================================================*/

/**
 * @brief  初始化 SDIO 外设并检测 SD 卡
 * @return SD_OK 成功，否则失败
 */
SD_Result_t SD_Init(void);

/**
 * @brief  读取数据块
 * @param  sector  起始扇区号 (LBA)
 * @param  buff    数据缓冲区
 * @param  count   块数量
 * @return SD_OK 成功，否则失败
 */
SD_Result_t SD_ReadBlocks(uint32_t sector, uint8_t *buff, uint32_t count);

/**
 * @brief  写入数据块
 * @param  sector  起始扇区号 (LBA)
 * @param  buff    数据缓冲区
 * @param  count   块数量
 * @return SD_OK 成功，否则失败
 */
SD_Result_t SD_WriteBlocks(uint32_t sector, const uint8_t *buff, uint32_t count);

/**
 * @brief  获取 SD 卡当前状态
 * @return SD_OK 就绪，否则失败/未初始化
 */
SD_Result_t SD_GetStatus(void);

/**
 * @brief  获取 SD 卡信息
 * @param  info  输出参数，填充卡片信息
 * @return SD_OK 成功，否则失败
 */
SD_Result_t SD_GetCardInfo(SD_CardInfo_t *info);

#ifdef __cplusplus
}
#endif

#endif /* __SDIO_SD_H */
