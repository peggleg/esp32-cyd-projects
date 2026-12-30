#include "med_logic.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace {

void toLocal(time_t t, struct tm& tm) {
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
}

void trimCopy(char* dst, size_t dstLen, const char* src, size_t srcLen) {
  while (srcLen > 0 && isspace(static_cast<unsigned char>(*src))) {
    ++src;
    --srcLen;
  }
  while (srcLen > 0 && isspace(static_cast<unsigned char>(src[srcLen - 1]))) --srcLen;
  if (srcLen >= dstLen) srcLen = dstLen - 1;
  memcpy(dst, src, srcLen);
  dst[srcLen] = 0;
}

bool parseEntry(const char* entry, size_t len, Reminder& r) {
  char buf[128];
  if (len >= sizeof(buf)) return false;
  memcpy(buf, entry, len);
  buf[len] = 0;

  // Split off the last two whitespace-separated tokens: days and HH:MM.
  char* end = buf + strlen(buf);
  auto prevToken = [&](char*& tokStart) -> bool {
    while (end > buf && isspace(static_cast<unsigned char>(end[-1]))) --end;
    if (end == buf) return false;
    char* p = end;
    while (p > buf && !isspace(static_cast<unsigned char>(p[-1]))) --p;
    tokStart = p;
    *end = 0;
    end = p;
    return true;
  };

  char* daysTok = nullptr;
  char* timeTok = nullptr;
  if (!prevToken(daysTok)) return false;
  if (!prevToken(timeTok)) return false;

  const uint8_t mask = daysFromToken(daysTok);
  if (mask == 0) return false;

  int h = -1, m = -1;
  if (sscanf(timeTok, "%d:%d", &h, &m) != 2) return false;
  if (h < 0 || h > 23 || m < 0 || m > 59) return false;

  char name[kReminderNameLen];
  trimCopy(name, sizeof(name), buf, static_cast<size_t>(timeTok - buf));
  if (name[0] == 0) return false;

  r = Reminder{};
  snprintf(r.name, sizeof(r.name), "%s", name);
  r.hour = static_cast<uint8_t>(h);
  r.minute = static_cast<uint8_t>(m);
  r.days = mask;
  r.enabled = true;
  return true;
}

int weekdayMon0(const struct tm& t) { return (t.tm_wday + 6) % 7; }

}  // namespace

uint8_t daysFromToken(const char* token) {
  if (!token) return 0;
  char lower[32];
  size_t n = 0;
  for (; token[n] && n + 1 < sizeof(lower); ++n) {
    lower[n] = static_cast<char>(tolower(static_cast<unsigned char>(token[n])));
  }
  lower[n] = 0;
  if (strcmp(lower, "daily") == 0 || strcmp(lower, "everyday") == 0) return 0x7F;
  if (strcmp(lower, "weekdays") == 0) return 0x1F;
  if (strcmp(lower, "weekends") == 0) return 0x60;

  // Seven character mask, Mon..Sun: letters on, '-'/'_'/'.' off.
  if (strlen(token) == 7) {
    uint8_t mask = 0;
    for (int i = 0; i < 7; ++i) {
      const char c = static_cast<char>(toupper(static_cast<unsigned char>(token[i])));
      if (c == '-' || c == '_' || c == '.') continue;
      if (c != "MTWTFSS"[i]) return 0;
      mask |= static_cast<uint8_t>(1u << i);
    }
    return mask;
  }
  return 0;
}

bool parseSchedule(const char* text, Schedule& out) {
  out = Schedule{};
  if (!text) return true;
  const char* p = text;
  while (*p && out.count < kMaxReminders) {
    const char* start = p;
    while (*p && *p != ';' && *p != '\n' && *p != '\r') ++p;
    const char* stop = p;
    while (start < stop && isspace(static_cast<unsigned char>(*start))) ++start;
    if (start < stop) {
      Reminder r;
      if (parseEntry(start, static_cast<size_t>(stop - start), r)) {
        out.items[out.count++] = r;
      } else {
        return false;
      }
    }
    if (*p) ++p;
  }
  // Reject trailing content once the schedule is full.
  while (*p) {
    if (*p != ';' && *p != '\n' && *p != '\r' && !isspace(static_cast<unsigned char>(*p))) return false;
    ++p;
  }
  return true;
}

