#include <unity.h>

#include <cmath>
#include <cstring>

#include "marine_logic.h"

namespace {

const char* const kMarineFixture = R"JSON({
 "current": {"time":"2026-12-29T17:30","wave_height":2.34,"wave_period":7.95,"wave_direction":270,
  "swell_wave_height":1.36,"swell_wave_period":7.95,"swell_wave_direction":282,"sea_surface_temperature":11.7},
 "daily": {"time":["2026-12-29","2026-12-30","2026-12-31","2027-01-01","2027-01-02"],
  "wave_height_max":[2.66,3.76,null,3.88,2.60],"wave_period_max":[9.05,10.2,11.25,10.6,9.8],
  "swell_wave_height_max":[1.82,2.94,3.54,3.38,2.46],"wind_wave_height_max":[2.18,3.08,3.48,2.68,1.28]}
})JSON";

const char* const kInlandFixture = R"JSON({
 "current": {"time":"2026-12-29T17:30","wave_height":null,"wave_period":null}
})JSON";

void test_parse_marine() {
  MarineData d;
  TEST_ASSERT_TRUE(parseMarine(kMarineFixture, strlen(kMarineFixture), d));
  TEST_ASSERT_TRUE(d.valid);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.34f, d.cur.waveH);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 7.95f, d.cur.wavePeriod);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.36f, d.cur.swellH);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 11.7f, d.cur.sstC);
  TEST_ASSERT_EQUAL_INT(5, d.dayCount);
  // 2026-12-29 is a Tuesday (Mon=0 -> 1).
  TEST_ASSERT_EQUAL_INT(1, d.days[0].weekdayMon0);
  TEST_ASSERT_EQUAL_INT(3, d.days[2].weekdayMon0);  // Thu
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.66f, d.days[0].waveMax);
  TEST_ASSERT_TRUE(std::isnan(d.days[2].waveMax));

  MarineData inland;
  TEST_ASSERT_TRUE(parseMarine(kInlandFixture, strlen(kInlandFixture), inland));
  TEST_ASSERT_FALSE(inland.valid);
}

void test_parse_wind() {
  const char* json = R"JSON({"current":{"temperature_2m":9.4,"wind_speed_10m":18.0,"wind_direction_10m":315,"wind_gusts_10m":29.2}})JSON";
  WindCurrent w;
  TEST_ASSERT_TRUE(parseWind(json, strlen(json), w));
  TEST_ASSERT_TRUE(w.valid);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 18.0f, w.speedKmh);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 29.2f, w.gustKmh);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 9.4f, w.tempC);
}

void test_surf_rating() {
  TEST_ASSERT_TRUE(rateSurf(NAN, 10.0f, 10.0f) == SurfRating::NoData);
  TEST_ASSERT_TRUE(rateSurf(0.2f, 5.0f, 6.0f) == SurfRating::Flat);
  TEST_ASSERT_TRUE(rateSurf(1.6f, 18.0f, 9.0f) == SurfRating::Clean);
  TEST_ASSERT_TRUE(rateSurf(1.6f, 22.0f, 9.0f) == SurfRating::Fun);
  TEST_ASSERT_TRUE(rateSurf(1.6f, 30.0f, 9.0f) == SurfRating::Choppy);
  TEST_ASSERT_TRUE(rateSurf(0.5f, 10.0f, 6.0f) == SurfRating::Small);
  TEST_ASSERT_TRUE(rateSurf(3.5f, 12.0f, 12.0f) == SurfRating::Big);
  TEST_ASSERT_EQUAL_STRING("Clean", surfRatingName(SurfRating::Clean));
  TEST_ASSERT_EQUAL_STRING("No sea data", surfRatingName(SurfRating::NoData));
}

void test_units() {
  TEST_ASSERT_FLOAT_WITHIN(0.01, 5.249, metersToFeet(1.6));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 53.06, cToF(11.7));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 9.72, kmhToKnots(18.0));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse_marine);
  RUN_TEST(test_parse_wind);
  RUN_TEST(test_surf_rating);
  RUN_TEST(test_units);
  return UNITY_END();
}
