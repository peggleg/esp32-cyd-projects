// Medication Reminder: schedule parsing and next-dose calculation. Pure logic, host-tested.
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>

constexpr int kMaxReminders = 24;
constexpr int kReminderNameLen = 22;
// 24 worst-case entries (21-char name, time, 7-char mask, dose, separators) fit in 1536.
constexpr int kScheduleTextLen = 1536;
constexpr uint16_t kMaxDoseTenths = 999;  // 99.9

enum class DoseUnit : uint8_t {
  None = 0,
  Tablet = 1,
  Pill,
  Capsule,
  Ml,
  Drop,
  Spray,
  Puff,
  Sachet,
  Patch,
  Unit,
};
constexpr int kDoseUnitCount = 10;

// Day mask bits: bit 0 = Monday ... bit 6 = Sunday.
struct Reminder {
  char name[kReminderNameLen] = "";
  uint8_t hour = 8;
  uint8_t minute = 0;
  uint8_t days = 0x7F;
  uint16_t doseTenths = 0;  // 0 = blank/legacy (no dose), else 0.1 steps
  uint8_t doseUnit = 0;     // DoseUnit value; 0 when blank
  bool enabled = true;
};

struct Schedule {
  Reminder items[kMaxReminders];
  int count = 0;
};

struct NextDose {
  int index = -1;
  time_t due = 0;
  bool overdue = false;  // due time has passed and not yet taken/skipped
  bool today = false;    // due falls on the current local day
};

// Parses entries separated by ';' or newlines: "<name> <HH:MM> <days>" where days is
// "daily", "weekdays", "weekends" or a 7-char Mon..Sun mask using letters/dashes (e.g. "MTW-F--").
bool parseSchedule(const char* text, Schedule& out);
// Formats the schedule to the portal field syntax. Returns false when empty.
bool formatSchedule(const Schedule& s, char* out, size_t len);
uint8_t daysFromToken(const char* token);
// Human label for a day mask ("Daily", "Weekdays", "Weekends", "Mon Wed Fri").
void daysLabel(uint8_t mask, char* out, size_t len);

// Local-date key YYYYMMDD for a broken-down local time.
int32_t localDayKey(const struct tm& t);

// Finds the next dose from now. takenDay[i]/takenStatus[i] store the local day key and
// status (0 pending, 1 taken, 2 skipped) of the last action for reminder i.
NextDose nextDose(const Schedule& s, time_t now, const uint32_t takenDay[kMaxReminders],
                  const uint8_t takenStatus[kMaxReminders]);

// Today's scheduled reminders sorted by time (indices into s.items). Returns count.
int todaysDoses(const Schedule& s, time_t now, int outIdx[], int maxOut);

// True when both unix times fall on the same local calendar day.
bool sameLocalDay(time_t a, time_t b);

// --- on-device editor helpers -------------------------------------------------

// Trims leading/trailing spaces in place.
void trimName(char* name);
// Non-empty (after trim) and shorter than kReminderNameLen.
bool validName(const char* name);
// Valid name, at least one day selected, a valid 24-hour time and a dose.
bool validReminder(const Reminder& r);

// --- dose helpers ------------------------------------------------------------
bool validDose(uint16_t tenths, uint8_t unit);
void formatDoseAmount(uint16_t tenths, char* out, size_t len);
void formatDose(uint16_t tenths, uint8_t unit, char* out, size_t len);
const char* doseUnitName(uint8_t unit, bool plural);
uint8_t doseUnitFromName(const char* token);
// Parses "<amount> <unit>" (e.g. "2 tablets", "5 ml"); accepts singular/plural unit names.
bool parseDose(const char* text, uint16_t& tenths, uint8_t& unit);
// Parses keypad input (up to one decimal, 0.1..99.9) into tenths.
bool parseDoseAmountDigits(const char* digits, uint16_t& tenths);
// Adds (index < 0) or replaces (index >= 0) a validated entry. Fails when full or invalid.
bool setScheduleEntry(Schedule& s, int index, const Reminder& r);
// Removes an entry and shifts later ones down.
bool deleteScheduleEntry(Schedule& s, int index);
// Carries taken/skipped state across an edit by matching unchanged entries
// (name + time + days); new or changed entries get status 0.
void remapStatus(const Schedule& oldSched, const uint32_t oldDay[kMaxReminders],
                 const uint8_t oldVal[kMaxReminders], const Schedule& newSched,
                 uint32_t newDay[kMaxReminders], uint8_t newVal[kMaxReminders]);
// Parses four keypad digits as HHMM in 24-hour form (e.g. "0830" -> 8:30).
bool parseTimeDigits(const char digits[5], uint8_t& hour, uint8_t& minute);
