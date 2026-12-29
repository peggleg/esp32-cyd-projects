#include "ui.h"

#include <TJpg_Decoder.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config.h"
#include "geo.h"
#include "mapview.h"
#include "roads.h"
#include "theme.h"
#include "weather.h"

namespace ui {

namespace {

TFT_eSPI* tft = nullptr;
bool g_miles = false;

constexpr int kMaxTags = 20;

constexpr int kBar = 212;  // bottom nearest strip top y (matches ui::BAR_Y)

// On-screen boxes of the aircraft tag chips drawn by drawRadar(), used for tap hit-testing.
struct TagHit {
  int16_t x0, y0, x1, y1;
  char hex[8];
};
std::vector<TagHit> g_tagHits;

// --- text helpers -----------------------------------------------------------

void setFont(uint8_t font) {
  tft->setTextSize(1);
  tft->setTextFont(font);
}

void textTL(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t bg) {
  setFont(font);
  tft->setTextDatum(TL_DATUM);
  tft->setTextColor(fg, bg);
  tft->drawString(s, x, y);
}

void textTC(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t bg) {
  setFont(font);
  tft->setTextDatum(TC_DATUM);
  tft->setTextColor(fg, bg);
  tft->drawString(s, x, y);
}

void textTR(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t bg) {
  setFont(font);
  tft->setTextDatum(TR_DATUM);
  tft->setTextColor(fg, bg);
  tft->drawString(s, x, y);
}

void textMC(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t bg) {
  setFont(font);
  tft->setTextDatum(MC_DATUM);
  tft->setTextColor(fg, bg);
  tft->drawString(s, x, y);
}

int textW(const char* s, uint8_t font) {
  setFont(font);
  return tft->textWidth(s);
}

// Draws a single line, truncating trailing characters until it fits maxW pixels.
void drawFitTL(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t bg, int maxW) {
  char buf[96];
  snprintf(buf, sizeof(buf), "%s", s);
  setFont(font);
  while (strlen(buf) > 1 && tft->textWidth(buf) > maxW) buf[strlen(buf) - 1] = 0;
  textTL(buf, x, y, font, fg, bg);
}

void drawFitTC(const char* s, int cx, int y, uint8_t font, uint16_t fg, uint16_t bg, int maxW) {
  char buf[96];
  snprintf(buf, sizeof(buf), "%s", s);
  setFont(font);
  while (strlen(buf) > 1 && tft->textWidth(buf) > maxW) buf[strlen(buf) - 1] = 0;
  textTC(buf, cx, y, font, fg, bg);
}

// Text containing '^' renders '^' as a small degree ring ("5^C" -> 5°C), since the bitmap
// fonts have no degree glyph.
int degAdvance(uint8_t font) { return font == 1 ? 5 : 8; }

void drawTextDegTL(const char* s, int x, int y, uint8_t font, uint16_t fg, uint16_t bg) {
  char part[64];
  int n = 0;
  auto flush = [&]() {
    if (n > 0) {
      part[n] = 0;
      textTL(part, x, y, font, fg, bg);
      x += textW(part, font);
      n = 0;
    }
  };
  for (const char* p = s; *p; ++p) {
    if (*p == '^') {
      flush();
      const int r = (font == 1) ? 1 : 2;
      const int adv = degAdvance(font);
      tft->drawCircle(x + adv / 2, y + ((font == 1) ? 2 : 4), r, fg);
      x += adv;
    } else if (n < 63) {
      part[n++] = *p;
    }
  }
  flush();
}

// --- buttons ------------------------------------------------------------------

void drawButton(int x, int y, int w, int h, const char* label, bool enabled = true, bool danger = false) {
  const Palette& C = palette();
  uint16_t bg, fg, line;
  if (!enabled) {
    bg = C.btnDisabled;
    fg = C.btnDisabledInk;
    line = C.cardLine;
  } else if (danger) {
    bg = C.danger;
    fg = C.onAccent;
    line = C.dangerLine;
  } else {
    bg = C.btn;
    fg = C.ink;
    line = C.btnLine;
  }
  tft->fillRoundRect(x, y, w, h, 6, bg);
  tft->drawRoundRect(x, y, w, h, 6, line);
  textMC(label, x + w / 2, y + h / 2, 2, fg, bg);
}

void drawAccentButton(int x, int y, int w, int h, const char* label) {
  const Palette& C = palette();
  tft->fillRoundRect(x, y, w, h, 6, C.accent);
  tft->drawRoundRect(x, y, w, h, 6, C.accent);
  textMC(label, x + w / 2, y + h / 2, 2, C.onAccent, C.accent);
}

// Settings chip: the selected option is filled with the accent colour.
void drawChip(int x, int y, int w, int h, const char* label, bool selected) {
  if (selected) {
    const Palette& C = palette();
    tft->fillRoundRect(x, y, w, h, 6, C.accent);
    tft->drawRoundRect(x, y, w, h, 6, C.accent);
    textMC(label, x + w / 2, y + h / 2, 2, C.onAccent, C.accent);
  } else {
    drawButton(x, y, w, h, label);
  }
}

void drawSep(int y) { tft->drawFastHLine(0, y, W, palette().cardLine); }

void groupDigits(long v, char* out, size_t outLen) {
  char raw[16];
  snprintf(raw, sizeof(raw), "%ld", labs(v));
  const int len = static_cast<int>(strlen(raw));
  size_t j = 0;
  if (v < 0 && outLen > 1) out[j++] = '-';
  for (int i = 0; i < len && j + 1 < outLen; ++i) {
    if (i > 0 && (len - i) % 3 == 0 && j + 1 < outLen) out[j++] = ',';
    out[j++] = raw[i];
  }
  out[j] = 0;
}

// --- flight data formatting ---------------------------------------------------

// Short tag for radar labels: "GND", "2400ft", "FL370" (+ climb / - descent).
void altitudeTag(const radar::Aircraft& a, char* out, size_t outLen) {
  char base[16];
  if (a.onGround) {
    snprintf(base, sizeof(base), "GND");
  } else if (!a.hasAlt) {
    snprintf(base, sizeof(base), "--");
  } else if (a.altFt >= 18000.0f) {
    snprintf(base, sizeof(base), "FL%03d", static_cast<int>(lroundf(a.altFt / 100.0f)));
  } else {
    snprintf(base, sizeof(base), "%dft", static_cast<int>(lroundf(a.altFt / 100.0f) * 100));
  }
  char trend = 0;
  if (!a.onGround && a.hasAlt && a.hasRate) {
    if (a.baroRateFpm >= 300) trend = '+';
    else if (a.baroRateFpm <= -300) trend = '-';
  }
  if (trend) snprintf(out, outLen, "%s%c", base, trend);
  else snprintf(out, outLen, "%s", base);
}

// "24,000 ft", "on ground" or "alt n/a".
void altitudeText(const radar::Aircraft& a, char* out, size_t outLen) {
  if (a.onGround) {
    snprintf(out, outLen, "on ground");
  } else if (!a.hasAlt) {
    snprintf(out, outLen, "alt n/a");
  } else {
    char num[16];
    groupDigits(lroundf(a.altFt), num, sizeof(num));
    snprintf(out, outLen, "%s ft", num);
  }
}

// " +1400" / " -800" when a meaningful vertical rate exists, else "".
void rateText(const radar::Aircraft& a, char* out, size_t outLen) {
  if (!a.onGround && a.hasAlt && a.hasRate && abs(a.baroRateFpm) >= 100) {
    snprintf(out, outLen, " %+d", a.baroRateFpm);
  } else {
    out[0] = 0;
  }
}

// --- small drawings -----------------------------------------------------------

void drawWifiBars(int x, int bottomY, int rssi) {
  const Palette& C = palette();
  int lit = 0;
  if (rssi >= -55) lit = 4;
  else if (rssi >= -67) lit = 3;
  else if (rssi >= -78) lit = 2;
  else if (rssi >= -90) lit = 1;
  const uint16_t col = lit >= 3 ? C.good : (lit == 2 ? C.warn : C.bad);
  static const int kBarHeights[4] = {3, 5, 7, 9};
  for (int i = 0; i < 4; ++i) {
    tft->fillRect(x + i * 3, bottomY - kBarHeights[i], 2, kBarHeights[i], i < lit ? col : C.cardLine);
  }
}

void drawPlaneIcon(int cx, int cy, float trackDeg, uint16_t color, float scale = 1.0f) {
  const float rad = trackDeg * 0.0174532925f;
  const float s = sinf(rad);
  const float c = cosf(rad);
  const float k = scale;
  // Local coords: f = forward along track, r = right of track.
  auto px = [&](float f, float r) { return cx + static_cast<int>(lroundf((f * s + r * c) * k)); };
  auto py = [&](float f, float r) { return cy + static_cast<int>(lroundf((-f * c + r * s) * k)); };

  const int noseX = px(6.0f, 0.0f), noseY = py(6.0f, 0.0f);
  const int leftX = px(-4.0f, -4.5f), leftY = py(-4.0f, -4.5f);
  const int rightX = px(-4.0f, 4.5f), rightY = py(-4.0f, 4.5f);
  const int notchX = px(-1.5f, 0.0f), notchY = py(-1.5f, 0.0f);
  tft->fillTriangle(noseX, noseY, leftX, leftY, notchX, notchY, color);
  tft->fillTriangle(noseX, noseY, notchX, notchY, rightX, rightY, color);
}

void drawSilhouette(int cx, int cy, uint16_t col) {
  // Generic airliner, top view, nose up (about 144 x 96 px, fits the 160 x 100 photo area).
  tft->fillRect(cx - 4, cy - 34, 8, 68, col);
  tft->fillTriangle(cx - 4, cy - 33, cx + 4, cy - 33, cx, cy - 46, col);
  tft->fillTriangle(cx - 4, cy + 34, cx + 4, cy + 34, cx, cy + 44, col);
  tft->fillTriangle(cx - 4, cy - 10, cx - 72, cy + 14, cx - 64, cy + 23, col);
  tft->fillTriangle(cx - 4, cy - 10, cx - 64, cy + 23, cx - 4, cy + 11, col);
  tft->fillTriangle(cx + 4, cy - 10, cx + 72, cy + 14, cx + 64, cy + 23, col);
  tft->fillTriangle(cx + 4, cy - 10, cx + 64, cy + 23, cx + 4, cy + 11, col);
  tft->fillTriangle(cx - 3, cy + 29, cx - 27, cy + 41, cx - 24, cy + 48, col);
  tft->fillTriangle(cx - 3, cy + 29, cx - 24, cy + 48, cx - 3, cy + 35, col);
  tft->fillTriangle(cx + 3, cy + 29, cx + 27, cy + 41, cx + 24, cy + 48, col);
  tft->fillTriangle(cx + 3, cy + 29, cx + 24, cy + 48, cx + 3, cy + 35, col);
  tft->fillRect(cx - 30, cy + 6, 5, 12, col);
  tft->fillRect(cx + 25, cy + 6, 5, 12, col);
}

// Flat weather icons on a 32x32 grid, scaled to `size` pixels.
void drawWeatherGlyph(int cx, int cy, int size, weather::Icon icon) {
  const Palette& C = palette();
  const float k = static_cast<float>(size) / 32.0f;
  auto X = [&](float v) { return cx + static_cast<int>(lroundf(v * k)); };
  auto Y = [&](float v) { return cy + static_cast<int>(lroundf(v * k)); };
  auto R = [&](float r) {
    const int ri = static_cast<int>(lroundf(r * k));
    return ri < 1 ? 1 : ri;
  };
  auto disc = [&](float x, float y, float r, uint16_t col) { tft->fillCircle(X(x), Y(y), R(r), col); };
  auto bar = [&](float x, float y, float w, float h, uint16_t col) {
    const int wi = static_cast<int>(lroundf(w * k));
    const int hi = static_cast<int>(lroundf(h * k));
    tft->fillRect(X(x - w / 2.0f), Y(y - h / 2.0f), wi < 1 ? 1 : wi, hi < 1 ? 1 : hi, col);
  };
  auto line = [&](float x0, float y0, float x1, float y1, uint16_t col, int thick = 1) {
    for (int t = 0; t < thick; ++t) tft->drawLine(X(x0) + t, Y(y0), X(x1) + t, Y(y1), col);
  };
  auto sun = [&](float sx, float sy, float r, bool rays) {
    disc(sx, sy, r, C.sun);
    if (rays) {
      const int thick = size >= 24 ? 2 : 1;
      for (int i = 0; i < 8; ++i) {
        const float a = i * 0.7853982f;
        line(sx + cosf(a) * (r + 2.0f), sy + sinf(a) * (r + 2.0f), sx + cosf(a) * (r + 5.2f),
             sy + sinf(a) * (r + 5.2f), C.sun, thick);
      }
    }
  };
  auto moon = [&](float mx, float my, float r) {
    disc(mx, my, r, C.ink);
    disc(mx + r * 0.55f, my - r * 0.35f, r * 0.85f, C.bg);
  };
  auto cloud = [&](float ox, float oy, float s) {
    disc(ox - 7.0f * s, oy + 2.5f * s, 5.2f * s, C.cloud);
    disc(ox - 0.5f * s, oy - 1.5f * s, 7.0f * s, C.cloud);
    disc(ox + 7.0f * s, oy + 2.0f * s, 5.6f * s, C.cloud);
    bar(ox, oy + 4.0f * s, 20.0f * s, 6.0f * s, C.cloud);
  };

  switch (icon) {
    case weather::kClearDay:
      sun(0.0f, 0.0f, 8.0f, true);
      break;
    case weather::kClearNight:
      moon(-1.0f, 0.0f, 9.0f);
      break;
    case weather::kPartlyDay:
      sun(6.0f, -6.0f, 5.5f, true);
      cloud(-3.0f, 5.0f, 0.85f);
      break;
    case weather::kPartlyNight:
      moon(6.0f, -6.0f, 6.0f);
      cloud(-3.0f, 5.0f, 0.85f);
      break;
    case weather::kCloud:
      cloud(0.0f, -1.0f, 1.05f);
      break;
    case weather::kFog:
      cloud(0.0f, -7.0f, 0.85f);
      bar(0.0f, 3.0f, 18.0f, 1.7f, C.cloud);
      bar(-2.0f, 8.0f, 14.0f, 1.7f, C.cloud);
      bar(2.0f, 13.0f, 12.0f, 1.7f, C.cloud);
      break;
    case weather::kDrizzle:
      cloud(0.0f, -6.0f, 0.9f);
      for (int i = -1; i <= 1; ++i) line(i * 6.0f + 0.5f, 5.0f, i * 6.0f, 9.0f, C.precip);
      break;
    case weather::kRain:
      cloud(0.0f, -6.0f, 0.9f);
      for (int i = -1; i <= 1; ++i) line(i * 6.0f + 1.2f, 4.0f, i * 6.0f - 1.0f, 11.0f, C.precip);
      break;
    case weather::kSnow:
      cloud(0.0f, -6.0f, 0.9f);
      for (int i = -1; i <= 1; ++i) disc(i * 6.0f, 8.0f, 1.5f, C.precip);
      break;
    case weather::kStorm:
      cloud(0.0f, -7.0f, 0.9f);
      line(1.5f, 2.0f, -2.5f, 9.0f, C.sun);
      line(-2.5f, 9.0f, 1.0f, 9.0f, C.sun);
      line(1.0f, 9.0f, -2.0f, 15.0f, C.sun);
      break;
  }
}

// --- JPEG photo window ------------------------------------------------------

int16_t g_clipX = 0, g_clipY = 0, g_clipW = 0, g_clipH = 0;

bool jpegBlock(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (x >= g_clipX && y >= g_clipY && x + static_cast<int>(w) <= g_clipX + g_clipW &&
      y + static_cast<int>(h) <= g_clipY + g_clipH) {
    tft->pushImage(x, y, w, h, bitmap);
  }
  return true;
}

void drawPhotoFrame() {
  tft->drawRoundRect(PHOTO_X - 1, PHOTO_Y - 1, PHOTO_W + 2, PHOTO_H + 2, 5, palette().cardLine);
}

// --- radar top bar ----------------------------------------------------------

void drawTopBar(const char* clock, size_t count, bool haveData, long ageSec, int rssi, uint16_t pollSec,
                const weather::Data& wx, const settings::Values& settings) {
  const Palette& C = palette();
  char ageTxt[24];
  uint16_t ageCol = C.dim;
  if (!haveData) {
    snprintf(ageTxt, sizeof(ageTxt), "age --");
    ageCol = C.warn;
  } else {
    const long age = ageSec < 0 ? 0 : ageSec;
    snprintf(ageTxt, sizeof(ageTxt), "age %lds", age);
    const int level = settings::ageLevel(age, pollSec);
    ageCol = level == 0 ? C.dim : (level == 1 ? C.warn : C.bad);
  }
  char cnt[16];
  snprintf(cnt, sizeof(cnt), "%u ac", static_cast<unsigned>(count));

  textTL(clock, 6, 8, 1, C.ink, C.bg);
  drawWifiBars(42, 15, rssi);
  textTL(cnt, 56, 8, 1, C.ink, C.bg);
  textTL(ageTxt, 94, 8, 1, ageCol, C.bg);
  textTL("adsb.fi", 143, 8, 1, C.faint, C.bg);

  // Weather chip: icon + temperature, opens the weather screen.
  tft->fillRoundRect(WX_BTN_X, 1, WX_BTN_W, 20, 6, C.btn);
  tft->drawRoundRect(WX_BTN_X, 1, WX_BTN_W, 20, 6, C.btnLine);
  if (wx.valid) {
    drawWeatherGlyph(WX_BTN_X + 11, 11, 13, weather::iconFor(wx.code, wx.isDay));
    const int t = static_cast<int>(lroundf(settings.fahrenheit ? weather::toFahrenheit(wx.tempC) : wx.tempC));
    char num[8];
    snprintf(num, sizeof(num), "%d", t);
    textTL(num, WX_BTN_X + 21, 8, 1, C.ink, C.btn);
    const int w = textW(num, 1);
    if (WX_BTN_X + 21 + w + 6 <= WX_BTN_X + WX_BTN_W) {
      tft->drawCircle(WX_BTN_X + 21 + w + 3, 10, 1, C.ink);
    }
  } else {
    drawWeatherGlyph(WX_BTN_X + 11, 11, 13, weather::kCloud);
    textTL("--", WX_BTN_X + 21, 8, 1, C.dim, C.btn);
  }

  drawButton(UNIT_BTN_X, 1, UNIT_BTN_W, 20, g_miles ? "mi" : "km");
  drawAccentButton(LIST_BTN_X, 1, LIST_BTN_W, 20, "LIST");
}

}  // namespace

// --------------------------------------------------------------------------- public API

void begin(TFT_eSPI* display) { tft = display; }

void setMiles(bool miles) { g_miles = miles; }

void setLight(bool light) { setLightTheme(light); }

void formatDistance(float km, char* out, size_t outLen) {
  if (g_miles) snprintf(out, outLen, "%.1f mi", km * settings::kMilesPerKm);
  else snprintf(out, outLen, "%.1f km", km);
}

void drawPortalScreen(const char* apName, const char* ip) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  textTL("WiFi setup", 10, 10, 2, C.ink, C.bg);
  tft->drawFastHLine(10, 32, W - 20, C.cardLine);
  char line[64];

