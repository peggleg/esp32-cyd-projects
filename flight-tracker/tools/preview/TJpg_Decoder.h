// Desktop stand-in for TJpg_Decoder: decodes real JPEG bytes with stb_image and
// feeds 8x8 blocks through the same callback contract ui.cpp uses.
#pragma once

#include <cstdint>
#include <cstring>

#include "stb_image.h"

typedef bool (*SketchCallback)(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* data);

enum JRESULT { JDR_OK = 0, JDR_INP = 1, JDR_FAIL = 2 };

class TJpg_Decoder {
 public:
  void setJpgScale(uint8_t s) { scale_ = (s == 0) ? 1 : (1 << (s - 1)); }
  void setSwapBytes(bool) {}
  void setCallback(SketchCallback cb) { cb_ = cb; }

  JRESULT getJpgSize(uint16_t* w, uint16_t* h, const uint8_t* data, uint32_t size) {
    int iw = 0, ih = 0, comp = 0;
    if (!stbi_info_from_memory(data, static_cast<int>(size), &iw, &ih, &comp)) return JDR_FAIL;
    *w = static_cast<uint16_t>(iw);
    *h = static_cast<uint16_t>(ih);
    return JDR_OK;
  }

  JRESULT drawJpg(int32_t x, int32_t y, const uint8_t* data, uint32_t size) {
    int iw = 0, ih = 0, comp = 0;
    uint8_t* rgb = stbi_load_from_memory(data, static_cast<int>(size), &iw, &ih, &comp, 3);
    if (!rgb) return JDR_FAIL;
    const int dw = std::max(1, iw / scale_);
    const int dh = std::max(1, ih / scale_);

    uint16_t block[8][8];
    for (int by = 0; by < dh; by += 8) {
      for (int bx = 0; bx < dw; bx += 8) {
        const int bw = std::min(8, dw - bx);
        const int bh = std::min(8, dh - by);
        for (int yy = 0; yy < bh; ++yy) {
          for (int xx = 0; xx < bw; ++xx) {
            const int sx = (bx + xx) * scale_;
            const int sy = (by + yy) * scale_;
            const uint8_t* p = rgb + (std::min(sy, ih - 1) * iw + std::min(sx, iw - 1)) * 3;
            const uint16_t r = (p[0] & 0xF8) << 8;
            const uint16_t g = (p[1] & 0xFC) << 3;
            const uint16_t b = p[2] >> 3;
            block[yy][xx] = static_cast<uint16_t>(r | g | b);
          }
        }
        if (cb_) cb_(static_cast<int16_t>(x + bx), static_cast<int16_t>(y + by),
                     static_cast<uint16_t>(bw), static_cast<uint16_t>(bh), &block[0][0]);
      }
    }
    stbi_image_free(rgb);
    return JDR_OK;
  }

 private:
  int scale_ = 1;
  SketchCallback cb_ = nullptr;
};

static TJpg_Decoder TJpgDec;
