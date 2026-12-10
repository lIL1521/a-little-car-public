/*
 * GPS 距离/方位测试
 * 覆盖: 同点、正北、正东、对跖点、NaN、纬度越界、空指针。
 */
#include <unity.h>
#include <math.h>

extern "C" {
#include "calc/geo_calc.h"
}

static void test_same_point(void)
{
    GeoCalcResult_t g;

    TEST_ASSERT_TRUE(geo_haversine(30.0f, 120.0f, 30.0f, 120.0f, &g));
    TEST_ASSERT_TRUE(g.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, g.distance_m);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, g.bearing_deg);
}

static void test_one_degree_north(void)
{
    GeoCalcResult_t g;

    TEST_ASSERT_TRUE(geo_haversine(0.0f, 0.0f, 1.0f, 0.0f, &g));
    TEST_ASSERT_TRUE(g.valid);
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 111194.93f, g.distance_m);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, g.bearing_deg);
}

static void test_one_degree_east(void)
{
    GeoCalcResult_t g;

    TEST_ASSERT_TRUE(geo_haversine(0.0f, 0.0f, 0.0f, 1.0f, &g));
    TEST_ASSERT_TRUE(g.valid);
    TEST_ASSERT_FLOAT_WITHIN(5.0f, 111194.93f, g.distance_m);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 90.0f, g.bearing_deg);
}

static void test_antipodal(void)
{
    GeoCalcResult_t g;

    TEST_ASSERT_TRUE(geo_haversine(0.0f, 0.0f, 0.0f, 180.0f, &g));
    TEST_ASSERT_TRUE(g.valid);
    TEST_ASSERT_FLOAT_WITHIN(1000.0f, 20015086.8f, g.distance_m);
}

static void test_nan_rejected(void)
{
    GeoCalcResult_t g;

    TEST_ASSERT_FALSE(geo_haversine(NAN, 0.0f, 1.0f, 0.0f, &g));
    TEST_ASSERT_FALSE(g.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, g.distance_m);
}

static void test_lat_out_of_range(void)
{
    GeoCalcResult_t g;

    TEST_ASSERT_FALSE(geo_haversine(91.0f, 0.0f, 0.0f, 0.0f, &g));
    TEST_ASSERT_FALSE(geo_haversine(0.0f, 0.0f, -91.0f, 0.0f, &g));
}

static void test_null_output(void)
{
    TEST_ASSERT_FALSE(geo_haversine(0.0f, 0.0f, 1.0f, 0.0f, NULL));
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
    RUN_TEST(test_same_point);
    RUN_TEST(test_one_degree_north);
    RUN_TEST(test_one_degree_east);
    RUN_TEST(test_antipodal);
    RUN_TEST(test_nan_rejected);
    RUN_TEST(test_lat_out_of_range);
    RUN_TEST(test_null_output);
    return UNITY_END();
}