  textTL("1. On your phone, join Wi-Fi:", 10, 42, 2, C.ink, C.bg);
  textTL(apName, 22, 64, 2, C.accent, C.bg);
  snprintf(line, sizeof(line), "2. Open http://%s", ip);
  textTL(line, 10, 92, 2, C.ink, C.bg);
  textTL("   (no popup? type it in browser)", 10, 112, 2, C.dim, C.bg);
  textTL("3. Pick your network, enter its", 10, 138, 2, C.ink, C.bg);
  textTL("   password and home latitude +", 10, 158, 2, C.ink, C.bg);
  textTL("   longitude, then tap Save.", 10, 178, 2, C.ink, C.bg);
  textTL("2.4 GHz WiFi only. This screen closes when saved.", 10, 224, 1, C.faint, C.bg);
}

void drawMessage(const char* title, const char* line1, const char* line2) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  textTC(title, W / 2, 86, 2, C.ink, C.bg);
  if (line1 && *line1) drawFitTC(line1, W / 2, 118, 1, C.dim, C.bg, W - 16);
  if (line2 && *line2) drawFitTC(line2, W / 2, 134, 1, C.dim, C.bg, W - 16);
}

void drawCalibrationIntro() {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  textTC("Touch calibration", W / 2, 34, 2, C.ink, C.bg);
  textTC("Tap the arrow in each corner as it", W / 2, 80, 2, C.ink, C.bg);
  textTC("appears (4 corners, top-left first).", W / 2, 100, 2, C.ink, C.bg);
  textTC("Touch and release each one.", W / 2, 126, 2, C.dim, C.bg);
  textTC("Hold finger on screen at power-on to redo this.", W / 2, 222, 1, C.faint, C.bg);
}

