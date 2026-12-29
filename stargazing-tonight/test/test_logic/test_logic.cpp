#include <unity.h>

#include <cstring>
#include <cstdlib>
#include <ctime>

#include "stargaze_logic.h"

namespace {

const char* const kFixture = R"JSON({
 "hourly": {
  "time": ["2026-12-29T21:00","2026-12-29T22:00","2026-12-29T23:00"],
  "cloud_cover": [30, 5, 60],
  "cloud_cover_low": [20, 0, 50],
  "cloud_cover_mid": [25, 5, 55],
  "cloud_cover_high": [40, 10, 70],
  "visibility": [24000, 30000, 12000],
  "relative_humidity_2m": [70, 62, 88],
  "dew_point_2m": [2, 0, 9],
  "temperature_2m": [6, 5, 11],
  "wind_speed_10m": [8, 4, 28]
 }
})JSON";

void test_parse_forecast() {
  SkyForecast f;
  TEST_ASSERT_TRUE(parseSkyForecast(kFixture, strlen(kFixture), f));
  TEST_ASSERT_EQUAL_INT(3, f.count);
  TEST_ASSERT_EQUAL_INT64(1798578000, static_cast<long long>(f.hours[0].t));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 30.0f, f.hours[0].cloud);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 30000.0f, f.hours[1].visibilityM);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 28.0f, f.hours[2].wind);
  SkyForecast bad;
  TEST_ASSERT_FALSE(parseSkyForecast("{}", 2, bad));
  TEST_ASSERT_FALSE(parseSkyForecast("not json", 8, bad));
}

void test_sky_score() {
  SkyHour clear;
  clear.cloud = 0;
  clear.cloudLow = 0;
  clear.cloudMid = 0;
  clear.cloudHigh = 0;
  clear.visibilityM = 25000;
  clear.temp = 6;
  clear.dewPoint = 0;
  clear.wind = 5;
  SkyHour cloudy = clear;
  cloudy.cloud = 95;
  cloudy.cloudLow = 90;
  cloudy.cloudMid = 92;
  cloudy.cloudHigh = 96;
  SkyHour humid = clear;
  humid.temp = 8;
  humid.dewPoint = 7.8f;
  humid.visibilityM = 3000;
  humid.wind = 45;
  TEST_ASSERT_FLOAT_WITHIN(0.03f, 1.0f, skyScore(clear));
  TEST_ASSERT_TRUE(skyScore(clear) > 0.7f);
  TEST_ASSERT_TRUE(skyScore(cloudy) < 0.15f);
  TEST_ASSERT_TRUE(skyScore(humid) < skyScore(clear) - 0.2f);
  TEST_ASSERT_TRUE(skyScore(cloudy) < skyScore(humid));
}

time_t utc(int y, int mo, int d, int h, int mi) {
  struct tm t {};
  t.tm_year = y - 1900;
  t.tm_mon = mo - 1;
  t.tm_mday = d;
  t.tm_hour = h;
  t.tm_min = mi;
#ifdef _WIN32
  return _mkgmtime(&t);
#else
  return timegm(&t);
#endif
}

void test_night_plan() {
  static const float clouds[] = {80, 70, 55, 35, 12, 5, 8, 20, 42, 68, 84, 90, 78};
  SkyForecast f;
  for (int i = 0; i < 13; ++i) {
    SkyHour& h = f.hours[f.count++];
    h.t = utc(2026, 12, 29, 18, 0) + i * 3600;
    h.cloud = clouds[i];
    h.cloudLow = clouds[i] * 0.65f;
    h.cloudMid = clouds[i] * 0.8f;
    h.cloudHigh = clouds[i] * 0.9f;
    h.visibilityM = 24000;
    h.humidity = 72;
    h.dewPoint = 2;
    h.temp = 5;
    h.wind = 9;
  }
  NightPlan p;
  const time_t now = utc(2026, 12, 29, 21, 30);
  buildNightPlan(f, 51.8161f, -0.8130f, now, p);
  TEST_ASSERT_TRUE(p.valid);
  TEST_ASSERT_TRUE(p.barCount >= 8);
  TEST_ASSERT_TRUE(p.haveSun);
  TEST_ASSERT_TRUE(p.haveAstroDark);
  TEST_ASSERT_TRUE(p.darkStart >= utc(2026, 12, 29, 17, 0));
  TEST_ASSERT_TRUE(p.darkStart <= utc(2026, 12, 29, 19, 0));
  TEST_ASSERT_TRUE(p.moonPhase[0] != 0);
  TEST_ASSERT_TRUE(p.verdict >= 2);
  // Best window is around the clearest hours (22:00-00:00).
  TEST_ASSERT_TRUE(p.bestStart >= utc(2026, 12, 29, 21, 0));
  TEST_ASSERT_TRUE(p.bestStart <= utc(2026, 12, 29, 23, 0));
  TEST_ASSERT_TRUE(p.bestEnd >= p.bestStart + 3600);
}

void test_no_darkness() {
  // Midsummer in Tromso: the sun never drops below -6 degrees.
  SkyForecast f;
  for (int i = 0; i < 24; ++i) {
    SkyHour& h = f.hours[f.count++];
    h.t = utc(2026, 6, 21, 0, 0) + i * 3600;
    h.cloud = 10;
  }
  NightPlan p;
  buildNightPlan(f, 69.65f, 18.96f, utc(2026, 6, 21, 12, 0), p);
  TEST_ASSERT_FALSE(p.valid);
  TEST_ASSERT_EQUAL_INT(0, p.barCount);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  #ifdef _WIN32
  _putenv_s("TZ", "UTC0");
  _tzset();
#else
  setenv("TZ", "UTC0", 1);
  tzset();
#endif
  UNITY_BEGIN();
  RUN_TEST(test_parse_forecast);
  RUN_TEST(test_sky_score);
  RUN_TEST(test_night_plan);
  RUN_TEST(test_no_darkness);
  return UNITY_END();
}
