#include <unity.h>

#include <cstring>

#include "converters.h"
#include "timer_logic.h"

namespace {

void test_timer_flow() {
  TimerState t;
  timerAdd(t, 10UL * 60 * 1000, 1000);
  TEST_ASSERT_EQUAL_UINT32(600000, t.totalMs);
  TEST_ASSERT_EQUAL_UINT32(600000, t.remainingMs);
  TEST_ASSERT_FALSE(t.running);
  timerToggle(t, 1000);
  TEST_ASSERT_TRUE(t.running);
  timerTick(t, 61000);
  TEST_ASSERT_EQUAL_UINT32(540000, t.remainingMs);
  // Pause holds the remaining time.
  timerToggle(t, 61000);
  TEST_ASSERT_FALSE(t.running);
  timerTick(t, 90000);
  TEST_ASSERT_EQUAL_UINT32(540000, t.remainingMs);
  // Resume, add time, and finish.
  timerToggle(t, 100000);
  timerAdd(t, 60UL * 1000, 110000);  // 10s elapsed while running -> 530s + 60s = 590s
  TEST_ASSERT_EQUAL_UINT32(590000, t.remainingMs);
  TEST_ASSERT_EQUAL_UINT32(660000, t.totalMs);
  timerTick(t, 110000 + 590000);
  TEST_ASSERT_TRUE(t.finished);
  TEST_ASSERT_FALSE(t.running);
  TEST_ASSERT_EQUAL_UINT32(0, t.remainingMs);
  // Adding time clears the alarm and allows restart.
  timerAdd(t, 60UL * 1000, 700000);
  TEST_ASSERT_FALSE(t.finished);
  TEST_ASSERT_EQUAL_UINT32(60000, t.remainingMs);
  timerToggle(t, 700000);
  TEST_ASSERT_TRUE(t.running);
  timerClear(t);
  TEST_ASSERT_FALSE(t.finished);
  TEST_ASSERT_EQUAL_UINT32(0, t.totalMs);
}

void test_timer_clamps_to_12h() {
  TimerState t;
  timerAdd(t, 10UL * 3600 * 1000, 0);
  timerAdd(t, 10UL * 3600 * 1000, 0);
  TEST_ASSERT_EQUAL_UINT32(kTimerMaxMs, t.remainingMs);
  TEST_ASSERT_EQUAL_UINT32(kTimerMaxMs, t.totalMs);
}

void test_format_timer() {
  char b[16];
  formatTimer(0, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("00:00", b);
  formatTimer(1, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("00:01", b);
  formatTimer(59000, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("00:59", b);
  formatTimer(60000, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("01:00", b);
  formatTimer(3661000, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("1:01:01", b);
  formatTimer(3600000, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("1:00:00", b);
}

void test_converters() {
  TEST_ASSERT_FLOAT_WITHIN(0.01, 356.0, conv::cToF(180.0));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 180.0, conv::fToC(356.0));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 100.0, conv::cToF(37.7778));
  TEST_ASSERT_FLOAT_WITHIN(0.02, 3.527, conv::gramsToOunces(100.0));
  TEST_ASSERT_FLOAT_WITHIN(0.02, 100.0, conv::ouncesToGrams(3.527));
  TEST_ASSERT_FLOAT_WITHIN(0.01, 2.113, conv::mlToCups(500.0));
  TEST_ASSERT_FLOAT_WITHIN(0.5, 500.0, conv::cupsToMl(2.113));
}

void test_format_number() {
  char b[24];
  conv::formatNumber(356.0, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("356", b);
  conv::formatNumber(3.527, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("3.53", b);
  conv::formatNumber(2.5, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("2.5", b);
  conv::formatNumber(12.345, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("12.3", b);
  conv::formatNumber(-0.0, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("0", b);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_timer_flow);
  RUN_TEST(test_timer_clamps_to_12h);
  RUN_TEST(test_format_timer);
  RUN_TEST(test_converters);
  RUN_TEST(test_format_number);
  return UNITY_END();
}
