/**
 * @file    sdio_sd.c
 * @brief   SDIO SD 卡驱动 (HAL 库实现, 4 位模式, 轮询方式)
 *
 * 引脚映射 (AF12):
 *   PC8  - SDIO_D0
 *   PC9  - SDIO_D1
 *   PC10 - SDIO_D2
 *   PC11 - SDIO_D3
 *   PC12 - SDIO_CK
 *   PD2  - SDIO_CMD
 */

#include "sdio_sd.h"
#include "stm32f4xx_hal.h"
#include "ff.h"          /* BYTE, UINT, LBA_t 等 FATFS 基础类型 */
#include "diskio.h"      /* CTRL_SYNC, GET_SECTOR_COUNT 等 ioctl 命令宏 */
#include "sd_bus.h"      /* SDIO 总线互斥（固件写卡 vs USB MSC 读卡） */
#include <string.h>

/* 任务上下文获取总线的最长等待（ms）。 */
#define SD_BUS_LOCK_TIMEOUT_MS 250u

/*==========================================================================*/
/* 本地变量                                                                  */
/*==========================================================================*/

static SD_HandleTypeDef  s_sd_handle;       /* HAL SD 句柄         */
static SD_CardInfo_t     s_sd_card_info;     /* 缓存卡片信息        */
static volatile uint8_t  s_sd_initialized = 0;

/*==========================================================================*/
/* HAL MSP 回调 —— 配置 GPIO、时钟、DMA                                     */
/*==========================================================================*/

/**
 * @brief  SDIO MSP 初始化 (HAL 库自动调用)
 * @note   配置 SDIO 所需的 GPIO 引脚和时钟，仅使用轮询模式（无 DMA）
 */
void HAL_SD_MspInit(SD_HandleTypeDef *hsd)
{
    GPIO_InitTypeDef gpio = {0};

    /* 使能 SDIO 时钟 */
    __HAL_RCC_SDIO_CLK_ENABLE();

    /* 使能 GPIO 时钟 */
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    /* PC8..PC11 = SDIO_D0..D3：4 位数据线必须上拉，否则悬空会导致 CRC 错误
     * 甚至数据相位停滞（在 USB 中断里执行时会表现为整机假死）。
     * PC12 = SDIO_CK 由主机驱动，不需上拉。 */
    gpio.Pin       = GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 | GPIO_PIN_11;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF12_SDIO;
    HAL_GPIO_Init(GPIOC, &gpio);

    gpio.Pin       = GPIO_PIN_12;
    gpio.Pull      = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOC, &gpio);

    /* PD2(SDIO_CMD) */
    gpio.Pin       = GPIO_PIN_2;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF12_SDIO;
    HAL_GPIO_Init(GPIOD, &gpio);

    /* SDIO 中断 (仅用于卡检测及命令响应超时, 轮询模式仍需启用) */
    HAL_NVIC_SetPriority(SDIO_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(SDIO_IRQn);
}

/*==========================================================================*/
/* SDIO 中断处理 (轮询模式下 HAL 内部使用)                                    */
/*==========================================================================*/

void SDIO_IRQHandler(void)
{
    HAL_SD_IRQHandler(&s_sd_handle);
}

/*==========================================================================*/
/* 公开 API                                                                  */
/*==========================================================================*/

