// Runtime OSM road cache (ESP32): downloads motorway/trunk/primary ways from Overpass for
// the home location, stores them as a compact CYDR blob (roadcodec.h) in the "roads" flash
// partition and memory-maps it for the map layer. Pure codec/parser parts live in
// roadcodec.* and overpass.*. Host previews link a stub for blob()/blobSize().
#pragma once

#include <cstddef>
#include <cstdint>

namespace roads {

constexpr float kMaxFetchRadiusKm = 50.0f;  // 50 mi scopes get roads only to this radius

// Mapped road blob, or nullptr when no valid cache is present.
const uint8_t* blob();
size_t blobSize();

// Cache centre matches (lat, lon) within about 1 km.
bool coversLocation(float lat, float lon);
// Cache matches the location and reaches at least radiusKm (0.1 km rounding).
bool matches(float lat, float lon, float radiusKm);

// One-line status for the settings screen. Returns true when an update is recommended
// (no cache, cache for another location, stored radius too small, or truncated store).
bool statusText(float lat, float lon, float needRadiusKm, char* out, size_t outLen);

enum class FetchError : uint8_t { None, NoPartition, Connect, Http, Timeout, Parser, Storage };

struct FetchResult {
  bool ok = false;
  bool truncated = false;
  FetchError error = FetchError::None;
  int httpCode = 0;
  uint32_t ways = 0;
  uint32_t bytesRead = 0;
  uint32_t storedBytes = 0;
  uint32_t elapsedMs = 0;
};

// Bytes read while the response streams; throttled inside fetch (about every 4 KB).
using ProgressFn = void (*)(void* ctx, uint32_t bytesRead, uint32_t ways);

const char* errorText(FetchError error, int httpCode, char* out, size_t outLen);

// Synchronous download and store for the location and radius (km). On success the new blob
// is mapped and blob() returns it. Calls progress from this thread.
FetchResult fetch(float lat, float lon, float radiusKm, ProgressFn progress, void* ctx);

}  // namespace roads
