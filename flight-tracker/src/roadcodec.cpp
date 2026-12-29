#include "roadcodec.h"

#include <cmath>
#include <cstring>

namespace roads {

namespace {

void markRange(const GeoPoint* pts, int a, int b, float kx, float ky, float tol2, uint8_t* keep, int depth) {
  if (b <= a + 1 || depth > 32) return;
  const float ax = pts[a].lon * kx, ay = pts[a].lat * ky;
  const float dx = pts[b].lon * kx - ax, dy = pts[b].lat * ky - ay;
  const float den = dx * dx + dy * dy;
  float best = -1.0f;
  int idx = -1;
  for (int i = a + 1; i < b; ++i) {
    const float ex = pts[i].lon * kx - ax, ey = pts[i].lat * ky - ay;
    float t = den > 0.0f ? (ex * dx + ey * dy) / den : 0.0f;
    if (t < 0.0f) t = 0.0f;
    else if (t > 1.0f) t = 1.0f;
    const float ddx = ex - t * dx, ddy = ey - t * dy;
    const float d2 = ddx * ddx + ddy * ddy;
    if (d2 > best) {
      best = d2;
      idx = i;
    }
  }
  if (best > tol2 && idx > a && idx < b) {
    keep[idx] = 1;
    markRange(pts, a, idx, kx, ky, tol2, keep, depth + 1);
    markRange(pts, idx, b, kx, ky, tol2, keep, depth + 1);
  }
}

// Marks the points to keep (first and last always kept). Returns the kept count.
size_t markPath(const GeoPoint* pts, size_t n, float tolKm, uint8_t* keep) {
  if (n == 0) return 0;
  std::memset(keep, 0, n);
  keep[0] = 1;
  keep[n - 1] = 1;
  if (n > 2 && tolKm > 0.0f) {
    float latSum = 0.0f;
    for (size_t i = 0; i < n; ++i) latSum += pts[i].lat;
    const float lat0 = latSum / static_cast<float>(n);
    const float kx = 111.32f * cosf(lat0 * 0.0174532925f);
    const float ky = 110.574f;
    markRange(pts, 0, static_cast<int>(n) - 1, kx, ky, tolKm * tolKm, keep, 0);
  }
  size_t kept = 0;
  for (size_t i = 0; i < n; ++i) kept += keep[i];
  return kept;
}

void put16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>(v >> 8);
}

void put32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

uint16_t get16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8)); }

uint32_t get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int16_t clamp16(long v) {
  if (v < -32767) return -32767;
  if (v > 32767) return 32767;
  return static_cast<int16_t>(v);
}

}  // namespace

size_t simplifyPath(const GeoPoint* in, size_t n, float tolKm, GeoPoint* out, size_t outCap) {
  if (n == 0) return 0;
  if (n > kMaxWayPoints) return 0;
  uint8_t keep[kMaxWayPoints];
  markPath(in, n, tolKm, keep);
  size_t m = 0;
  for (size_t i = 0; i < n; ++i) {
    if (!keep[i]) continue;
    if (m >= outCap) return 0;
    out[m++] = in[i];
  }
  return m;
}

size_t encodeWay(uint8_t cls, const GeoPoint* pts, size_t n, uint8_t* out, size_t outCap) {
  if (n < 2 || outCap < 3) return 0;
  // First pass: count distinct quantized points (consecutive duplicates dropped).
  size_t count = 0;
  int32_t prevLat = 0, prevLon = 0;
  for (size_t i = 0; i < n; ++i) {
    const int32_t qLat = static_cast<int32_t>(lroundf(pts[i].lat * kCoordQ));
    const int32_t qLon = static_cast<int32_t>(lroundf(pts[i].lon * kCoordQ));
    if (count > 0 && qLat == prevLat && qLon == prevLon) continue;
    prevLat = qLat;
    prevLon = qLon;
    ++count;
  }
  if (count < 2) return 0;

  uint8_t* p = out;
  uint8_t* const end = out + outCap;
  *p++ = cls;
  putVarint(p, static_cast<uint32_t>(count));
  count = 0;
  for (size_t i = 0; i < n; ++i) {
    const int32_t qLat = static_cast<int32_t>(lroundf(pts[i].lat * kCoordQ));
    const int32_t qLon = static_cast<int32_t>(lroundf(pts[i].lon * kCoordQ));
    if (count > 0 && qLat == prevLat && qLon == prevLon) continue;
    // Worst case 5 bytes per varint; bail before writing when it cannot fit.
    const size_t need = count == 0 ? 12 : 10;
    if (static_cast<size_t>(end - p) < need) return 0;
    if (count == 0) {
      putVarintZz(p, qLat);
      putVarintZz(p, qLon);
    } else {
      putVarintZz(p, qLat - prevLat);
      putVarintZz(p, qLon - prevLon);
    }
    prevLat = qLat;
    prevLon = qLon;
    ++count;
  }
  return static_cast<size_t>(p - out);
}

