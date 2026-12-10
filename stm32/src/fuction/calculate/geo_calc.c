/*
 * GPS 距离/方位计算 (纯 C)
 */
#include "calc/geo_calc.h"
#include "calc/calc_guard.h"

#include <math.h>
#include <stddef.h>

#define GEO_PI         3.14159265358979f
#define GEO_DEG2RAD    (GEO_PI / 180.0f)
#define GEO_RAD2DEG    (180.0f / GEO_PI)
#define GEO_EARTH_R_M  6371000.0f

bool geo_haversine(float lat1_deg,
                   float lon1_deg,
                   float lat2_deg,
                   float lon2_deg,
                   GeoCalcResult_t *out)
{
    float lat1, lon1, lat2, lon2;
    float dlat, dlon;
    float a, c, dist;
    float y, x, brg;

    if (out == NULL)
        return false;

    out->distance_m  = 0.0f;
    out->bearing_deg = 0.0f;
    out->valid       = false;

    if (!calc_is_finite(lat1_deg) || !calc_is_finite(lon1_deg) ||
        !calc_is_finite(lat2_deg) || !calc_is_finite(lon2_deg))
        return false;

    if (lat1_deg < -90.0f || lat1_deg > 90.0f ||
        lat2_deg < -90.0f || lat2_deg > 90.0f)
        return false;

    lat1 = lat1_deg * GEO_DEG2RAD;
    lon1 = lon1_deg * GEO_DEG2RAD;
    lat2 = lat2_deg * GEO_DEG2RAD;
    lon2 = lon2_deg * GEO_DEG2RAD;

    dlat = lat2 - lat1;
    dlon = lon2 - lon1;

    a = sinf(dlat * 0.5f) * sinf(dlat * 0.5f) +
        cosf(lat1) * cosf(lat2) *
        sinf(dlon * 0.5f) * sinf(dlon * 0.5f);
    a = calc_clampf(a, 0.0f, 1.0f);
    c = 2.0f * atan2f(sqrtf(a), sqrtf(1.0f - a));
    dist = GEO_EARTH_R_M * c;

    y = sinf(dlon) * cosf(lat2);
    x = cosf(lat1) * sinf(lat2) -
        sinf(lat1) * cosf(lat2) * cosf(dlon);
    brg = atan2f(y, x) * GEO_RAD2DEG;
    if (brg < 0.0f)
        brg += 360.0f;

    if (!calc_is_finite(dist) || !calc_is_finite(brg))
        return false;

    out->distance_m  = dist;
    out->bearing_deg = brg;
    out->valid       = true;
    return true;
}
