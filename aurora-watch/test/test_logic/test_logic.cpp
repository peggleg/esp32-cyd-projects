#include <unity.h>

#include <cstring>

#include "aurora_logic.h"

namespace {

const char* const kKpFixture = R"JSON([
 {"time_tag":"2026-12-29T15:00:00","kp":4.33,"observed":"observed","noaa_scale":null},
 {"time_tag":"2026-12-29T18:00:00","kp":5.33,"observed":"observed","noaa_scale":"G1"},
 {"time_tag":"2026-12-29T21:00:00","kp":6.67,"observed":"predicted","noaa_scale":"G2"},
 {"time_tag":"2026-12-30T00:00:00","kp":4.0,"observed":"predicted","noaa_scale":null},
 {"time_tag":"2026-12-30T21:00:00","kp":8.0,"observed":"predicted","noaa_scale":"G4"}
])JSON";

void test_parse_iso_utc() {
  TEST_ASSERT_EQUAL_INT64(1798569000, static_cast<long long>(parseIsoUtc("2026-12-29T18:30:00")));
  TEST_ASSERT_EQUAL_INT64(1798569000, static_cast<long long>(parseIsoUtc("2026-12-29T18:30:00Z")));
  TEST_ASSERT_EQUAL_INT64(0, static_cast<long long>(parseIsoUtc("nonsense")));
}

void test_parse_kp_forecast() {
  KpData d;
  const time_t now = parseIsoUtc("2026-12-29T18:10:00");
  TEST_ASSERT_TRUE(parseKpForecast(kKpFixture, strlen(kKpFixture), now, d));
  TEST_ASSERT_EQUAL_INT(5, d.count);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.33f, d.currentKp);
  TEST_ASSERT_EQUAL_INT64(1798567200, static_cast<long long>(d.currentTime));
  // 8.0 at +27h is outside the 24 h window, so the peak is 6.67 at +3h.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 6.67f, d.next24MaxKp);
  TEST_ASSERT_EQUAL_INT64(1798578000, static_cast<long long>(d.next24MaxTime));
}

void test_summary_and_gscale() {
  const char* wind = R"JSON([{"proton_speed": 606, "time_tag": "2026-12-29T17:02:00Z"}])JSON";
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 606.0f, parseSummaryValue(wind, strlen(wind), "proton_speed"));
  const char* mag = R"JSON([{"bt": 6, "bz_gsm": -7, "time_tag": "2026-12-29T17:02:00Z"}])JSON";
  TEST_ASSERT_FLOAT_WITHIN(0.1f, -7.0f, parseSummaryValue(mag, strlen(mag), "bz_gsm"));
  const char* flare = R"JSON([{"current_class": "B4.1"}])JSON";
  char cls[8] = "";
  TEST_ASSERT_TRUE(parseSummaryString(flare, strlen(flare), "current_class", cls, sizeof(cls)));
  TEST_ASSERT_EQUAL_STRING("B4.1", cls);
  TEST_ASSERT_EQUAL_STRING("G0", gScaleFor(3.9f));
  TEST_ASSERT_EQUAL_STRING("G1", gScaleFor(5.0f));
  TEST_ASSERT_EQUAL_STRING("G3", gScaleFor(7.2f));
  TEST_ASSERT_EQUAL_STRING("G5", gScaleFor(9.0f));
  TEST_ASSERT_EQUAL_STRING("Quiet", kpDescription(2.0f));
  TEST_ASSERT_EQUAL_STRING("Minor storm", kpDescription(5.0f));
}

void test_geomagnetic_latitude_and_outlook() {
  const float uk = geomagneticLatitude(51.8161f, -0.8130f);
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 54.6f, uk);
  // A high-latitude observer (Tromso, Norway).
  const float tromso = geomagneticLatitude(69.65f, 18.96f);
  TEST_ASSERT_TRUE(tromso > 64.0f);
  TEST_ASSERT_TRUE(outlookFor(uk, 2.0f) == AuroraOutlook::Unlikely);
  TEST_ASSERT_TRUE(outlookFor(uk, 7.0f) == AuroraOutlook::Horizon);
  TEST_ASSERT_TRUE(outlookFor(uk, 9.0f) == AuroraOutlook::Overhead);
  TEST_ASSERT_TRUE(outlookFor(tromso, 2.0f) == AuroraOutlook::Horizon);
  TEST_ASSERT_TRUE(outlookFor(tromso, 4.0f) == AuroraOutlook::Overhead);
  TEST_ASSERT_TRUE(outlookFor(-60.0f, 6.0f) == AuroraOutlook::Horizon);
  TEST_ASSERT_TRUE(outlookFor(-60.0f, 7.0f) == AuroraOutlook::Overhead);
  TEST_ASSERT_EQUAL_STRING("Low on horizon", outlookName(AuroraOutlook::Horizon));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_parse_iso_utc);
  RUN_TEST(test_parse_kp_forecast);
  RUN_TEST(test_summary_and_gscale);
  RUN_TEST(test_geomagnetic_latitude_and_outlook);
  return UNITY_END();
}
