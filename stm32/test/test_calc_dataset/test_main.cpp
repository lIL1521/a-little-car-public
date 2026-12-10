/*
 * python-pan CSV 数据集回放测试 (native, 无需硬件)
 * - 真实录制文件: test/python-pan/records/pan_*.csv, 7 字节分块喂入
 *   (故意切在行中/数字中), 验证增量行装配
 * - 时区: 行内显式 +00:00 → UTC; 文件名是本地 UTC+8, 两者必须对齐
 * - 脏数据: 字母/NaN 文本、未知多列、缺列、非法时间、超长行、
 *   结尾截断、序号/时间跳变
 */
#include <unity.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include "calc/csv_replay.h"
#include "calc/vehicle_model.h"
#include "calc/battery_calc.h"
}

#ifndef PIO_PROJECT_DIR
#define PIO_PROJECT_DIR "."
#endif

#define RECORDS_DIR PIO_PROJECT_DIR "/test/python-pan/records"
#define CHUNK_BYTES 7u

/* ── 回放上下文: 逐行驱动车辆模型 + 电池模型 ── */

typedef struct {
    VehicleModelState_t veh;
    BatteryCalcState_t  bat;
    uint32_t rows;
    uint32_t prev_seq;
    uint32_t prev_t_ms;
    bool     seq_monotonic;
    bool     time_monotonic;
    CsvReplayRow_t first;
    CsvReplayRow_t last;
} ReplayCtx;

static VehicleModelConfig_t veh_cfg(void)
{
    VehicleModelConfig_t c;

    c.wheelbase_m           = 0.18f;
    c.track_m               = 0.14f;
    c.max_steer_rad         = 0.5f;
    c.steer_rate_rad_s      = 2.0f;
    c.max_speed_mps         = 1.802f; /* 530 rpm × 0.204 m */
    c.wheel_circumference_m = 0.204f;
    c.gear_ratio            = 18.8f;
    c.encoder_cpr           = 44.0f;
    c.speed_tau_s           = 0.0f;
    return c;
}

static void replay_init(ReplayCtx *c)
{
    VehicleModelConfig_t cfg = veh_cfg();
    BatteryCalcConfig_t bcfg;

    memset(c, 0, sizeof *c);
    c->seq_monotonic  = true;
    c->time_monotonic = true;

    vehicle_model_init(&c->veh, &cfg);
    battery_calc_default_config(&bcfg);
    battery_calc_init(&c->bat, &bcfg, 3, 0.0f);
}

static void on_row(const CsvReplayRow_t *row, CsvLineStatus_t status, void *user)
{
    ReplayCtx *c = (ReplayCtx *)user;
    VehicleCmd_t cmd;
    float v_left = 0.0f;
    float v_right = 0.0f;

    if (status != CSV_LINE_OK)
        return;

    if (c->rows == 0)
    {
        c->first    = *row;
        c->prev_seq = row->seq;
        c->prev_t_ms = row->t_ms;
    }
    else
    {
        if (row->seq <= c->prev_seq)
            c->seq_monotonic = false;
        if (row->t_ms <= c->prev_t_ms)
            c->time_monotonic = false;
        c->prev_seq  = row->seq;
        c->prev_t_ms = row->t_ms;
    }

    c->rows++;
    c->last = *row;

    cmd.x = row->cmd_x;
    cmd.y = row->cmd_y;
    TEST_ASSERT_TRUE(vehicle_model_step(&c->veh, &cmd, row->dt_ms));

    TEST_ASSERT_TRUE(vehicle_model_speed_from_counts(&c->veh,
                                                     row->delta_left,
                                                     row->delta_right,
                                                     row->dt_ms,
                                                     &v_left,
                                                     &v_right));
    TEST_ASSERT_TRUE(isfinite(v_left) && isfinite(v_right));

    BatterySampleStatus_t st = battery_calc_update(&c->bat, row->volt_v,
                                                   row->curr_a, 3, row->dt_ms);
    TEST_ASSERT_TRUE(st >= BATTERY_SAMPLE_OK && st <= BATTERY_SAMPLE_GAP);
    TEST_ASSERT_TRUE(isfinite(c->bat.soc_pct));
    TEST_ASSERT_TRUE(c->bat.soc_pct >= 0.0f && c->bat.soc_pct <= 100.0f);
}

/* ── 文件 ── */

