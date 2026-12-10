#include "io.h"
#include "timesync.h"
#include "swo.h"
#include <EEPROM.h>

static uint32_t s_local_timestamp_base = 0;
static uint32_t s_local_base_tick_ms = 0;

static uint32_t TimeSync_NowTimestamp(void)
{
    uint32_t elapsed_s;
    uint32_t base_tick;
    uint32_t base_ts;

    /* 进入临界区，防止在读取过程中被 TimeSync_SetLocalTimestamp 打断导致数据不一致 */
    taskENTER_CRITICAL();
    base_tick = s_local_base_tick_ms;
    base_ts = s_local_timestamp_base;
    taskEXIT_CRITICAL();

    /* 耗时计算放在临界区外，降低系统中断延迟 */
    elapsed_s = (HAL_GetTick() - base_tick) / 1000U;
    return base_ts + elapsed_s;
}

void TimeSync_Init(uint32_t initial_timestamp)
{
	s_local_timestamp_base = initial_timestamp;
	s_local_base_tick_ms = HAL_GetTick();
}

void TimeSync_SetLocalTimestamp(uint32_t timestamp)
{
    /* 替换原有的 __get_PRIMASK / __disable_irq / __enable_irq 逻辑 */
    taskENTER_CRITICAL();
    s_local_timestamp_base = timestamp;
    s_local_base_tick_ms = HAL_GetTick();
    taskEXIT_CRITICAL();
}

uint32_t TimeSync_GetLocalTimestamp(void)
{
	return TimeSync_NowTimestamp();
}

void TimeSync_OnTimeRequest(uint8_t mode)
{
	(void)mode;
	char payload[MAX_DATA_LEN + 1] = {0};
	uint32_t now_ts = TimeSync_GetLocalTimestamp();
	int written = snprintf(payload, sizeof(payload), "T:%lu", (unsigned long)now_ts);
	if ((written <= 0) || (written > MAX_DATA_LEN))
	{
		return;
	}
	io_SendPacket(CMD_TIME_DATA, (const uint8_t *)payload, (uint16_t)written);
}

void TimeSync_OnTimeData(uint32_t peer_timestamp)
{
	TimeSync_SetLocalTimestamp(peer_timestamp);
	TimeSync_SaveToRtcCounter(peer_timestamp);  /* 写入 RTC，硬件持续走时 */
	TimeSync_SaveToStorage();                    /* 写入 EEPROM，掉电快照兜底 */
}

void TimeSync_SaveToRtcCounter(uint32_t timestamp)
{
    RTC_SetUnixTimestamp(timestamp);
}

void time_sync(void)
{
    uint32_t boot_ts = 0UL;

    /* 1) 优先从 RTC 读取 —— 只要备份域未掉电，RTC 一直在走 */
    if (RTC_IsTimeValid())
    {
        uint32_t rtc_ts = RTC_GetUnixTimestamp();
        Log.print("TimeSync: RTC raw timestamp = ");
        Log.println(rtc_ts);

        /* 合理性校验：RTC 复位值（约 2000-01-01）或明显异常值一律拒绝 */
        if (rtc_ts > 1577836800UL)  /* 2020-01-01 00:00:00 UTC */
        {
            boot_ts = rtc_ts;
            Log.print("TimeSync: restored from RTC -> ");
            Log.println(boot_ts);
        }
        else
        {
            Log.println("TimeSync: RTC timestamp out of range, ignored");
        }
    }

    /* 2) RTC 无效时回退到 EEPROM（上次 UART 同步时写入的快照） */
    if (boot_ts == 0UL)
    {
        boot_ts = TimeSync_LoadFromStorage();
        if (boot_ts != 0UL)
        {
            Log.print("TimeSync: restored from EEPROM -> ");
            Log.println(boot_ts);
            /* EEPROM 值回写到 RTC，此后 RTC 持续走时 */
            RTC_SetUnixTimestamp(boot_ts);
        }
    }

    /* 3) 都没有 → 编译时默认值 */
    if (boot_ts == 0UL)
    {
        boot_ts = 1711788888UL;
        Log.println("TimeSync: using default timestamp (no RTC / EEPROM)");
    }

    TimeSync_Init(boot_ts);
    TimeSync_StartShowTask(2, 512, 1000U);
}
#define TIMESTAMP_STORAGE_MAGIC     0x5453494DUL   // "STIM"
#define EEPROM_ADDR_STORAGE         0

// 时间戳合理性校验范围（UTC 秒），用于过滤全 FF、乱码等明显异常值
#define MIN_VALID_TIMESTAMP         1577836800UL   // 2020-01-01 00:00:00 UTC
#define MAX_VALID_TIMESTAMP         4102444800UL   // 2100-01-01 00:00:00 UTC

