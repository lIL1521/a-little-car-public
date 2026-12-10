#ifndef CSV_REPLAY_H
#define CSV_REPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * python-pan CSV 增量回放解析层 (纯 C, 主机可测)
 *
 * - 时间: 只认行内显式偏移 (Z / +HH:MM), 绝不读宿主时区;
 *         本地化统一用固件常量 UTC+8 (timeshow.cpp 的
 *         LOCAL_TIMEZONE_OFFSET_SECONDS), 保证 native 与设备显示一致。
 * - 增量: 分块喂入, 跨块残行保留, 行写完 (遇 '\n') 才回调。
 * - 脏数据: 空行/注释/首行表头忽略; 列数不符/字母或 NaN 非数值/
 *           非法时间/超长行/结尾截断 → 计数跳过, 不污染已解析状态。
 *           未知 events 词元按前向兼容忽略。
 * ================================================================ */

#define CSV_REPLAY_LOCAL_OFFSET_S (8 * 3600) /* 固件本地时区 UTC+8 */
#define CSV_REPLAY_MAX_FIELDS     32
#define CSV_REPLAY_LINE_MAX       320

typedef struct {
    uint32_t t_ms;
    uint32_t dt_ms;
    uint32_t seq;
    int32_t  utc_s;     /* 已按行内偏移换算为 UTC epoch 秒 */
    int32_t  offset_s;  /* 行内显式偏移秒, 缺省 0 */
    float    cmd_x;     /* 左转为正, 直接填 VehicleCmd_t.x */
    float    cmd_y;     /* 前进为正, 直接填 VehicleCmd_t.y */
    float    volt_v[3]; /* motor_a, motor_b, bus */
    float    curr_a[3];
    int32_t  delta_left;  /* 本行 dt_ms 内电机轴计数增量 */
    int32_t  delta_right;
    bool     volt_lost;
    bool     volt_overflow;
    bool     wheel_lost;
} CsvReplayRow_t;

typedef enum {
    CSV_LINE_IGNORED = 0,   /* 空行 / 注释 / 表头 */
    CSV_LINE_OK,
    CSV_LINE_DIRTY_COLUMNS, /* 列数不符或表头不认识 */
    CSV_LINE_DIRTY_NUMBER,  /* 数值列含字母 / NaN / Inf */
    CSV_LINE_DIRTY_TIME,    /* utc 列非法 */
    CSV_LINE_TOO_LONG,      /* 超过 CSV_REPLAY_LINE_MAX */
    CSV_LINE_TRUNCATED,     /* 流结束时行未写完 */
} CsvLineStatus_t;

typedef struct {
    char     line[CSV_REPLAY_LINE_MAX];
    size_t   len;
    bool     too_long;
    bool     header_seen;
    bool     schema_ok;
    uint32_t ok_count;
    uint32_t dirty_count;
    uint32_t ignored_count;
    uint32_t last_seq;
} CsvReplayState_t;

typedef void (*CsvRowCallback_t)(const CsvReplayRow_t *row,
                                 CsvLineStatus_t status,
                                 void *user);

/* 期望表头, 供测试构造脏数据样本 */
const char *csv_replay_schema(void);

void csv_replay_init(CsvReplayState_t *st);

/* "2026-10-31T09:21:14.935+00:00" / "...Z" / "...+08:00" → UTC 秒 */
bool csv_time_parse(const char *s, int32_t *utc_s, int32_t *offset_s);

/* 文件名本地戳 "20261031_172114" → UTC 秒 (本地 = UTC + offset_s) */
bool csv_time_parse_filename_stamp(const char *s, int32_t offset_s, int32_t *utc_s);

int32_t csv_time_local_from_utc(int32_t utc_s, int32_t offset_s);

/* 分块喂入, 每条完整行回调一次 (cb 可为 NULL)。返回本次完整行数 */
uint32_t csv_replay_feed(CsvReplayState_t *st,
                         const char *data,
                         size_t len,
                         CsvRowCallback_t cb,
                         void *user);

/* 流结束: 处理残留残行 (视为截断脏行) */
void csv_replay_flush(CsvReplayState_t *st, CsvRowCallback_t cb, void *user);

#ifdef __cplusplus
}
#endif

#endif /* CSV_REPLAY_H */