static bool find_dataset(char *path, size_t cap, char *stamp, size_t stamp_cap)
{
    DIR *d = opendir(RECORDS_DIR);
    struct dirent *e;

    if (d == NULL)
        return false;

    while ((e = readdir(d)) != NULL)
    {
        size_t n = strlen(e->d_name);
        const char *base = e->d_name;
        size_t base_len;

        if (n < 5 || strcmp(e->d_name + n - 4, ".csv") != 0)
            continue;
        if (strncmp(base, "pan_", 4) == 0)
            base += 4; /* 文件名本地戳紧跟在 pan_ 之后 */
        base_len = strlen(base) - 4;

        snprintf(path, cap, "%s/%s", RECORDS_DIR, e->d_name);
        snprintf(stamp, stamp_cap, "%.*s", (int)base_len, base);
        closedir(d);
        return true;
    }

    closedir(d);
    return false;
}

static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    long size;
    char *buf;

    if (f == NULL)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) <= 0 ||
        fseek(f, 0, SEEK_SET) != 0)
    {
        fclose(f);
        return NULL;
    }

    buf = (char *)malloc((size_t)size);
    if (buf == NULL || fread(buf, 1, (size_t)size, f) != (size_t)size)
    {
        free(buf);
        fclose(f);
        return NULL;
    }

    fclose(f);
    *len = (size_t)size;
    return buf;
}

/* ── 时区 ── */

static void test_time_parse_explicit_offset(void)
{
    int32_t utc = 0;
    int32_t off = -1;
    int32_t u2 = 0;
    int32_t u3 = 0;
    int32_t u4 = 0;

    TEST_ASSERT_TRUE(csv_time_parse("2026-10-31T09:21:14.935+00:00", &utc, &off));
    TEST_ASSERT_EQUAL_INT32(0, off);
    TEST_ASSERT_EQUAL_INT32(1793438474, utc);
    TEST_ASSERT_EQUAL_INT32(17 * 3600 + 21 * 60 + 14,
                            csv_time_local_from_utc(utc, CSV_REPLAY_LOCAL_OFFSET_S) % 86400);

    /* 同一时刻的三种写法必须收敛到同一 UTC */
    TEST_ASSERT_TRUE(csv_time_parse("2026-10-31T09:21:14Z", &u2, NULL));
    TEST_ASSERT_EQUAL_INT32(utc, u2);
    TEST_ASSERT_TRUE(csv_time_parse("2026-10-31T17:21:14+08:00", &u3, &off));
    TEST_ASSERT_EQUAL_INT32(utc, u3);
    TEST_ASSERT_EQUAL_INT32(8 * 3600, off);
    TEST_ASSERT_TRUE(csv_time_parse("2026-10-31T03:51:14-05:30", &u4, NULL));
    TEST_ASSERT_EQUAL_INT32(utc, u4);

    /* 无时区/非法值一律拒绝, 不允许暗中按宿主时区猜 */
    TEST_ASSERT_FALSE(csv_time_parse("2026-10-31T09:21:14", &utc, NULL));
    TEST_ASSERT_FALSE(csv_time_parse("2026-13-31T09:21:14Z", &utc, NULL));
    TEST_ASSERT_FALSE(csv_time_parse("2026-02-30T09:21:14Z", &utc, NULL));
    TEST_ASSERT_FALSE(csv_time_parse("2026-10-31T09:21:14+08:00junk", &utc, NULL));
    TEST_ASSERT_FALSE(csv_time_parse("abc", &utc, NULL));
    TEST_ASSERT_FALSE(csv_time_parse(NULL, &utc, NULL));
}

static void test_filename_stamp_is_local_utc8(void)
{
    int32_t utc = 0;
    int32_t utc_as_if_utc = 0;

    TEST_ASSERT_TRUE(csv_time_parse_filename_stamp("20261031_172114",
                                                   CSV_REPLAY_LOCAL_OFFSET_S, &utc));
    TEST_ASSERT_EQUAL_INT32(1793438474, utc);

    /* 把本地戳误当 UTC 会整整偏 8 小时 —— 该差异必须显式可见 */
    TEST_ASSERT_TRUE(csv_time_parse_filename_stamp("20261031_172114", 0, &utc_as_if_utc));
    TEST_ASSERT_EQUAL_INT32(8 * 3600, utc_as_if_utc - utc);

    TEST_ASSERT_FALSE(csv_time_parse_filename_stamp("20261331_172114", 0, &utc));
    TEST_ASSERT_FALSE(csv_time_parse_filename_stamp("20261031", 0, &utc));
    TEST_ASSERT_FALSE(csv_time_parse_filename_stamp(NULL, 0, &utc));
}

