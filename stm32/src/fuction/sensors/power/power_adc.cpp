/*
 * PC4 / ADC1_IN14 驱动电流检测 (轮询, 12bit)
 * - PC4 对应 ADC1_IN14 (IN15 是 PC5), 原代码误用 IN15 会采到悬空 PC5
 * - 电流传感器 100 mV/A 单向: I(A) = V(mV) / 100
 * - 16 次累加平均 + ADC 校准 + VREFINT 实测 VDDA, 提高 mV 级小信号精度
 * - 与 motor_adc_read 共用引脚: 两处 ADC 配置一致, 仅共享 ADC1 外设
 * - 10ms 采样, 1s 输出一次日志 (POWER_ADC_LOG_EN=0 关闭)
 */
#include "sensors/power_adc.h"
#include "open_calc.h"

#if OPEN_SENSOR_ADC_POWER

#include "stm32f4xx_hal.h"
#include "swo.h"

#ifndef POWER_ADC_LOG_EN
#define POWER_ADC_LOG_EN 1
#endif

#define PWR_ADC_PORT       GPIOC
#define PWR_ADC_PIN        GPIO_PIN_4
#define PWR_ADC_CHANNEL    ADC_CHANNEL_14   /* PC4 = ADC1_IN14 */
#define PWR_ADC_SAMPLE_MS  10u
#define PWR_ADC_LOG_MS     1000u
#define PWR_ADC_VREF_V     3.3f
#define PWR_ADC_FULL_SCALE 4095.0f
#define PWR_ADC_MV_PER_A   100.0f   /* 电流传感器灵敏度: 100 mV/A */
#define PWR_ADC_OVERSAMPLE 64u      /* 连续采样 64 次 ≈1.5ms, 覆盖约 31 个 PWM 周期 */
#define PWR_ADC_VREFINT_MV 1210.0f  /* F407 VREFINT 典型值 */

static ADC_HandleTypeDef s_hadc;
static bool     s_ready;
static bool     s_last_ok;
static uint32_t s_last_raw;
static uint32_t s_last_min;
static uint32_t s_last_max;
static float    s_last_amp;
static float    s_vdda_mv;      /* 实测 VDDA(mV), 测不到用 3300 */
static float    s_mv_per_lsb;   /* s_vdda_mv / 4095 */
static uint32_t s_last_sample_ms;
static uint32_t s_last_log_ms;
static float    s_win_amp_sum;  /* 1s 窗口累计电流 */
static uint32_t s_win_n;        /* 1s 窗口采样次数 */
static uint32_t s_win_min;
static uint32_t s_win_max;

/* 单次转换 (供 VREFINT 自检用; 连续模式下取一个样本后停止) */
static bool adc_convert_once(uint32_t *raw)
{
    if (HAL_ADC_Start(&s_hadc) != HAL_OK)
        return false;
    if (HAL_ADC_PollForConversion(&s_hadc, 10) != HAL_OK)
    {
        HAL_ADC_Stop(&s_hadc);
        return false;
    }
    *raw = HAL_ADC_GetValue(&s_hadc);
    HAL_ADC_Stop(&s_hadc);
    return true;
}

/* 连续转换连采 n 次, 返回和/最小/最大; 每次转换 ≈23.4us @21MHz */
static bool adc_sample_block(uint32_t n, uint32_t *sum,
                             uint32_t *raw_min, uint32_t *raw_max)
{
    uint32_t guard;
    uint32_t raw;

    if (HAL_ADC_Start(&s_hadc) != HAL_OK)
        return false;

    *sum     = 0u;
    *raw_min = 0xFFFFFFFFu;
    *raw_max = 0u;

    for (uint32_t i = 0; i < n; i++)
    {
        for (guard = 0u;
             !__HAL_ADC_GET_FLAG(&s_hadc, ADC_FLAG_EOC) && guard < 10000u;
             guard++)
            ;
        if (!__HAL_ADC_GET_FLAG(&s_hadc, ADC_FLAG_EOC))
        {
            HAL_ADC_Stop(&s_hadc);
            return false;
        }

        raw = HAL_ADC_GetValue(&s_hadc);   /* 读 DR 清 EOC */
        *sum += raw;
        if (raw < *raw_min)
            *raw_min = raw;
        if (raw > *raw_max)
            *raw_max = raw;
    }

    HAL_ADC_Stop(&s_hadc);
    return true;
}

