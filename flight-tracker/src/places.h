// Nearest place name from the embedded map blob (GeoNames places stored in src/map_data.bin).
#pragma once

#include <cstddef>
#include <cstdint>

// Returns the name of the closest place to (lat, lon) within maxKm, or nullptr when none is
// in range or the blob is missing/invalid. outDistKm (optional) receives the distance.
const char* nearestPlaceName(const uint8_t* blob, size_t size, float lat, float lon, float maxKm,
                             float* outDistKm = nullptr);