const uint8_t* decodeWay(const uint8_t* p, const uint8_t* end, uint8_t& cls, QPoint* out, size_t outCap,
                         size_t& count) {
  count = 0;
  if (p >= end) return nullptr;
  cls = *p++;
  if (p >= end) return nullptr;
  const uint32_t n = getVarint(p);
  if (n < 2 || n > outCap || p >= end) return nullptr;
  int32_t qLat = getVarintZz(p);
  int32_t qLon = getVarintZz(p);
  out[0].lat = qLat;
  out[0].lon = qLon;
  for (uint32_t i = 1; i < n; ++i) {
    if (p >= end) return nullptr;
    qLat += getVarintZz(p);
    qLon += getVarintZz(p);
    out[i].lat = qLat;
    out[i].lon = qLon;
  }
  count = n;
  return p;
}

void encodeHeader(const Header& h, uint8_t out[48]) {
  std::memset(out, 0, 48);
  put32(out + 0, kBlobMagic);
  out[4] = kBlobVersion;
  out[5] = h.flags;
  put16(out + 6, h.chunkWays);
  put32(out + 8, static_cast<uint32_t>(h.centerLatE5));
  put32(out + 12, static_cast<uint32_t>(h.centerLonE5));
  put16(out + 16, h.radiusKm10);
  put32(out + 20, h.wayCount);
  put32(out + 24, h.chunkCount);
  put32(out + 28, h.dataOffset);
  put32(out + 32, h.totalBytes);
}

bool decodeHeader(const uint8_t* blob, size_t size, Header& h) {
  if (!blob || size < 48 || get32(blob) != kBlobMagic || blob[4] != kBlobVersion) return false;
  h.flags = blob[5];
  h.chunkWays = get16(blob + 6);
  h.centerLatE5 = static_cast<int32_t>(get32(blob + 8));
  h.centerLonE5 = static_cast<int32_t>(get32(blob + 12));
  h.radiusKm10 = get16(blob + 16);
  h.wayCount = get32(blob + 20);
  h.chunkCount = get32(blob + 24);
  h.dataOffset = get32(blob + 28);
  h.totalBytes = get32(blob + 32);
  if (h.chunkWays == 0 || h.dataOffset < 48 || h.dataOffset > size || h.totalBytes > size ||
      h.totalBytes < h.dataOffset || h.chunkCount > (h.dataOffset - 48) / 16) {
    return false;
  }
  return true;
}

// ---- Writer ----------------------------------------------------------------------------------

Writer::Writer(Sink& sink, uint32_t capacity, float centerLat, float centerLon, float radiusKm, uint16_t chunkWays)
    : sink_(sink), capacity_(capacity), chunkWays_(chunkWays == 0 ? kChunkWays : chunkWays) {
  if (chunkWays_ > 4096) chunkWays_ = 4096;
  h_.centerLatE5 = static_cast<int32_t>(lroundf(centerLat * 100000.0f));
  h_.centerLonE5 = static_cast<int32_t>(lroundf(centerLon * 100000.0f));
  h_.radiusKm10 = static_cast<uint16_t>(lroundf(radiusKm * 10.0f));
  h_.chunkWays = chunkWays_;
}

bool Writer::begin() {
  h_.flags = 0;
  h_.wayCount = 0;
  h_.chunkCount = 0;
  h_.dataOffset = kDataOffset;
  h_.totalBytes = 0;
  failed_ = false;
  chunkOpen_ = false;
  dataStart_ = 0;
  bufLen_ = 0;
  if (capacity_ <= kDataOffset + 8) {
    failed_ = true;
    return false;
  }
  if (!sink_.erase(capacity_)) {
    failed_ = true;
    return false;
  }
  return true;
}

