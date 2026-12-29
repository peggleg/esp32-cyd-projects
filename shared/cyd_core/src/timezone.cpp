#include "timezone.h"

#include <cmath>
#include <cstring>

namespace {

uint16_t rd16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int16_t rds16(const uint8_t* p) { return static_cast<int16_t>(rd16(p)); }

struct Reader {
  const uint8_t* p;

  uint32_t varint() {
    uint32_t v = 0;
    int shift = 0;
    for (;;) {
      const uint8_t c = *p++;
      v |= static_cast<uint32_t>(c & 0x7F) << shift;
      if (!(c & 0x80)) return v;
      shift += 7;
    }
  }

  int32_t svarint() {
    const uint32_t u = varint();
    return static_cast<int32_t>((u >> 1) ^ -(u & 1));
  }
};

// Even-odd ray casting in 0.001 degree integer space; the ring's closing edge is implicit.
bool ringContains(const uint8_t* payload, uint32_t n, int qla, int qlo) {
  Reader r{payload};
  const int fy = r.svarint();
  const int fx = r.svarint();
  int py = fy;
  int px = fx;
  bool inside = false;
  for (uint32_t i = 1; i < n; ++i) {
    const int y1 = py + r.svarint();
    const int x1 = px + r.svarint();
    if ((py > qla) != (y1 > qla)) {
      const float xint = static_cast<float>(px) + static_cast<float>(qla - py) * static_cast<float>(x1 - px) /
                                                  static_cast<float>(y1 - py);
      if (xint > static_cast<float>(qlo)) inside = !inside;
    }
    py = y1;
    px = x1;
  }
  if ((py > qla) != (fy > qla)) {
    const float xint = static_cast<float>(px) + static_cast<float>(qla - py) * static_cast<float>(fx - px) /
                                                static_cast<float>(fy - py);
    if (xint > static_cast<float>(qlo)) inside = !inside;
  }
  return inside;
}

}  // namespace

TimezoneHit tz::lookup(float lat, float lon) {
  const uint8_t* blob = tzBlobData();
  const size_t size = tzBlobSize();
  if (!blob || size < 32 || std::memcmp(blob, "CYDT", 4) != 0) return {nullptr, nullptr};
  const uint16_t version = rd16(blob + 4);
  const uint16_t zones = rd16(blob + 6);
  const uint32_t zoneTableOff = rd32(blob + 8);
  const uint32_t totalSize = rd32(blob + 20);
  if (version != 1 || totalSize != size || zoneTableOff + zones * 24u > size) return {nullptr, nullptr};

  const int la100 = static_cast<int>(lroundf(lat * 100.0f));
  const int lo100 = static_cast<int>(lroundf(lon * 100.0f));
  const int qla = static_cast<int>(lroundf(lat * 1000.0f));
  const int qlo = static_cast<int>(lroundf(lon * 1000.0f));

  for (uint16_t zi = 0; zi < zones; ++zi) {
    const uint8_t* e = blob + zoneTableOff + zi * 24u;
    if (la100 < rds16(e) || la100 > rds16(e + 4) || lo100 < rds16(e + 2) || lo100 > rds16(e + 6)) continue;
    const uint32_t ringsOff = rd32(e + 8);
    const uint32_t nameOff = rd32(e + 12);
    const uint32_t posixOff = rd32(e + 16);
    const uint16_t ringCount = rd16(e + 20);
    if (ringsOff >= size || nameOff >= size || posixOff >= size) continue;

    const uint8_t* p = blob + ringsOff;
    bool inside = false;
    for (uint16_t ri = 0; ri < ringCount; ++ri) {
      const uint8_t* ring = p;
      if (la100 >= rds16(ring) && la100 <= rds16(ring + 4) && lo100 >= rds16(ring + 2) &&
          lo100 <= rds16(ring + 6)) {
        Reader h{ring + 8};
        const uint32_t n = h.varint();
        const uint32_t payloadLen = h.varint();
        if (n >= 3 && ringContains(h.p, n, qla, qlo)) inside = !inside;
        p = h.p + payloadLen;
      } else {
        Reader h{ring + 8};
        h.varint();
        const uint32_t payloadLen = h.varint();
        p = h.p + payloadLen;
      }
    }
    if (inside) return {reinterpret_cast<const char*>(blob + nameOff),
                        reinterpret_cast<const char*>(blob + posixOff)};
  }
  return {nullptr, nullptr};
}