/**
 * @brief  EEPROM 存储结构体（12 字节，单次原子写入）
 * @note   packed 确保无平台填充字节，跨平台兼容
 */
struct __attribute__((packed)) TimestampStorage {
    uint32_t magic;      // 魔数 0x5453494DUL
    uint32_t timestamp;  // UTC 时间戳
    uint32_t crc;        // CRC32，校验覆盖 magic + timestamp
};

/**
 * @brief
 * @param  data 数据指针
 * @param  len  数据长度（字节）
 * @return
 */
static uint32_t crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFUL;
    while (len--) {
        crc ^= *p++;
        for (uint8_t i = 0; i < 8; i++) {
            if (crc & 1UL)
                crc = (crc >> 1) ^ 0xEDB88320UL;
            else
                crc >>= 1;
        }
    }
    return crc ^ 0xFFFFFFFFUL;
}

/**
 * @brief  缓冲写入任意结构体，最后只 flush 一次
 * @note   直接 EEPROM.put() 会逐字节触发 eeprom_buffer_flush()，
 *         即每个字节一次扇区擦除+整块编程（~200-400ms），12 字节需数秒。
 *         先 fill 保留原有内容，再写缓冲，最后整块只擦写一次。
 */
static void eeprom_write_struct(uint32_t addr, const void *data, size_t len)
{
    eeprom_buffer_fill();
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; ++i) {
        eeprom_buffered_write_byte(addr + i, p[i]);
    }
    eeprom_buffer_flush();
}

/**
 * @brief  将当前本地时间戳保存到 EEPROM（固定存储），掉电不丢失
 * @note
 * 
 * @warning
 * 
 */
void TimeSync_SaveToStorage(void)
{
    TimestampStorage storage;
    storage.magic     = TIMESTAMP_STORAGE_MAGIC;
    storage.timestamp = TimeSync_GetLocalTimestamp();
    // CRC 校验覆盖 magic(4 字节) + timestamp(4 字节)，不包含 crc 自身
    storage.crc       = crc32(&storage, 8);

    eeprom_write_struct(EEPROM_ADDR_STORAGE, &storage, sizeof(storage));

    Log.print("TimeSync: timestamp saved to EEPROM -> ");
    Log.println(storage.timestamp);
}

/**
 * @brief  从 EEPROM 读取之前保存的时间戳
 * @return
 */
uint32_t TimeSync_LoadFromStorage(void)
{
    TimestampStorage storage;

    EEPROM.get(EEPROM_ADDR_STORAGE, storage);
    if (storage.magic != TIMESTAMP_STORAGE_MAGIC) {
        Log.println("TimeSync: no valid timestamp in EEPROM (bad magic)");
        return 0UL;
    }

    if (storage.timestamp < MIN_VALID_TIMESTAMP ||
        storage.timestamp > MAX_VALID_TIMESTAMP) {
        Log.print("TimeSync: timestamp out of range -> ");
        Log.println(storage.timestamp);
        return 0UL;
    }
    uint32_t expected_crc = crc32(&storage, 8);
    if (expected_crc != storage.crc) {
        Log.println("TimeSync: CRC mismatch, data corrupted");
        return 0UL;
    }

    Log.print("TimeSync: timestamp loaded from EEPROM -> ");
    Log.println(storage.timestamp);
    return storage.timestamp;
}

/**
 * @brief  查询 EEPROM 中是否存有有效时间（魔数 + CRC32 + 合理性 三重校验）
 * @return
 */
bool TimeSync_HasStoredTimestamp(void)
{
    TimestampStorage storage;

    EEPROM.get(EEPROM_ADDR_STORAGE, storage);

    /* 魔数校验 */
    if (storage.magic != TIMESTAMP_STORAGE_MAGIC)
        return false;

    /* 合理性校验 */
    if (storage.timestamp < MIN_VALID_TIMESTAMP ||
        storage.timestamp > MAX_VALID_TIMESTAMP)
        return false;

    /* CRC32 校验 */
    uint32_t expected_crc = crc32(&storage, 8);
    if (expected_crc != storage.crc)
        return false;

    return true;
}

/**
 * @brief  清除 EEPROM 中存储的时间（整个结构体清零，魔数/CRC 均失效）
 */
void TimeSync_ClearStorage(void)
{
    TimestampStorage empty = {};
    eeprom_write_struct(EEPROM_ADDR_STORAGE, &empty, sizeof(empty));
    Log.println("TimeSync: EEPROM storage cleared");
}