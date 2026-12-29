// Offline time zone lookup from src/tz_data.bin (built by tools/tzgen/build_tz_data.py):
// latitude/longitude -> IANA zone name and POSIX TZ rule for configTzTime(). Pure logic.
#pragma once

#include <cstddef>
#include <cstdint>

struct TimezoneHit {
  const char* name;   // representative IANA zone, e.g. "Europe/London"
  const char* posix;  // POSIX TZ rule, e.g. "GMT0BST,M3.5.0/1,M10.5.0"
};

// Blob accessor, implemented per platform (embedded on ESP32, file-backed on host).
const uint8_t* tzBlobData();
size_t tzBlobSize();

namespace tz {

// Returns the zone containing (lat, lon), or {nullptr, nullptr} when no zone matches
// (ocean/edge coordinates) or the blob is missing or invalid.
TimezoneHit lookup(float lat, float lon);

}  // namespace tz