SD_Result_t SD_Init(void)
{
    HAL_StatusTypeDef hal_status;

    if (s_sd_initialized) {
        return SD_OK;   /* 已初始化 */
    }

    memset(&s_sd_handle, 0, sizeof(s_sd_handle));
    s_sd_handle.Instance = SDIO;

    /* SDIO 初始化参数:
     *   ClockEdge:       SDIO_CLOCK_EDGE_RISING
     *   ClockBypass:     SDIO_CLOCK_BYPASS_DISABLE
     *   ClockPowerSave:  SDIO_CLOCK_POWER_SAVE_DISABLE
     *   BusWide:         SDIO_BUS_WIDE_1B    (初始化时用 1 位, 成功后切到 4 位)
     *   HardwareFlowControl: SDIO_HARDWARE_FLOW_CONTROL_DISABLE
     *   ClockDiv:        118  (约 400 kHz, 适配 SD 卡初始化低速要求)
     */
    s_sd_handle.Init.ClockEdge           = SDIO_CLOCK_EDGE_RISING;
    s_sd_handle.Init.ClockBypass         = SDIO_CLOCK_BYPASS_DISABLE;
    s_sd_handle.Init.ClockPowerSave      = SDIO_CLOCK_POWER_SAVE_DISABLE;
    s_sd_handle.Init.BusWide             = SDIO_BUS_WIDE_1B;
    s_sd_handle.Init.HardwareFlowControl = SDIO_HARDWARE_FLOW_CONTROL_DISABLE;
    /* 目标工作时钟 48/(2+2)=12 MHz；识别阶段 HAL 内部固定用 400 kHz，
     * 识别完成后本值自动生效。 */
    s_sd_handle.Init.ClockDiv            = 2;

    hal_status = HAL_SD_Init(&s_sd_handle);
    if (hal_status != HAL_OK) {
        return SD_ERROR;
    }

    /* 切到 4 位：卡侧 ACMD6 + SDIO 外设侧同时置 4 位，二者必须成对。
     * 之后严禁再调用 HAL_SD_InitCard——其内部 CMD0 会把卡复位回 1 位，
     * 造成“控制器 4 位 / 卡 1 位”错配，命令能过但数据块读写全部失败。 */
    hal_status = HAL_SD_ConfigWideBusOperation(&s_sd_handle, SDIO_BUS_WIDE_4B);
    if (hal_status != HAL_OK) {
        return SD_ERROR;
    }

    /* 读取卡片信息 */
    HAL_SD_CardInfoTypeDef hal_info;
    hal_status = HAL_SD_GetCardInfo(&s_sd_handle, &hal_info);
    if (hal_status != HAL_OK) {
        return SD_ERROR;
    }

    /* 缓存到本地结构 */
    s_sd_card_info.CardType     = hal_info.CardType;
    s_sd_card_info.CardVersion  = hal_info.CardVersion;
    s_sd_card_info.Class        = hal_info.Class;
    s_sd_card_info.RelCardAdd   = hal_info.RelCardAdd;
    s_sd_card_info.BlockNbr     = hal_info.BlockNbr;
    s_sd_card_info.BlockSize    = hal_info.BlockSize;
    s_sd_card_info.LogBlockNbr  = hal_info.LogBlockNbr;
    s_sd_card_info.LogBlockSize = hal_info.LogBlockSize;

    s_sd_initialized = 1;
    return SD_OK;
}

SD_Result_t SD_ReadBlocks(uint32_t sector, uint8_t *buff, uint32_t count)
{
    HAL_StatusTypeDef hal_status;

    if (!s_sd_initialized) return SD_ERROR;

    /* 使用轮询模式读取 (FATFS 需要同步操作) */
    hal_status = HAL_SD_ReadBlocks(&s_sd_handle, buff, sector, count, 5000);
    if (hal_status != HAL_OK) {
        return (hal_status == HAL_TIMEOUT) ? SD_TIMEOUT : SD_ERROR;
    }
    return SD_OK;
}

SD_Result_t SD_WriteBlocks(uint32_t sector, const uint8_t *buff, uint32_t count)
{
    HAL_StatusTypeDef hal_status;

    if (!s_sd_initialized) return SD_ERROR;

    /* 使用轮询模式写入 */
    hal_status = HAL_SD_WriteBlocks(&s_sd_handle, (uint8_t *)buff, sector, count, 5000);
    if (hal_status != HAL_OK) {
        return (hal_status == HAL_TIMEOUT) ? SD_TIMEOUT : SD_ERROR;
    }

    /* 轮询写入返回仅代表数据段结束，卡内部仍在编程(DAT0 busy)。
     * 必须等卡回到 TRANSFER，否则紧跟其后的读命令会因卡无响应而失败。 */
    uint32_t t0 = HAL_GetTick();
    while (HAL_SD_GetCardState(&s_sd_handle) != HAL_SD_CARD_TRANSFER) {
        if ((HAL_GetTick() - t0) > 1000u) {
            return SD_TIMEOUT;
        }
    }
    return SD_OK;
}

