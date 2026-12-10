#ifndef GEO_CALC_H
#define GEO_CALC_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ================================================================
 * GPS 距离/方位计算 (纯函数, 主机可测)
 * - float 近似 Haversine, 1e-7° ≈ 1 cm
 * - 经纬度非法/NaN/Inf 返回 false
 * ================================================================ */

typedef struct {
    float distance_m;
    float bearing_deg; /* 0..360, 正北=0, 顺时针 */
    bool valid;
} GeoCalcResult_t;

bool geo_haversine(float lat1_deg,
                   float lon1_deg,
                   float lat2_deg,
                   float lon2_deg,
                   GeoCalcResult_t *out);

#ifdef __cplusplus
}
#endif

#endif /* GEO_CALC_H */