/* F4 自校准 (框架无 HAL_ADCEx): 关 ADC → 重开稳定 → 复位校准 → 启动校准 */
#define PWR_ADC_CR2_CAL    (1u << 2)   /* RM0090: CAL */
#define PWR_ADC_CR2_RSTCAL (1u << 3)   /* RM0090: RSTCAL */
static bool adc_calibrate(void)
{
    uint32_t guard;

    ADC1->CR2 &= ~ADC_CR2_ADON;
    for (guard = 0u; (ADC1->CR2 & ADC_CR2_ADON) && guard < 10000u; guard++)
        ;

    ADC1->CR2 |= ADC_CR2_ADON;
    for (guard = 0u; !(ADC1->CR2 & ADC_CR2_ADON) && guard < 10000u; guard++)
        ;

    ADC1->CR2 |= PWR_ADC_CR2_RSTCAL;
    for (guard = 0u; (ADC1->CR2 & PWR_ADC_CR2_RSTCAL) && guard < 10000u; guard++)
        ;

    ADC1->CR2 |= PWR_ADC_CR2_CAL;
    for (guard = 0u; (ADC1->CR2 & PWR_ADC_CR2_CAL) && guard < 10000u; guard++)
        ;

    return (ADC1->CR2 & PWR_ADC_CR2_CAL) == 0u;
}

/* 用 VREFINT(~1.21V) 反推实际 VDDA, 再把通道切回主通道 */
static void adc_measure_vdda(void)
{
    ADC_ChannelConfTypeDef cfg = {0};
    uint32_t raw = 0;

    s_vdda_mv = PWR_ADC_VREF_V * 1000.0f;

    cfg.Channel      = ADC_CHANNEL_VREFINT;
    cfg.Rank         = 1;
    cfg.SamplingTime = ADC_SAMPLETIME_480CYCLES;
    if (HAL_ADC_ConfigChannel(&s_hadc, &cfg) == HAL_OK &&
        adc_convert_once(&raw) && raw > 0u)
    {
        const float vdda = PWR_ADC_VREFINT_MV * PWR_ADC_FULL_SCALE / (float)raw;
        if (vdda > 2000.0f && vdda < 4000.0f)
            s_vdda_mv = vdda;
    }

    cfg.Channel = PWR_ADC_CHANNEL;
    (void)HAL_ADC_ConfigChannel(&s_hadc, &cfg);
    s_mv_per_lsb = s_vdda_mv / PWR_ADC_FULL_SCALE;
}

void power_adc_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    ADC_ChannelConfTypeDef cfg = {0};

    if (s_ready)
        return;

    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_ADC1_CLK_ENABLE();

    gpio.Pin  = PWR_ADC_PIN;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(PWR_ADC_PORT, &gpio);

    s_hadc.Instance                   = ADC1;
    s_hadc.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4;
    s_hadc.Init.Resolution            = ADC_RESOLUTION_12B;
    s_hadc.Init.ScanConvMode          = DISABLE;
    s_hadc.Init.ContinuousConvMode    = ENABLE;   /* 连续转换: 块采样平均用 */
    s_hadc.Init.DiscontinuousConvMode = DISABLE;
    s_hadc.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    s_hadc.Init.NbrOfConversion       = 1;
    if (HAL_ADC_Init(&s_hadc) != HAL_OK)
        return;

    (void)adc_calibrate();

    cfg.Channel      = PWR_ADC_CHANNEL;
    cfg.Rank         = 1;
    /* 480 周期: 高阻源也能充饱, 否则采样保持电容充不满会读 0 */
    cfg.SamplingTime = ADC_SAMPLETIME_480CYCLES;
    if (HAL_ADC_ConfigChannel(&s_hadc, &cfg) != HAL_OK)
        return;

    adc_measure_vdda();
    s_ready = true;
}

bool power_adc_read(float *amp_a)
{
    uint32_t sum;
    uint32_t raw_min;
    uint32_t raw_max;

    if (!s_ready || amp_a == NULL)
        return false;

    if (!adc_sample_block(PWR_ADC_OVERSAMPLE, &sum, &raw_min, &raw_max))
        return false;

    s_last_raw = sum / PWR_ADC_OVERSAMPLE;
    s_last_min = raw_min;
    s_last_max = raw_max;
    /* 引脚 mV → A: I = V(mV) / 100 (用累加和, 保留亚 LSB 分辨率) */
    s_last_amp = ((float)sum * s_mv_per_lsb / (float)PWR_ADC_OVERSAMPLE)
                 / PWR_ADC_MV_PER_A;
    *amp_a     = s_last_amp;
    return true;
}

uint32_t power_adc_last_raw(void)
{
    return s_last_raw;
}

