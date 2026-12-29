// ESP32 side of timezone.h: src/tz_data.bin is embedded by PlatformIO (board_build.embed_files).
#include <Arduino.h>

#include <cstddef>
#include <cstdint>

#include "timezone.h"

extern const uint8_t kTzBlobStart[] asm("_binary_src_tz_data_bin_start");
extern const uint8_t kTzBlobEnd[] asm("_binary_src_tz_data_bin_end");

const uint8_t* tzBlobData() { return kTzBlobStart; }
size_t tzBlobSize() { return static_cast<size_t>(kTzBlobEnd - kTzBlobStart); }
