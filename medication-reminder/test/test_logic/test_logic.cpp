#include <unity.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include <alarm_pattern.h>
#include "med_logic.h"

namespace {

void giveDose(Reminder& r, uint16_t tenths = 10, DoseUnit unit = DoseUnit::Tablet) {
  r.doseTenths = tenths;
  r.doseUnit = static_cast<uint8_t>(unit);
}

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
  TEST_ASSERT_EQUAL_INT(0, s.items[0].doseTenths);  // legacy entries have no dose
  TEST_ASSERT_EQUAL_INT(0, s.items[0].doseUnit);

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

void test_name_validation() {
  char n[32];
  snprintf(n, sizeof(n), "  Metformin  ");
  trimName(n);
  TEST_ASSERT_EQUAL_STRING("Metformin", n);
  TEST_ASSERT_TRUE(validName("Metformin"));
  TEST_ASSERT_TRUE(validName("  Vitamin D3 "));
  TEST_ASSERT_FALSE(validName("   "));
  TEST_ASSERT_FALSE(validName(""));
  TEST_ASSERT_TRUE(validName("ABCDEFGHIJKLMNOPQRSTU"));   // 21 chars
  TEST_ASSERT_FALSE(validName("ABCDEFGHIJKLMNOPQRSTUV"));  // 22 chars
  char spaces[] = "   ";
  trimName(spaces);
  TEST_ASSERT_EQUAL_STRING("", spaces);
}

void test_time_digits() {
  uint8_t h = 0, m = 0;
  TEST_ASSERT_TRUE(parseTimeDigits("0830", h, m));
  TEST_ASSERT_EQUAL_INT(8, h);
  TEST_ASSERT_EQUAL_INT(30, m);
  TEST_ASSERT_TRUE(parseTimeDigits("2359", h, m));
  TEST_ASSERT_EQUAL_INT(23, h);
  TEST_ASSERT_EQUAL_INT(59, m);
  TEST_ASSERT_TRUE(parseTimeDigits("0000", h, m));
  TEST_ASSERT_FALSE(parseTimeDigits("2400", h, m));
  TEST_ASSERT_FALSE(parseTimeDigits("1260", h, m));
  TEST_ASSERT_FALSE(parseTimeDigits("830", h, m));
  TEST_ASSERT_FALSE(parseTimeDigits("08a0", h, m));
  TEST_ASSERT_FALSE(parseTimeDigits("", h, m));
}

void test_entry_add_edit_delete_and_capacity() {
  Schedule s;
  Reminder r;
  snprintf(r.name, sizeof(r.name), "Metformin");
  r.hour = 8;
  r.minute = 0;
  r.days = 0x7F;
  giveDose(r);
  TEST_ASSERT_TRUE(setScheduleEntry(s, -1, r));
  TEST_ASSERT_EQUAL_INT(1, s.count);
  // Invalid entries are rejected.
  r.days = 0;
  TEST_ASSERT_FALSE(setScheduleEntry(s, -1, r));
  r.days = 0x1F;
  snprintf(r.name, sizeof(r.name), "   ");
  TEST_ASSERT_FALSE(setScheduleEntry(s, -1, r));
  TEST_ASSERT_EQUAL_INT(1, s.count);
  // A dose is required for new/edited entries.
  Reminder nodose = r;
  snprintf(nodose.name, sizeof(nodose.name), "No dose");
  nodose.doseTenths = 0;
  nodose.doseUnit = 0;
  TEST_ASSERT_FALSE(validReminder(nodose));
  TEST_ASSERT_FALSE(setScheduleEntry(s, -1, nodose));
  TEST_ASSERT_EQUAL_INT(1, s.count);

  // Edit replaces in place, trims the name.
  snprintf(r.name, sizeof(r.name), "  Vitamin D  ");
  r.hour = 12;
  r.minute = 30;
  r.days = 0x1F;
  TEST_ASSERT_TRUE(setScheduleEntry(s, 0, r));
  TEST_ASSERT_EQUAL_INT(1, s.count);
  TEST_ASSERT_EQUAL_STRING("Vitamin D", s.items[0].name);
  TEST_ASSERT_EQUAL_INT(12, s.items[0].hour);
  TEST_ASSERT_FALSE(setScheduleEntry(s, 5, r));

  // Fill to 24, then adding a 25th fails.
  for (int i = s.count; i < kMaxReminders; ++i) {
    Reminder x;
    snprintf(x.name, sizeof(x.name), "Med %d", i + 1);
    x.hour = static_cast<uint8_t>(i);
    x.days = 0x7F;
    giveDose(x);
    TEST_ASSERT_TRUE(setScheduleEntry(s, -1, x));
  }
  TEST_ASSERT_EQUAL_INT(kMaxReminders, s.count);
  TEST_ASSERT_FALSE(setScheduleEntry(s, -1, r));
  // Delete shifts entries down and rejects bad indices.
  TEST_ASSERT_TRUE(deleteScheduleEntry(s, 0));
  TEST_ASSERT_EQUAL_INT(kMaxReminders - 1, s.count);
  TEST_ASSERT_EQUAL_STRING("Med 2", s.items[0].name);
  TEST_ASSERT_FALSE(deleteScheduleEntry(s, 99));
  TEST_ASSERT_FALSE(deleteScheduleEntry(s, -1));
}

void test_status_remap() {
  Schedule oldS, newS;
  Reminder a, b, c, d;
  snprintf(a.name, sizeof(a.name), "A");
  a.hour = 8; a.days = 0x7F;
  snprintf(b.name, sizeof(b.name), "B");
  b.hour = 12; b.days = 0x1F;
  snprintf(c.name, sizeof(c.name), "C");
  c.hour = 20; c.days = 0x7F;
  d = a;
  snprintf(d.name, sizeof(d.name), "D");
  giveDose(a);
  giveDose(b);
  giveDose(c);
  giveDose(d);
  setScheduleEntry(oldS, -1, a);
  setScheduleEntry(oldS, -1, b);
  setScheduleEntry(oldS, -1, c);
  uint32_t oldDay[kMaxReminders] = {0};
  uint8_t oldVal[kMaxReminders] = {0};
  oldDay[0] = 20261229; oldVal[0] = 1;  // A taken
  oldDay[1] = 20261229; oldVal[1] = 2;  // B skipped

  // Reordered + one new entry: statuses follow unchanged entries.
  setScheduleEntry(newS, -1, c);
  setScheduleEntry(newS, -1, b);
  setScheduleEntry(newS, -1, d);
  setScheduleEntry(newS, -1, a);
  uint32_t newDay[kMaxReminders] = {0};
  uint8_t newVal[kMaxReminders] = {0};
  remapStatus(oldS, oldDay, oldVal, newS, newDay, newVal);
  TEST_ASSERT_EQUAL_UINT32(0, newDay[0]);  // C had none
  TEST_ASSERT_EQUAL_UINT32(20261229, newDay[1]);  // B skipped
  TEST_ASSERT_EQUAL_UINT8(2, newVal[1]);
  TEST_ASSERT_EQUAL_UINT32(0, newDay[2]);  // D is new
  TEST_ASSERT_EQUAL_UINT32(20261229, newDay[3]);  // A taken
  TEST_ASSERT_EQUAL_UINT8(1, newVal[3]);

  // Changing B's time makes it a new entry (no carried status).
  Schedule edited = oldS;
  edited.items[1].minute = 15;
  newDay[0] = 99; newVal[0] = 1;
  remapStatus(oldS, oldDay, oldVal, edited, newDay, newVal);
  TEST_ASSERT_EQUAL_UINT32(20261229, newDay[0]);
  TEST_ASSERT_EQUAL_UINT8(1, newVal[0]);
  TEST_ASSERT_EQUAL_UINT32(0, newDay[1]);
  TEST_ASSERT_EQUAL_UINT8(0, newVal[1]);
}

void test_alarm_pattern() {
  ToneAlarm alarm;
  AlarmConfig cfg;
  cfg.beepOnMs = 100;
  cfg.beepOffMs = 50;
  cfg.beepsPerBurst = 3;
  cfg.repeatMs = 1000;
  cfg.maxMs = 2500;
  alarm.configure(cfg);

  TEST_ASSERT_FALSE(alarm.active());
  TEST_ASSERT_FALSE(alarm.update(0));
  alarm.start(0);
  TEST_ASSERT_TRUE(alarm.active());
  // Immediate triple burst (period 150 ms): on 0-100, off 100-150, on 150-250, off 250-300,
  // on 300-400, off 400-450.
  TEST_ASSERT_TRUE(alarm.update(0));
  TEST_ASSERT_TRUE(alarm.update(50));
  TEST_ASSERT_FALSE(alarm.update(100));
  TEST_ASSERT_FALSE(alarm.update(149));
  TEST_ASSERT_TRUE(alarm.update(150));
  TEST_ASSERT_TRUE(alarm.update(200));
  TEST_ASSERT_FALSE(alarm.update(250));
  TEST_ASSERT_TRUE(alarm.update(300));
  TEST_ASSERT_TRUE(alarm.update(350));
  TEST_ASSERT_FALSE(alarm.update(400));
  TEST_ASSERT_FALSE(alarm.update(450));
  TEST_ASSERT_FALSE(alarm.update(999));
  // Second burst at +1000 ms.
  TEST_ASSERT_TRUE(alarm.update(1000));
  TEST_ASSERT_FALSE(alarm.update(1100));
  TEST_ASSERT_FALSE(alarm.update(1500));
  TEST_ASSERT_TRUE(alarm.update(2000));
  // 5-minute (2500 ms) cap ends the alarm.
  TEST_ASSERT_FALSE(alarm.update(2500));
  TEST_ASSERT_FALSE(alarm.active());
  TEST_ASSERT_FALSE(alarm.update(2501));
  TEST_ASSERT_FALSE(alarm.update(3000));
  // Restart queues an immediate burst again; stop cancels.
  alarm.start(5000);
  TEST_ASSERT_TRUE(alarm.update(5000));
  alarm.stop();
  TEST_ASSERT_FALSE(alarm.active());
  TEST_ASSERT_FALSE(alarm.update(5001));
}

void test_case_preserving_name() {
  Schedule s;
  Reminder r;
  snprintf(r.name, sizeof(r.name), "Vitamin D3");
  r.hour = 8;
  r.minute = 30;
  r.days = 0x7F;
  giveDose(r, 20, DoseUnit::Capsule);
  TEST_ASSERT_TRUE(setScheduleEntry(s, -1, r));
  TEST_ASSERT_EQUAL_STRING("Vitamin D3", s.items[0].name);
  r.name[0] = 'v';
  TEST_ASSERT_TRUE(setScheduleEntry(s, -1, r));
  TEST_ASSERT_EQUAL_STRING("vitamin D3", s.items[1].name);
}

void test_schedule_round_trip_24() {
  TEST_ASSERT_EQUAL_INT(24, kMaxReminders);
  Schedule s;
  for (int i = 0; i < kMaxReminders; ++i) {
    Reminder r;
    snprintf(r.name, sizeof(r.name), "Med %02d ABCD EFGH IJKL", i + 1);  // 21 chars
    r.hour = static_cast<uint8_t>(i);
    r.minute = static_cast<uint8_t>((i * 7) % 60);
    r.days = (i % 3 == 0) ? 0x7F : ((i % 3 == 1) ? 0x1F : 0x55);
    r.doseTenths = 999;  // "99.9 <unit>": worst-case length
    r.doseUnit = static_cast<uint8_t>(1 + (i % kDoseUnitCount));
    TEST_ASSERT_TRUE(setScheduleEntry(s, -1, r));
  }
  TEST_ASSERT_EQUAL_INT(kMaxReminders, s.count);

  char text[kScheduleTextLen];
  TEST_ASSERT_TRUE(formatSchedule(s, text, sizeof(text)));
  TEST_ASSERT_TRUE(strlen(text) < sizeof(text));
  printf("24-entry worst-case schedule length: %u chars\n", static_cast<unsigned>(strlen(text)));
  Schedule round;
  TEST_ASSERT_TRUE(parseSchedule(text, round));
  TEST_ASSERT_EQUAL_INT(kMaxReminders, round.count);
  for (int i = 0; i < kMaxReminders; ++i) {
    TEST_ASSERT_EQUAL_STRING(s.items[i].name, round.items[i].name);
    TEST_ASSERT_EQUAL_UINT8(s.items[i].hour, round.items[i].hour);
    TEST_ASSERT_EQUAL_UINT8(s.items[i].minute, round.items[i].minute);
    TEST_ASSERT_EQUAL_HEX8(s.items[i].days, round.items[i].days);
    TEST_ASSERT_EQUAL_UINT16(s.items[i].doseTenths, round.items[i].doseTenths);
    TEST_ASSERT_EQUAL_UINT8(s.items[i].doseUnit, round.items[i].doseUnit);
  }

  // A buffer too small fails cleanly instead of truncating.
  char small[128];
  TEST_ASSERT_FALSE(formatSchedule(s, small, sizeof(small)));

  // Taken/skipped state at the last slot survives an unchanged schedule.
  uint32_t oldDay[kMaxReminders] = {0};
  uint8_t oldVal[kMaxReminders] = {0};
  oldDay[23] = 20261230;
  oldVal[23] = 2;
  uint32_t newDay[kMaxReminders] = {0};
  uint8_t newVal[kMaxReminders] = {0};
  remapStatus(s, oldDay, oldVal, round, newDay, newVal);
  TEST_ASSERT_EQUAL_UINT32(20261230, newDay[23]);
  TEST_ASSERT_EQUAL_UINT8(2, newVal[23]);
}

void test_dose_units_and_format() {
  TEST_ASSERT_EQUAL_INT(10, kDoseUnitCount);
  static const char* const kSing[] = {"", "tablet", "pill", "capsule", "ml",
                                      "drop", "spray", "puff", "sachet", "patch", "unit"};
  static const char* const kPlur[] = {"", "tablets", "pills", "capsules", "ml",
                                      "drops", "sprays", "puffs", "sachets", "patches", "units"};
  for (uint8_t u = 1; u <= kDoseUnitCount; ++u) {
    TEST_ASSERT_EQUAL_STRING(kSing[u], doseUnitName(u, false));
    TEST_ASSERT_EQUAL_STRING(kPlur[u], doseUnitName(u, true));
    TEST_ASSERT_EQUAL_UINT8(u, doseUnitFromName(kSing[u]));
    TEST_ASSERT_EQUAL_UINT8(u, doseUnitFromName(kPlur[u]));
  }
  TEST_ASSERT_EQUAL_UINT8(0, doseUnitFromName("spoon"));
  TEST_ASSERT_EQUAL_UINT8(0, doseUnitFromName(""));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DoseUnit::Pill), doseUnitFromName("PILLS"));

  char b[32];
  formatDose(10, static_cast<uint8_t>(DoseUnit::Tablet), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("1 tablet", b);
  formatDose(20, static_cast<uint8_t>(DoseUnit::Tablet), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("2 tablets", b);
  formatDose(5, static_cast<uint8_t>(DoseUnit::Tablet), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("0.5 tablets", b);
  formatDose(25, static_cast<uint8_t>(DoseUnit::Capsule), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("2.5 capsules", b);
  formatDose(10, static_cast<uint8_t>(DoseUnit::Ml), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("1 ml", b);
  formatDose(50, static_cast<uint8_t>(DoseUnit::Ml), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("5 ml", b);
  formatDose(10, static_cast<uint8_t>(DoseUnit::Patch), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("1 patch", b);
  formatDose(20, static_cast<uint8_t>(DoseUnit::Patch), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("2 patches", b);
  formatDose(10, static_cast<uint8_t>(DoseUnit::Unit), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("1 unit", b);
  formatDose(20, static_cast<uint8_t>(DoseUnit::Unit), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("2 units", b);
  formatDose(0, static_cast<uint8_t>(DoseUnit::Tablet), b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("", b);
  formatDose(10, 0, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("", b);

  TEST_ASSERT_TRUE(validDose(1, static_cast<uint8_t>(DoseUnit::Tablet)));
  TEST_ASSERT_FALSE(validDose(0, static_cast<uint8_t>(DoseUnit::Tablet)));
  TEST_ASSERT_FALSE(validDose(10, 0));
  TEST_ASSERT_FALSE(validDose(10, 11));
  TEST_ASSERT_FALSE(validDose(1000, static_cast<uint8_t>(DoseUnit::Tablet)));

  char a[8];
  formatDoseAmount(20, a, sizeof(a));
  TEST_ASSERT_EQUAL_STRING("2", a);
  formatDoseAmount(25, a, sizeof(a));
  TEST_ASSERT_EQUAL_STRING("2.5", a);
  formatDoseAmount(5, a, sizeof(a));
  TEST_ASSERT_EQUAL_STRING("0.5", a);
  formatDoseAmount(100, a, sizeof(a));
  TEST_ASSERT_EQUAL_STRING("10", a);
  formatDoseAmount(999, a, sizeof(a));
  TEST_ASSERT_EQUAL_STRING("99.9", a);
  formatDoseAmount(0, a, sizeof(a));
  TEST_ASSERT_EQUAL_STRING("", a);
}

void test_parse_dose() {
  uint16_t t = 0;
  uint8_t u = 0;
  const uint8_t tablet = static_cast<uint8_t>(DoseUnit::Tablet);
  const uint8_t pill = static_cast<uint8_t>(DoseUnit::Pill);
  const uint8_t ml = static_cast<uint8_t>(DoseUnit::Ml);
  const uint8_t patch = static_cast<uint8_t>(DoseUnit::Patch);
  const uint8_t unit = static_cast<uint8_t>(DoseUnit::Unit);

  TEST_ASSERT_TRUE(parseDose("2 tablets", t, u));
  TEST_ASSERT_EQUAL_UINT16(20, t);
  TEST_ASSERT_EQUAL_UINT8(tablet, u);
  TEST_ASSERT_TRUE(parseDose("1 tablet", t, u));
  TEST_ASSERT_EQUAL_UINT16(10, t);
  TEST_ASSERT_TRUE(parseDose("0.5 tablets", t, u));
  TEST_ASSERT_EQUAL_UINT16(5, t);
  TEST_ASSERT_TRUE(parseDose("5 ml", t, u));
  TEST_ASSERT_EQUAL_UINT16(50, t);
  TEST_ASSERT_EQUAL_UINT8(ml, u);
  TEST_ASSERT_TRUE(parseDose("2 PILLS", t, u));
  TEST_ASSERT_EQUAL_UINT16(20, t);
  TEST_ASSERT_EQUAL_UINT8(pill, u);
  TEST_ASSERT_TRUE(parseDose("2 patches", t, u));
  TEST_ASSERT_EQUAL_UINT8(patch, u);
  TEST_ASSERT_TRUE(parseDose("1 unit", t, u));
  TEST_ASSERT_EQUAL_UINT8(unit, u);
  TEST_ASSERT_TRUE(parseDose("  12.5   capsules  ", t, u));
  TEST_ASSERT_EQUAL_UINT16(125, t);
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DoseUnit::Capsule), u);

  TEST_ASSERT_FALSE(parseDose("0 tablets", t, u));
  TEST_ASSERT_FALSE(parseDose("2", t, u));
  TEST_ASSERT_FALSE(parseDose("2 spoons", t, u));
  TEST_ASSERT_FALSE(parseDose("2.55 ml", t, u));
  TEST_ASSERT_FALSE(parseDose("100 tablets", t, u));
  TEST_ASSERT_FALSE(parseDose("2ml", t, u));
  TEST_ASSERT_FALSE(parseDose("", t, u));
  TEST_ASSERT_FALSE(parseDose("   ", t, u));
  TEST_ASSERT_FALSE(parseDose("1 tablet extra", t, u));

  char b[32];
  TEST_ASSERT_TRUE(parseDose("0.5 tablets", t, u));
  formatDose(t, u, b, sizeof(b));
  TEST_ASSERT_EQUAL_STRING("0.5 tablets", b);

  // Schedule entries with/without doses; dose-like words in the name stay in the name.
  Schedule s;
  TEST_ASSERT_TRUE(parseSchedule(
      "Med 2 tablets 08:00 daily 1 tablet; Water 12:00 weekdays 2.5 ml; Legacy 09:00 daily", s));
  TEST_ASSERT_EQUAL_INT(3, s.count);
  TEST_ASSERT_EQUAL_STRING("Med 2 tablets", s.items[0].name);
  TEST_ASSERT_EQUAL_UINT16(10, s.items[0].doseTenths);
  TEST_ASSERT_EQUAL_UINT8(tablet, s.items[0].doseUnit);
  TEST_ASSERT_EQUAL_STRING("Water", s.items[1].name);
  TEST_ASSERT_EQUAL_UINT16(25, s.items[1].doseTenths);
  TEST_ASSERT_EQUAL_UINT8(ml, s.items[1].doseUnit);
  TEST_ASSERT_EQUAL_UINT16(0, s.items[2].doseTenths);
  TEST_ASSERT_EQUAL_UINT8(0, s.items[2].doseUnit);

  char out[256];
  TEST_ASSERT_TRUE(formatSchedule(s, out, sizeof(out)));
  TEST_ASSERT_NOT_NULL(strstr(out, "daily 1 tablet"));
  TEST_ASSERT_NOT_NULL(strstr(out, "weekdays 2.5 ml"));
  Schedule round;
  TEST_ASSERT_TRUE(parseSchedule(out, round));
  TEST_ASSERT_EQUAL_INT(3, round.count);
  TEST_ASSERT_EQUAL_STRING("Med 2 tablets", round.items[0].name);
  TEST_ASSERT_EQUAL_UINT16(10, round.items[0].doseTenths);
  TEST_ASSERT_EQUAL_UINT8(tablet, round.items[0].doseUnit);
  TEST_ASSERT_EQUAL_UINT16(25, round.items[1].doseTenths);
  TEST_ASSERT_EQUAL_UINT16(0, round.items[2].doseTenths);
}

void test_dose_amount_digits() {
  uint16_t t = 0;
  TEST_ASSERT_TRUE(parseDoseAmountDigits("2", t));
  TEST_ASSERT_EQUAL_UINT16(20, t);
  TEST_ASSERT_TRUE(parseDoseAmountDigits("0.5", t));
  TEST_ASSERT_EQUAL_UINT16(5, t);
  TEST_ASSERT_TRUE(parseDoseAmountDigits("2.5", t));
  TEST_ASSERT_EQUAL_UINT16(25, t);
  TEST_ASSERT_TRUE(parseDoseAmountDigits("12.5", t));
  TEST_ASSERT_EQUAL_UINT16(125, t);
  TEST_ASSERT_TRUE(parseDoseAmountDigits("0.1", t));
  TEST_ASSERT_EQUAL_UINT16(1, t);
  TEST_ASSERT_TRUE(parseDoseAmountDigits("99.9", t));
  TEST_ASSERT_EQUAL_UINT16(999, t);
  TEST_ASSERT_FALSE(parseDoseAmountDigits("", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("0", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("0.0", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits(".5", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("2.", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("2.55", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("100", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("abc", t));
  TEST_ASSERT_FALSE(parseDoseAmountDigits("1,5", t));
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
  RUN_TEST(test_name_validation);
  RUN_TEST(test_time_digits);
  RUN_TEST(test_entry_add_edit_delete_and_capacity);
  RUN_TEST(test_status_remap);
  RUN_TEST(test_alarm_pattern);
  RUN_TEST(test_case_preserving_name);
  RUN_TEST(test_schedule_round_trip_24);
  RUN_TEST(test_dose_units_and_format);
  RUN_TEST(test_parse_dose);
  RUN_TEST(test_dose_amount_digits);
  return UNITY_END();
}
