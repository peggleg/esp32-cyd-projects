#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include <astro.h>
#include "theme.h"

namespace skyui {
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

void hm(time_t t, char* out, size_t len) {
  if (t <= 0) {
    snprintf(out, len, "--:--");
    return;
  }
  struct tm tm;
  toLocal(t, tm);
  snprintf(out, len, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

uint16_t scoreColor(float s, const Palette& p) {
  if (s >= 0.72f) return p.good;
  if (s >= 0.50f) return p.accent;
  if (s >= 0.30f) return p.warn;
  return p.bad;
}

uint16_t verdictColor(int v, const Palette& p) {
  if (v >= 3) return p.good;
  if (v == 2) return p.accent;
  if (v == 1) return p.warn;
  return p.bad;
}

void drawMoon(int cx, int cy, int r, float illum, bool waxing) {
  const Palette& p = palette();
  float f = illum;
  if (f < 0.0f) f = 0.0f;
  if (f > 1.0f) f = 1.0f;
  g_tft->fillCircle(cx, cy, r, p.sun);
  const int dx = static_cast<int>(lroundf((waxing ? -1.0f : 1.0f) * 2.0f * r * f));
  g_tft->fillCircle(cx + dx, cy, r, p.card);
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
  text("Stargazing setup", W / 2, 34, 4, p.ink, MC_DATUM);
  text("1. Join Wi-Fi network", 18, 70, 2, p.dim);
  text(apName ? apName : "CYD-Stars", 18, 88, 4, p.accent);
  text("2. Open in your browser", 18, 132, 2, p.dim);
  text(ip ? ip : "192.168.4.1", 18, 150, 4, p.ink);
  text("Pick your Wi-Fi and enter home latitude/longitude.", 18, 196, 2, p.dim);
  text("Forecast: Open-Meteo - Sun/moon: offline", 18, 220, 1, p.faint);
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  char buf[128];

  // Top bar
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text("STARGAZING TONIGHT", 8, 5, 2, p.label);
  char clock[12] = "--:--";
  if (m.now > 0) hm(m.now, clock, sizeof(clock));
  text(clock, 262, 5, 2, p.ink, TR_DATUM);
  g_tft->fillRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btn);
  g_tft->drawRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btnLine);
  text(m.light ? "DARK" : "LIGHT", THEME_X + THEME_W / 2, THEME_Y + 5, 1, p.label, TC_DATUM);
  drawCalChip();

  const int cardX = 8, cardW = W - 16;
  if (!m.haveData) {
    g_tft->fillRoundRect(cardX, 30, cardW, 174, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 174, 10, p.cardLine);
    if (m.loading) {
      text("Checking tonight's sky...", W / 2, 98, 4, p.dim, MC_DATUM);
      text("Open-Meteo cloud forecast", W / 2, 130, 2, p.faint, MC_DATUM);
    } else {
      text("Sky forecast unavailable", W / 2, 92, 4, p.ink, MC_DATUM);
      if (m.message[0]) text(m.message, W / 2, 122, 2, p.warn, MC_DATUM);
      text("Retrying every minute", W / 2, 148, 2, p.dim, MC_DATUM);
    }
  } else {
    const NightPlan& pl = m.plan;
    // Main card
    g_tft->fillRoundRect(cardX, 30, cardW, 92, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 92, 10, p.cardLine);
    text("TONIGHT", 18, 38, 2, p.label);
    const char* verdict = pl.valid ? verdictName(pl.verdict) : "No night";
    text(verdict, 18, 52, 4, pl.valid ? verdictColor(pl.verdict, p) : p.dim);
    if (pl.valid) {
      char a[12], b[12];
      hm(pl.bestStart, a, sizeof(a));
      hm(pl.bestEnd, b, sizeof(b));
      snprintf(buf, sizeof(buf), "Best %s - %s", a, b);
      text(buf, 18, 86, 2, p.accent);
    } else {
      text("No dark hours in the next 20h", 18, 86, 2, p.dim);
    }

    text("MOON", 268, 38, 1, p.dim, TC_DATUM);
    const bool waxing = astro::moonAgeDays(m.now > 0 ? m.now : time(nullptr)) < 14.765f;
    drawMoon(268, 68, 17, pl.moonIllum, waxing);
    snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(lroundf(pl.moonIllum * 100.0f)));
    text(buf, 268, 92, 2, p.ink, TC_DATUM);

    // Hourly strip
    g_tft->fillRoundRect(cardX, 130, cardW, 74, 10, p.card);
    g_tft->drawRoundRect(cardX, 130, cardW, 74, 10, p.cardLine);
    text("HOURLY VIEWING SCORE", 18, 136, 1, p.dim);
    text("taller = clearer", W - 18, 136, 1, p.faint, TR_DATUM);
    const int baseY = 184, maxH = 34;
    if (pl.barCount > 0) {
      const int n = pl.barCount;
      const int x0 = 20, x1 = 300;
      const int slot = (x1 - x0) / n;
      const int bw = slot > 14 ? 12 : (slot > 8 ? slot - 4 : 4);
      for (int i = 0; i < n; ++i) {
        const SkyBar& b = pl.bars[i];
        const int cx = x0 + slot * i + slot / 2;
        if (b.dark) {
          int hgt = static_cast<int>(lroundf(b.score * maxH));
          if (hgt < 3) hgt = 3;
          g_tft->fillRoundRect(cx - bw / 2, baseY - hgt, bw, hgt, 2, scoreColor(b.score, p));
        }
        struct tm tm;
        toLocal(b.t, tm);
        snprintf(buf, sizeof(buf), "%02d", tm.tm_hour);
        text(buf, cx, 189, 1, p.dim, TC_DATUM);
      }
    } else {
      text("No darkness to plot", W / 2, 162, 2, p.dim, MC_DATUM);
    }
    if (m.message[0]) text(m.message, 18, 191, 1, p.warn);

    // Sun / moon / twilight details
    char ss[12], sr[12], ms[12], mr[12];
    hm(pl.sunset, ss, sizeof(ss));
    hm(pl.sunrise, sr, sizeof(sr));
    if (pl.haveSun) {
      if (pl.haveAstroDark) {
        char ds[12], de[12];
        hm(pl.darkStart, ds, sizeof(ds));
        hm(pl.darkEnd, de, sizeof(de));
        snprintf(buf, sizeof(buf), "Sunset %s  Sunrise %s  Dark %s-%s", ss, sr, ds, de);
      } else {
        snprintf(buf, sizeof(buf), "Sunset %s  Sunrise %s  No astro dark", ss, sr);
      }
    } else {
      snprintf(buf, sizeof(buf), "Sun / twilight unavailable at this latitude");
    }
    text(buf, 8, 209, 1, p.dim);
    hm(pl.moonrise, ms, sizeof(ms));
    hm(pl.moonset, mr, sizeof(mr));
    snprintf(buf, sizeof(buf), "Moonrise %s  Moonset %s  %s %d%%", ms, mr, pl.moonPhase,
             static_cast<int>(lroundf(pl.moonIllum * 100.0f)));
    text(buf, 8, 220, 1, p.dim);
  }

  text("Forecast: Open-Meteo - sun & moon computed offline", 8, 231, 1, p.faint);
}

}  // namespace skyui
