#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "geo.h"
#include "theme.h"

namespace issui {
namespace {

TFT_eSPI* g_tft = nullptr;

constexpr float kRad = 0.01745329252f;

void text(const char* s, int x, int y, uint8_t font, uint16_t color, uint8_t datum = TL_DATUM) {
  g_tft->setTextFont(font);
  g_tft->setTextSize(1);
  g_tft->setTextDatum(datum);
  g_tft->setTextColor(color);
  g_tft->drawString(s, x, y);
}

// Draws an elevation value followed by a small degree ring (classic TFT fonts have no degree glyph).
void textDeg(const char* s, int x, int y, uint8_t font, uint16_t color) {
  text(s, x, y, font, color);
  const int w = g_tft->textWidth(s);
  const int cx = x + w + (font == 4 ? 5 : (font == 2 ? 3 : 2));
  const int cy = y + (font == 4 ? 6 : (font == 2 ? 4 : 2));
  const int r = font == 4 ? 4 : (font == 2 ? 2 : 1);
  g_tft->drawCircle(cx, cy, r, color);
}

const IssPass* nextPass(const Model& m, int& index) {
  for (int i = 0; i < m.passes.count; ++i) {
    const IssPass& p = m.passes.passes[i];
    if (p.los > m.now) {
      index = i;
      return &p;
    }
  }
  index = -1;
  return nullptr;
}

bool isActive(const IssPass& p, time_t now) { return now >= p.aos && now <= p.los; }

void currentLook(const IssPass& p, time_t now, float& az, float& el) {
  if (now <= p.aos) {
    az = p.az[0];
    el = p.el[0];
    return;
  }
  if (now >= p.los) {
    az = p.az[kIssTrackPoints - 1];
    el = p.el[kIssTrackPoints - 1];
    return;
  }
  const float f = static_cast<float>(now - p.aos) / static_cast<float>(p.los - p.aos) *
                  (kIssTrackPoints - 1);
  int i = static_cast<int>(f);
  if (i >= kIssTrackPoints - 1) i = kIssTrackPoints - 2;
  const float t = f - i;
  float d = p.az[i + 1] - p.az[i];
  if (d > 180.0f) d -= 360.0f;
  if (d < -180.0f) d += 360.0f;
  az = p.az[i] + d * t;
  if (az < 0.0f) az += 360.0f;
  if (az >= 360.0f) az -= 360.0f;
  el = p.el[i] + (p.el[i + 1] - p.el[i]) * t;
}

void compass(float az, char* out, size_t len) {
  static const char* const k8[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  int i = static_cast<int>(floorf((az + 22.5f) / 45.0f)) % 8;
  if (i < 0) i += 8;
  snprintf(out, len, "%s", k8[i]);
}

void toLocal(time_t t, struct tm& tm) {
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
}

void localTimeStr(time_t t, bool withSeconds, char* out, size_t len) {
  struct tm tm;
  toLocal(t, tm);
  strftime(out, len, withSeconds ? "%H:%M:%S" : "%H:%M", &tm);
}

void dayLabel(time_t now, time_t t, char* out, size_t len) {
  struct tm a, b;
  toLocal(now, a);
  toLocal(t, b);
  if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) {
    snprintf(out, len, "Today");
  } else if (b.tm_yday == a.tm_yday + 1 || (b.tm_yday == 0 && a.tm_yday == 364) ||
             (b.tm_yday == 0 && a.tm_yday == 365)) {
    snprintf(out, len, "Tomorrow");
  } else {
    strftime(out, len, "%a %d %b", &b);
  }
}

void durationStr(time_t seconds, char* out, size_t len) {
  const int mins = static_cast<int>((seconds + 30) / 60);
  if (mins >= 60) snprintf(out, len, "%dh %02dm", mins / 60, mins % 60);
  else snprintf(out, len, "%d min", mins < 1 ? 1 : mins);
}

void relativeAge(time_t now, time_t then, char* out, size_t len) {
  if (then <= 0 || now <= then) {
    snprintf(out, len, "age unknown");
    return;
  }
  const long s = static_cast<long>(now - then);
  if (s < 3600) snprintf(out, len, "%ldm old", s / 60);
  else if (s < 48 * 3600) snprintf(out, len, "%ldh old", s / 3600);
  else snprintf(out, len, "%ldd old", s / 86400);
}

void drawDome(const IssPass* pass, time_t now, int cx, int cy, int r) {
  const Palette& p = palette();
  g_tft->drawCircle(cx, cy, r, p.cardLine);
  g_tft->drawFastHLine(cx - r, cy, r * 2 + 1, p.grid);
  g_tft->drawFastVLine(cx, cy - r, r * 2 + 1, p.grid);
  text("N", cx, cy - r - 8, 1, p.dim, TC_DATUM);
  text("S", cx, cy + r + 1, 1, p.dim, TC_DATUM);
  text("E", cx + r + 4, cy, 1, p.dim, ML_DATUM);
  text("W", cx - r - 4, cy, 1, p.dim, MR_DATUM);
  if (!pass) return;

  int px[kIssTrackPoints], py[kIssTrackPoints];
  for (int i = 0; i < kIssTrackPoints; ++i) {
    float el = pass->el[i];
    if (el < 0.0f) el = 0.0f;
    if (el > 90.0f) el = 90.0f;
    const float rr = r * (1.0f - el / 90.0f);
    const float a = pass->az[i] * kRad;
    px[i] = cx + static_cast<int>(lroundf(rr * sinf(a)));
    py[i] = cy - static_cast<int>(lroundf(rr * cosf(a)));
  }
  for (int i = 1; i < kIssTrackPoints; ++i) {
    g_tft->drawLine(px[i - 1], py[i - 1], px[i], py[i], p.accent);
  }
  g_tft->fillCircle(px[0], py[0], 2, p.good);
  g_tft->fillCircle(px[kIssTrackPoints - 1], py[kIssTrackPoints - 1], 2, p.cardLine);
  int maxI = 0;
  for (int i = 1; i < kIssTrackPoints; ++i) {
    if (pass->el[i] > pass->el[maxI]) maxI = i;
  }
  g_tft->fillCircle(px[maxI], py[maxI], 2, p.bad);

  if (isActive(*pass, now)) {
    float az = 0.0f, el = 0.0f;
    currentLook(*pass, now, az, el);
    const float rr = r * (1.0f - (el < 0.0f ? 0.0f : (el > 90.0f ? 90.0f : el)) / 90.0f);
    const float a = az * kRad;
    const int ix = cx + static_cast<int>(lroundf(rr * sinf(a)));
    const int iy = cy - static_cast<int>(lroundf(rr * cosf(a)));
    g_tft->fillCircle(ix, iy, 4, p.ink);
    g_tft->fillCircle(ix, iy, 2, p.card);
  }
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

void drawBoot(const char* title, const char* subtitle) {
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  text(title, W / 2, 94, 4, p.ink, MC_DATUM);
  if (subtitle) text(subtitle, W / 2, 130, 2, p.dim, MC_DATUM);
}

void drawPortal(const char* apName, const char* ip) {
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  text("ISS Spotter setup", W / 2, 34, 4, p.ink, MC_DATUM);
  text("1. Join Wi-Fi network", 18, 70, 2, p.dim);
  text(apName ? apName : "CYD-ISS", 18, 88, 4, p.accent);
  text("2. Open in your browser", 18, 132, 2, p.dim);
  text(ip ? ip : "192.168.4.1", 18, 150, 4, p.ink);
  text("Pick your Wi-Fi and enter home latitude/longitude.", 18, 196, 2, p.dim);
  text("Orbit data: wheretheiss.at", 18, 220, 1, p.faint);
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);

  // Top bar
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text("ISS SPOTTER", 8, 5, 2, p.label);
  char clock[16] = "--:--";
  if (m.now > 0) localTimeStr(m.now, false, clock, sizeof(clock));
  text(clock, 262, 5, 2, p.ink, TR_DATUM);
  g_tft->fillRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btn);
  g_tft->drawRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btnLine);
  text(m.light ? "DARK" : "LIGHT", THEME_X + THEME_W / 2, THEME_Y + 5, 1,
       m.light ? p.label : p.label, TC_DATUM);
  drawCalChip();

