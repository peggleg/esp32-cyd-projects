#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "theme.h"

namespace medui {
namespace {

TFT_eSPI* g_tft = nullptr;

constexpr int BACK_X = 6, BACK_Y = 2, BACK_W = 74, BACK_H = 20;
constexpr int TODAY_PREV_X = 196, TODAY_PREV_Y = 123, TODAY_PREV_W = 22, TODAY_PREV_H = 14;
constexpr int TODAY_NEXT_X = 290, TODAY_NEXT_Y = 123, TODAY_NEXT_W = 22, TODAY_NEXT_H = 14;
constexpr int LIST_PREV_X = 164, LIST_PREV_Y = 208, LIST_PREV_W = 30, LIST_PREV_H = 24;
constexpr int LIST_NEXT_X = 282, LIST_NEXT_Y = 208, LIST_NEXT_W = 30, LIST_NEXT_H = 24;

void text(const char* s, int x, int y, uint8_t font, uint16_t color, uint8_t datum = TL_DATUM) {
  g_tft->setTextFont(font);
  g_tft->setTextSize(1);
  g_tft->setTextDatum(datum);
  g_tft->setTextColor(color);
  g_tft->drawString(s, x, y);
}

void pill(int x, int y, int w, int h, const char* label, uint16_t fill, uint16_t line,
          uint16_t fg, uint8_t font = 2, bool border = true) {
  g_tft->fillRoundRect(x, y, w, h, 7, fill);
  if (border) g_tft->drawRoundRect(x, y, w, h, 7, line);
  const int ty = font == 2 ? (y + (h - 16) / 2 + 1) : (y + (h - 8) / 2 + 1);
  text(label, x + w / 2, ty, font, fg, TC_DATUM);
}

void pagerButton(int x, int y, int w, int h, const char* label, bool enabled, uint8_t font) {
  const Palette& p = palette();
  pill(x, y, w, h, label, enabled ? p.btn : p.btnDisabled, p.btnLine,
       enabled ? p.label : p.btnDisabledInk, font);
}

void toLocal(time_t t, struct tm& tm) {
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
}

void timeStr(time_t t, char* out, size_t len) {
  struct tm tm;
  toLocal(t, tm);
  snprintf(out, len, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

void dateLabel(time_t now, time_t t, char* out, size_t len) {
  struct tm a, b;
  toLocal(now, a);
  toLocal(t, b);
  const int32_t da = localDayKey(a);
  const int32_t db = localDayKey(b);
  if (da == db) {
    snprintf(out, len, "Today");
  } else {
    struct tm next = a;
    next.tm_mday += 1;
    next.tm_hour = 12;
    next.tm_min = 0;
    next.tm_isdst = -1;
    const time_t nt = mktime(&next);
    struct tm nb;
    toLocal(nt, nb);
    if (localDayKey(nb) == db) snprintf(out, len, "Tomorrow");
    else strftime(out, len, "%a %d %b", &b);
  }
}

void durStr(long sec, char* out, size_t len) {
  if (sec < 3600) {
    const long m = (sec + 59) / 60;
    snprintf(out, len, "%ld min", m < 1 ? 1 : m);
  } else {
    const long m = (sec % 3600 + 59) / 60;
    snprintf(out, len, "%ldh %02ldm", sec / 3600, m == 60 ? 59 : m);
  }
}

void drawThemeChip(const Model& m) {
  const Palette& p = palette();
  g_tft->fillRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btn);
  g_tft->drawRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btnLine);
  text(m.light ? "DARK" : "LIGHT", THEME_X + THEME_W / 2, THEME_Y + 5, 1, p.label, TC_DATUM);
}

void drawCalChip() {
  const Palette& p = palette();
  g_tft->fillRoundRect(CAL_X, CAL_Y, CAL_W, CAL_H, 6, p.btn);
  g_tft->drawRoundRect(CAL_X, CAL_Y, CAL_W, CAL_H, 6, p.btnLine);
  text("CAL", CAL_X + CAL_W / 2, CAL_Y + 5, 1, p.label, TC_DATUM);
}

void drawSubTop(const Model& m, const char* title, const char* backLabel) {
  const Palette& p = palette();
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  pill(BACK_X, BACK_Y, BACK_W, BACK_H, backLabel, p.btn, p.btnLine, p.label, 2);
  text(title, 92, 5, 2, p.label);
  drawCalChip();
  drawThemeChip(m);
}

void drawMain(const Model& m) {
  const Palette& p = palette();
  char buf[96];
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text("MED REMINDER", 8, 5, 2, p.label);
  char clock[12] = "--:--";
  if (m.haveClock) timeStr(m.now, clock, sizeof(clock));
  text(clock, 262, 5, 2, p.ink, TR_DATUM);
  drawCalChip();
  drawThemeChip(m);

  const int cardX = 8, cardW = W - 16;

  if (!m.haveClock) {
    g_tft->fillRoundRect(cardX, 30, cardW, 176, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 176, 10, p.cardLine);
    text("Waiting for the clock...", W / 2, 96, 4, p.dim, MC_DATUM);
    text("Wi-Fi connected; network time not synced yet", W / 2, 128, 2, p.faint, MC_DATUM);
    if (m.message[0]) text(m.message, W / 2, 154, 2, p.warn, MC_DATUM);
  } else if (m.sched.count == 0) {
    g_tft->fillRoundRect(cardX, 30, cardW, 176, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 176, 10, p.cardLine);
    text("No medications yet", W / 2, 54, 4, p.ink, MC_DATUM);
    text("Tap MEDS below to add one on the device.", W / 2, 96, 2, p.dim, MC_DATUM);
    text("Each entry needs a name, time and days.", W / 2, 114, 2, p.dim, MC_DATUM);
    snprintf(buf, sizeof(buf), "Up to %d dose entries.", kMaxReminders);
    text(buf, W / 2, 142, 2, p.accent, MC_DATUM);
    text("SETUP stays available for Wi-Fi and location.", W / 2, 164, 1, p.faint, MC_DATUM);
  } else {
    // Next dose card
    const bool hasNext = m.next.index >= 0 && m.next.index < m.sched.count;
    const bool overdue = hasNext && m.next.overdue;
    const bool pulse = overdue && m.alarmActive && m.alarmPhase;
    const uint16_t cardBg = pulse ? p.bad : p.card;
    const uint16_t cardInk = pulse ? p.onAccent : p.ink;
    const uint16_t cardAlert = pulse ? p.onAccent : p.bad;
    g_tft->fillRoundRect(cardX, 30, cardW, 88, 10, cardBg);
    g_tft->drawRoundRect(cardX, 30, cardW, 88, 10, overdue ? p.bad : p.cardLine);
    g_tft->fillRoundRect(cardX, 122, cardW, 84, 10, p.card);
    g_tft->drawRoundRect(cardX, 122, cardW, 84, 10, p.cardLine);

    if (!hasNext) {
      text("NEXT DOSE", 18, 38, 2, p.label);
      text("No upcoming doses", 18, 64, 4, p.dim);
    } else {
      const Reminder& r = m.sched.items[m.next.index];
      text(overdue ? "DOSE DUE" : "NEXT DOSE", 18, 38, 2, overdue ? cardAlert : p.label);

      g_tft->setTextFont(4);
      const int nameW = g_tft->textWidth(r.name);
      if (nameW <= 150) text(r.name, 18, 54, 4, cardInk);
      else text(r.name, 18, 63, 2, cardInk);

      char tstr[12];
      timeStr(m.next.due, tstr, sizeof(tstr));
      text(tstr, 302, 54, 4, overdue ? cardAlert : p.accent, TR_DATUM);

      if (overdue) {
        char d[24];
        durStr(static_cast<long>(m.now - m.next.due), d, sizeof(d));
        snprintf(buf, sizeof(buf), "overdue %s", d);
        text(buf, 18, 96, 2, cardAlert);
      } else {
        char d[24];
        durStr(static_cast<long>(m.next.due - m.now), d, sizeof(d));
        char day[16];
        dateLabel(m.now, m.next.due, day, sizeof(day));
        if (m.next.today) snprintf(buf, sizeof(buf), "in %s", d);
        else snprintf(buf, sizeof(buf), "%s - in %s", day, d);
        text(buf, 18, 96, 2, p.accent);
      }

      if (m.next.today) {
        if (m.next.overdue) {
          pill(SKIP_X, SKIP_Y, SKIP_W, SKIP_H, "SKIP", pulse ? p.card : p.btn,
               pulse ? p.card : p.btnLine, pulse ? p.bad : p.label, 2);
        }
        pill(TAKEN_X, TAKEN_Y, TAKEN_W, TAKEN_H, "TAKEN", pulse ? p.card : p.accent,
             pulse ? p.card : p.accent, pulse ? p.bad : p.onAccent, 2, false);
      }
    }

    // Today's schedule: 4 rows per page with prev/next paging.
    text("TODAY", 18, 127, 1, p.dim);
    const int todayPages = m.todayCount > 0 ? (m.todayCount + 3) / 4 : 1;
    int page = m.todayPage;
    if (page < 0) page = 0;
    if (page >= todayPages) page = todayPages - 1;
    if (todayPages > 1) {
      pagerButton(TODAY_PREV_X, TODAY_PREV_Y, TODAY_PREV_W, TODAY_PREV_H, "<", page > 0, 1);
      pagerButton(TODAY_NEXT_X, TODAY_NEXT_Y, TODAY_NEXT_W, TODAY_NEXT_H, ">", page + 1 < todayPages, 1);
      snprintf(buf, sizeof(buf), "%d/%d", page + 1, todayPages);
      text(buf, 286, 127, 1, p.dim, TR_DATUM);
    } else if (m.todayCount == 0) {
      text("Nothing scheduled today", 18, 158, 2, p.dim);
    }
    struct tm nowTm;
    toLocal(m.now, nowTm);
    const int32_t todayKey = localDayKey(nowTm);
    const int start = page * 4;
    int rows = m.todayCount - start;
    if (rows < 0) rows = 0;
    if (rows > 4) rows = 4;
    for (int row = 0; row < rows; ++row) {
      const int ri = m.todayIdx[start + row];
      const Reminder& r = m.sched.items[ri];
      const int y = 138 + row * 16;
      snprintf(buf, sizeof(buf), "%02u:%02u", r.hour, r.minute);
      struct tm dueTm = nowTm;
      dueTm.tm_hour = r.hour;
      dueTm.tm_min = r.minute;
      dueTm.tm_sec = 0;
      dueTm.tm_isdst = -1;
      const time_t due = mktime(&dueTm);
      uint8_t st = 0;
      if (m.statusDay[ri] == static_cast<uint32_t>(todayKey)) st = m.statusVal[ri];
      const char* status = "UPCOMING";
      uint16_t sc = p.faint;
      uint16_t tc = p.ink;
      if (st == 1) {
        status = "TAKEN";
        sc = p.good;
        tc = p.dim;
      } else if (st == 2) {
        status = "SKIPPED";
        sc = p.dim;
        tc = p.dim;
      } else if (due <= m.now) {
        status = "DUE";
        sc = p.bad;
        tc = p.bad;
      }
      text(buf, 18, y, 2, tc);
      text(r.name, 58, y, 2, tc);
      text(status, 302, y + 4, 1, sc, TR_DATUM);
    }
  }

  // Footer: MEDS + SETUP buttons, hint and disclaimer.
  pill(MEDS_X, FOOT_Y, FOOT_W, FOOT_H, "MEDS", p.btn, p.btnLine, p.label, 2);
  pill(SETUP_X, FOOT_Y, FOOT_W, FOOT_H, "SETUP", p.btn, p.btnLine, p.label, 2);
  if (m.message[0]) text(m.message, 128, 213, 1, p.warn);
  else text("Tap a dose to mark taken", 128, 213, 1, p.dim);
  text("Reminder only - not a medical device", 8, 231, 1, p.faint);
}

void drawList(const Model& m) {
  const Palette& p = palette();
  drawSubTop(m, "MEDICATIONS", "< BACK");
  char buf[64];
  if (m.sched.count == 0) {
    text("No medications yet", W / 2, 86, 4, p.ink, MC_DATUM);
    text("Tap + ADD MEDICATION to create one.", W / 2, 118, 2, p.dim, MC_DATUM);
  }
  const int pages = m.sched.count > 0 ? (m.sched.count + 7) / 8 : 1;
  int page = m.listPage;
  if (page < 0) page = 0;
  if (page >= pages) page = pages - 1;
  const int start = page * 8;
  for (int row = 0; row < 8; ++row) {
    const int i = start + row;
    if (i >= m.sched.count) break;
    const Reminder& r = m.sched.items[i];
    const int y = 28 + row * 22;
    g_tft->fillRoundRect(8, y, W - 16, 20, 6, p.card);
    g_tft->drawRoundRect(8, y, W - 16, 20, 6, p.cardLine);
    text(r.name, 16, y + 2, 2, p.ink);
    snprintf(buf, sizeof(buf), "%02u:%02u", r.hour, r.minute);
    text(buf, 242, y + 2, 2, p.ink, TR_DATUM);
    daysLabel(r.days, buf, sizeof(buf));
    text(buf, 304, y + 6, 1, p.dim, TR_DATUM);
  }
  if (m.sched.count < kMaxReminders) {
    pill(8, 208, 150, 24, "+ ADD MEDICATION", p.accent, p.accent, p.onAccent, 2, false);
  } else {
    snprintf(buf, sizeof(buf), "%d ENTRIES MAX", kMaxReminders);
    pill(8, 208, 150, 24, buf, p.btnDisabled, p.btnLine, p.btnDisabledInk, 2);
  }
  if (pages > 1) {
    pagerButton(LIST_PREV_X, LIST_PREV_Y, LIST_PREV_W, LIST_PREV_H, "<", page > 0, 2);
    pagerButton(LIST_NEXT_X, LIST_NEXT_Y, LIST_NEXT_W, LIST_NEXT_H, ">", page + 1 < pages, 2);
    snprintf(buf, sizeof(buf), "%d/%d", page + 1, pages);
    text(buf, 238, 212, 2, p.label, TC_DATUM);
    if (m.message[0]) text(m.message, 304, 231, 1, p.warn, TR_DATUM);
    else text("Tap a row to edit", 304, 231, 1, p.dim, TR_DATUM);
  } else if (m.message[0]) {
    text(m.message, 304, 216, 1, p.warn, TR_DATUM);
  } else {
    text("Tap a row to edit", 304, 216, 1, p.dim, TR_DATUM);
  }
}

void drawEdit(const Model& m) {
  const Palette& p = palette();
  drawSubTop(m, "MEDICATION", "< MEDS");
  const int rowY[3] = {30, 70, 110};
  const char* labels[3] = {"NAME", "TIME", "DAYS"};
  const bool hasName = m.draft.name[0] != 0;
  char timeVal[12];
  snprintf(timeVal, sizeof(timeVal), "%02u:%02u", m.draft.hour, m.draft.minute);
  char daysVal[32];
  if (m.draft.days == 0) snprintf(daysVal, sizeof(daysVal), "Pick days");
  else daysLabel(m.draft.days, daysVal, sizeof(daysVal));
  const char* values[3] = {hasName ? m.draft.name : "(tap to enter name)", timeVal, daysVal};
  const bool isPlaceholder[3] = {!hasName, false, m.draft.days == 0};
  for (int i = 0; i < 3; ++i) {
    g_tft->fillRoundRect(8, rowY[i], W - 16, 34, 8, p.card);
    g_tft->drawRoundRect(8, rowY[i], W - 16, 34, 8, p.cardLine);
    text(labels[i], 16, rowY[i] + 4, 1, p.dim);
    text(values[i], 16, rowY[i] + 16, 2, isPlaceholder[i] ? p.faint : p.ink);
  }
  const bool canSave = validReminder(m.draft);
  pill(8, 154, W - 16, 32, "SAVE", canSave ? p.accent : p.btnDisabled, p.accent,
       canSave ? p.onAccent : p.btnDisabledInk, 2, false);
  if (m.editIndex >= 0) {
    if (m.deleteArmed) {
      pill(8, 194, W - 16, 30, "SURE? TAP AGAIN", p.bad, p.bad, p.onAccent, 2, false);
    } else {
      pill(8, 194, W - 16, 30, "DELETE", p.btn, p.dangerLine, p.bad, 2);
    }
  } else {
    text("Fill Name, Time and Days, then SAVE.", W / 2, 204, 1, p.faint, TC_DATUM);
  }
}

void drawNamePad(const Model& m) {
  const Palette& p = palette();
  drawSubTop(m, "NAME", "< BACK");
  g_tft->fillRoundRect(8, 28, W - 16, 34, 8, p.card);
  g_tft->drawRoundRect(8, 28, W - 16, 34, 8, p.cardLine);
  const bool empty = m.draft.name[0] == 0;
  text(empty ? "Type a name" : m.draft.name, 16, 37, 2, empty ? p.faint : p.ink);
  char count[12];
  snprintf(count, sizeof(count), "%u/%d", static_cast<unsigned>(strlen(m.draft.name)), kReminderNameLen - 1);
  text(count, W - 16, 42, 1, p.dim, TR_DATUM);

  const int x0 = 7, y0 = 68, kw = 42, kh = 26, gx = 44, gy = 28;
  char lbl[2] = {0, 0};
  for (int row = 0; row < 5; ++row) {
    for (int col = 0; col < 7; ++col) {
      const int idx = row * 7 + col;
      if (idx < 26) lbl[0] = static_cast<char>((m.shift ? 'A' : 'a') + idx);
      else lbl[0] = static_cast<char>('0' + (idx - 26));
      pill(x0 + col * gx, y0 + row * gy, kw, kh, lbl, p.btn, p.btnLine, p.label, 2);
    }
  }
  const int ry = y0 + 5 * gy;
  pill(x0 + 0 * gx, ry, kw, kh, "9", p.btn, p.btnLine, p.label, 2);
  pill(x0 + 1 * gx, ry, kw, kh, "-", p.btn, p.btnLine, p.label, 2);
  if (m.shift) pill(x0 + 2 * gx, ry, kw, kh, "SHIFT", p.accent, p.accent, p.onAccent, 1, false);
  else pill(x0 + 2 * gx, ry, kw, kh, "SHIFT", p.btn, p.btnLine, p.label, 1);
  pill(x0 + 3 * gx, ry, kw, kh, "SPACE", p.btn, p.btnLine, p.label, 1);
  pill(x0 + 4 * gx, ry, kw, kh, "DEL", p.btn, p.btnLine, p.label, 2);
  pill(x0 + 5 * gx, ry, 2 * gx - 2, kh, "OK", p.accent, p.accent, p.onAccent, 2, false);
}

void drawTimePad(const Model& m) {
  const Palette& p = palette();
  drawSubTop(m, "TIME", "< BACK");
  g_tft->fillRoundRect(8, 28, W - 16, 54, 8, p.card);
  g_tft->drawRoundRect(8, 28, W - 16, 54, 8, p.cardLine);
  char disp[6] = "__:__";
  const size_t len = strlen(m.timeDigits);
  const int pos[4] = {0, 1, 3, 4};
  for (size_t i = 0; i < len && i < 4; ++i) disp[pos[i]] = m.timeDigits[i];
  uint8_t hh = 0, mm = 0;
  const bool complete = len == 4;
  const bool valid = complete && parseTimeDigits(m.timeDigits, hh, mm);
  const uint16_t dc = complete ? (valid ? p.ink : p.bad) : p.dim;
  text(disp, W / 2, 52, 4, dc, MC_DATUM);
  if (complete && !valid) {
    text("Not a valid time (00:00-23:59)", W / 2, 70, 1, p.bad, TC_DATUM);
  } else {
    text("Type 4 digits, 24-hour (e.g. 0800)", W / 2, 70, 1, p.dim, TC_DATUM);
  }

  static const char* const kKeys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "DEL", "0", "OK"};
  const int xs[3] = {14, 114, 214};
  for (int i = 0; i < 12; ++i) {
    const int r = i / 3, c = i % 3;
    const int y = 88 + r * 38;
    if (i == 11) {
      if (valid) pill(xs[c], y, 92, 34, kKeys[i], p.accent, p.accent, p.onAccent, 2, false);
      else pill(xs[c], y, 92, 34, kKeys[i], p.btnDisabled, p.btnLine, p.btnDisabledInk, 2);
    } else {
      pill(xs[c], y, 92, 34, kKeys[i], p.btn, p.btnLine, p.label, 2);
    }
  }
}

void drawDays(const Model& m) {
  const Palette& p = palette();
  drawSubTop(m, "DAYS", "< BACK");
  static const char* const kPresets[3] = {"Daily", "Weekdays", "Weekends"};
  static const uint8_t kMasks[3] = {0x7F, 0x1F, 0x60};
  const int px[3] = {8, 112, 216};
  for (int i = 0; i < 3; ++i) {
    if (m.draft.days == kMasks[i]) pill(px[i], 34, 96, 32, kPresets[i], p.accent, p.accent, p.onAccent, 2, false);
    else pill(px[i], 34, 96, 32, kPresets[i], p.btn, p.btnLine, p.label, 2);
  }
  static const char* const kDays[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  for (int i = 0; i < 7; ++i) {
    const bool on = (m.draft.days & (1u << i)) != 0;
    if (on) pill(8 + i * 44, 86, 40, 46, kDays[i], p.accent, p.accent, p.onAccent, 2, false);
    else pill(8 + i * 44, 86, 40, 46, kDays[i], p.btn, p.btnLine, p.label, 2);
  }
  const bool ok = m.draft.days != 0;
  pill(8, 150, W - 16, 34, "DONE", ok ? p.accent : p.btnDisabled, p.accent,
       ok ? p.onAccent : p.btnDisabledInk, 2, false);
  text(ok ? "Tap presets or individual days" : "Pick at least one day", W / 2, 200, 2,
       ok ? p.dim : p.warn, TC_DATUM);
}

}  // namespace

void begin(TFT_eSPI* display) { g_tft = display; }

bool themeHit(int x, int y) {
  return x >= THEME_X && x < THEME_X + THEME_W && y >= THEME_Y && y < THEME_Y + THEME_H;
}
bool calHit(int x, int y) {
  return x >= CAL_X && x < CAL_X + CAL_W && y >= CAL_Y && y < CAL_Y + CAL_H;
}
bool medsHit(int x, int y) {
  return x >= MEDS_X && x < MEDS_X + FOOT_W && y >= FOOT_Y && y < FOOT_Y + FOOT_H;
}
bool setupHit(int x, int y) {
  return x >= SETUP_X && x < SETUP_X + FOOT_W && y >= FOOT_Y && y < FOOT_Y + FOOT_H;
}
bool takenHit(int x, int y) {
  return x >= TAKEN_X && x < TAKEN_X + TAKEN_W && y >= TAKEN_Y && y < TAKEN_Y + TAKEN_H;
}
bool skipHit(int x, int y) {
  return x >= SKIP_X && x < SKIP_X + SKIP_W && y >= SKIP_Y && y < SKIP_Y + SKIP_H;
}
int todayRowHit(int x, int y) {
  if (x < 8 || x >= W - 8 || y < 138 || y >= 202) return -1;
  const int row = (y - 138) / 16;
  return (row >= 0 && row < 4) ? row : -1;
}
bool todayPrevHit(int x, int y) {
  return x >= TODAY_PREV_X && x < TODAY_PREV_X + TODAY_PREV_W && y >= TODAY_PREV_Y &&
         y < TODAY_PREV_Y + TODAY_PREV_H;
}
bool todayNextHit(int x, int y) {
  return x >= TODAY_NEXT_X && x < TODAY_NEXT_X + TODAY_NEXT_W && y >= TODAY_NEXT_Y &&
         y < TODAY_NEXT_Y + TODAY_NEXT_H;
}
bool backHit(int x, int y) {
  return x >= BACK_X && x < BACK_X + BACK_W && y >= BACK_Y && y < BACK_Y + BACK_H;
}
int listRowHit(int x, int y) {
  if (x < 8 || x >= W - 8 || y < 28 || y >= 204) return -1;
  const int offset = y - 28;
  const int row = offset / 22;
  if (offset % 22 >= 20) return -1;
  return (row >= 0 && row < 8) ? row : -1;
}
bool listPrevHit(int x, int y) {
  return x >= LIST_PREV_X && x < LIST_PREV_X + LIST_PREV_W && y >= LIST_PREV_Y &&
         y < LIST_PREV_Y + LIST_PREV_H;
}
bool listNextHit(int x, int y) {
  return x >= LIST_NEXT_X && x < LIST_NEXT_X + LIST_NEXT_W && y >= LIST_NEXT_Y &&
         y < LIST_NEXT_Y + LIST_NEXT_H;
}
bool listAddHit(int x, int y) { return x >= 8 && x < 158 && y >= 208 && y < 232; }
bool editNameHit(int x, int y) { return x >= 8 && x < W - 8 && y >= 30 && y < 64; }
bool editTimeHit(int x, int y) { return x >= 8 && x < W - 8 && y >= 70 && y < 104; }
bool editDaysHit(int x, int y) { return x >= 8 && x < W - 8 && y >= 110 && y < 144; }
bool saveHit(int x, int y) { return x >= 8 && x < W - 8 && y >= 154 && y < 186; }
bool deleteHit(int x, int y) { return x >= 8 && x < W - 8 && y >= 194 && y < 224; }
int keypadHit(int x, int y) {
  const int x0 = 7, y0 = 68, kw = 42, kh = 26, gx = 44, gy = 28;
  if (x < x0 || x >= x0 + 7 * gx - 2 || y < y0 || y >= y0 + 6 * gy - 2) return -1;
  const int row = (y - y0) / gy;
  const int dy = (y - y0) % gy;
  if (dy >= kh) return -1;
  if (row < 5) {
    if (x >= x0 + 7 * gx - 2) return -1;
    const int col = (x - x0) / gx;
    const int dx = (x - x0) % gx;
    if (dx >= kw) return -1;
    const int idx = row * 7 + col;
    return idx < 26 ? ('A' + idx) : ('0' + (idx - 26));
  }
  if (x < x0 + 5 * gx) {
    const int col = (x - x0) / gx;
    const int dx = (x - x0) % gx;
    if (dx >= kw) return -1;
    if (col == 0) return '9';
    if (col == 1) return '-';
    if (col == 2) return 130;  // SHIFT
    if (col == 3) return ' ';
    return 128;  // DEL
  }
  if (y - y0 - 5 * gy >= kh) return -1;
  return 129;  // OK (wide button)
}
int timeKeyHit(int x, int y) {
  static const int kMap[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11};
  if (y < 88 || y >= 236) return -1;
  const int row = (y - 88) / 38;
  if (row < 0 || row > 3 || (y - 88) % 38 >= 34) return -1;
  int col;
  if (x >= 14 && x < 106) col = 0;
  else if (x >= 114 && x < 206) col = 1;
  else if (x >= 214 && x < 306) col = 2;
  else return -1;
  return kMap[row * 3 + col];
}
int daysPresetHit(int x, int y) {
  if (y < 34 || y >= 66) return -1;
  if (x >= 8 && x < 104) return 0;
  if (x >= 112 && x < 208) return 1;
  if (x >= 216 && x < 312) return 2;
  return -1;
}
int daysDayHit(int x, int y) {
  if (y < 86 || y >= 132) return -1;
  for (int i = 0; i < 7; ++i) {
    if (x >= 8 + i * 44 && x < 8 + i * 44 + 40) return i;
  }
  return -1;
}
bool daysDoneHit(int x, int y) { return x >= 8 && x < W - 8 && y >= 150 && y < 184; }

void drawBoot(const char* title, const char* subtitle) {
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  text(title, W / 2, 94, 4, p.ink, MC_DATUM);
  if (subtitle) text(subtitle, W / 2, 130, 2, p.dim, MC_DATUM);
}

void drawMessage(const char* title, const char* line1, const char* line2) {
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  text(title, W / 2, 90, 4, p.ink, MC_DATUM);
  if (line1) text(line1, W / 2, 124, 2, p.dim, MC_DATUM);
  if (line2) text(line2, W / 2, 144, 2, p.dim, MC_DATUM);
}

void drawPortal(const char* apName, const char* ip) {
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  text("Med Reminder setup", W / 2, 28, 4, p.ink, MC_DATUM);
  text("1. Join Wi-Fi", 16, 58, 2, p.dim);
  text(apName ? apName : "CYD-Meds", 16, 74, 4, p.accent);
  text("2. Open", 16, 112, 2, p.dim);
  text(ip ? ip : "192.168.4.1", 70, 110, 4, p.ink);
  text("3. Enter Wi-Fi, home latitude/longitude,", 16, 146, 2, p.ink);
  text("plus optional medication fields.", 16, 164, 2, p.ink);
  text("Or add medications later on the device:", 16, 186, 2, p.dim);
  text("tap MEDS on the home screen.", 16, 202, 2, p.dim);
  text("Reminder only - not a medical device.", 16, 226, 1, p.faint);
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  switch (m.screen) {
    case Screen::Main: drawMain(m); break;
    case Screen::List: drawList(m); break;
    case Screen::Edit: drawEdit(m); break;
    case Screen::NamePad: drawNamePad(m); break;
    case Screen::TimePad: drawTimePad(m); break;
    case Screen::Days: drawDays(m); break;
  }
}

}  // namespace medui
