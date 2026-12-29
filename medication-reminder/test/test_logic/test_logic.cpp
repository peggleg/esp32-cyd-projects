#include <unity.h>

#include <cstring>
#include <cstdlib>
#include <ctime>

#include "med_logic.h"

namespace {

void test_parse_days_token() {
  TEST_ASSERT_EQUAL_HEX8(0x7F, daysFromToken("daily"));
  TEST_ASSERT_EQUAL_HEX8(0x7F, daysFromToken("DAILY"));
  TEST_ASSERT_EQUAL_HEX8(0x1F, daysFromToken("weekdays"));
  TEST_ASSERT_EQUAL_HEX8(0x60, daysFromToken("weekends"));
  TEST_ASSERT_EQUAL_HEX8(0x17, daysFromToken("MTW-F--"));
  TEST_ASSERT_EQUAL_HEX8(0x00, daysFromToken("MTX-F--"));
  TEST_ASSERT_EQUAL_HEX8(0x00, daysFromToken("sometimes"));
}

void test_parse_and_format_schedule() {
  Schedule s;
  TEST_ASSERT_TRUE(parseSchedule(
      "Metformin 08:00 daily; Vitamin D 12:30 weekdays; Warfarin 18:05 M-W-F--; Melatonin 21:30 weekends", s));
  TEST_ASSERT_EQUAL_INT(4, s.count);
  TEST_ASSERT_EQUAL_STRING("Metformin", s.items[0].name);
  TEST_ASSERT_EQUAL_INT(8, s.items[0].hour);
  TEST_ASSERT_EQUAL_INT(0, s.items[0].minute);
  TEST_ASSERT_EQUAL_HEX8(0x7F, s.items[0].days);
  TEST_ASSERT_EQUAL_HEX8(0x15, s.items[2].days);
  TEST_ASSERT_EQUAL_INT(5, s.items[2].minute);

  char out[240];
  TEST_ASSERT_TRUE(formatSchedule(s, out, sizeof(out)));
  Schedule round;
  TEST_ASSERT_TRUE(parseSchedule(out, round));
  TEST_ASSERT_EQUAL_INT(s.count, round.count);
  TEST_ASSERT_EQUAL_STRING("Metformin", round.items[0].name);
  TEST_ASSERT_EQUAL_HEX8(0x15, round.items[2].days);

  Schedule bad;
  TEST_ASSERT_FALSE(parseSchedule("Metformin 25:00 daily", bad));
  TEST_ASSERT_FALSE(parseSchedule("Metformin 08:00 someday", bad));
  TEST_ASSERT_FALSE(parseSchedule("08:00 daily", bad));
  TEST_ASSERT_TRUE(parseSchedule("", bad));
  TEST_ASSERT_EQUAL_INT(0, bad.count);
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

void test_next_dose_and_today() {
  Schedule s;
  TEST_ASSERT_TRUE(parseSchedule("Metformin 08:00 daily; Vitamin D 12:30 weekdays; Atorvastatin 20:00 daily", s));
  uint32_t day[kMaxReminders] = {0};
  uint8_t val[kMaxReminders] = {0};
  // Tuesday 29 Dec 2026, 07:41 UTC
  const time_t now = utc(2026, 12, 29, 7, 41);
  NextDose n = nextDose(s, now, day, val);
  TEST_ASSERT_EQUAL_INT(0, n.index);
  TEST_ASSERT_TRUE(n.today);
  TEST_ASSERT_FALSE(n.overdue);
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 29, 8, 0), static_cast<long long>(n.due));

  int today[kMaxReminders];
  const int cnt = todaysDoses(s, now, today, kMaxReminders);
  TEST_ASSERT_EQUAL_INT(3, cnt);
  TEST_ASSERT_EQUAL_INT(0, today[0]);
  TEST_ASSERT_EQUAL_INT(1, today[1]);
  TEST_ASSERT_EQUAL_INT(2, today[2]);

  // After taking Metformin, next is Vitamin D; marking it skipped moves to Atorvastatin.
  day[0] = 20261229;
  val[0] = 1;
  n = nextDose(s, now, day, val);
  TEST_ASSERT_EQUAL_INT(1, n.index);
  day[1] = 20261229;
  val[1] = 2;
  n = nextDose(s, now, day, val);
  TEST_ASSERT_EQUAL_INT(2, n.index);

  // At 08:25 with Metformin not taken it is overdue and still first.
  day[0] = 0;
  val[0] = 0;
  day[1] = 0;
  val[1] = 0;
  n = nextDose(s, utc(2026, 12, 29, 8, 25), day, val);
  TEST_ASSERT_EQUAL_INT(0, n.index);
  TEST_ASSERT_TRUE(n.overdue);
  TEST_ASSERT_TRUE(n.today);

  // After all three taken, the next dose is tomorrow 08:00.
  day[0] = day[1] = day[2] = 20261229;
  val[0] = val[1] = val[2] = 1;
  n = nextDose(s, now, day, val);
  TEST_ASSERT_EQUAL_INT(0, n.index);
  TEST_ASSERT_FALSE(n.today);
  TEST_ASSERT_EQUAL_INT64(utc(2026, 12, 30, 8, 0), static_cast<long long>(n.due));

  // Saturday: Vitamin D is weekdays-only, so the next one is Metformin Monday 08:00.
  Schedule wk;
  TEST_ASSERT_TRUE(parseSchedule("Vitamin D 12:30 weekdays", wk));
  uint32_t d2[kMaxReminders] = {0};
  uint8_t v2[kMaxReminders] = {0};
  const time_t sat = utc(2027, 1, 2, 9, 0);  // Saturday
  n = nextDose(wk, sat, d2, v2);
  TEST_ASSERT_EQUAL_INT(0, n.index);
  TEST_ASSERT_EQUAL_INT64(utc(2027, 1, 4, 12, 30), static_cast<long long>(n.due));
  TEST_ASSERT_EQUAL_INT(0, todaysDoses(wk, sat, today, kMaxReminders));
}

void test_days_label() {
  char b[32];
  daysLabel(0x7F, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("Daily", b);
  daysLabel(0x1F, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("Weekdays", b);
  daysLabel(0x60, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("Weekends", b);
  daysLabel(0x15, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("Mon Wed Fri", b);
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
  RUN_TEST(test_parse_days_token);
  RUN_TEST(test_parse_and_format_schedule);
  RUN_TEST(test_next_dose_and_today);
  RUN_TEST(test_days_label);
  return UNITY_END();
}