bool Writer::flushData(bool pad) {
  uint32_t len = bufLen_;
  if (pad) {
    if (len == 0) return !failed_;
    while (len % 4 != 0) buf_[len++] = 0;
  }
  if (len == 0) return !failed_;
  if (!sink_.write(kDataOffset + dataStart_, buf_, len)) {
    failed_ = true;
    return false;
  }
  dataStart_ += len;
  bufLen_ = 0;
  return true;
}

void Writer::truncate() { h_.flags |= kFlagTruncated; }

bool Writer::closeChunk() {
  if (!chunkOpen_) return true;
  // Pad the chunk's tail to a 4-byte boundary so the sink (flash write) stays aligned; the
  // padding lies past chunk.byteLen and is never read.
  if (!flushData(true)) return false;
  uint8_t entry[16];
  encodeChunk(chunk_, entry);
  if (!sink_.write(48 + h_.chunkCount * 16u, entry, 16)) {
    failed_ = true;
    return false;
  }
  h_.chunkCount++;
  chunkOpen_ = false;
  return true;
}

bool Writer::addWay(uint8_t cls, GeoPoint* pts, size_t n) {
  if (failed_) return false;
  if ((h_.flags & kFlagTruncated) != 0) return false;
  if (n < 2 || n > kMaxWayPoints) return true;  // ignore unusable ways
  const size_t kept = markPath(pts, n, kSimplifyTolKm, keep_);
  if (kept < 2) return true;
  // Compact in place.
  size_t m = 0;
  for (size_t i = 0; i < n; ++i) {
    if (keep_[i]) pts[m++] = pts[i];
  }
  const size_t recLen = encodeWay(cls, pts, m, rec_, sizeof(rec_));
  if (recLen == 0) return true;  // degenerate or unusually long way: skip, keep going

  if (!chunkOpen_) {
    if (h_.chunkCount >= kMaxChunks) {
      truncate();
      return false;
    }
    chunk_ = ChunkEntry{};
    chunk_.minLat100 = 32767;
    chunk_.minLon100 = 32767;
    chunk_.maxLat100 = -32767;
    chunk_.maxLon100 = -32767;
    chunk_.offset = kDataOffset + dataStart_ + bufLen_;
    chunk_.byteLen = 0;
    chunkOpen_ = true;
  }
  // Keep 4 bytes of headroom so finish() can pad the final block.
  if (static_cast<uint64_t>(kDataOffset) + dataStart_ + bufLen_ + recLen + 4 > capacity_) {
    truncate();
    return false;
  }

  // Update the chunk's bounding box (0.01 degree units, rounded outwards).
  for (size_t i = 0; i < m; ++i) {
    const int16_t mnLa = clamp16(static_cast<long>(floorf(pts[i].lat * kBboxQ)));
    const int16_t mxLa = clamp16(static_cast<long>(ceilf(pts[i].lat * kBboxQ)));
    const int16_t mnLo = clamp16(static_cast<long>(floorf(pts[i].lon * kBboxQ)));
    const int16_t mxLo = clamp16(static_cast<long>(ceilf(pts[i].lon * kBboxQ)));
    if (mnLa < chunk_.minLat100) chunk_.minLat100 = mnLa;
    if (mxLa > chunk_.maxLat100) chunk_.maxLat100 = mxLa;
    if (mnLo < chunk_.minLon100) chunk_.minLon100 = mnLo;
    if (mxLo > chunk_.maxLon100) chunk_.maxLon100 = mxLo;
  }

  // Append the record through the 1 KB staging buffer.
  size_t off = 0;
  while (off < recLen) {
    size_t take = sizeof(buf_) - bufLen_;
    if (take > recLen - off) take = recLen - off;
    std::memcpy(buf_ + bufLen_, rec_ + off, take);
    bufLen_ += static_cast<uint32_t>(take);
    off += take;
    if (bufLen_ == sizeof(buf_) && !flushData(false)) return false;
  }
  chunk_.byteLen += static_cast<uint32_t>(recLen);
  h_.wayCount++;
  if (h_.wayCount % chunkWays_ == 0 && !closeChunk()) return false;
  return true;
}

bool Writer::finish() {
  if (failed_) return false;
  if (chunkOpen_ && !closeChunk()) return false;
  if (!flushData(true)) return false;
  h_.totalBytes = kDataOffset + dataStart_;
  uint8_t hdr[48];
  encodeHeader(h_, hdr);
  if (!sink_.write(0, hdr, 48)) {
    failed_ = true;
    return false;
  }
  return true;
}

}  // namespace roads
