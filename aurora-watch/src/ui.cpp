#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "theme.h"

namespace auroraui {
namespace {

TFT_eSPI* g_tft = nullptr;

void text(const char* s, int x, int y, uint8_t font, uint16_t color, uint8_t datum = TL_DATUM) {
  g_tft->setTextFont(font);
  g_tft->setTextSize(1);
  g_tft->setTextDatum(datum);
  g_tft->setTextColor(color);
  g_tft->drawString(s, x, y);
}

void textDeg(const char* s, int x, int y, uint8_t font, uint16_t color) {
  text(s, x, y, font, color);
  const int w = g_tft->textWidth(s);
  const int cx = x + w + (font == 4 ? 5 : (font == 2 ? 3 : 2));
  const int cy = y + (font == 4 ? 6 : (font == 2 ? 4 : 2));
  const int r = font == 4 ? 4 : (font == 2 ? 2 : 1);
  g_tft->drawCircle(cx, cy, r, color);
}

uint16_t kpColor(float kp) {
  const Palette& p = palette();
  if (kp < 4.0f) return p.good;
  if (kp < 6.0f) return p.warn;
  return p.bad;
}

void toLocal(time_t t, struct tm& tm) {
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
}

void localTimeStr(time_t t, char* out, size_t len) {
  struct tm tm;
  toLocal(t, tm);
  strftime(out, len, "%H:%M", &tm);
}

void ageStr(time_t now, time_t t, char* out, size_t len) {
  if (t <= 0 || now <= t) {
    snprintf(out, len, "updated");
    return;
  }
  const long s = static_cast<long>(now - t);
  if (s < 3600) snprintf(out, len, "updated %ldm ago", s / 60);
  else snprintf(out, len, "updated %ldh ago", s / 3600);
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
  text("Aurora Watch setup", W / 2, 34, 4, p.ink, MC_DATUM);
  text("1. Join Wi-Fi network", 18, 70, 2, p.dim);
  text(apName ? apName : "CYD-Aurora", 18, 88, 4, p.accent);
  text("2. Open in your browser", 18, 132, 2, p.dim);
  text(ip ? ip : "192.168.4.1", 18, 150, 4, p.ink);
  text("Pick your Wi-Fi and enter home latitude/longitude.", 18, 196, 2, p.dim);
  text("Space weather: NOAA SWPC - clouds: Open-Meteo", 18, 220, 1, p.faint);
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);