void drawRadar(const std::vector<radar::Aircraft>& list, float homeLat, float homeLon, float rangeKm,
               const char* clock, bool haveData, long ageSec, int rssi, uint16_t pollSec,
               const weather::Data& wx, const settings::Values& settings) {
  const Palette& C = palette();
  g_tagHits.clear();
  // Only aircraft inside the chosen scope: right after the range setting shrinks, the feed
  // list can still hold aircraft from the previous larger range until the next poll.
  std::vector<const radar::Aircraft*> vis;
  vis.reserve(list.size());
  for (const radar::Aircraft& a : list) {
    if (a.distanceKm <= rangeKm) vis.push_back(&a);
  }
  tft->fillScreen(C.bg);
  drawTopBar(clock, vis.size(), haveData, ageSec, rssi, pollSec, wx, settings);

  // Vector map layer inside the scope, with the downloaded road cache when present.
  std::vector<mapview::Box> mapBoxes;
  const uint8_t* roadBlob = roads::blob();
  mapview::drawRadarMap(*tft, homeLat, homeLon, rangeKm, RADAR_CX, RADAR_CY, RADAR_R, mapBoxes, roadBlob,
                        roadBlob ? roads::blobSize() : 0);

  // Crosshair and range rings (20 %, 50 %, 100 % of the chosen radar distance).
  tft->drawFastVLine(RADAR_CX, RADAR_CY - RADAR_R + 2, 2 * RADAR_R - 4, C.grid);
  tft->drawFastHLine(RADAR_CX - RADAR_R + 2, RADAR_CY, 2 * RADAR_R - 4, C.grid);
  tft->drawCircle(RADAR_CX, RADAR_CY, RADAR_R, C.ringOut);
  tft->drawCircle(RADAR_CX, RADAR_CY, static_cast<int>(lroundf(RADAR_R * 0.2f)), C.ring);
  tft->drawCircle(RADAR_CX, RADAR_CY, static_cast<int>(lroundf(RADAR_R * 0.5f)), C.ring);

  // 30-degree ticks outside the outer ring (cardinals carry letters instead).
  for (int deg = 30; deg < 360; deg += 30) {
    if (deg % 90 == 0) continue;
    const float a = deg * 0.0174532925f;
    const float dx = sinf(a), dy = -cosf(a);
    tft->drawLine(RADAR_CX + static_cast<int>(lroundf(dx * (RADAR_R + 1.5f))),
                  RADAR_CY + static_cast<int>(lroundf(dy * (RADAR_R + 1.5f))),
                  RADAR_CX + static_cast<int>(lroundf(dx * (RADAR_R + 4.5f))),
                  RADAR_CY + static_cast<int>(lroundf(dy * (RADAR_R + 4.5f))), C.ringOut);
  }

  // Ring distance labels along the north-east diagonal, in the active unit.
  const float rangeUnit = g_miles ? rangeKm * settings::kMilesPerKm : rangeKm;
  const char* unitSuffix = g_miles ? " mi" : " km";
  const float kRingFracs[3] = {0.5f, 0.2f, 1.0f};
  for (int i = 0; i < 3; ++i) {
    const float rr = RADAR_R * kRingFracs[i];
    const int lx = RADAR_CX + static_cast<int>(lroundf(rr * 0.7071f)) + 3;
    const int ly = RADAR_CY - static_cast<int>(lroundf(rr * 0.7071f)) - 9;
    const float d = rangeUnit * kRingFracs[i];
    const char* suffix = (i == 2) ? unitSuffix : "";
    char txt[16];
    if (fabsf(d - lroundf(d)) < 0.05f) snprintf(txt, sizeof(txt), "%ld%s", lroundf(d), suffix);
    else snprintf(txt, sizeof(txt), "%.1f%s", d, suffix);
    textTL(txt, lx, ly, 1, C.dim, C.bg);
  }

  // Compass letters just inside the outer ring.
  textMC("N", RADAR_CX, RADAR_CY - RADAR_R + 9, 1, C.dim, C.bg);
  textMC("E", RADAR_CX + RADAR_R - 8, RADAR_CY, 1, C.dim, C.bg);
  textMC("S", RADAR_CX, RADAR_CY + RADAR_R - 9, 1, C.dim, C.bg);
  textMC("W", RADAR_CX - RADAR_R + 8, RADAR_CY, 1, C.dim, C.bg);

  // Home marker.
  tft->drawCircle(RADAR_CX, RADAR_CY, 4, C.ink);
  tft->fillCircle(RADAR_CX, RADAR_CY, 1, C.ink);

  // Screen positions for every aircraft in range.
  struct Box {
    int x0, y0, x1, y1;
  };
  auto overlaps = [](const Box& a, const Box& b) {
    return a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1;
  };
  std::vector<Box> taken;
  for (const mapview::Box& mb : mapBoxes) taken.push_back(Box{mb.x0, mb.y0, mb.x1, mb.y1});
  std::vector<int> sx(vis.size()), sy(vis.size());
  for (size_t i = 0; i < vis.size(); ++i) {
    const geo::Point p = geo::projectKm(vis[i]->lat, vis[i]->lon, homeLat, homeLon, rangeKm, RADAR_R);
    sx[i] = RADAR_CX + static_cast<int>(lroundf(p.x));
    sy[i] = RADAR_CY + static_cast<int>(lroundf(p.y));
    taken.push_back(Box{sx[i] - 7, sy[i] - 7, sx[i] + 7, sy[i] + 7});
  }

  // Velocity leader lines (length grows with ground speed).
  for (size_t i = 0; i < vis.size(); ++i) {
    const radar::Aircraft& a = *vis[i];
    if (a.onGround || a.gsKt <= 20.0f) continue;
    const uint16_t col = C.bands[radar::altitudeBand(a.onGround, a.hasAlt, a.altFt)];
    const float rad = a.trackDeg * 0.0174532925f;
    const float fx = sinf(rad), fy = -cosf(rad);
    float len = 3.0f + a.gsKt * 0.014f;
    if (len > 12.0f) len = 12.0f;
    const float dx = static_cast<float>(sx[i] - RADAR_CX), dy = static_cast<float>(sy[i] - RADAR_CY);
    const float avail = RADAR_R - 1.5f - sqrtf(dx * dx + dy * dy) - 6.5f;
    if (avail < 2.0f) continue;
    if (len > avail) len = avail;
    tft->drawLine(sx[i] + static_cast<int>(lroundf(fx * 6.5f)), sy[i] + static_cast<int>(lroundf(fy * 6.5f)),
                  sx[i] + static_cast<int>(lroundf(fx * (6.5f + len))),
                  sy[i] + static_cast<int>(lroundf(fy * (6.5f + len))), col);
  }

  // Aircraft icons: a paper-coloured halo under the altitude colour for contrast on the map.
  for (size_t i = 0; i < vis.size(); ++i) {
    const radar::Aircraft& a = *vis[i];
    const uint16_t col = C.bands[radar::altitudeBand(a.onGround, a.hasAlt, a.altFt)];
    if (a.onGround) {
      tft->fillRoundRect(sx[i] - 3, sy[i] - 3, 7, 7, 2, C.bg);
      tft->fillRect(sx[i] - 2, sy[i] - 2, 5, 5, col);
    } else {
      drawPlaneIcon(sx[i], sy[i], a.trackDeg, C.bg, 1.5f);
      drawPlaneIcon(sx[i], sy[i], a.trackDeg, col, 1.0f);
    }
  }

  // Nearest aircraft: olive ring on the scope (the one named in the bottom bar).
  if (!vis.empty()) {
    tft->drawCircle(sx[0], sy[0], 12, C.accent);
  }

  // Tag chips: white cards with callsign and altitude, placed nearest-first with collision
  // avoidance. The whole chip is the tap target.
  int placed = 0;
  for (size_t i = 0; i < vis.size() && placed < kMaxTags; ++i) {
    const radar::Aircraft& a = *vis[i];
    char alt[16];
    altitudeTag(a, alt, sizeof(alt));
    const int w1 = textW(a.callsign, 1), w2 = textW(alt, 1);
    const int cw = (w1 > w2 ? w1 : w2) + 8;
    const int ch = 20;
    const int candX[10] = {sx[i] + 9,     sx[i] - 9 - cw, sx[i] + 4,      sx[i] + 4,      sx[i] - 4 - cw,
                           sx[i] - 4 - cw, sx[i] + 9,      sx[i] - 9 - cw, sx[i] + 9,      sx[i] - 9 - cw};
    const int candY[10] = {sy[i] - 10,    sy[i] - 10,    sy[i] - 10 - ch, sy[i] + 10,     sy[i] - 10 - ch,
                           sy[i] + 10,    sy[i] - 10 - ch, sy[i] - 10 - ch, sy[i] + 10,     sy[i] + 10};
    bool ok = false;
    Box chosen{};
    for (int c = 0; c < 10 && !ok; ++c) {
      int x = candX[c], y = candY[c];
      if (x < 4) x = 4;
      if (x + cw > W - 4) x = W - 4 - cw;
      if (y < TOP_H + 2) y = TOP_H + 2;
      if (y + ch > kBar - 12) y = kBar - 12 - ch;  // stay above the legend row
      const Box b{x, y, x + cw, y + ch};
      bool clash = false;
      for (const Box& t : taken) {
        if (overlaps(b, t)) {
          clash = true;
          break;
        }
      }
      if (!clash) {
        chosen = b;
        ok = true;
      }
    }
    if (!ok) continue;
    taken.push_back(chosen);
    placed++;
    TagHit tagHit{};
    tagHit.x0 = static_cast<int16_t>(chosen.x0);
    tagHit.y0 = static_cast<int16_t>(chosen.y0);
    tagHit.x1 = static_cast<int16_t>(chosen.x1);
    tagHit.y1 = static_cast<int16_t>(chosen.y1);
    std::strncpy(tagHit.hex, a.hex, sizeof(tagHit.hex) - 1);
    g_tagHits.push_back(tagHit);

    const uint16_t band = C.bands[radar::altitudeBand(a.onGround, a.hasAlt, a.altFt)];
    tft->fillRoundRect(chosen.x0, chosen.y0, cw, ch, 3, C.tagBg);
    tft->drawRoundRect(chosen.x0, chosen.y0, cw, ch, 3, C.tagLine);
    textTL(a.callsign, chosen.x0 + 4, chosen.y0 + 2, 1, i == 0 ? C.accent : C.ink, C.tagBg);
    textTL(alt, chosen.x0 + 4, chosen.y0 + 10, 1, band, C.tagBg);
  }

  if (vis.empty() && haveData) {
    textMC("No aircraft in range", RADAR_CX, RADAR_CY + 40, 2, C.dim, C.bg);
  }

  // Compact altitude legend along the bottom of the map area, OSM credit on the right.
  {
    static const char* const kLegend[5] = {"GND", "<5k", "5-15k", "15-30k", "30k+"};
    int x = 8;
    for (int i = 0; i < 5; ++i) {
      tft->fillRoundRect(x, 205, 5, 5, 1, C.bands[i]);
      x += 7;
      textTL(kLegend[i], x, 203, 1, C.dim, C.bg);
      x += textW(kLegend[i], 1) + 6;
    }
    textTR("(c)OSM", W - 6, 203, 1, C.faint, C.bg);
  }

  // Bottom bar: nearest traffic summary.
  tft->fillRect(0, kBar, W, H - kBar, C.bar);
  tft->drawFastHLine(0, kBar, W, C.cardLine);
  if (!haveData) {
    textTL("WAITING FOR FEED", 12, kBar + 10, 2, C.warn, C.bar);
  } else if (vis.empty()) {
    textTL("NO AIRCRAFT IN RANGE", 12, kBar + 10, 2, C.dim, C.bar);
  } else {
    const radar::Aircraft& n = *vis[0];
    const int band = radar::altitudeBand(n.onGround, n.hasAlt, n.altFt);
    textTL("NEAREST", 12, kBar + 2, 1, C.dim, C.bar);
    tft->fillRoundRect(10, kBar + 14, 4, 12, 2, C.bands[band]);
    textTL(n.callsign, 19, kBar + 11, 2, C.ink, C.bar);
    char alt[24], rate[12], comp[3], dist[16], altRate[48], distBear[24];
    altitudeText(n, alt, sizeof(alt));
    rateText(n, rate, sizeof(rate));
    snprintf(altRate, sizeof(altRate), "%s%s", alt, rate);
    geo::compassPoint(n.bearingDeg, comp);
    formatDistance(n.distanceKm, dist, sizeof(dist));
    snprintf(distBear, sizeof(distBear), "%s %s", dist, comp);
    textTR(altRate, W - 10, kBar + 2, 1, C.dim, C.bar);
    textTR(distBear, W - 10, kBar + 11, 2, C.ink, C.bar);
  }
}

