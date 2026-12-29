// Device settings model: defaults, presets and unit conversion. Pure logic (native-tested);
// persistence lives in provisioning.cpp, the touch UI in ui.cpp / main.cpp.
#pragma once

#include <cstdint>

namespace settings {

// Radar distance presets, expressed in the active unit (km or miles). The largest is the
// full scope; the scope circle always maps to the chosen range, so a smaller preset zooms in.
constexpr int kRangePresetCount = 4;
constexpr int kRangePresets[kRangePresetCount] = {5, 10, 25, 50};
constexpr int kDefaultRangeIdx = kRangePresetCount - 1;

// Feed refresh presets (seconds). adsb.fi allows 1 request/second; 5 s is the default.
constexpr int kRefreshPresetCount = 5;
constexpr uint16_t kRefreshPresetsSec[kRefreshPresetCount] = {5, 10, 15, 30, 60};
constexpr int kDefaultRefreshIdx = 0;

constexpr float kKmPerMile = 1.609344f;
constexpr float kMilesPerKm = 1.0f / kKmPerMile;

struct Values {
  bool miles = false;        // radar distance unit: km (false) or statute miles (true)
  uint8_t refreshIdx = kDefaultRefreshIdx;
  uint8_t rangeIdx = kDefaultRangeIdx;
  bool light = true;         // theme: light (default) or dark
  bool fahrenheit = false;   // weather temperature unit
  bool mph = false;          // weather wind speed unit
  bool inches = false;       // weather precipitation unit
};

inline Values sanitize(Values v) {
  if (v.refreshIdx >= kRefreshPresetCount) v.refreshIdx = kDefaultRefreshIdx;
  if (v.rangeIdx >= kRangePresetCount) v.rangeIdx = kDefaultRangeIdx;
  return v;
}

// Radar scope radius in km for the selected preset and unit; used by the map layer, the
// radar projection, the tap hit-test and the adsb.fi query.
inline float rangeKm(const Values& v) {
  return static_cast<float>(kRangePresets[v.rangeIdx]) * (v.miles ? kKmPerMile : 1.0f);
}

inline uint32_t refreshMs(const Values& v) {
  return static_cast<uint32_t>(kRefreshPresetsSec[v.refreshIdx]) * 1000UL;
}

// Feed staleness relative to the chosen refresh interval: 0 fresh, 1 aging, 2 stale.
inline int ageLevel(long ageSec, uint16_t pollSec) {
  if (ageSec < 0) ageSec = 0;
  if (ageSec <= 2L * pollSec + 5) return 0;
  if (ageSec <= 4L * pollSec + 15) return 1;
  return 2;
}

}  // namespace settings
