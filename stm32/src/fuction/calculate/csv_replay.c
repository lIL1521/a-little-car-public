/*
 * python-pan CSV 增量回放解析层 (纯 C)
 * - 解析 + 时区换算 + 分块行装配 + 脏行计数
 * - 不做运动学/电池计算, 由调用方按 CsvReplayRow_t 驱动 calc 模块
 */
#include "calc/csv_replay.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CSV_REPLAY_FIELD_COUNT 26
#define CSV_EPOCH_YEAR         1970

static const char kSchema[] =
    "t_ms,utc,seq,dt_ms,joy_x,joy_y,cmd_x,cmd_y,auto_center,link_mode,"
    "motor_a_v,motor_a_i,motor_b_v,motor_b_i,bus_v,bus_i,"
    "volt_lost,volt_overflow,wheel_lost,wheel_left_counts,wheel_right_counts,"
    "wheel_left_rpm,wheel_right_rpm,wheel_left_mps,wheel_right_mps,events";

const char *csv_replay_schema(void)
{
    return kSchema;
}

/* ── 时间 ────────────────────────────────────────────── */

static bool is_leap(int32_t y)
{
    return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
}

static int32_t days_from_civil(int32_t y, int32_t m, int32_t d)
{
    int32_t era;
    int32_t yoe;
    int32_t doy;
    int32_t doe;

    y -= (m <= 2);
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static bool read_digits(const char **pp, int n, int32_t lo, int32_t hi, int32_t *out)
{
    const char *p = *pp;
    int32_t v = 0;
    int i;

    for (i = 0; i < n; i++)
    {
        if (p[i] < '0' || p[i] > '9')
            return false;
        v = v * 10 + (p[i] - '0');
    }
    if (v < lo || v > hi)
        return false;

    *pp = p + n;
    *out = v;
    return true;
}

static bool civil_from_parts(int32_t y, int32_t mo, int32_t d,
                             int32_t h, int32_t mi, int32_t se,
                             int32_t *epoch_s)
{
    static const int32_t mdays[12] = { 31, 28, 31, 30, 31, 30,
                                       31, 31, 30, 31, 30, 31 };
    int32_t dim = mdays[mo - 1] + ((mo == 2 && is_leap(y)) ? 1 : 0);

    if (d > dim || h > 23 || mi > 59 || se > 60)
        return false;

    *epoch_s = days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se;
    return true;
}

bool csv_time_parse(const char *s, int32_t *utc_s, int32_t *offset_s)
{
    int32_t y, mo, d, h, mi, se;
    int32_t off = 0;
    int32_t epoch;
    bool off_seen = false;

    if (s == NULL || utc_s == NULL)
        return false;

    if (!read_digits(&s, 4, CSV_EPOCH_YEAR, 2099, &y) || *s++ != '-' ||
        !read_digits(&s, 2, 1, 12, &mo) || *s++ != '-' ||
        !read_digits(&s, 2, 1, 31, &d))
        return false;
    if (*s != 'T' && *s != ' ')
        return false;
    s++;
    if (!read_digits(&s, 2, 0, 23, &h) || *s++ != ':' ||
        !read_digits(&s, 2, 0, 59, &mi) || *s++ != ':' ||
        !read_digits(&s, 2, 0, 60, &se))
        return false;

    if (*s == '.') /* 小数秒: 回放到整秒精度够用 */
    {
        s++;
        if (*s < '0' || *s > '9')
            return false;
        while (*s >= '0' && *s <= '9')
            s++;
    }

    if (*s == 'Z' || *s == 'z')
    {
        s++;
        off_seen = true;
    }
    else if (*s == '+' || *s == '-')
    {
        int32_t sign = (*s == '-') ? -1 : 1;
        int32_t oh, om;

        s++;
        if (!read_digits(&s, 2, 0, 14, &oh))
            return false;
        if (*s == ':')
            s++;
        if (!read_digits(&s, 2, 0, 59, &om))
            return false;
        off = sign * (oh * 3600 + om * 60);
        off_seen = true;
    }

    /* 无显式偏移一律拒绝: 不允许暗中按宿主时区猜 */
    if (*s != '\0' || !off_seen)
        return false;

    if (!civil_from_parts(y, mo, d, h, mi, se, &epoch))
        return false;

    *utc_s = epoch - off;
    if (offset_s != NULL)
        *offset_s = off;
    return true;
}

bool csv_time_parse_filename_stamp(const char *s, int32_t offset_s, int32_t *utc_s)
{
    int32_t y, mo, d, h, mi, se;
    int32_t local;

    if (s == NULL || utc_s == NULL)
        return false;

    if (!read_digits(&s, 4, CSV_EPOCH_YEAR, 2099, &y) ||
        !read_digits(&s, 2, 1, 12, &mo) ||
        !read_digits(&s, 2, 1, 31, &d) ||
        *s++ != '_' ||
        !read_digits(&s, 2, 0, 23, &h) ||
        !read_digits(&s, 2, 0, 59, &mi) ||
        !read_digits(&s, 2, 0, 59, &se))
        return false;

    if (*s != '\0' && *s != '.')
        return false;

    if (!civil_from_parts(y, mo, d, h, mi, se, &local))
        return false;

    *utc_s = local - offset_s;
    return true;
}

int32_t csv_time_local_from_utc(int32_t utc_s, int32_t offset_s)
{
    return utc_s + offset_s;
}

/* ── 字段 ────────────────────────────────────────────── */

/* 严格数值: 可选符号 + 十进制/小数 + 可选指数; 拒绝 nan/inf/字母/空串 */
static bool token_is_number(const char *t)
{
    const char *p = t;

    if (p == NULL || *p == '\0')
        return false;
    if (*p == '+' || *p == '-')
        p++;
    if (*p == '.')
        p++;
    if (*p < '0' || *p > '9')
        return false;
    while (*p >= '0' && *p <= '9')
        p++;
    if (*p == '.')
    {
        p++;
        if (*p < '0' || *p > '9')
            return false;
        while (*p >= '0' && *p <= '9')
            p++;
    }
    if (*p == 'e' || *p == 'E')
    {
        p++;
        if (*p == '+' || *p == '-')
            p++;
        if (*p < '0' || *p > '9')
            return false;
        while (*p >= '0' && *p <= '9')
            p++;
    }
    return *p == '\0';
}

static bool field_f32(const char *t, float *out)
{
    char *end = NULL;
    float v;

    if (!token_is_number(t))
        return false;

    v = strtof(t, &end);
    if (end == t || *end != '\0' || !isfinite(v))
        return false;

    *out = v;
    return true;
}

static bool field_i32(const char *t, int32_t *out)
{
    char *end = NULL;
    long v;

    if (!token_is_number(t))
        return false;

    v = strtol(t, &end, 10);
    if (end == t || *end != '\0')
        return false;
    if (v < -2147483647L - 1L || v > 2147483647L)
        return false;

    *out = (int32_t)v;
    return true;
}

static bool field_u32(const char *t, uint32_t *out)
{
    int32_t v;

    if (!field_i32(t, &v) || v < 0)
        return false;

    *out = (uint32_t)v;
    return true;
}

static bool field_time(const char *t, int32_t *utc_s, int32_t *offset_s)
{
    return csv_time_parse(t, utc_s, offset_s);
}

static uint32_t split_fields(char *line, char **fields, bool *overflow)
{
    uint32_t n = 0;
    char *p = line;

    *overflow = false;
    fields[n++] = p;

    while (*p != '\0')
    {
        if (*p == ',')
        {
            *p = '\0';
            if (n >= CSV_REPLAY_MAX_FIELDS)
            {
                *overflow = true;
                return n;
            }
            fields[n++] = p + 1;
        }
        p++;
    }
    return n;
}

static bool header_matches(char *const *fields, uint32_t nf)
{
    const char *p = kSchema;
    uint32_t i;

    if (nf != CSV_REPLAY_FIELD_COUNT)
        return false;

    for (i = 0; i < nf; i++)
    {
        size_t n = strcspn(p, ",");

        if (strlen(fields[i]) != n || strncmp(fields[i], p, n) != 0)
            return false;
        p += n;
        if (*p == ',')
            p++;
    }
    return *p == '\0';
}

static CsvLineStatus_t parse_row(char *const *f, uint32_t nf, CsvReplayRow_t *row)
{
    float scratch;
    int32_t flag;

    if (nf != CSV_REPLAY_FIELD_COUNT)
        return CSV_LINE_DIRTY_COLUMNS;

    if (!field_u32(f[0], &row->t_ms) ||
        !field_u32(f[2], &row->seq) ||
        !field_u32(f[3], &row->dt_ms))
        return CSV_LINE_DIRTY_NUMBER;

    if (!field_time(f[1], &row->utc_s, &row->offset_s))
        return CSV_LINE_DIRTY_TIME;

    /* joy_x / joy_y 仅校验: 回放用 cmd_x / cmd_y (VehicleCmd_t 口径) */
    if (!field_f32(f[4], &scratch) || !field_f32(f[5], &scratch) ||
        !field_f32(f[6], &row->cmd_x) || !field_f32(f[7], &row->cmd_y))
        return CSV_LINE_DIRTY_NUMBER;

    /* auto_center / link_mode 仅校验 */
    if (!field_i32(f[8], &flag) || !field_i32(f[9], &flag))
        return CSV_LINE_DIRTY_NUMBER;

    if (!field_f32(f[10], &row->volt_v[0]) || !field_f32(f[11], &row->curr_a[0]) ||
        !field_f32(f[12], &row->volt_v[1]) || !field_f32(f[13], &row->curr_a[1]) ||
        !field_f32(f[14], &row->volt_v[2]) || !field_f32(f[15], &row->curr_a[2]))
        return CSV_LINE_DIRTY_NUMBER;

    if (!field_i32(f[16], &flag))
        return CSV_LINE_DIRTY_NUMBER;
    row->volt_lost = (flag != 0);

    if (!field_i32(f[17], &flag))
        return CSV_LINE_DIRTY_NUMBER;
    row->volt_overflow = (flag != 0);

    if (!field_i32(f[18], &flag))
        return CSV_LINE_DIRTY_NUMBER;
    row->wheel_lost = (flag != 0);

    if (!field_i32(f[19], &row->delta_left) ||
        !field_i32(f[20], &row->delta_right))
        return CSV_LINE_DIRTY_NUMBER;

    /* wheel_*_rpm / wheel_*_mps 仅校验: 轮速由计数反算交叉验证 */
    if (!field_f32(f[21], &scratch) || !field_f32(f[22], &scratch) ||
        !field_f32(f[23], &scratch) || !field_f32(f[24], &scratch))
        return CSV_LINE_DIRTY_NUMBER;

    return CSV_LINE_OK; /* f[25] events 为自由文本, 未知词元前向兼容 */
}

/* ── 行装配 ──────────────────────────────────────────── */

static CsvLineStatus_t handle_line(CsvReplayState_t *st,
                                   CsvRowCallback_t cb,
                                   void *user,
                                   bool truncated)
{
    CsvLineStatus_t status;
    CsvReplayRow_t row;
    char *fields[CSV_REPLAY_MAX_FIELDS];
    bool overflow = false;
    uint32_t nf;

    memset(&row, 0, sizeof row);

    if (st->too_long)
        status = CSV_LINE_TOO_LONG;
    else if (st->len == 0 || st->line[0] == '#')
        status = CSV_LINE_IGNORED;
    else
    {
        nf = split_fields(st->line, fields, &overflow);

        if (!st->header_seen)
        {
            st->header_seen = true;
            st->schema_ok = !overflow && header_matches(fields, nf);
            status = st->schema_ok ? CSV_LINE_IGNORED : CSV_LINE_DIRTY_COLUMNS;
        }
        else if (!st->schema_ok)
            status = CSV_LINE_DIRTY_COLUMNS;
        else
            status = overflow ? CSV_LINE_DIRTY_COLUMNS : parse_row(fields, nf, &row);

        if (status == CSV_LINE_OK)
            st->last_seq = row.seq;
    }

    /* 流结束的残行: 能完整解析才算有效, 否则按截断脏行计 */
    if (truncated && status != CSV_LINE_IGNORED && status != CSV_LINE_OK)
        status = CSV_LINE_TRUNCATED;

    if (status == CSV_LINE_OK)
        st->ok_count++;
    else if (status == CSV_LINE_IGNORED)
        st->ignored_count++;
    else
        st->dirty_count++;

    if (cb != NULL)
        cb(&row, status, user);

    return status;
}

void csv_replay_init(CsvReplayState_t *st)
{
    if (st == NULL)
        return;
    memset(st, 0, sizeof *st);
}

uint32_t csv_replay_feed(CsvReplayState_t *st,
                         const char *data,
                         size_t len,
                         CsvRowCallback_t cb,
                         void *user)
{
    uint32_t lines = 0;
    size_t i;

    if (st == NULL || data == NULL)
        return 0;

    for (i = 0; i < len; i++)
    {
        char c = data[i];

        if (c == '\n')
        {
            (void)handle_line(st, cb, user, false);
            lines++;
            st->len = 0;
            st->too_long = false;
        }
        else if (c != '\r')
        {
            if (st->len + 1u < sizeof st->line)
                st->line[st->len++] = c;
            else
                st->too_long = true;
        }
    }

    st->line[st->len] = '\0';
    return lines;
}

void csv_replay_flush(CsvReplayState_t *st, CsvRowCallback_t cb, void *user)
{
    if (st == NULL || st->len == 0)
        return;

    st->line[st->len] = '\0';
    (void)handle_line(st, cb, user, true);
    st->len = 0;
    st->too_long = false;
}