void drawList(const std::vector<radar::Aircraft>& list, int page) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  drawButton(LIST_BACK_X, LIST_BACK_Y, LIST_BACK_W, LIST_BACK_H, "< RADAR");
  drawButton(LIST_SETUP_X, LIST_SETUP_Y, LIST_SETUP_W, LIST_SETUP_H, "SETUP");
  textTC("NEAREST | adsb.fi", W / 2, 5, 2, C.ink, C.bg);

  const int total = static_cast<int>(list.size());
  const int start = page * ROWS_PER_PAGE;
  if (total == 0) textMC("No aircraft in range", W / 2, 112, 2, C.dim, C.bg);

  for (int i = 0; i < ROWS_PER_PAGE && start + i < total; ++i) {
    const radar::Aircraft& a = list[start + i];
    const int y = ROW_Y0 + i * ROW_H;
    const uint16_t band = C.bands[radar::altitudeBand(a.onGround, a.hasAlt, a.altFt)];
    const int cardH = ROW_H - 4;

    tft->fillRoundRect(ROW_X, y, W - 2 * ROW_X, cardH, 5, C.card);
    tft->drawRoundRect(ROW_X, y, W - 2 * ROW_X, cardH, 5, C.cardLine);

    // Heading dart (or ground square) coloured by altitude band.
    if (a.onGround) tft->fillRoundRect(ROW_X + 16, y + 16, 8, 8, 2, band);
    else drawPlaneIcon(ROW_X + 20, y + 20, a.trackDeg, band, 1.1f);

    textTL(a.callsign, ROW_X + 34, y + 5, 2, C.ink, C.card);

    char sub[24];
    if (a.type[0] && a.reg[0]) snprintf(sub, sizeof(sub), "%s  %s", a.type, a.reg);
    else if (a.type[0]) snprintf(sub, sizeof(sub), "%s", a.type);
    else snprintf(sub, sizeof(sub), "%s", a.reg);
    if (sub[0]) textTL(sub, ROW_X + 34, y + 25, 1, C.dim, C.card);

    char dist[16];
    formatDistance(a.distanceKm, dist, sizeof(dist));
    textTR(dist, W - ROW_X - 10, y + 5, 2, C.ink, C.card);

    char alt[24], rate[12], altLine[44];
    altitudeText(a, alt, sizeof(alt));
    rateText(a, rate, sizeof(rate));
    snprintf(altLine, sizeof(altLine), "%s%s", alt, rate);
    textTR(altLine, W - ROW_X - 10, y + 25, 1, C.dim, C.card);
  }

  const int pages = total == 0 ? 1 : (total + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;
  drawButton(PAGE_PREV_X, PAGE_BTN_Y, PAGE_BTN_W, PAGE_BTN_H, "< PREV", page > 0);
  drawButton(PAGE_NEXT_X, PAGE_BTN_Y, PAGE_BTN_W, PAGE_BTN_H, "NEXT >", page + 1 < pages);
  if (pages <= 7) {
    const int dotW = 5, gap = 5;
    const int totalW = pages * dotW + (pages - 1) * gap;
    int x = W / 2 - totalW / 2;
    const int cy = PAGE_BTN_Y + PAGE_BTN_H / 2;
    for (int i = 0; i < pages; ++i) {
      tft->fillRoundRect(x, cy - 2, dotW, 5, 2, i == page ? C.accent : C.ring);
      x += dotW + gap;
    }
  } else {
    char pg[16];
    snprintf(pg, sizeof(pg), "%d/%d", page + 1, pages);
    textMC(pg, W / 2, PAGE_BTN_Y + PAGE_BTN_H / 2, 2, C.dim, C.bg);
  }
}