  // Top bar
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text("AURORA WATCH", 8, 5, 2, p.label);
  char clock[16] = "--:--";
  if (m.now > 0) localTimeStr(m.now, clock, sizeof(clock));
  text(clock, 262, 5, 2, p.ink, TR_DATUM);
  g_tft->fillRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btn);
  g_tft->drawRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btnLine);
  text(m.light ? "DARK" : "LIGHT", THEME_X + THEME_W / 2, THEME_Y + 5, 1, p.label, TC_DATUM);
  drawCalChip();

  const int cardX = 8, cardW = W - 16;
  char buf[64];

  if (!m.haveData) {
    g_tft->fillRoundRect(cardX, 30, cardW, 186, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 186, 10, p.cardLine);
    if (m.loading) {
      text("Fetching space weather...", W / 2, 100, 4, p.dim, MC_DATUM);
      text("NOAA SWPC - Open-Meteo", W / 2, 132, 2, p.faint, MC_DATUM);
    } else {
      text("Space weather unavailable", W / 2, 94, 4, p.ink, MC_DATUM);
      if (m.message[0]) text(m.message, W / 2, 126, 2, p.warn, MC_DATUM);
      text("Retrying every minute", W / 2, 150, 2, p.dim, MC_DATUM);
    }
  } else {
    // Kp card
    g_tft->fillRoundRect(cardX, 30, cardW, 112, 10, p.card);
    g_tft->drawRoundRect(cardX, 30, cardW, 112, 10, p.cardLine);
    text("PLANETARY K-INDEX", 18, 36, 1, p.dim);
    const float kp = m.kp.currentKp;
    int whole = static_cast<int>(floorf(kp + 0.05f));
    int tenth = static_cast<int>(lroundf((kp - whole) * 10.0f));
    if (tenth >= 10) {
      whole += 1;
      tenth = 0;
    }
    if (whole < 0) whole = 0;
    const uint16_t kc = kpColor(kp);
    snprintf(buf, sizeof(buf), "%d", whole);
    g_tft->setTextFont(6);
    const int bigW = g_tft->textWidth(buf);
    text(buf, 18, 54, 6, kc);
    snprintf(buf, sizeof(buf), ".%d", tenth);
    text(buf, 18 + bigW + 2, 72, 4, kc);

    const char* scale = gScaleFor(kp);
    g_tft->fillRoundRect(18, 110, 44, 20, 6, kc);
    text(scale, 40, 115, 2, p.onAccent, TC_DATUM);
    text(kpDescription(kp), 68, 114, 2, p.ink);

    // Next 24 h Kp bars
    text("NEXT 24H FORECAST", 170, 40, 1, p.dim);
    int bars = 0;
    float barKp[10];
    for (int i = 0; i < m.kp.count && bars < 10; ++i) {
      const KpPoint& pt = m.kp.pts[i];
      if (pt.t >= m.now - 900 && pt.t <= m.now + 24 * 3600) barKp[bars++] = pt.kp;
    }
    const int baseY = 106;
    g_tft->drawFastHLine(168, baseY, 140, p.cardLine);
    if (bars > 0) {
      const int slot = 136 / (bars > 8 ? 8 : bars);
      const int bw = slot > 12 ? 9 : slot - 3;
      for (int i = 0; i < bars && i < 8; ++i) {
        float v = barKp[i];
        if (v < 0.0f) v = 0.0f;
        if (v > 9.0f) v = 9.0f;
        const int h = 2 + static_cast<int>(lroundf(v / 9.0f * 44.0f));
        const int x = 172 + i * slot;
        g_tft->fillRect(x, baseY - h, bw, h, kpColor(barKp[i]));
      }
      text("now", 170, 110, 1, p.faint);
      text("+24h", 300, 110, 1, p.faint, TR_DATUM);
    }
    snprintf(buf, sizeof(buf), "peak %.1f", m.kp.next24MaxKp);
    text(buf, 170, 122, 2, kpColor(m.kp.next24MaxKp));

    // Local card
    g_tft->fillRoundRect(cardX, 148, cardW, 80, 10, p.card);
    g_tft->drawRoundRect(cardX, 148, cardW, 80, 10, p.cardLine);
    const float outlookKp = m.kp.next24MaxKp > m.kp.currentKp ? m.kp.next24MaxKp : m.kp.currentKp;
    const AuroraOutlook outlook = outlookFor(m.geomagLat, outlookKp);
    uint16_t oc = p.dim;
    const char* verdict = "Unlikely";
    if (outlook == AuroraOutlook::Overhead) {
      verdict = "Overhead";
      oc = p.good;
    } else if (outlook == AuroraOutlook::Horizon) {
      verdict = "Horizon";
      oc = p.warn;
    }
    text("AT HOME - NEXT 24H", 18, 155, 1, p.dim);
    text(verdict, 18, 166, 4, oc);

    const char* sky = "Daylight now";
    if (m.sunElevation < -6.0f) sky = "Dark sky";
    else if (m.sunElevation < 0.0f) sky = "Twilight";
    if (std::isnan(m.cloudPct)) snprintf(buf, sizeof(buf), "%s - cloud --", sky);
    else snprintf(buf, sizeof(buf), "%s - cloud %d%%", sky, static_cast<int>(lroundf(m.cloudPct)));
    text(buf, 18, 196, 2, p.ink);

    const char* look = m.geomagLat >= 0.0f ? "look north" : "look south";
    snprintf(buf, sizeof(buf), "Geomag %.1f - %s", static_cast<double>(fabsf(m.geomagLat)), look);
    text(buf, 18, 213, 1, p.dim);

    // Right column stats
    char val[24];
    text("SOLAR WIND", 176, 160, 1, p.dim);
    if (std::isnan(m.windKms)) snprintf(val, sizeof(val), "-- km/s");
    else snprintf(val, sizeof(val), "%d km/s", static_cast<int>(lroundf(m.windKms)));
    text(val, 300, 156, 2, p.ink, TR_DATUM);

    text("BZ (GSM)", 176, 180, 1, p.dim);
    if (std::isnan(m.bzNt)) snprintf(val, sizeof(val), "-- nT");
    else snprintf(val, sizeof(val), "%+.0f nT", static_cast<double>(m.bzNt));
    text(val, 300, 176, 2, (!std::isnan(m.bzNt) && m.bzNt <= -5.0f) ? p.good : p.ink, TR_DATUM);

    text("X-RAY FLARE", 176, 200, 1, p.dim);
    snprintf(val, sizeof(val), "%s", m.flare[0] ? m.flare : "--");
    uint16_t fc = p.ink;
    if (m.flare[0] == 'M') fc = p.warn;
    else if (m.flare[0] == 'X') fc = p.bad;
    text(val, 300, 196, 2, fc, TR_DATUM);

    if (m.message[0]) text(m.message, 176, 214, 1, p.warn);
  }

  // Footer
  char age[28];
  ageStr(m.now, m.updatedAt, age, sizeof(age));
  text("Data: NOAA SWPC - Open-Meteo", 8, 231, 1, p.faint);
  if (m.haveData) text(age, W - 8, 231, 1, m.message[0] ? p.warn : p.faint, TR_DATUM);
  else if (m.message[0]) text(m.message, W - 8, 231, 1, p.warn, TR_DATUM);
}

}  // namespace auroraui
