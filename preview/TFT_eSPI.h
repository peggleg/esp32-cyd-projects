// Desktop stand-in for the parts of TFT_eSPI that ui.cpp uses. Rasterises into a
// 320x240 RGB565 framebuffer with the real Font16 advance-width table so layout
// and text fitting match the firmware closely enough to review screenshots.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#define PROGMEM
#include "font5x7.h"

#define TFT_WHITE 0xFFFF
#define TFT_BLACK 0x0000
#define TFT_RED 0xF800
#define TFT_GREEN 0x07E0

enum {
  TL_DATUM = 0, TC_DATUM = 1, TR_DATUM = 2, ML_DATUM = 3, MC_DATUM = 4,
  MR_DATUM = 5, BL_DATUM = 6, BC_DATUM = 7, BR_DATUM = 8
};

class TFT_eSPI {
 public:
  static constexpr int W = 320;
  static constexpr int H = 240;

  uint16_t fb[H][W];
  uint8_t textfont = 1;
  uint8_t textdatum = TL_DATUM;
  uint16_t fg = TFT_WHITE;
  uint16_t bg = TFT_BLACK;
  bool transparent = true;
  bool swapBytes = false;

  TFT_eSPI() { fillScreen(TFT_BLACK); }

  // --- attributes used by ui.cpp ---
  void setTextSize(uint8_t) {}
  void setTextFont(uint8_t f) { textfont = f; }
  void setTextDatum(uint8_t d) { textdatum = d; }
  void setTextColor(uint16_t f, uint16_t b) { fg = f; bg = b; transparent = false; }
  void setTextColor(uint16_t f) { fg = f; bg = f; transparent = true; }
  void setSwapBytes(bool s) { swapBytes = s; }

  static int width2(char ch) {
    static const unsigned char wt[96] = {
        6, 3, 4, 9, 8, 9, 9, 3, 7, 7, 8, 6, 3, 6, 5, 7,
        8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 3, 3, 6, 6, 6, 8,
        9, 8, 8, 8, 8, 8, 8, 8, 8, 4, 8, 8, 7, 10, 8, 8,
        8, 8, 8, 8, 8, 8, 8, 10, 8, 8, 8, 4, 7, 4, 7, 9,
        5, 7, 7, 7, 7, 7, 6, 7, 7, 4, 5, 6, 4, 8, 7, 8,
        7, 8, 6, 6, 5, 7, 8, 8, 6, 7, 7, 5, 3, 5, 8, 6};
    unsigned char c = static_cast<unsigned char>(ch);
    if (c < 32 || c > 127) c = '?';
    return wt[c - 32];
  }

  // Approximate advances: font 4 uses the real 26 px font's proportions (digit ~14 px),
  // font 6 matches Font64rle (digit 27 px, '-' 15 px).
  static int widthFor(uint8_t font, char ch) {
    if (font == 4) return (width2(ch) * 7 + 2) / 4;
    if (font == 6) {
      if (ch >= '0' && ch <= '9') return 27;
      if (ch == '-') return 15;
      return 12;
    }
    if (font == 3) return (width2(ch) * 9 + 2) / 4;
    if (font == 2) return width2(ch);
    return 6;
  }

  int textWidth(const char* s) const {
    int w = 0;
    for (const char* p = s; p && *p; ++p) w += widthFor(textfont, *p);
    return w;
  }

  int textWidth(const char* s, uint8_t font) const {
    int w = 0;
    for (const char* p = s; p && *p; ++p) w += widthFor(font, *p);
    return w;
  }

  void drawString(const char* s, int x, int y) {
    const uint8_t f = textfont;
    const int w = textWidth(s);
    const int h = (f == 6) ? 48 : (f == 4) ? 26 : (f == 2) ? 16 : 8;
    int ox = x;
    int oy = y;
    switch (textdatum) {
      case TC_DATUM: case MC_DATUM: case BC_DATUM: ox = x - w / 2; break;
      case TR_DATUM: case MR_DATUM: case BR_DATUM: ox = x - w; break;
      default: break;
    }
    switch (textdatum) {
      case ML_DATUM: case MC_DATUM: case MR_DATUM: oy = y - h / 2; break;
      case BL_DATUM: case BC_DATUM: case BR_DATUM: oy = y - h; break;
      default: break;
    }
    for (const char* p = s; p && *p; ++p) {
      const int adv = widthFor(f, *p);
      drawGlyph(*p, ox, oy, adv);
      ox += adv;
    }
  }

