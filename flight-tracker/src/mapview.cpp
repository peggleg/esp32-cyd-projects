#include "mapview.h"

#include <Arduino.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "map.h"
#include "roadcodec.h"
#include "theme.h"

namespace mapview {
namespace {

constexpr int kScreenW = 320;
constexpr int kLabelTop = 24;     // below the radar top bar
constexpr int kLabelBottom = 200; // above the altitude legend / bottom bar
constexpr int kMaxTownLabels = 9;
constexpr int kMaxAirportLabels = 8;
constexpr float kQ = 0.0001f;

// Sections in the blob, see tools/mapgen/build_map_data.py
enum Section { kCoast = 0, kBorder = 1, kRiver = 2, kLake = 3, kRoad = 4, kPlace = 5, kAirport = 6, kRunway = 7 };

struct Reader {
  const uint8_t* p;
  int16_t i16() {
    const int16_t v = static_cast<int16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8));
    p += 2;
    return v;
  }
  int32_t i32() {
    const uint32_t v = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    p += 4;
    return static_cast<int32_t>(v);
  }
  uint16_t u16() {
    const uint16_t v = static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
    p += 2;
    return v;
  }
  uint32_t u32() {
    const uint32_t v = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    p += 4;
    return v;
  }
  uint8_t u8() { return *p++; }
  uint32_t varint() {
    uint32_t v = 0;
    int s = 0;
    for (;;) {
      const uint8_t b = *p++;
      v |= static_cast<uint32_t>(b & 0x7F) << s;
      if (!(b & 0x80)) return v;
      s += 7;
    }
  }
  void skipVarint() {
    while (*p & 0x80) p++;
    p++;
  }
};

int32_t unzigzag(uint32_t u) { return static_cast<int32_t>((u >> 1) ^ -(u & 1)); }

uint32_t readU32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool overlaps(const Box& a, const Box& b) {
  return a.x0 <= b.x1 && b.x0 <= a.x1 && a.y0 <= b.y1 && b.y0 <= a.y1;
}

// Clips a segment (relative to the scope centre) to the circle of radius r.
bool clipCircle(float x0, float y0, float x1, float y1, float r, int& ox0, int& oy0, int& ox1, int& oy1) {
  const float dx = x1 - x0, dy = y1 - y0;
  const float a = dx * dx + dy * dy;
  if (a < 1e-6f) return false;
  const float b = 2.0f * (x0 * dx + y0 * dy);
  const float c = x0 * x0 + y0 * y0 - r * r;
  const float disc = b * b - 4.0f * a * c;
  if (disc < 0.0f) return false;
  const float sq = sqrtf(disc);
  float t0 = (-b - sq) / (2.0f * a);
  float t1 = (-b + sq) / (2.0f * a);
  if (t1 < 0.0f || t0 > 1.0f) return false;
  if (t0 < 0.0f) t0 = 0.0f;
  if (t1 > 1.0f) t1 = 1.0f;
  ox0 = lroundf(x0 + dx * t0);
  oy0 = lroundf(y0 + dy * t0);
  ox1 = lroundf(x0 + dx * t1);
  oy1 = lroundf(y0 + dy * t1);
  return true;
}

// Projects a lat/lon to pixel offsets relative to the scope centre.
struct Projector {
  float lat0, lon0, rangeKm, kx, ky;
  int radius;
  void toPx(float lat, float lon, float& x, float& y) const {
    x = (lon - lon0) * kx / rangeKm * radius;
    y = -(lat - lat0) * ky / rangeKm * radius;
  }
};