SD_Result_t SD_GetStatus(void)
{
    if (!s_sd_initialized) return SD_ERROR;

    HAL_SD_StateTypeDef state = HAL_SD_GetState(&s_sd_handle);
    switch (state) {
    case HAL_SD_STATE_READY:
    case HAL_SD_STATE_TRANSFER:
        return SD_OK;
    case HAL_SD_STATE_BUSY:
    case HAL_SD_STATE_PROGRAMMING:
    case HAL_SD_STATE_RECEIVING:
        return SD_BUSY;
    case HAL_SD_STATE_TIMEOUT:
        return SD_TIMEOUT;
    default:
        return SD_ERROR;
    }
}

SD_Result_t SD_GetCardInfo(SD_CardInfo_t *info)
{
    if (!info) return SD_ERROR;
    if (!s_sd_initialized) return SD_ERROR;

    memcpy(info, &s_sd_card_info, sizeof(SD_CardInfo_t));
    return SD_OK;
}

/*==========================================================================*/
/* FATFS diskio 胶合: MMC_disk_* 函数                                        */
/*   storage.h 中声明的 MMC_disk_* 实现在此                                  */
/*   返回值: 0 = 成功, 非 0 = 失败                                           */
/*==========================================================================*/

#include "storage.h"

int MMC_disk_status(void)
{
    if (!s_sd_initialized) return 1;
    return (SD_GetStatus() == SD_OK) ? 0 : 1;
}

int MMC_disk_initialize(void)
{
    return (SD_Init() == SD_OK) ? 0 : 1;
}

int MMC_disk_read(uint8_t *buff, uint32_t sector, unsigned int count)
{
    int ok;
    if (!sd_bus_take(SD_BUS_LOCK_TIMEOUT_MS)) return 1;
    ok = (SD_ReadBlocks(sector, buff, count) == SD_OK) ? 0 : 1;
    sd_bus_give();
    return ok;
}

int MMC_disk_write(const uint8_t *buff, uint32_t sector, unsigned int count)
{
    int ok;
    if (!sd_bus_take(SD_BUS_LOCK_TIMEOUT_MS)) return 1;
    ok = (SD_WriteBlocks(sector, (uint8_t *)buff, count) == SD_OK) ? 0 : 1;
    sd_bus_give();
    return ok;
}

int MMC_disk_ioctl(uint8_t cmd, void *buff)
{
    HAL_SD_CardInfoTypeDef hal_info;
    uint32_t *p = (uint32_t *)buff;
    int ret = 1;   /* 默认: 不支持/失败 */

    if (!s_sd_initialized) return 1;

    switch (cmd) {
    case CTRL_SYNC:
        /* 确保数据已写入 */
        ret = 0;   /* 轮询模式下无缓存, 直接返回成功 */
        break;

    case GET_SECTOR_COUNT:
        if (HAL_SD_GetCardInfo(&s_sd_handle, &hal_info) == HAL_OK) {
            *p = hal_info.LogBlockNbr;
            ret = 0;
        }
        break;

    case GET_SECTOR_SIZE:
        if (HAL_SD_GetCardInfo(&s_sd_handle, &hal_info) == HAL_OK) {
            *p = hal_info.LogBlockSize;
            ret = 0;
        }
        break;

    case GET_BLOCK_SIZE:
        /* SD 卡的擦除块大小通常为 512 字节或更多, 返回 1 表示以扇区为单位 */
        *p = 1;
        ret = 0;
        break;

    case CTRL_TRIM:
        /* 不支持 TRIM, 返回成功表示无操作 */
        ret = 0;
        break;

    default:
        break;
    }

    return ret;
}