  // --- primitives ---
  void fillScreen(uint16_t c) {
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) fb[y][x] = c;
  }

  void fillRect(int x, int y, int w, int h, uint16_t c) {
    for (int yy = std::max(0, y); yy < std::min(H, y + h); ++yy)
      for (int xx = std::max(0, x); xx < std::min(W, x + w); ++xx) fb[yy][xx] = c;
  }

  void drawFastHLine(int x, int y, int w, uint16_t c) { fillRect(x, y, w, 1, c); }
  void drawFastVLine(int x, int y, int h, uint16_t c) { fillRect(x, y, 1, h, c); }

  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
      drawPixel(x0, y0, c);
      if (x0 == x1 && y0 == y1) break;
      int e2 = 2 * err;
      if (e2 >= dy) { err += dy; x0 += sx; }
      if (e2 <= dx) { err += dx; y0 += sy; }
    }
  }

  void drawPixel(int x, int y, uint16_t c) {
    if (x >= 0 && x < W && y >= 0 && y < H) fb[y][x] = c;
  }

  void drawCircle(int cx, int cy, int r, uint16_t c) {
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
      drawPixel(cx + x, cy + y, c); drawPixel(cx + y, cy + x, c);
      drawPixel(cx - y, cy + x, c); drawPixel(cx - x, cy + y, c);
      drawPixel(cx - x, cy - y, c); drawPixel(cx - y, cy - x, c);
      drawPixel(cx + y, cy - x, c); drawPixel(cx + x, cy - y, c);
      ++y;
      if (err < 0) err += 2 * y + 1; else { --x; err += 2 * (y - x) + 1; }
    }
  }

  void fillCircle(int cx, int cy, int r, uint16_t c) {
    for (int dy = -r; dy <= r; ++dy)
      for (int dx = -r; dx <= r; ++dx)
        if (dx * dx + dy * dy <= r * r) drawPixel(cx + dx, cy + dy, c);
  }

  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    const int minx = std::max(0, std::min({x0, x1, x2}));
    const int maxx = std::min(W - 1, std::max({x0, x1, x2}));
    const int miny = std::max(0, std::min({y0, y1, y2}));
    const int maxy = std::min(H - 1, std::max({y0, y1, y2}));
    const long area = long(x1 - x0) * (y2 - y0) - long(x2 - x0) * (y1 - y0);
    if (area == 0) return;
    for (int y = miny; y <= maxy; ++y) {
      for (int x = minx; x <= maxx; ++x) {
        const long w0 = long(x1 - x0) * (y - y0) - long(x - x0) * (y1 - y0);
        const long w1 = long(x2 - x1) * (y - y1) - long(x - x1) * (y2 - y1);
        const long w2 = long(x0 - x2) * (y - y2) - long(x - x2) * (y0 - y2);
        if ((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0)) drawPixel(x, y, c);
      }
    }
  }

  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
    fillRect(x + r, y, w - 2 * r, h, c);
    fillRect(x, y + r, w, h - 2 * r, c);
    fillCircle(x + r, y + r, r, c);
    fillCircle(x + w - r - 1, y + r, r, c);
    fillCircle(x + r, y + h - r - 1, r, c);
    fillCircle(x + w - r - 1, y + h - r - 1, r, c);
  }

  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) {
    drawFastHLine(x + r, y, w - 2 * r, c);
    drawFastHLine(x + r, y + h - 1, w - 2 * r, c);
    drawFastVLine(x, y + r, h - 2 * r, c);
    drawFastVLine(x + w - 1, y + r, h - 2 * r, c);
  }

  void pushImage(int x, int y, int w, int h, const uint16_t* data) {
    for (int yy = 0; yy < h; ++yy)
      for (int xx = 0; xx < w; ++xx) {
        if (x + xx >= 0 && x + xx < W && y + yy >= 0 && y + yy < H) fb[y + yy][x + xx] = data[yy * w + xx];
      }
  }

 private:
  void drawGlyph(char ch, int gx, int gy, int adv) {
    const unsigned char* g = &kFont5x7[(static_cast<unsigned char>(ch) & 0xFF) * 5];
    if (textfont == 4 || textfont == 6) {
      const int hgt = (textfont == 6) ? 48 : 26;
      const int yOff = (textfont == 6) ? 6 : 2;
      const int yScale = (textfont == 6) ? 5 : 3;
      if (!transparent) fillRect(gx, gy, adv, hgt, bg);
      const int gw = std::max(1, adv - 2);
      for (int px = 0; px < gw; ++px) {
        const int sx = std::min(4, px * 5 / gw);
        const unsigned char colByte = g[sx];
        for (int row = 0; row < 7; ++row) {
          if (colByte & (1 << row)) fillRect(gx + 1 + px, gy + yOff + row * yScale, 1, yScale, fg);
        }
      }
      return;
    }
    if (!transparent) fillRect(gx, gy, adv, (textfont == 2) ? 16 : 8, bg);
    if (textfont == 2) {
      const int gw = std::max(1, std::min(adv - 1, 5));
      for (int px = 0; px < gw; ++px) {
        const int sx = std::min(4, px * 5 / gw);
        const unsigned char colByte = g[sx];
        for (int row = 0; row < 7; ++row) {
          if (colByte & (1 << row)) fillRect(gx + px, gy + 1 + row * 2, 1, 2, fg);
        }
      }
    } else {
      for (int px = 0; px < 5; ++px) {
        const unsigned char colByte = g[px];
        for (int row = 0; row < 7; ++row) {
          if (colByte & (1 << row)) drawPixel(gx + px, gy + row, fg);
        }
      }
    }
  }
};