  // Next pass card
  const int cardX = 8, cardY = 30, cardW = W - 16, cardH = 108;
  g_tft->fillRoundRect(cardX, cardY, cardW, cardH, 10, p.card);
  g_tft->drawRoundRect(cardX, cardY, cardW, cardH, 10, p.cardLine);

  int idx = -1;
  const IssPass* pass = nextPass(m, idx);
  char buf[64];
  char dir[4];

  if (pass && isActive(*pass, m.now)) {
    float az = 0.0f, el = 0.0f;
    currentLook(*pass, m.now, az, el);
    compass(az, dir, sizeof(dir));
    text("ISS VISIBLE NOW", 18, 40, 2, p.good);
    snprintf(buf, sizeof(buf), "%s %d", dir, static_cast<int>(lroundf(el)));
    textDeg(buf, 18, 62, 4, p.ink);
    const int leftMin = static_cast<int>((pass->los - m.now + 59) / 60);
    snprintf(buf, sizeof(buf), "Look up - ends in %d min", leftMin < 1 ? 1 : leftMin);
    text(buf, 18, 100, 2, p.accent);

    compass(pass->azPeak, dir, sizeof(dir));
    text("PEAK", 224, 42, 1, p.dim);
    snprintf(buf, sizeof(buf), "%d", static_cast<int>(lroundf(pass->maxEl)));
    textDeg(buf, 222, 55, 4, p.ink);
    char dur[16];
    durationStr(pass->los - pass->aos, dur, sizeof(dur));
    snprintf(buf, sizeof(buf), "%s - %s", dir, dur);
    text(buf, 222, 88, 2, p.label);
  } else if (pass) {
    text("NEXT VISIBLE PASS", 18, 40, 2, p.label);
    char tstr[16];
    localTimeStr(pass->aos, false, tstr, sizeof(tstr));
    text(tstr, 18, 60, 4, p.ink);
    char day[20];
    dayLabel(m.now, pass->aos, day, sizeof(day));
    text(day, 126, 62, 2, p.dim);
    const time_t until = pass->aos - m.now;
    if (until >= 86400 * 2) snprintf(buf, sizeof(buf), "in %ldd %ldh", static_cast<long>(until / 86400),
                                     static_cast<long>((until % 86400) / 3600));
    else if (until >= 3600) snprintf(buf, sizeof(buf), "in %ldh %02ldm", static_cast<long>(until / 3600),
                                     static_cast<long>((until % 3600) / 60));
    else snprintf(buf, sizeof(buf), "in %ld min", static_cast<long>((until + 59) / 60));
    text(buf, 126, 82, 2, p.accent);

    compass(pass->azPeak, dir, sizeof(dir));
    text("PEAK", 224, 42, 1, p.dim);
    snprintf(buf, sizeof(buf), "%d", static_cast<int>(lroundf(pass->maxEl)));
    textDeg(buf, 222, 55, 4, p.ink);
    char dur[16];
    durationStr(pass->los - pass->aos, dur, sizeof(dur));
    snprintf(buf, sizeof(buf), "%s - %s", dir, dur);
    text(buf, 222, 88, 2, p.label);

    if (m.message[0]) {
      text(m.message, 18, 120, 1, p.warn);
    }
  } else {
    text("NEXT VISIBLE PASS", 18, 40, 2, p.label);
    if (m.loading || !m.haveTle) {
      text("Fetching orbit data...", 18, 64, 4, p.dim);
    } else {
      text("None in next 3 days", 18, 62, 4, p.ink);
      text("Check back later; the ISS may be in daylight.", 18, 98, 2, p.dim);
    }
    if (m.message[0] && m.haveTle) text(m.message, 18, 118, 1, p.warn);
  }

