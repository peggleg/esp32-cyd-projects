#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "theme.h"

namespace medui {
namespace {

TFT_eSPI* g_tft = nullptr;

void text(const char* s, int x, int y, uint8_t font, uint16_t color, uint8_t datum = TL_DATUM) {
  g_tft->setTextFont(font);
  g_tft->setTextSize(1);
  g_tft->setTextDatum(datum);
  g_tft->setTextColor(color);
  g_tft->drawString(s, x, y);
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
    // tomorrow check via tm arithmetic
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
  if (sec < 60) {
    snprintf(out, len, "%ld min", (sec + 59) / 60 < 1 ? 1 : (sec + 59) / 60);
  } else if (sec < 3600) {
    snprintf(out, len, "%ld min", (sec + 59) / 60);
  } else {
    const long m = (sec % 3600 + 59) / 60;
    snprintf(out, len, "%ldh %02ldm", sec / 3600, m == 60 ? 59 : m);
  }
}

const Reminder* sortedToday(const Schedule& s, int idxOut[kMaxReminders], int& count) {
  struct tm nowTm;
  toLocal(time(nullptr), nowTm);
  count = todaysDoses(s, time(nullptr), idxOut, kMaxReminders);
  if (count > 0) return &s.items[idxOut[0]];
  return nullptr;
}

}  // namespace

void begin(TFT_eSPI* display) { g_tft = display; }

bool themeHit(int x, int y) {
  return x >= THEME_X && x < THEME_X + THEME_W && y >= THEME_Y && y < THEME_Y + THEME_H;
}
bool calHit(int x, int y) {
  return x >= CAL_X && x < CAL_X + CAL_W && y >= CAL_Y && y < CAL_Y + CAL_H;
}
void drawCalChip() {
  const Palette& p = palette();
  g_tft->fillRoundRect(CAL_X, CAL_Y, CAL_W, CAL_H, 6, p.btn);
  g_tft->drawRoundRect(CAL_X, CAL_Y, CAL_W, CAL_H, 6, p.btnLine);
  text("CAL", CAL_X + CAL_W / 2, CAL_Y + 5, 1, p.label, TC_DATUM);
}
bool setupHit(int x, int y) {
  return x >= SETUP_X && x < SETUP_X + SETUP_W && y >= SETUP_Y && y < SETUP_Y + SETUP_H;
}
bool takenHit(int x, int y) {
  return x >= TAKEN_X && x < TAKEN_X + TAKEN_W && y >= TAKEN_Y && y < TAKEN_Y + TAKEN_H;
}
bool skipHit(int x, int y) {
  return x >= SKIP_X && x < SKIP_X + SKIP_W && y >= SKIP_Y && y < SKIP_Y + SKIP_H;
}
int todayRowHit(int x, int y) {
  if (x < 8 || x >= W - 8 || y < 141 || y >= 205) return -1;
  const int row = (y - 141) / 16;
  return (row >= 0 && row < 4) ? row : -1;
}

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
  text("3. Enter Wi-Fi, home latitude/longitude", 16, 146, 2, p.ink);
  text("and up to 8 medications (name, time, days):", 16, 164, 2, p.ink);
  text("e.g. Metformin / 08:00 / daily", 16, 186, 2, p.dim);
  text("Blank rows are ignored.", 16, 202, 2, p.dim);
  text("Reminder only - not a medical device.", 16, 224, 1, p.faint);
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  char buf[96];