bool formatSchedule(const Schedule& s, char* out, size_t len) {
  if (!out || len == 0) return false;
  out[0] = 0;
  if (s.count == 0) return false;
  size_t used = 0;
  out[0] = 0;
  for (int i = 0; i < s.count; ++i) {
    const Reminder& r = s.items[i];
    char days[24];
    if (r.days == 0x7F) snprintf(days, sizeof(days), "daily");
    else if (r.days == 0x1F) snprintf(days, sizeof(days), "weekdays");
    else if (r.days == 0x60) snprintf(days, sizeof(days), "weekends");
    else {
      char mask[8];
      for (int d = 0; d < 7; ++d) mask[d] = (r.days & (1u << d)) ? "MTWTFSS"[d] : '-';
      mask[7] = 0;
      snprintf(days, sizeof(days), "%s", mask);
    }
    char full[128];
    snprintf(full, sizeof(full), "%s%s %02u:%02u %s", i ? "; " : "", r.name, r.hour, r.minute, days);
    if (used + strlen(full) + 1 > len) return false;
    strcat(out, full);
    used += strlen(full);
  }
  return true;
}

void daysLabel(uint8_t mask, char* out, size_t len) {
  if (!out || len == 0) return;
  if (mask == 0x7F) {
    snprintf(out, len, "Daily");
  } else if (mask == 0x1F) {
    snprintf(out, len, "Weekdays");
  } else if (mask == 0x60) {
    snprintf(out, len, "Weekends");
  } else if (mask == 0) {
    snprintf(out, len, "Never");
  } else {
    static const char* const kShort[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    out[0] = 0;
    size_t used = 0;
    for (int d = 0; d < 7; ++d) {
      if (!(mask & (1u << d))) continue;
      const int n = snprintf(out + used, used < len ? len - used : 0, "%s%s", used ? " " : "", kShort[d]);
      if (n < 0) break;
      used += static_cast<size_t>(n);
      if (used >= len) break;
    }
  }
}

int32_t localDayKey(const struct tm& t) {
  return static_cast<int32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
}

NextDose nextDose(const Schedule& s, time_t now, const uint32_t takenDay[kMaxReminders],
                  const uint8_t takenStatus[kMaxReminders]) {
  NextDose best;
  if (s.count == 0) return best;
  struct tm nowTm;
  toLocal(now, nowTm);
  const int32_t todayKey = localDayKey(nowTm);

  for (int i = 0; i < s.count; ++i) {
    const Reminder& r = s.items[i];
    if (!r.enabled) continue;
    for (int offset = 0; offset <= 7; ++offset) {
      struct tm t = nowTm;
      t.tm_mday += offset;
      t.tm_hour = r.hour;
      t.tm_min = r.minute;
      t.tm_sec = 0;
      t.tm_isdst = -1;
      const time_t due = mktime(&t);
      if (due == static_cast<time_t>(-1)) continue;
      struct tm dueTm;
      toLocal(due, dueTm);
      if (!(r.days & (1u << weekdayMon0(dueTm)))) continue;
      const int32_t dueKey = localDayKey(dueTm);
      const bool done = takenDay[i] == static_cast<uint32_t>(dueKey) &&
                        (takenStatus[i] == 1 || takenStatus[i] == 2);
      if (done) continue;
      if (best.index < 0 || due < best.due || (due == best.due && i < best.index)) {
        best.index = i;
        best.due = due;
        best.today = (dueKey == todayKey);
        best.overdue = best.today && due <= now;
      }
      break;  // earliest remaining occurrence for this reminder found
    }
  }
  return best;
}

int todaysDoses(const Schedule& s, time_t now, int outIdx[], int maxOut) {
  struct tm nowTm;
  toLocal(now, nowTm);
  const int wd = weekdayMon0(nowTm);
  int count = 0;
  for (int i = 0; i < s.count && count < maxOut; ++i) {
    const Reminder& r = s.items[i];
    if (!r.enabled || !(r.days & (1u << wd))) continue;
    // Insertion sort by time of day.
    int pos = count;
    while (pos > 0) {
      const Reminder& prev = s.items[outIdx[pos - 1]];
      if (prev.hour * 60 + prev.minute <= r.hour * 60 + r.minute) break;
      outIdx[pos] = outIdx[pos - 1];
      --pos;
    }
    outIdx[pos] = i;
    ++count;
  }
  return count;
}

bool sameLocalDay(time_t a, time_t b) {
  struct tm ta, tb;
  toLocal(a, ta);
  toLocal(b, tb);
  return localDayKey(ta) == localDayKey(tb);
}

void trimName(char* name) {
  if (!name) return;
  char* start = name;
  while (*start && isspace(static_cast<unsigned char>(*start))) ++start;
  size_t len = strlen(start);
  while (len > 0 && isspace(static_cast<unsigned char>(start[len - 1]))) --len;
  if (start != name) memmove(name, start, len);
  name[len] = 0;
}

bool validName(const char* name) {
  if (!name) return false;
  const char* start = name;
  while (*start && isspace(static_cast<unsigned char>(*start))) ++start;
  const char* end = start + strlen(start);
  while (end > start && isspace(static_cast<unsigned char>(end[-1]))) --end;
  const size_t len = static_cast<size_t>(end - start);
  return len > 0 && len < kReminderNameLen;
}

bool validReminder(const Reminder& r) {
  return validName(r.name) && r.days != 0 && r.hour < 24 && r.minute < 60;
}

bool setScheduleEntry(Schedule& s, int index, const Reminder& rIn) {
  Reminder r = rIn;
  trimName(r.name);
  if (!validReminder(r)) return false;
  r.enabled = true;
  if (index < 0) {
    if (s.count >= kMaxReminders) return false;
    s.items[s.count++] = r;
    return true;
  }
  if (index >= s.count) return false;
  s.items[index] = r;
  return true;
}

bool deleteScheduleEntry(Schedule& s, int index) {
  if (index < 0 || index >= s.count) return false;
  for (int i = index; i + 1 < s.count; ++i) s.items[i] = s.items[i + 1];
  s.items[s.count - 1] = Reminder{};
  --s.count;
  return true;
}

void remapStatus(const Schedule& oldSched, const uint32_t oldDay[kMaxReminders],
                 const uint8_t oldVal[kMaxReminders], const Schedule& newSched,
                 uint32_t newDay[kMaxReminders], uint8_t newVal[kMaxReminders]) {
  bool used[kMaxReminders] = {false};
  for (int i = 0; i < kMaxReminders; ++i) {
    newDay[i] = 0;
    newVal[i] = 0;
  }
  for (int j = 0; j < newSched.count && j < kMaxReminders; ++j) {
    const Reminder& nr = newSched.items[j];
    for (int k = 0; k < oldSched.count && k < kMaxReminders; ++k) {
      if (used[k]) continue;
      const Reminder& orr = oldSched.items[k];
      if (orr.hour == nr.hour && orr.minute == nr.minute && orr.days == nr.days &&
          strcmp(orr.name, nr.name) == 0) {
        newDay[j] = oldDay[k];
        newVal[j] = oldVal[k];
        used[k] = true;
        break;
      }
    }
  }
}

bool parseTimeDigits(const char digits[5], uint8_t& hour, uint8_t& minute) {
  if (!digits || strlen(digits) != 4) return false;
  int d[4];
  for (int i = 0; i < 4; ++i) {
    if (digits[i] < '0' || digits[i] > '9') return false;
    d[i] = digits[i] - '0';
  }
  const int h = d[0] * 10 + d[1];
  const int m = d[2] * 10 + d[3];
  if (h > 23 || m > 59) return false;
  hour = static_cast<uint8_t>(h);
  minute = static_cast<uint8_t>(m);
  return true;
}
