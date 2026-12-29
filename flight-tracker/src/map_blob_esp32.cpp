// ESP32 side of map.h: src/map_data.bin is embedded by PlatformIO (board_build.embed_files).
#include <Arduino.h>

#include <cstddef>
#include <cstdint>

#include "map.h"

extern const uint8_t kMapBlobStart[] asm("_binary_src_map_data_bin_start");
extern const uint8_t kMapBlobEnd[] asm("_binary_src_map_data_bin_end");

const uint8_t* mapBlobData() { return kMapBlobStart; }
size_t mapBlobSize() { return static_cast<size_t>(kMapBlobEnd - kMapBlobStart); }