/* ── 真实数据集 ── */

static void test_real_dataset_incremental_replay(void)
{
    char path[512];
    char stamp[64];
    char *buf;
    size_t len = 0;
    size_t off;
    uint32_t lines = 0;
    int32_t stamp_utc = 0;
    CsvReplayState_t st;
    ReplayCtx ctx;

    if (!find_dataset(path, sizeof path, stamp, sizeof stamp))
    {
        TEST_IGNORE_MESSAGE("no python-pan csv dataset");
        return;
    }

    buf = read_all(path, &len);
    TEST_ASSERT_NOT_NULL(buf);

    replay_init(&ctx);
    csv_replay_init(&st);

    /* 7 字节分块: 行、数字、时间戳都会被切在中间 */
    for (off = 0; off < len; off += CHUNK_BYTES)
    {
        size_t n = len - off;

        if (n > CHUNK_BYTES)
            n = CHUNK_BYTES;
        lines += csv_replay_feed(&st, buf + off, n, on_row, &ctx);
    }
    csv_replay_flush(&st, on_row, &ctx);
    free(buf);

    /* 录制可开启脏数据开关: 脏行/空行允许存在, 但每行都必须被分类且不污染状态 */
    TEST_ASSERT_TRUE(st.ok_count + st.dirty_count + st.ignored_count >= lines);
    TEST_ASSERT_TRUE(st.ignored_count >= 1); /* 表头 */
    TEST_ASSERT_EQUAL_UINT32(st.ok_count, ctx.rows);
    TEST_ASSERT_TRUE(ctx.rows > 100);
    TEST_ASSERT_TRUE(ctx.seq_monotonic);
    TEST_ASSERT_TRUE(ctx.time_monotonic);

    TEST_ASSERT_EQUAL_UINT32(0, ctx.first.seq);
    TEST_ASSERT_EQUAL_INT32(0, ctx.first.offset_s);

    /* 文件名本地戳(UTC+8) 与首行 utc 列必须指向同一时刻 */
    TEST_ASSERT_TRUE(csv_time_parse_filename_stamp(stamp, CSV_REPLAY_LOCAL_OFFSET_S,
                                                   &stamp_utc));
    TEST_ASSERT_EQUAL_INT32(stamp_utc, ctx.first.utc_s);
    TEST_ASSERT_EQUAL_INT32(ctx.first.utc_s + CSV_REPLAY_LOCAL_OFFSET_S,
                            ctx.first.utc_s + 8 * 3600);

    TEST_ASSERT_TRUE(isfinite(ctx.veh.x_m) && isfinite(ctx.veh.yaw_rad));
    TEST_ASSERT_TRUE(isfinite(ctx.bat.used_mah));
    TEST_ASSERT_TRUE(ctx.bat.soc_pct > 99.0f); /* 录制时长内几乎空载 */
}

/* ── 脏数据 ── */

static char s_dirty[4096];