  // Sky path card
  const int skyY = 146, skyH = 78;
  g_tft->fillRoundRect(cardX, skyY, cardW, skyH, 10, p.card);
  g_tft->drawRoundRect(cardX, skyY, cardW, skyH, 10, p.cardLine);
  drawDome(pass, m.now, 48, 187, 31);
  text("SKY PATH", 100, 153, 1, p.dim);
  if (pass) {
    compass(pass->azStart, dir, sizeof(dir));
    snprintf(buf, sizeof(buf), "Starts  %s %d", dir, static_cast<int>(lroundf(pass->el[0] < 0 ? 0 : pass->el[0])));
    textDeg(buf, 100, 166, 2, p.ink);
    compass(pass->azPeak, dir, sizeof(dir));
    snprintf(buf, sizeof(buf), "Peak    %s %d", dir, static_cast<int>(lroundf(pass->maxEl)));
    textDeg(buf, 100, 182, 2, p.ink);
    compass(pass->azStop, dir, sizeof(dir));
    snprintf(buf, sizeof(buf), "Ends    %s %d", dir,
             static_cast<int>(lroundf(pass->el[kIssTrackPoints - 1] < 0 ? 0 : pass->el[kIssTrackPoints - 1])));
    textDeg(buf, 100, 198, 2, p.ink);
  } else {
    text("No pass to plot", 100, 180, 2, p.dim);
  }

  // Footer credit / TLE age
  char age[24] = "";
  if (m.haveTle) relativeAge(m.now, m.tleAt, age, sizeof(age));
  snprintf(buf, sizeof(buf), "Orbit: wheretheiss.at - SGP4%s%s", age[0] ? " - TLE " : "", age);
  text(buf, 8, 230, 1, p.faint);
}

}  // namespace issui
