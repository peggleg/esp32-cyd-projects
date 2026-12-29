#include <unity.h>

#include "iss_logic.h"

namespace {

// Reference TLE for 28-29 Dec 2026 and an observer near Aylesbury, UK.
const char* const kLine1 =
    "1 25544U 98067A   26362.66833197  .00006687  00000+0  12486-3 0  9992";
const char* const kLine2 =
    "2 25544  51.6325  57.4853 0006473 177.5750 182.5272 15.50035822601902";
constexpr time_t kStart = 1798563501;
constexpr float kLat = 51.8161f;
constexpr float kLon = -0.8130f;

void test_rejects_bad_tle() {
  IssPassList list;
  TEST_ASSERT_FALSE(predictIssPasses("", kLine2, kLat, kLon, 100.0f, kStart, 24, 10.0f, list));
  TEST_ASSERT_EQUAL_INT(0, list.count);
}

void test_finds_visible_passes_with_tracks() {
  IssPassList list;
  uint32_t ms = 0;
  const bool ok = predictIssPasses(kLine1, kLine2, kLat, kLon, 100.0f, kStart, 72, 10.0f, list, &ms);
  TEST_ASSERT_TRUE(ok);
  TEST_ASSERT_GREATER_THAN(0, list.count);
  for (int i = 0; i < list.count; ++i) {
    const IssPass& p = list.passes[i];
    TEST_ASSERT_TRUE(p.los > kStart);
    TEST_ASSERT_TRUE(p.aos <= p.max);
    TEST_ASSERT_TRUE(p.max <= p.los);
    TEST_ASSERT_TRUE(p.maxEl >= 10.0f && p.maxEl <= 90.0f);
    // AOS/LOS are horizon crossings; sampling is rounded to whole seconds so allow ~1 degree.
    TEST_ASSERT_TRUE(p.el[0] >= -1.0f && p.el[kIssTrackPoints - 1] >= -1.0f);
    TEST_ASSERT_TRUE(p.el[kIssTrackPoints / 2] >= p.el[0]);
    if (i > 0) TEST_ASSERT_TRUE(p.aos >= list.passes[i - 1].los);
  }
}

void test_respects_window_and_min_elevation() {
  IssPassList list;
  TEST_ASSERT_FALSE(predictIssPasses(kLine1, kLine2, kLat, kLon, 100.0f, kStart, 1, 10.0f, list));
  IssPassList high;
  predictIssPasses(kLine1, kLine2, kLat, kLon, 100.0f, kStart, 72, 80.0f, high);
  for (int i = 0; i < high.count; ++i) TEST_ASSERT_TRUE(high.passes[i].maxEl >= 80.0f);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_rejects_bad_tle);
  RUN_TEST(test_finds_visible_passes_with_tracks);
  RUN_TEST(test_respects_window_and_min_elevation);
  return UNITY_END();
}