static void test_dirty_rows_skipped(void)
{
    CsvReplayState_t st;
    ReplayCtx ctx;
    int n;

    /* 字母 / NaN 文本 / 多一列 / 少列 / 非法月份 / 超长行 / 未知事件 / 序号跳变 */
    n = snprintf(s_dirty, sizeof s_dirty,
                 "%s\n"
                 "0,2026-10-31T09:21:14.935+00:00,0,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,record_start\n"
                 "\n"
                 "# utc=local-8h\n"
                 "50,2026-10-31T09:21:14.985+00:00,1,50,abc,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n"
                 "100,2026-10-31T09:21:15.035+00:00,2,50,0,0,0,0,0,0,NaN,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n"
                 "150,2026-10-31T09:21:15.085+00:00,3,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,junk\n"
                 "200,2026-10-31T09:21:15.135+00:00,4,50,0,0,0,0,0,0,12,0,12\n"
                 "250,2026-13-31T09:21:15.185+00:00,5,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n"
                 "300,2026-10-31T09:21:15.235+00:00,6,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n"
                 "\n"
                 "2000,2026-10-31T09:21:16.935+00:00,8,1700,0,0,0.3,0.6,0,0,12,0.2,12,0.2,12,0.9,0,0,0,0,0,0,0,0,0,\n",
                 csv_replay_schema());
    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof s_dirty);

    /* 超长行插在末尾前 (>= 320 字符) */
    {
        size_t len = strlen(s_dirty);
        size_t i;

        for (i = 0; i < 400 && len + 1 < sizeof s_dirty; i++)
            s_dirty[len++] = 'x';
        if (len + 1 < sizeof s_dirty)
            s_dirty[len++] = '\n';
        s_dirty[len] = '\0';
    }

    replay_init(&ctx);
    csv_replay_init(&st);

    {
        size_t total = strlen(s_dirty);

        for (size_t off = 0; off < total; off += 5)
        {
            size_t n = total - off;

            if (n > 5)
                n = 5;
            (void)csv_replay_feed(&st, s_dirty + off, n, on_row, &ctx);
        }
    }

    /* 有效行: seq 0 / 3(未知事件容忍) / 6 / 8; 脏行: 字母、NaN、缺列、非法月份、超长 */
    TEST_ASSERT_EQUAL_UINT32(4, st.ok_count);
    TEST_ASSERT_EQUAL_UINT32(4, ctx.rows);
    TEST_ASSERT_EQUAL_UINT32(0, ctx.first.seq);
    TEST_ASSERT_EQUAL_UINT32(8, st.last_seq);
    TEST_ASSERT_EQUAL_UINT32(5, st.dirty_count);
    TEST_ASSERT_EQUAL_UINT32(4, st.ignored_count); /* 表头 + 2 空行 + 注释 */

    /* 脏行不得污染状态: 序号/时间跳变仍被接受, 位姿保持有限 */
    TEST_ASSERT_TRUE(isfinite(ctx.veh.x_m) && isfinite(ctx.veh.y_m));
    TEST_ASSERT_TRUE(isfinite(ctx.bat.used_mah));
}

/* python-pan 脏数据开关产出的行: 纯垃圾/NaN/溢出/多列/缺列/无偏移/超长 */
static void test_dirty_random_style_rows(void)
{
    CsvReplayState_t st;
    ReplayCtx ctx;
    char csv[1024];
    char longline[512];
    int n;
    int m;

    n = snprintf(csv, sizeof csv,
                 "%s\n"
                 "10,2026-10-31T09:21:14.935+00:00,0,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n",
                 csv_replay_schema());
    TEST_ASSERT_TRUE(n > 0 && (size_t)n < sizeof csv);

    replay_init(&ctx);
    csv_replay_init(&st);
    (void)csv_replay_feed(&st, csv, (size_t)n, on_row, &ctx);

    {
        static const char *const bad[] = {
            "!@#$ abc NaN 12\n",
            "20,2026-10-31T09:21:14.985+00:00,1,50,nan,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n",
            "30,2026-10-31T09:21:15.035+00:00,2,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,1e999,0,0,0,\n",
            "40,2026-10-31T09:21:15.085+00:00,3,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,junk,junk\n",
            "50,2026-10-31T09:21:15.135+00:00,4,50,0,0,0,0,0,0,12,0,12\n",
            "60,2026-10-31T09:21:15.185,5,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n",
            NULL,
        };
        size_t i;

        for (i = 0; bad[i] != NULL; i++)
            (void)csv_replay_feed(&st, bad[i], strlen(bad[i]), on_row, &ctx);
    }

    /* 超长行 (> CSV_REPLAY_LINE_MAX = 320) */
    m = snprintf(longline, sizeof longline,
                 "70,2026-10-31T09:21:15.235+00:00,6,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,");
    while (m > 0 && m < 400 && (size_t)m + 2 < sizeof longline)
        longline[m++] = 'x';
    longline[m++] = '\n';
    (void)csv_replay_feed(&st, longline, (size_t)m, on_row, &ctx);

    /* 脏行之后仍能正常续读 */
    n = snprintf(csv, sizeof csv,
                 "80,2026-10-31T09:21:15.285+00:00,7,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n");
    (void)csv_replay_feed(&st, csv, (size_t)n, on_row, &ctx);

    TEST_ASSERT_EQUAL_UINT32(2, st.ok_count);      /* seq 0 / 7 */
    TEST_ASSERT_EQUAL_UINT32(7, st.dirty_count);   /* 垃圾/NaN/溢出/多列/缺列/时间/超长 */
    TEST_ASSERT_EQUAL_UINT32(1, st.ignored_count); /* 表头 */
    TEST_ASSERT_EQUAL_UINT32(7, st.last_seq);
    TEST_ASSERT_EQUAL_UINT32(2, ctx.rows);
    TEST_ASSERT_TRUE(isfinite(ctx.veh.x_m) && isfinite(ctx.veh.y_m));
}