void drawPolySection(TFT_eSPI& tft, const uint8_t* blob, int section, const Projector& pr, int cx, int cy,
                     float latMargin, float lonMargin, uint16_t color, uint16_t colorAlt) {
  const uint32_t count = readU32(blob + 8 + 8 * section);
  const uint32_t offset = readU32(blob + 12 + 8 * section);
  Reader r{blob + offset};
  const float latMin = pr.lat0 - latMargin, latMax = pr.lat0 + latMargin;
  const float lonMin = pr.lon0 - lonMargin, lonMax = pr.lon0 + lonMargin;

  for (uint32_t idx = 0; idx < count; ++idx) {
    const int16_t mnLa = r.i16(), mnLo = r.i16(), mxLa = r.i16(), mxLo = r.i16();
    const uint8_t cls = r.u8();
    if (static_cast<float>(mxLa) < latMin * 100.0f || static_cast<float>(mnLa) > latMax * 100.0f ||
        static_cast<float>(mxLo) < lonMin * 100.0f || static_cast<float>(mnLo) > lonMax * 100.0f) {
      r.skipVarint();
      const uint32_t blen = r.varint();
      r.p += blen;
      continue;
    }
    const uint32_t n = r.varint();
    const uint32_t blen = r.varint();
    const uint8_t* end = r.p + blen;
    if (n >= 2) {
      float lat = static_cast<float>(unzigzag(r.varint())) * kQ;
      float lon = static_cast<float>(unzigzag(r.varint())) * kQ;
      float px, py;
      pr.toPx(lat, lon, px, py);
      const uint16_t col = (colorAlt && cls == 1) ? colorAlt : color;
      for (uint32_t i = 1; i < n; ++i) {
        lat += static_cast<float>(unzigzag(r.varint())) * kQ;
        lon += static_cast<float>(unzigzag(r.varint())) * kQ;
        float qx, qy;
        pr.toPx(lat, lon, qx, qy);
        int ax, ay, bx, by;
        if (clipCircle(px, py, qx, qy, static_cast<float>(pr.radius) - 1.0f, ax, ay, bx, by)) {
          tft.drawLine(cx + ax, cy + ay, cx + bx, cy + by, col);
        }
        px = qx;
        py = qy;
      }
    }
    r.p = end;
  }
}

// Tries to place an 8 px-high label around (px, py) without hitting an already used box.
bool placeLabel(TFT_eSPI& tft, const char* text, int px, int py, std::vector<Box>& reserved, int& outX, int& outY) {
  const int w = tft.textWidth(text, 1);
  const int h = 8;
  const int candX[4] = {px + 4, px - 4 - w, px - w / 2, px - w / 2};
  const int candY[4] = {py - 4, py - 4, py + 4, py - 4 - h - 1};
  for (int i = 0; i < 4; ++i) {
    const int x = candX[i], y = candY[i];
    if (x < 2 || x + w > kScreenW - 2 || y < kLabelTop || y + h > kLabelBottom) continue;
    const Box b{static_cast<int16_t>(x - 1), static_cast<int16_t>(y - 1), static_cast<int16_t>(x + w),
                static_cast<int16_t>(y + h)};
    bool clash = false;
    for (const Box& t : reserved) {
      if (overlaps(b, t)) {
        clash = true;
        break;
      }
    }
    if (clash) continue;
    reserved.push_back(b);
    outX = x;
    outY = y;
    return true;
  }
  return false;
}

// Downloaded road cache blob (CYDR): chunks of way records, culled by chunk bbox.
void drawRuntimeRoads(TFT_eSPI& tft, const uint8_t* blob, size_t size, float homeLat, float homeLon, float rangeKm,
                      int cx, int cy, int radius) {
  roads::Header h;
  if (!blob || !roads::decodeHeader(blob, size, h)) return;
  Projector pr;
  pr.lat0 = homeLat;
  pr.lon0 = homeLon;
  pr.rangeKm = rangeKm;
  pr.kx = 111.320f * cosf(homeLat * 0.0174532925f);
  pr.ky = 110.574f;
  pr.radius = radius;
  const float latMargin = rangeKm / pr.ky * 1.02f + 0.01f;
  const float lonMargin = rangeKm / pr.kx * 1.02f + 0.01f;
  const int minLa = static_cast<int>(floorf((homeLat - latMargin) * roads::kBboxQ)) - 1;
  const int maxLa = static_cast<int>(ceilf((homeLat + latMargin) * roads::kBboxQ)) + 1;
  const int minLo = static_cast<int>(floorf((homeLon - lonMargin) * roads::kBboxQ)) - 1;
  const int maxLo = static_cast<int>(ceilf((homeLon + lonMargin) * roads::kBboxQ)) + 1;

  const uint8_t* chunkTable = blob + 48;
  for (uint32_t ci = 0; ci < h.chunkCount; ++ci) {
    const roads::ChunkEntry c = roads::decodeChunk(chunkTable + ci * 16);
    if (c.maxLat100 < minLa || c.minLat100 > maxLa || c.maxLon100 < minLo || c.minLon100 > maxLo) continue;
    if (c.offset < h.dataOffset || static_cast<uint64_t>(c.offset) + c.byteLen > h.totalBytes) continue;
    const uint8_t* p = blob + c.offset;
    const uint8_t* const end = p + c.byteLen;
    while (p < end) {
      const uint8_t cls = *p++;
      if (p >= end) break;
      const uint32_t n = roads::getVarint(p);
      if (n < 2 || p >= end) break;
      int32_t qLat = roads::getVarintZz(p);
      int32_t qLon = roads::getVarintZz(p);
      float px = 0.0f, py = 0.0f;
      pr.toPx(static_cast<float>(qLat) / roads::kCoordQ, static_cast<float>(qLon) / roads::kCoordQ, px, py);
      const uint16_t col = cls == 0 ? palette().roadTrunk : palette().roadPrimary;
      for (uint32_t i = 1; i < n; ++i) {
        if (p >= end) break;
        qLat += roads::getVarintZz(p);
        qLon += roads::getVarintZz(p);
        float qx = 0.0f, qy = 0.0f;
        pr.toPx(static_cast<float>(qLat) / roads::kCoordQ, static_cast<float>(qLon) / roads::kCoordQ, qx, qy);
        int ax, ay, bx, by;
        if (clipCircle(px, py, qx, qy, static_cast<float>(radius) - 1.0f, ax, ay, bx, by)) {
          tft.drawLine(cx + ax, cy + ay, cx + bx, cy + by, col);
        }
        px = qx;
        py = qy;
      }
    }
  }
}

}  // namespace