void drawDetail(const radar::Aircraft& a, bool photoCached) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  drawPhotoPlaceholder(a, photoCached ? nullptr : "loading photo...");
  drawDetailText(a);
  drawButton(DETAIL_BACK_X, DETAIL_BACK_Y, DETAIL_BACK_W, DETAIL_BACK_H, "< RADAR");
  drawButton(DETAIL_LIST_X, DETAIL_LIST_Y, DETAIL_LIST_W, DETAIL_LIST_H, "LIST >");
  textTC("adsb.fi | (c) OpenStreetMap contributors, GeoNames", W / 2, 231, 1, C.faint, C.bg);
}

void drawDetailText(const radar::Aircraft& a) {
  const Palette& C = palette();
  // Identity block to the right of the photo.
  const int x0 = PHOTO_X + PHOTO_W + 8;  // 176
  const int wRight = W - x0 - 8;         // 136
  tft->fillRect(x0, PHOTO_Y, wRight, PHOTO_H, C.bg);
  const bool big = textW(a.callsign, 4) <= wRight;
  textTL(a.callsign, x0, big ? 18 : 26, big ? 4 : 2, C.ink, C.bg);

  char sub1[32] = "";
  if (a.ownOp[0]) snprintf(sub1, sizeof(sub1), "%s", a.ownOp);
  else if (a.desc[0]) snprintf(sub1, sizeof(sub1), "%s", a.desc);
  if (sub1[0]) drawFitTL(sub1, x0, 54, 2, C.accent, C.bg, wRight);

  char line2[32];
  if (a.type[0] && a.reg[0]) snprintf(line2, sizeof(line2), "%s  %s", a.type, a.reg);
  else if (a.type[0]) snprintf(line2, sizeof(line2), "%s", a.type);
  else snprintf(line2, sizeof(line2), "%s", a.reg);
  if (line2[0]) drawFitTL(line2, x0, 76, 1, C.dim, C.bg, wRight);
  if (a.ownOp[0] && a.desc[0]) drawFitTL(a.desc, x0, 88, 1, C.dim, C.bg, wRight);

  // Four stat tiles: DISTANCE / ALTITUDE / SPEED / HEADING.
  const int tileY = 134, tileH = 46, tileW = 73, gap = 4;
  char dist[16], comp[3], bear[12], dval[28];
  formatDistance(a.distanceKm, dist, sizeof(dist));
  geo::compassPoint(a.bearingDeg, comp);
  snprintf(dval, sizeof(dval), "%s", dist);
  const int hdg = ((static_cast<int>(lroundf(a.trackDeg)) % 360) + 360) % 360;
  snprintf(bear, sizeof(bear), "%s %03d", comp, hdg);
  char altVal[24], spdVal[16], hdgVal[8];
  altitudeText(a, altVal, sizeof(altVal));
  snprintf(spdVal, sizeof(spdVal), "%d kt", static_cast<int>(lroundf(a.gsKt)));
  snprintf(hdgVal, sizeof(hdgVal), "%03d", hdg);
  const char* labels[4] = {"DISTANCE", "ALTITUDE", "SPEED", "HEADING"};
  const char* vals[4] = {dval, altVal, spdVal, hdgVal};
  for (int i = 0; i < 4; ++i) {
    const int x = 8 + i * (tileW + gap);
    tft->fillRoundRect(x, tileY, tileW, tileH, 5, C.card);
    tft->drawRoundRect(x, tileY, tileW, tileH, 5, C.cardLine);
    textTC(labels[i], x + tileW / 2, tileY + 5, 1, C.dim, C.card);
    drawFitTC(vals[i], x + tileW / 2, tileY + 16, 2, C.ink, C.card, tileW - 4);
    if (i == 0) textTC(bear, x + tileW / 2, tileY + 34, 1, C.dim, C.card);
  }

  // Metadata line: ICAO hex, squawk, vertical rate.
  char hexUp[12];
  snprintf(hexUp, sizeof(hexUp), "%s", a.hex);
  for (char* p = hexUp; *p; ++p) {
    if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 'a' + 'A');
  }
  char meta[96];
  snprintf(meta, sizeof(meta), "ICAO %s", hexUp);
  if (a.squawk[0]) {
    strncat(meta, " | SQUAWK ", sizeof(meta) - strlen(meta) - 1);
    strncat(meta, a.squawk, sizeof(meta) - strlen(meta) - 1);
  }
  if (!a.onGround && a.hasAlt && a.hasRate && abs(a.baroRateFpm) >= 100) {
    char rate[32];
    snprintf(rate, sizeof(rate), " | %s %+d fpm", a.baroRateFpm > 0 ? "CLIMB" : "DESCENT", a.baroRateFpm);
    strncat(meta, rate, sizeof(meta) - strlen(meta) - 1);
  }
  tft->fillRect(0, 187, W, 13, C.bg);
  drawFitTC(meta, W / 2, 190, 1, C.dim, C.bg, W - 12);
}

