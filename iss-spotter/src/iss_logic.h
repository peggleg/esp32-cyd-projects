// ISS visible-pass prediction built on the vendored SparkFun/Hopperpop SGP4 library.
#pragma once

#include <cstdint>
#include <ctime>

constexpr int kIssTrackPoints = 17;

struct IssPass {
  time_t aos = 0;   // start of pass (UTC)
  time_t max = 0;   // peak elevation (UTC)
  time_t los = 0;   // end of pass (UTC)
  float maxEl = 0.0f;
  float azStart = 0.0f;
  float azPeak = 0.0f;
  float azStop = 0.0f;
  float az[kIssTrackPoints] = {0};  // sampled azimuth (deg, 0=N)
  float el[kIssTrackPoints] = {0};  // sampled elevation (deg)
};

struct IssPassList {
  static constexpr int kMax = 8;
  IssPass passes[kMax];
  int count = 0;
};

// Finds visible ISS passes above minElDeg within [startUtc - 15 min, startUtc + hoursAhead].
// Only passes where the satellite is sunlit and the observer is in darkness are kept.
bool predictIssPasses(const char* line1, const char* line2, float lat, float lon, float altM,
                      time_t startUtc, int hoursAhead, float minElDeg, IssPassList& out,
                      uint32_t* elapsedMs = nullptr);
