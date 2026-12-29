#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "geo.h"
#include "theme.h"

namespace marineui {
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
  struct tm tm;
  toLocal(t, tm);
  snprintf(out, len, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

uint16_t ratingColor(SurfRating r, const Palette& p) {
  switch (r) {
    case SurfRating::Clean: return p.good;
    case SurfRating::Fun: return p.accent;
    case SurfRating::Big: return p.warn;
    case SurfRating::Choppy: return p.warn;
    case SurfRating::Small: return p.label;
    case SurfRating::Flat: return p.faint;
    default: return p.dim;
  }
}

void compass(float deg, char* out, size_t len) {
  char c[3] = "";
  geo::compassPoint(deg, c);
  snprintf(out, len, "%s", c);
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
  text("Marine & Surf setup", W / 2, 34, 4, p.ink, MC_DATUM);
  text("1. Join Wi-Fi network", 18, 70, 2, p.dim);
  text(apName ? apName : "CYD-Marine", 18, 88, 4, p.accent);
  text("2. Open in your browser", 18, 132, 2, p.dim);
  text(ip ? ip : "192.168.4.1", 18, 150, 4, p.ink);
  text("Pick Wi-Fi and enter a coastal latitude/longitude", 18, 192, 2, p.dim);
  text("(waves need a sea location).", 18, 208, 2, p.dim);
  text("Data: Open-Meteo Marine & Weather (CC BY 4.0)", 18, 226, 1, p.faint);
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  char buf[112];

  // Top bar
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text("MARINE & SURF", 8, 5, 2, p.label);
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
      text("Checking the sea...", W / 2, 98, 4, p.dim, MC_DATUM);
      text("Open-Meteo Marine & Weather", W / 2, 130, 2, p.faint, MC_DATUM);
    } else {
      text("Marine forecast unavailable", W / 2, 92, 4, p.ink, MC_DATUM);
      if (m.message[0]) text(m.message, W / 2, 122, 2, p.warn, MC_DATUM);
      text("Retrying every minute", W / 2, 148, 2, p.dim, MC_DATUM);
    }
  } else {
    // Current conditions card
    g_tft->fillRoundRect(cardX, 30, cardW, 110, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 110, 10, p.cardLine);
    text("SURF NOW", 18, 38, 1, p.dim);

    const MarineCurrent& c = m.marine.cur;
    if (m.marine.valid && m.haveMarine) {
      const SurfRating rating = rateSurf(c.waveH, m.wind.valid ? m.wind.speedKmh : NAN, c.wavePeriod);
      text(surfRatingName(rating), 18, 48, 4, ratingColor(rating, p));

      snprintf(buf, sizeof(buf), "%.1f m", static_cast<double>(c.waveH));
      text(buf, 18, 80, 4, p.ink);
      g_tft->setTextFont(4);
      const int ww = g_tft->textWidth(buf);
      snprintf(buf, sizeof(buf), "(%.1f ft)", metersToFeet(c.waveH));
      text(buf, 18 + ww + 8, 88, 2, p.dim);

      char swellDir[4] = "", waveDir[4] = "";
      if (std::isfinite(c.swellDir)) compass(c.swellDir, swellDir, sizeof(swellDir));
      if (std::isfinite(c.waveDir)) compass(c.waveDir, waveDir, sizeof(waveDir));
      (void)waveDir;
      if (std::isfinite(c.wavePeriod) && std::isfinite(c.swellH)) {
        if (std::isfinite(c.swellPeriod) && std::isfinite(c.swellDir)) {
          snprintf(buf, sizeof(buf), "%.0f s - swell %.1f m %s %.0f s", static_cast<double>(c.wavePeriod),
                   static_cast<double>(c.swellH), swellDir, static_cast<double>(c.swellPeriod));
        } else {
          snprintf(buf, sizeof(buf), "%.0f s - swell %.1f m", static_cast<double>(c.wavePeriod),
                   static_cast<double>(c.swellH));
        }
      } else if (std::isfinite(c.wavePeriod)) {
        snprintf(buf, sizeof(buf), "period %.0f s", static_cast<double>(c.wavePeriod));
      } else {
        snprintf(buf, sizeof(buf), "wave period --");
      }
      text(buf, 18, 114, 2, p.label);
    } else {
      text("No sea data here", 18, 52, 4, p.dim);
      text("Pick a coastal spot in SETUP", 18, 90, 2, p.dim);
      text("(waves need a latitude/longitude at sea).", 18, 108, 1, p.faint);
    }

    // Right column: sea temperature + wind
    text("SEA", 198, 38, 1, p.dim);
    if (std::isfinite(c.sstC)) {
      snprintf(buf, sizeof(buf), "%.1f C", static_cast<double>(c.sstC));
      text(buf, 198, 48, 4, p.ink);
      snprintf(buf, sizeof(buf), "%.1f F", cToF(c.sstC));
      text(buf, 198, 76, 1, p.dim);
    } else {
      text("--", 198, 48, 4, p.dim);
    }
    text("WIND", 198, 92, 1, p.dim);
    if (m.wind.valid) {
      char dir[4] = "";
      if (std::isfinite(m.wind.dir)) compass(m.wind.dir, dir, sizeof(dir));
      snprintf(buf, sizeof(buf), "%s %.0f km/h", dir, static_cast<double>(m.wind.speedKmh));
      text(buf, 198, 103, 2, p.ink);
      if (std::isfinite(m.wind.gustKmh)) {
        snprintf(buf, sizeof(buf), "%.0f kn - gusts %.0f", kmhToKnots(m.wind.speedKmh),
                 static_cast<double>(m.wind.gustKmh));
        text(buf, 198, 122, 1, p.dim);
      }
    } else {
      text("--", 198, 103, 2, p.dim);
    }

    // 5-day wave outlook
    g_tft->fillRoundRect(cardX, 148, cardW, 64, 10, p.card);
    g_tft->drawRoundRect(cardX, 148, cardW, 64, 10, p.cardLine);
    text("5-DAY MAX WAVE HEIGHT", 18, 152, 1, p.dim);
    if (m.marine.valid && m.marine.dayCount > 0) {
      float maxVal = 1.0f;
      for (int i = 0; i < m.marine.dayCount; ++i) {
        if (std::isfinite(m.marine.days[i].waveMax) && m.marine.days[i].waveMax > maxVal) {
          maxVal = m.marine.days[i].waveMax;
        }
      }
      const int n = m.marine.dayCount;
      const int x0 = 18, x1 = 302;
      const int slot = (x1 - x0) / n;
      const int baseY = 190;
      static const char* const kWd[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
      for (int i = 0; i < n; ++i) {
        const MarineDay& d = m.marine.days[i];
        const int cx = x0 + slot * i + slot / 2;
        if (std::isfinite(d.waveMax)) {
          int hgt = static_cast<int>(lroundf(d.waveMax / maxVal * 22.0f));
          if (hgt < 2) hgt = 2;
          g_tft->fillRoundRect(cx - 11, baseY - hgt, 22, hgt, 3, p.precip);
          snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(d.waveMax));
          text(buf, cx, 160, 1, p.ink, TC_DATUM);
        } else {
          text("--", cx, 160, 1, p.faint, TC_DATUM);
        }
        text(i == 0 ? "Today" : kWd[d.weekdayMon0 % 7], cx, 193, 1, i == 0 ? p.label : p.dim, TC_DATUM);
      }
    } else {
      text("No daily marine forecast", 18, 174, 2, p.dim);
    }

    // Footer
    if (m.message[0]) {
      text(m.message, 8, 217, 1, p.warn);
    } else {
      text("Rating is a guide from wave height, period and wind.", 8, 217, 1, p.dim);
    }
  }

  text("Data: Open-Meteo Marine + Weather (CC BY 4.0)", 8, 230, 1, p.faint);
}

}  // namespace marineui