static void test_truncated_tail(void)
{
    CsvReplayState_t st;
    ReplayCtx ctx;
    char csv[512];
    size_t len;

    /* 最后一行被截断 (数据移除/写到一半) */
    snprintf(csv, sizeof csv,
             "%s\n"
             "0,2026-10-31T09:21:14.935+00:00,0,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,\n"
             "50,2026-10-31T09:21:14.9",
             csv_replay_schema());
    len = strlen(csv);

    replay_init(&ctx);
    csv_replay_init(&st);
    (void)csv_replay_feed(&st, csv, len, on_row, &ctx);
    TEST_ASSERT_EQUAL_UINT32(1, st.ok_count);
    TEST_ASSERT_EQUAL_UINT32(0, st.dirty_count);

    csv_replay_flush(&st, on_row, &ctx);
    TEST_ASSERT_EQUAL_UINT32(1, st.ok_count);
    TEST_ASSERT_EQUAL_UINT32(1, st.dirty_count);
    TEST_ASSERT_EQUAL_UINT32(1, ctx.rows);

    /* 末行没有换行但内容完整 → 仍算有效 (不误判为截断) */
    snprintf(csv, sizeof csv,
             "%s\n"
             "0,2026-10-31T09:21:14.935+00:00,0,50,0,0,0,0,0,0,12,0,12,0,12,0.5,0,0,0,0,0,0,0,0,0,zero_once",
             csv_replay_schema());
    replay_init(&ctx);
    csv_replay_init(&st);
    (void)csv_replay_feed(&st, csv, strlen(csv), on_row, &ctx);
    csv_replay_flush(&st, on_row, &ctx);
    TEST_ASSERT_EQUAL_UINT32(1, st.ok_count);
    TEST_ASSERT_EQUAL_UINT32(0, st.dirty_count);
    TEST_ASSERT_EQUAL_UINT32(1, ctx.rows);
}

static void test_unknown_header_rejected(void)
{
    CsvReplayState_t st;
    ReplayCtx ctx;
    const char *csv =
        "t_ms,utc,seq,dt_ms,joy_x,joy_y,cmd_x,cmd_y,auto_center,link_mode,"
        "motor_a_v,motor_a_i,motor_b_v,motor_b_i,bus_v,bus_i,"
        "volt_lost,volt_overflow,wheel_lost,wheel_left_counts,wheel_right_counts,"
        "wheel_left_rpm,wheel_right_rpm,wheel_left_mps,wheel_right_mps,events,"
        "mystery_column\n"
        "0,2026-10-31T09:21:14.935+00:00,0,50,0,0,0,0,0,0,12,0,12,0,12,0.5,"
        "0,0,0,0,0,0,0,0,0,,42\n";

    replay_init(&ctx);
    csv_replay_init(&st);
    (void)csv_replay_feed(&st, csv, strlen(csv), on_row, &ctx);
    csv_replay_flush(&st, on_row, &ctx);

    TEST_ASSERT_EQUAL_UINT32(0, st.ok_count);
    TEST_ASSERT_EQUAL_UINT32(2, st.dirty_count); /* 表头 + 数据行均拒 */
    TEST_ASSERT_EQUAL_UINT32(0, ctx.rows);
}

void setUp(void)
{
}

void tearDown(void)
{
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    UNITY_BEGIN();
    RUN_TEST(test_time_parse_explicit_offset);
    RUN_TEST(test_filename_stamp_is_local_utc8);
    RUN_TEST(test_real_dataset_incremental_replay);
    RUN_TEST(test_dirty_rows_skipped);
    RUN_TEST(test_dirty_random_style_rows);
    RUN_TEST(test_truncated_tail);
    RUN_TEST(test_unknown_header_rejected);
    return UNITY_END();
}