void drawSettings(const settings::Values& values, uint8_t page, bool wifiArmed, const char* tzName,
                  const char* roadsLine, bool roadsWarn) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  drawButton(SET_BACK_X, SET_BACK_Y, SET_BACK_W, SET_BACK_H, "< LIST");
  textTC("SETTINGS", W / 2, 5, 2, C.ink, C.bg);
  drawButton(SET_PAGE_X, SET_PAGE_Y, SET_PAGE_W, SET_PAGE_H, page == 0 ? "MORE >" : "< BACK");

  char tzline[72];
  snprintf(tzline, sizeof(tzline), "Time zone: %s (automatic)", (tzName && *tzName) ? tzName : "UTC");

  if (page == 0) {
    // Feed refresh interval.
    textTL("REFRESH", SET_CHIP_X0, 31, 1, C.dim, C.bg);
    static const char* const kRefreshLabels[settings::kRefreshPresetCount] = {"5s", "10s", "15s", "30s", "1m"};
    for (int i = 0; i < settings::kRefreshPresetCount; ++i) {
      drawChip(SET_CHIP_X0 + i * SET_REFRESH_STEP, SET_REFRESH_Y, SET_REFRESH_W, SET_CHIP_H, kRefreshLabels[i],
               i == values.refreshIdx);
    }

    // Radar distance presets, in the active unit.
    char hdr[28];
    snprintf(hdr, sizeof(hdr), "RADAR DISTANCE (%s)", g_miles ? "mi" : "km");
    textTL(hdr, SET_CHIP_X0, 73, 1, C.dim, C.bg);
    for (int i = 0; i < settings::kRangePresetCount; ++i) {
      char label[8];
      snprintf(label, sizeof(label), "%d", settings::kRangePresets[i]);
      drawChip(SET_CHIP_X0 + i * SET_RANGE_STEP, SET_RANGE_Y, SET_RANGE_W, SET_CHIP_H, label, i == values.rangeIdx);
    }

    // Distance units.
    textTL("DISTANCE UNITS", SET_CHIP_X0, 115, 1, C.dim, C.bg);
    drawChip(SET_CHIP_X0, SET_UNITS_Y, SET_UNIT_W, SET_CHIP_H, "Kilometres", !g_miles);
    drawChip(SET_CHIP_X0 + SET_UNIT_STEP, SET_UNITS_Y, SET_UNIT_W, SET_CHIP_H, "Miles", g_miles);

    // OSM road cache (Overpass) and WiFi + home location (CYD-Radar portal).
    drawButton(SET_ROADS_X, SET_ROADS_Y, SET_ROADS_W, SET_ROADS_H, "ROADS");
    drawButton(SET_WIFI_X, SET_WIFI_Y, SET_WIFI_W, SET_WIFI_H, wifiArmed ? "SURE? TAP AGAIN" : "WiFi SETUP", true,
               wifiArmed);
    drawFitTL(roadsLine ? roadsLine : "", SET_CHIP_X0, 195, 1, roadsWarn ? C.warn : C.dim, C.bg,
              W - 2 * SET_CHIP_X0);
    textTL("ROADS downloads OSM roads for this home area.", SET_CHIP_X0, 209, 1, C.faint, C.bg);
    drawFitTL(tzline, SET_CHIP_X0, 222, 1, C.faint, C.bg, W - 2 * SET_CHIP_X0);
    return;
  }

  // Page 2: weather units (independent of the distance unit) and theme.
  textTL("TEMPERATURE", SET_CHIP_X0, 31, 1, C.dim, C.bg);
  drawChip(SET_CHIP_X0, SET_TEMP_Y, SET_UNIT_W, SET_CHIP_H, "Celsius", !values.fahrenheit);
  drawChip(SET_CHIP_X0 + SET_UNIT_STEP, SET_TEMP_Y, SET_UNIT_W, SET_CHIP_H, "Fahrenheit", values.fahrenheit);

  textTL("WIND SPEED", SET_CHIP_X0, 73, 1, C.dim, C.bg);
  drawChip(SET_CHIP_X0, SET_WIND_Y, SET_UNIT_W, SET_CHIP_H, "km/h", !values.mph);
  drawChip(SET_CHIP_X0 + SET_UNIT_STEP, SET_WIND_Y, SET_UNIT_W, SET_CHIP_H, "mph", values.mph);

  textTL("RAIN", SET_CHIP_X0, 115, 1, C.dim, C.bg);
  drawChip(SET_CHIP_X0, SET_RAIN_Y, SET_UNIT_W, SET_CHIP_H, "Millimetres", !values.inches);
  drawChip(SET_CHIP_X0 + SET_UNIT_STEP, SET_RAIN_Y, SET_UNIT_W, SET_CHIP_H, "Inches", values.inches);

  textTL("APPEARANCE", SET_CHIP_X0, 157, 1, C.dim, C.bg);
  drawChip(SET_CHIP_X0, SET_APPEAR_Y, SET_UNIT_W, SET_CHIP_H, "Light", values.light);
  drawChip(SET_CHIP_X0 + SET_UNIT_STEP, SET_APPEAR_Y, SET_UNIT_W, SET_CHIP_H, "Dark", !values.light);

  textTL("Weather units are independent of distance units.", SET_CHIP_X0, 209, 1, C.faint, C.bg);
  drawFitTL(tzline, SET_CHIP_X0, 222, 1, C.faint, C.bg, W - 2 * SET_CHIP_X0);
}

