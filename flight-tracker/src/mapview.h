// Map layer drawn under the radar scope: coastline, borders, rivers, lakes, roads, towns,
// airports and runways from the embedded vector blob.
#pragma once

#include <TFT_eSPI.h>

#include <vector>

namespace mapview {

struct Box {
  int16_t x0, y0, x1, y1;
};

// Draws the map inside the scope circle centred (cx, cy) with pixel radius `radius`.
// Appends the label rectangles it placed to `reserved` so aircraft tags can avoid them.
// When runtimeRoads points to a valid downloaded road cache (CYDR format, see roadcodec.h)
// those roads are drawn in place of the embedded local road layer.
void drawRadarMap(TFT_eSPI& tft, float homeLat, float homeLon, float rangeKm, int cx, int cy, int radius,
                  std::vector<Box>& reserved, const uint8_t* runtimeRoads = nullptr,
                  size_t runtimeRoadsSize = 0);

}  // namespace mapview
