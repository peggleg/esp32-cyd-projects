// Medication Reminder: schedule parsing and next-dose calculation. Pure logic, host-tested.
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>

constexpr int kMaxReminders = 8;
constexpr int kReminderNameLen = 22;

// Day mask bits: bit 0 = Monday ... bit 6 = Sunday.
struct Reminder {
  char name[kReminderNameLen] = "";
  uint8_t hour = 8;
  uint8_t minute = 0;
  uint8_t days = 0x7F;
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