void drawRoadsProgress(float homeLat, float homeLon, float rangeKm, uint32_t bytesRead, uint32_t ways,
                       uint32_t elapsedSec) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  textTC("OSM ROADS", W / 2, 14, 2, C.ink, C.bg);
  textTC("Downloading roads from Overpass", W / 2, 44, 2, C.ink, C.bg);
  char line[72];
  snprintf(line, sizeof(line), "Home %.3f, %.3f  |  up to %g km", static_cast<double>(homeLat),
           static_cast<double>(homeLon), static_cast<double>(rangeKm));
  textTC(line, W / 2, 68, 1, C.dim, C.bg);

  // Indeterminate bar: Overpass streams the response without a total size.
  const int bx = 24, by = 92, bw = W - 48, bh = 12;
  tft->drawRoundRect(bx, by, bw, bh, 6, C.cardLine);
  const int segW = 72;
  const int span = bw - segW - 4;
  const int cyc = static_cast<int>(((ways * 3u + bytesRead / 256u + elapsedSec * 29u) % static_cast<uint32_t>(2 * span)));
  const int phase = cyc > span ? 2 * span - cyc : cyc;
  tft->fillRoundRect(bx + 2 + phase, by + 2, segW, bh - 4, 4, C.accent);

  char waysTxt[16];
  groupDigits(static_cast<long>(ways), waysTxt, sizeof(waysTxt));
  char stats[72];
  if (bytesRead >= 1024u * 1024u) {
    snprintf(stats, sizeof(stats), "%.1f MB  |  %s ways  |  %lu s", bytesRead / 1048576.0, waysTxt,
             static_cast<unsigned long>(elapsedSec));
  } else {
    snprintf(stats, sizeof(stats), "%lu KB  |  %s ways  |  %lu s", static_cast<unsigned long>(bytesRead / 1024u),
             waysTxt, static_cast<unsigned long>(elapsedSec));
  }
  textTC(stats, W / 2, 118, 2, C.ink, C.bg);

  textTC("motorway, trunk and primary roads", W / 2, 148, 1, C.dim, C.bg);
  textTC("(c) OpenStreetMap contributors, ODbL", W / 2, 160, 1, C.faint, C.bg);
  textTC("Stored on the device for this home location.", W / 2, 186, 1, C.faint, C.bg);
  textTC("The radar starts when the download finishes.", W / 2, 198, 1, C.faint, C.bg);
  textTC("Dense cities can take a few minutes.", W / 2, 218, 1, C.warn, C.bg);
}