void drawRadarMap(TFT_eSPI& tft, float homeLat, float homeLon, float rangeKm, int cx, int cy, int radius,
                  std::vector<Box>& reserved, const uint8_t* runtimeRoads, size_t runtimeRoadsSize) {
  const uint8_t* blob = mapBlobData();
  const size_t size = mapBlobSize();
  if (!blob || size < 72 || memcmp(blob, "CYDM", 4) != 0) return;

  Projector pr;
  pr.lat0 = homeLat;
  pr.lon0 = homeLon;
  pr.rangeKm = rangeKm;
  pr.kx = 111.320f * cosf(homeLat * 0.0174532925f);
  pr.ky = 110.574f;
  pr.radius = radius;
  const float latMargin = rangeKm / pr.ky * 1.02f + 0.01f;
  const float lonMargin = rangeKm / pr.kx * 1.02f + 0.01f;

  // --- water, land outlines, roads -------------------------------------------------------
  drawPolySection(tft, blob, kLake, pr, cx, cy, latMargin, lonMargin, palette().mapWater, 0);
  drawPolySection(tft, blob, kRiver, pr, cx, cy, latMargin, lonMargin, palette().mapWater, 0);
  drawPolySection(tft, blob, kCoast, pr, cx, cy, latMargin, lonMargin, palette().mapCoast, 0);
  drawPolySection(tft, blob, kBorder, pr, cx, cy, latMargin, lonMargin, palette().mapBorder, 0);
  if (runtimeRoads) {
    drawRuntimeRoads(tft, runtimeRoads, runtimeRoadsSize, homeLat, homeLon, rangeKm, cx, cy, radius);
  } else {
    drawPolySection(tft, blob, kRoad, pr, cx, cy, latMargin, lonMargin, palette().roadTrunk, palette().roadPrimary);
  }

  // --- runways ---------------------------------------------------------------------------
  {
    const uint32_t count = readU32(blob + 8 + 8 * kRunway);
    const uint32_t offset = readU32(blob + 12 + 8 * kRunway);
    Reader r{blob + offset};
    for (uint32_t k = 0; k < count; ++k) {
      const float la1 = static_cast<float>(r.i32()) * kQ;
      const float lo1 = static_cast<float>(r.i32()) * kQ;
      const float la2 = static_cast<float>(r.i32()) * kQ;
      const float lo2 = static_cast<float>(r.i32()) * kQ;
      if (fabsf(la1 - pr.lat0) > latMargin || fabsf(lo1 - pr.lon0) > lonMargin) continue;
      float x1, y1, x2, y2;
      pr.toPx(la1, lo1, x1, y1);
      pr.toPx(la2, lo2, x2, y2);
      int ax, ay, bx, by;
      if (clipCircle(x1, y1, x2, y2, static_cast<float>(radius) - 1.0f, ax, ay, bx, by)) {
        tft.drawLine(cx + ax, cy + ay, cx + bx, cy + by, palette().runway);
      }
    }
  }

  tft.setTextFont(1);
  tft.setTextSize(1);
  tft.setTextDatum(TL_DATUM);

  // --- airports: marker for all in range, labels by importance -----------------------------
  struct Ap {
    uint8_t kind;
    float distKm;
    int px, py;
    char code[5];
  };
  std::vector<Ap> airports;
  {
    const uint32_t count = readU32(blob + 8 + 8 * kAirport);
    const uint32_t offset = readU32(blob + 12 + 8 * kAirport);
    for (uint32_t k = 0; k < count; ++k) {
      Reader r{blob + offset + k * 13};
      const float lat = static_cast<float>(r.i32()) * kQ;
      const float lon = static_cast<float>(r.i32()) * kQ;
      const char* codeP = reinterpret_cast<const char*>(r.p);
      r.p += 4;
      const uint8_t kind = r.u8();
      const float dlat = lat - pr.lat0, dlon = lon - pr.lon0;
      if (fabsf(dlat) > latMargin || fabsf(dlon) > lonMargin) continue;
      const float dx = dlon * pr.kx, dy = dlat * pr.ky;
      const float d2 = dx * dx + dy * dy;
      if (d2 > rangeKm * rangeKm) continue;
      Ap a;
      a.kind = kind;
      a.distKm = sqrtf(d2);
      a.px = cx + static_cast<int>(lroundf(dx / rangeKm * radius));
      a.py = cy - static_cast<int>(lroundf(dy / rangeKm * radius));
      memcpy(a.code, codeP, 4);
      a.code[4] = 0;
      for (char* p = a.code; *p; ++p) {
        if (*p == ' ') {
          *p = 0;
          break;
        }
      }
      if (a.code[0]) airports.push_back(a);
      tft.drawCircle(a.px, a.py, 2, palette().apIcon);
    }
  }
  std::sort(airports.begin(), airports.end(), [](const Ap& a, const Ap& b) {
    if (a.kind != b.kind) return a.kind < b.kind;
    return a.distKm < b.distKm;
  });
  int apLabels = 0;
  for (const Ap& a : airports) {
    if (apLabels >= kMaxAirportLabels) break;
    int lx, ly;
    if (!placeLabel(tft, a.code, a.px, a.py, reserved, lx, ly)) continue;
    tft.setTextColor(a.kind <= 1 ? palette().apLabel : palette().townLabel, palette().bg);
    tft.drawString(a.code, lx, ly);
    apLabels++;
  }

  // --- towns / cities: dots for all in range, labels by population (home town first) ------
  struct Town {
    uint16_t popK;
    float distKm;
    int px, py;
    const char* name;
  };
  std::vector<Town> towns;
  {
    const uint32_t count = readU32(blob + 8 + 8 * kPlace);
    const uint32_t offset = readU32(blob + 12 + 8 * kPlace);
    const uint8_t* namesBase = blob + offset + count * 16;
    for (uint32_t k = 0; k < count; ++k) {
      Reader r{blob + offset + k * 16};
      const float lat = static_cast<float>(r.i32()) * kQ;
      const float lon = static_cast<float>(r.i32()) * kQ;
      const uint32_t nameOff = r.u32();
      const uint16_t popK = r.u16();
      const float dlat = lat - pr.lat0, dlon = lon - pr.lon0;
      if (fabsf(dlat) > latMargin || fabsf(dlon) > lonMargin) continue;
      const float dx = dlon * pr.kx, dy = dlat * pr.ky;
      const float d2 = dx * dx + dy * dy;
      if (d2 > rangeKm * rangeKm) continue;
      Town t;
      t.popK = popK;
      t.distKm = sqrtf(d2);
      t.px = cx + static_cast<int>(lroundf(dx / rangeKm * radius));
      t.py = cy - static_cast<int>(lroundf(dy / rangeKm * radius));
      t.name = reinterpret_cast<const char*>(namesBase + nameOff);
      towns.push_back(t);
      tft.fillRect(t.px - 1, t.py - 1, 2, 2, palette().townDot);
    }
  }
  // The town closest to home (within 25 km) gets first claim on a label; the rest by size.
  if (!towns.empty()) {
    size_t nearest = 0;
    for (size_t i = 1; i < towns.size(); ++i) {
      if (towns[i].distKm < towns[nearest].distKm) nearest = i;
    }
    if (towns[nearest].distKm <= 25.0f && nearest != 0) std::swap(towns[0], towns[nearest]);
  }
  if (towns.size() > 1) {
    std::sort(towns.begin() + 1, towns.end(), [](const Town& a, const Town& b) { return a.popK > b.popK; });
  }
  int townLabels = 0;
  for (const Town& t : towns) {
    if (townLabels >= kMaxTownLabels) break;
    int lx, ly;
    if (!placeLabel(tft, t.name, t.px, t.py, reserved, lx, ly)) continue;
    tft.setTextColor(palette().townLabel, palette().bg);
    tft.drawString(t.name, lx, ly);
    townLabels++;
  }
}

}  // namespace mapview