#ifndef PWR_ADC_SCAN_PROBE
#define PWR_ADC_SCAN_PROBE 0   /* 临时: 1=扫描 ADC1 IN0..IN15, 定位问题用; 正常运行为 0 */
#endif

#if PWR_ADC_SCAN_PROBE
/* 临时探针: ch0..7=PA0..PA7, ch8/9=PB0/PB1, ch10..15=PC0..PC5 */
static void adc_probe_scan(void)
{
    static const uint32_t chs[16] = {
        ADC_CHANNEL_0,  ADC_CHANNEL_1,  ADC_CHANNEL_2,  ADC_CHANNEL_3,
        ADC_CHANNEL_4,  ADC_CHANNEL_5,  ADC_CHANNEL_6,  ADC_CHANNEL_7,
        ADC_CHANNEL_8,  ADC_CHANNEL_9,  ADC_CHANNEL_10, ADC_CHANNEL_11,
        ADC_CHANNEL_12, ADC_CHANNEL_13, ADC_CHANNEL_14, ADC_CHANNEL_15,
    };
    ADC_ChannelConfTypeDef cfg = {0};
    uint32_t raw;

    cfg.Rank         = 1;
    cfg.SamplingTime = ADC_SAMPLETIME_480CYCLES;

    /* moder_pc4: 3=模拟输入(正常), 其他值说明引脚被重配 */
    Log.printf("[PROBE] moder_pc4=%lu ch:",
               (unsigned long)((GPIOC->MODER >> 8) & 3u));
    for (uint32_t i = 0; i < 16u; i++)
    {
        raw = 0xFFFFFFFFu;
        cfg.Channel = chs[i];
        /* 切通道后第一次转换带前一通道残留电荷: 丢掉, 取第二次 */
        if (HAL_ADC_ConfigChannel(&s_hadc, &cfg) != HAL_OK ||
            !adc_convert_once(&raw) ||
            !adc_convert_once(&raw))
            raw = 0xFFFFFFFFu;
        if (raw == 0xFFFFFFFFu)
            Log.printf(" --");
        else
            Log.printf(" %lu", (unsigned long)raw);
    }

    cfg.Channel = PWR_ADC_CHANNEL;   /* 恢复主通道 */
    (void)HAL_ADC_ConfigChannel(&s_hadc, &cfg);
    Log.printf("\r\n");
}
#endif

void power_adc_poll(void)
{
    uint32_t now = HAL_GetTick();

    if (!s_ready)
        return;

    if ((uint32_t)(now - s_last_sample_ms) >= PWR_ADC_SAMPLE_MS)
    {
        s_last_sample_ms = now;
        s_last_ok = power_adc_read(&s_last_amp);
        if (s_last_ok)
        {
            if (s_win_n == 0u || s_last_min < s_win_min)
                s_win_min = s_last_min;
            if (s_win_n == 0u || s_last_max > s_win_max)
                s_win_max = s_last_max;
            s_win_amp_sum += s_last_amp;
            s_win_n++;
        }
    }

#if POWER_ADC_LOG_EN
    if ((uint32_t)(now - s_last_log_ms) >= PWR_ADC_LOG_MS)
    {
        const uint32_t n = (s_win_n > 0u) ? s_win_n : 1u;
        const float avg_amp = s_win_amp_sum / (float)n;

        s_last_log_ms = now;
        /* 1s 窗口统计; 442 counts ≈ 360mV ≈ 3.6A (100mV/A) */
        Log.printf("[PWR] PC4 avgmA=%lu min=%lu max=%lu vdda=%lumV n=%lu ok=%d\r\n",
                   (unsigned long)(avg_amp * 1000.0f + 0.5f),
                   (unsigned long)((s_win_n > 0u) ? s_win_min : 0u),
                   (unsigned long)((s_win_n > 0u) ? s_win_max : 0u),
                   (unsigned long)(s_vdda_mv + 0.5f),
                   (unsigned long)n,
                   (int)s_last_ok);

        s_win_amp_sum = 0.0f;
        s_win_n    = 0u;
        s_win_min  = 0u;
        s_win_max  = 0u;
#if PWR_ADC_SCAN_PROBE
        adc_probe_scan();
#endif
    }
#endif
}

#else /* !OPEN_SENSOR_ADC_POWER */

void power_adc_init(void) {}
void power_adc_poll(void) {}
bool power_adc_read(float *amp_a)
{
    (void)amp_a;
    return false;
}
uint32_t power_adc_last_raw(void)
{
    return 0;
}

#endif /* OPEN_SENSOR_ADC_POWER */
