// Compact OSM road cache format ("CYDR") plus encoding helpers: Douglas-Peucker
// simplification, delta-varint way records, and a chunked blob writer. Pure logic, no Arduino
// or flash dependencies, so it builds and runs in the native tests and the desktop preview.
#pragma once

#include <cstddef>
#include <cstdint>

namespace roads {

constexpr uint32_t kBlobMagic = 0x52445943u;  // "CYDR" little endian
constexpr uint8_t kBlobVersion = 1;
constexpr uint32_t kDataOffset = 8192;  // reserved for header (48 B) and chunk table
constexpr uint16_t kChunkWays = 256;    // ways per spatial chunk (Overpass qt order)
constexpr uint16_t kMaxChunks = (kDataOffset - 48) / 16;  // 509 chunks, ~130k ways
constexpr int kCoordQ = 10000;          // way payload units per degree (0.0001 deg)
constexpr int kBboxQ = 100;             // chunk bbox units per degree (0.01 deg)
constexpr float kSimplifyTolKm = 0.28f;
constexpr size_t kMaxWayPoints = 2000;  // OSM way node limit; longer ways are skipped

enum BlobFlags : uint8_t {
  kFlagTruncated = 0x01,  // the road area did not fit the partition; store is partial
};

struct GeoPoint {
  float lat;
  float lon;
};

struct QPoint {
  int32_t lat;  // degrees * kCoordQ
  int32_t lon;
};

struct Header {
  uint8_t flags = 0;
  uint16_t chunkWays = kChunkWays;
  int32_t centerLatE5 = 0;  // degrees * 1e5
  int32_t centerLonE5 = 0;
  uint16_t radiusKm10 = 0;  // km * 10
  uint32_t wayCount = 0;
  uint32_t chunkCount = 0;
  uint32_t dataOffset = kDataOffset;
  uint32_t totalBytes = 0;  // header + chunks + way data actually written
};

struct ChunkEntry {
  int16_t minLat100, minLon100, maxLat100, maxLon100;  // degrees * 100
  uint32_t offset;  // absolute offset of the chunk's first way record
  uint32_t byteLen;  // bytes of way records in this chunk
};

// ---- varints -------------------------------------------------------------------------------
inline void putVarint(uint8_t*& p, uint32_t v) {
  while (v >= 0x80u) {
    *p++ = static_cast<uint8_t>(v | 0x80u);
    v >>= 7;
  }
  *p++ = static_cast<uint8_t>(v);
}

inline uint32_t getVarint(const uint8_t*& p) {
  uint32_t v = 0;
  int shift = 0;
  for (;;) {
    const uint8_t c = *p++;
    v |= static_cast<uint32_t>(c & 0x7Fu) << shift;
    if (!(c & 0x80u)) return v;
    shift += 7;
  }
}

inline uint32_t zigzag(int32_t v) {
  return v >= 0 ? static_cast<uint32_t>(v) * 2u : static_cast<uint32_t>(-(static_cast<int64_t>(v))) * 2u - 1u;
}

inline int32_t unzigzag(uint32_t u) { return static_cast<int32_t>((u >> 1) ^ -(u & 1u)); }

inline void putVarintZz(uint8_t*& p, int32_t v) { putVarint(p, zigzag(v)); }

inline int32_t getVarintZz(const uint8_t*& p) { return unzigzag(getVarint(p)); }

// ---- header / chunk records ----------------------------------------------------------------
void encodeHeader(const Header& h, uint8_t out[48]);
bool decodeHeader(const uint8_t* blob, size_t size, Header& h);
inline void encodeChunk(const ChunkEntry& c, uint8_t out[16]) {
  auto put16 = [&](int o, uint16_t v) {
    out[o] = static_cast<uint8_t>(v & 0xFF);
    out[o + 1] = static_cast<uint8_t>(v >> 8);
  };
  auto put32 = [&](int o, uint32_t v) {
    out[o] = static_cast<uint8_t>(v & 0xFF);
    out[o + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[o + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    out[o + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
  };
  put16(0, static_cast<uint16_t>(c.minLat100));
  put16(2, static_cast<uint16_t>(c.minLon100));
  put16(4, static_cast<uint16_t>(c.maxLat100));
  put16(6, static_cast<uint16_t>(c.maxLon100));
  put32(8, c.offset);
  put32(12, c.byteLen);
}
inline ChunkEntry decodeChunk(const uint8_t* p) {
  auto get16 = [&](int o) -> int16_t {
    return static_cast<int16_t>(static_cast<uint16_t>(p[o] | (static_cast<uint16_t>(p[o + 1]) << 8)));
  };
  auto get32 = [&](int o) -> uint32_t {
    return static_cast<uint32_t>(p[o]) | (static_cast<uint32_t>(p[o + 1]) << 8) |
           (static_cast<uint32_t>(p[o + 2]) << 16) | (static_cast<uint32_t>(p[o + 3]) << 24);
  };
  ChunkEntry c;
  c.minLat100 = get16(0);
  c.minLon100 = get16(2);
  c.maxLat100 = get16(4);
  c.maxLon100 = get16(6);
  c.offset = get32(8);
  c.byteLen = get32(12);
  return c;
}

// ---- geometry / way records ----------------------------------------------------------------
// Douglas-Peucker in local km. The kept points are written to `out` (may alias `in`? no:
// out must be a different buffer or the caller compacts afterwards). Returns the number of
// kept points, or 0 if outCap is too small.
size_t simplifyPath(const GeoPoint* in, size_t n, float tolKm, GeoPoint* out, size_t outCap);

// Encodes one way record: [u8 cls][varint n][zigzag varint qLat0, qLon0]
// followed by n-1 pairs of zigzag varint deltas. Consecutive duplicate points are dropped.
// Returns the record length, or 0 when fewer than 2 distinct points remain or outCap is too small.
size_t encodeWay(uint8_t cls, const GeoPoint* pts, size_t n, uint8_t* out, size_t outCap);

// Decodes one way record at p (end is the end of the containing buffer). Returns the pointer
// just past the record and writes cls and up to outCap quantized points (count = total
// point count in the record), or nullptr when the record is malformed or larger than outCap.
const uint8_t* decodeWay(const uint8_t* p, const uint8_t* end, uint8_t& cls, QPoint* out, size_t outCap,
                         size_t& count);

// ---- blob writer ----------------------------------------------------------------------------
class Sink {
 public:
  virtual ~Sink() {}
  virtual bool erase(uint32_t size) = 0;
  // Writes len bytes at a 4-byte aligned offset; len is a multiple of 4. The data buffer must
  // stay valid for the call only.
  virtual bool write(uint32_t offset, const uint8_t* data, uint32_t len) = 0;
};

// Streams way records into a chunked CYDR blob. Records are appended atomically (a way never
// straddles the capacity limit); once the partition or the chunk table is full the writer
// stops and marks the blob truncated.
class Writer {
 public:
  Writer(Sink& sink, uint32_t capacity, float centerLat, float centerLon, float radiusKm,
         uint16_t chunkWays = kChunkWays);
  bool begin();
  // pts may be modified (simplified in place). Returns false when the caller should stop
  // feeding ways (storage full, or the sink failed).
  bool addWay(uint8_t cls, GeoPoint* pts, size_t n);
  bool finish();

  bool truncated() const { return (h_.flags & kFlagTruncated) != 0; }
  uint32_t wayCount() const { return h_.wayCount; }
  uint32_t chunkCount() const { return h_.chunkCount; }
  uint32_t totalBytes() const { return dataStart_ + kDataOffset; }
  bool failed() const { return failed_; }

 private:
  bool flushData(bool pad);
  bool closeChunk();
  void truncate();

  Sink& sink_;
  uint32_t capacity_;
  Header h_;
  uint16_t chunkWays_;
  bool failed_ = false;
  bool chunkOpen_ = false;
  uint32_t dataStart_ = 0;  // bytes of way data flushed to the sink
  uint32_t bufLen_ = 0;
  ChunkEntry chunk_{};
  uint8_t keep_[kMaxWayPoints];
  uint8_t buf_[1024];
  uint8_t rec_[4096];
};

}  // namespace roads