  // Top bar
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text("MED REMINDER", 8, 5, 2, p.label);
  char clock[12] = "--:--";
  if (m.haveClock) timeStr(m.now, clock, sizeof(clock));
  text(clock, 262, 5, 2, p.ink, TR_DATUM);
  g_tft->fillRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btn);
  g_tft->drawRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btnLine);
  text(m.light ? "DARK" : "LIGHT", THEME_X + THEME_W / 2, THEME_Y + 5, 1, p.label, TC_DATUM);
  drawCalChip();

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
    text("No reminders yet", W / 2, 58, 4, p.ink, MC_DATUM);
    text("Tap SETUP to open the setup portal", W / 2, 100, 2, p.dim, MC_DATUM);
    text("and add reminders like:", W / 2, 118, 2, p.dim, MC_DATUM);
    text("Metformin 08:00 daily", W / 2, 148, 2, p.accent, MC_DATUM);
    text("Vitamin D 12:30 weekdays", W / 2, 166, 2, p.accent, MC_DATUM);
    text("They are saved on the device after setup.", W / 2, 190, 1, p.faint, MC_DATUM);
  } else {
    // Next dose card
    const bool hasNext = m.next.index >= 0 && m.next.index < m.sched.count;
    const uint16_t edge = (hasNext && m.next.overdue) ? p.bad : p.cardLine;
    g_tft->fillRoundRect(cardX, 30, cardW, 88, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 88, 10, edge);
    uint16_t edge2 = p.cardLine;
    g_tft->fillRoundRect(cardX, 124, cardW, 86, 10, p.card);
    g_tft->drawRoundRect(cardX, 124, cardW, 86, 10, edge2);

    if (!hasNext) {
      text("NEXT DOSE", 18, 38, 2, p.label);
      text("No upcoming doses", 18, 64, 4, p.dim);
    } else {
      const Reminder& r = m.sched.items[m.next.index];
      text(m.next.overdue ? "DOSE DUE" : "NEXT DOSE", 18, 38, 2, m.next.overdue ? p.bad : p.label);

      g_tft->setTextFont(4);
      const int nameW = g_tft->textWidth(r.name);
      if (nameW <= 150) text(r.name, 18, 54, 4, p.ink);
      else text(r.name, 18, 63, 2, p.ink);

      char tstr[12];
      timeStr(m.next.due, tstr, sizeof(tstr));
      text(tstr, 302, 54, 4, m.next.overdue ? p.bad : p.accent, TR_DATUM);

      if (m.next.overdue) {
        char d[24];
        durStr(static_cast<long>(m.now - m.next.due), d, sizeof(d));
        snprintf(buf, sizeof(buf), "overdue %s", d);
        text(buf, 18, 96, 2, p.bad);
      } else {
        char d[24];
        durStr(static_cast<long>(m.next.due - m.now), d, sizeof(d));
        char day[16];
        dateLabel(m.now, m.next.due, day, sizeof(day));
        if (m.next.today) snprintf(buf, sizeof(buf), "in %s", d);
        else snprintf(buf, sizeof(buf), "%s - in %s", day, d);
        text(buf, 18, 96, 2, p.accent);
      }

      // TAKEN / SKIP buttons (only for today's dose).
      if (m.next.today) {
        if (m.next.overdue) {
          g_tft->fillRoundRect(SKIP_X, SKIP_Y, SKIP_W, SKIP_H, 8, p.btn);
          g_tft->drawRoundRect(SKIP_X, SKIP_Y, SKIP_W, SKIP_H, 8, p.btnLine);
          text("SKIP", SKIP_X + SKIP_W / 2, SKIP_Y + 7, 2, p.label, TC_DATUM);
        }
        g_tft->fillRoundRect(TAKEN_X, TAKEN_Y, TAKEN_W, TAKEN_H, 8, p.accent);
        text("TAKEN", TAKEN_X + TAKEN_W / 2, TAKEN_Y + 7, 2, p.onAccent, TC_DATUM);
      }
    }

    // Today's schedule
    text("TODAY", 18, 130, 1, p.dim);
    if (m.todayCount > 4) {
      snprintf(buf, sizeof(buf), "+%d more", m.todayCount - 4);
      text(buf, 302, 130, 1, p.faint, TR_DATUM);
    } else if (m.todayCount == 0) {
      text("Nothing scheduled today", 18, 160, 2, p.dim);
    }
    struct tm nowTm;
    toLocal(m.now, nowTm);
    const int32_t todayKey = localDayKey(nowTm);
    const int rows = m.todayCount < 4 ? m.todayCount : 4;
    for (int row = 0; row < rows; ++row) {
      const int ri = m.todayIdx[row];
      const Reminder& r = m.sched.items[ri];
      const int y = 141 + row * 16;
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

  // Footer
  g_tft->fillRoundRect(SETUP_X, SETUP_Y, SETUP_W, SETUP_H, 7, p.btn);
  g_tft->drawRoundRect(SETUP_X, SETUP_Y, SETUP_W, SETUP_H, 7, p.btnLine);
  text("SETUP", SETUP_X + SETUP_W / 2, SETUP_Y + 5, 2, p.label, TC_DATUM);
  text(m.message[0] ? m.message : "Tap a dose to mark it taken", 74, 214, 1,
       m.message[0] ? p.warn : p.dim);
  text("Reminder only - not a medical device", 74, 227, 1, p.faint);
}

}  // namespace medui
