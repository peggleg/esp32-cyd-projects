// Access to the embedded vector map blob (src/map_data.bin, format documented in
// tools/mapgen/build_map_data.py). Implemented per platform: map_blob_esp32.cpp links the
// binary into the firmware; the desktop preview supplies it from disk.
#pragma once

#include <cstddef>
#include <cstdint>

const uint8_t* mapBlobData();
size_t mapBlobSize();