void drawWeather(const weather::Data& wx, const settings::Values& settings, const char* placeName) {
  const Palette& C = palette();
  tft->fillScreen(C.bg);
  drawButton(WX_BACK_X, WX_BACK_Y, WX_BACK_W, WX_BACK_H, "< RADAR");
  textTC("Weather", W / 2, 5, 2, C.ink, C.bg);
  if (placeName && *placeName) {
    char pb[28];
    snprintf(pb, sizeof(pb), "%s", placeName);
    setFont(1);
    while (strlen(pb) > 1 && tft->textWidth(pb) > 92) pb[strlen(pb) - 1] = 0;
    textTR(pb, W - 8, 8, 1, C.dim, C.bg);
  }
  textTC("Weather data by Open-Meteo.com | CC BY 4.0", W / 2, 230, 1, C.faint, C.bg);

  if (!wx.valid) {
    drawWeatherGlyph(W / 2, 98, 58, weather::kCloud);
    textTC("Waiting for weather data", W / 2, 150, 2, C.ink, C.bg);
    textTC("The forecast loads once WiFi is connected.", W / 2, 172, 1, C.dim, C.bg);
    return;
  }

  const bool f = settings.fahrenheit, mph = settings.mph, inch = settings.inches;
  auto tempC = [&](float c) { return f ? weather::toFahrenheit(c) : c; };

  // Hero: icon on the left, big temperature, condition and feels-like/hi-lo.
  drawWeatherGlyph(64, 82, 62, weather::iconFor(wx.code, wx.isDay));
  char num[8];
  snprintf(num, sizeof(num), "%d", static_cast<int>(lroundf(tempC(wx.tempC))));
  const int tx = 120, ty = 40;
  textTL(num, tx, ty, 6, C.ink, C.bg);
  const int nw = textW(num, 6);
  tft->drawCircle(tx + nw + 9, ty + 9, 3, C.ink);
  textTL(f ? "F" : "C", tx + nw + 16, ty + 24, 2, C.ink, C.bg);
  drawFitTL(weather::conditionText(wx.code), tx, 92, 2, C.ink, C.bg, W - tx - 8);

  char feels[96];
  snprintf(feels, sizeof(feels), "Feels like %d^%c  |  High %d^  |  Low %d^",
           static_cast<int>(lroundf(tempC(wx.feelsC))), f ? 'F' : 'C',
           static_cast<int>(lroundf(tempC(wx.maxC))), static_cast<int>(lroundf(tempC(wx.minC))));
  drawTextDegTL(feels, 12, 118, 1, C.dim, C.bg);

  // Two cards: wind and rain.
  const int cardY = 134, cardH = 48, cardW = 148;
  const int cards[2] = {8, 164};
  for (int i = 0; i < 2; ++i) {
    tft->fillRoundRect(cards[i], cardY, cardW, cardH, 5, C.card);
    tft->drawRoundRect(cards[i], cardY, cardW, cardH, 5, C.cardLine);
  }
  textTL("WIND", cards[0] + 10, cardY + 6, 1, C.dim, C.card);
  char wind[24], dir[3];
  weather::windDirText(wx.windDirDeg, dir);
  const float wv = mph ? weather::toMph(wx.windKmh) : wx.windKmh;
  snprintf(wind, sizeof(wind), "%d %s", static_cast<int>(lroundf(wv)), mph ? "mph" : "km/h");
  drawFitTL(wind, cards[0] + 10, cardY + 17, 2, C.ink, C.card, cardW - 16);
  char wsub[32];
  snprintf(wsub, sizeof(wsub), "from %s, %d%% RH", dir, static_cast<int>(lroundf(wx.humidity)));
  drawFitTL(wsub, cards[0] + 10, cardY + 34, 1, C.dim, C.card, cardW - 16);

  textTL("RAIN", cards[1] + 10, cardY + 6, 1, C.dim, C.card);
  char rain[16];
  snprintf(rain, sizeof(rain), "%d%%", static_cast<int>(lroundf(wx.rainProb)));
  textTL(rain, cards[1] + 10, cardY + 17, 2, C.ink, C.card);
  char rsub[32];
  if (inch) snprintf(rsub, sizeof(rsub), "next 3 h, %.2f in", static_cast<double>(weather::toInches(wx.rainMm)));
  else snprintf(rsub, sizeof(rsub), "next 3 h, %.1f mm", static_cast<double>(wx.rainMm));
  drawFitTL(rsub, cards[1] + 10, cardY + 34, 1, C.dim, C.card, cardW - 16);

  // Next three hours.
  for (uint8_t i = 0; i < wx.hours && i < weather::kMaxHours; ++i) {
    const int x = 8 + i * 105;
    const int y = 188;
    tft->fillRoundRect(x, y, 94, 30, 5, C.card);
    tft->drawRoundRect(x, y, 94, 30, 5, C.cardLine);
    char t[8];
    snprintf(t, sizeof(t), "%02u:00", static_cast<unsigned>(wx.hour[i]));
    textTL(t, x + 8, y + 4, 1, C.dim, C.card);
    drawWeatherGlyph(x + 30, y + 19, 16, weather::iconFor(wx.hourCode[i], wx.hourIsDay[i]));
    char ht[12];
    snprintf(ht, sizeof(ht), "%d^", static_cast<int>(lroundf(tempC(wx.hourTempC[i]))));
    drawTextDegTL(ht, x + 52, y + 7, 2, C.ink, C.card);
  }

  char sunline[48];
  snprintf(sunline, sizeof(sunline), "Sunrise %02u:%02u  |  Sunset %02u:%02u", static_cast<unsigned>(wx.sunriseH),
           static_cast<unsigned>(wx.sunriseM), static_cast<unsigned>(wx.sunsetH), static_cast<unsigned>(wx.sunsetM));
  textTC(sunline, W / 2, 221, 1, C.dim, C.bg);
}

void drawPhotoPlaceholder(const radar::Aircraft& a, const char* note) {
  (void)a;
  const Palette& C = palette();
  tft->fillRect(PHOTO_X, PHOTO_Y, PHOTO_W, PHOTO_H, C.panel);
  drawSilhouette(PHOTO_X + PHOTO_W / 2, PHOTO_Y + (PHOTO_H - 17) / 2, C.silhouette);
  if (note) {
    const int y0 = PHOTO_Y + PHOTO_H - 17;
    tft->fillRect(PHOTO_X, y0, PHOTO_W, 17, C.strip);
    textTC(note, PHOTO_X + PHOTO_W / 2, y0 + 4, 1, C.dim, C.strip);
  }
  drawPhotoFrame();
}

void drawPhotoCredit(const char* photographer) {
  const Palette& C = palette();
  const int y0 = PHOTO_Y + PHOTO_H - 17;
  tft->fillRect(PHOTO_X, y0, PHOTO_W, 17, C.strip);
  char line1[48];
  snprintf(line1, sizeof(line1), "(c) %s", (photographer && *photographer) ? photographer : "unknown");
  drawFitTL(line1, PHOTO_X + 3, y0 + 1, 1, C.ink, C.strip, PHOTO_W - 6);
  textTL("airport-data.com", PHOTO_X + 3, y0 + 9, 1, C.dim, C.strip);
}

bool drawPhoto(const std::vector<uint8_t>& jpg, const char* photographer) {
  const Palette& C = palette();
  if (jpg.empty() || !tft) return false;

  uint16_t iw = 0, ih = 0;
  TJpgDec.setSwapBytes(false);
  TJpgDec.setJpgScale(1);
  if (TJpgDec.getJpgSize(&iw, &ih, jpg.data(), static_cast<uint32_t>(jpg.size())) != JDR_OK || iw == 0 || ih == 0) {
    return false;
  }

  // Keep the photo above the 17 px credit strip. Thumbnails vary in size (airport-data
  // returns about 150x100), so centre them in the free area and fall back to half-scale for
  // anything too big.
  const int areaW = PHOTO_W;
  const int areaH = PHOTO_H - 17;
  uint16_t dw = iw, dh = ih;
  if (iw > areaW || ih > areaH) {
    TJpgDec.setJpgScale(2);
    dw = static_cast<uint16_t>((iw + 1) / 2);
    dh = static_cast<uint16_t>((ih + 1) / 2);
  }

  tft->fillRect(PHOTO_X, PHOTO_Y, PHOTO_W, PHOTO_H, C.panel);
  const int px = PHOTO_X + (areaW - static_cast<int>(dw)) / 2;
  const int py = PHOTO_Y + (areaH - static_cast<int>(dh)) / 2;
  g_clipX = PHOTO_X;
  g_clipY = PHOTO_Y;
  g_clipW = PHOTO_W;
  g_clipH = PHOTO_H;

  TJpgDec.setCallback(jpegBlock);
  tft->setSwapBytes(true);  // JPEG blocks are big-endian RGB565
  const JRESULT res = TJpgDec.drawJpg(px, py, jpg.data(), static_cast<uint32_t>(jpg.size()));
  tft->setSwapBytes(false);
  drawPhotoFrame();
  if (res != JDR_OK) return false;

  drawPhotoCredit(photographer);
  return true;
}

bool radarTagAt(int x, int y, char hexOut[8]) {
  for (const TagHit& t : g_tagHits) {
    if (x >= t.x0 && x <= t.x1 && y >= t.y0 && y <= t.y1) {
      std::strncpy(hexOut, t.hex, 7);
      hexOut[7] = 0;
      return true;
    }
  }
  return false;
}

}  // namespace ui
