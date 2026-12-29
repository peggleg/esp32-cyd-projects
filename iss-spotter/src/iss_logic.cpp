#include "iss_logic.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#ifdef ARDUINO
#include <Arduino.h>
static uint32_t nowMs() { return millis(); }
#else
#include <chrono>
static uint32_t nowMs() {
  using namespace std::chrono;
  return static_cast<uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
#endif

#include <Sgp4.h>

bool predictIssPasses(const char* line1, const char* line2, float lat, float lon, float altM,
                      time_t startUtc, int hoursAhead, float minElDeg, IssPassList& out,
                      uint32_t* elapsedMs) {
  out.count = 0;
  if (!line1 || !line2 || strlen(line1) < 60 || strlen(line2) < 60) return false;
  if (!(minElDeg >= 0.0f && minElDeg < 90.0f)) minElDeg = 10.0f;

  const uint32_t t0 = nowMs();
  Sgp4 sat;
  char name[] = "ISS (ZARYA)";
  char l1[80], l2[80];
  snprintf(l1, sizeof(l1), "%s", line1);
  snprintf(l2, sizeof(l2), "%s", line2);
  if (!sat.init(name, l1, l2)) return false;
  sat.site(lat, lon, altM);
  sat.setsunrise(-6.0);  // civil twilight boundary for "dark enough to see it"

  const time_t windowStart = startUtc - 15 * 60;
  const time_t windowEnd = startUtc + static_cast<time_t>(hoursAhead) * 3600;
  // startelevation only sets the search offset; the real minimum elevation is passed to
  // nextpass() below (passing minElDeg in both places would double the threshold).
  if (!sat.initpredpoint(static_cast<unsigned long>(windowStart), 0.0)) {
    if (elapsedMs) *elapsedMs = nowMs() - t0;
    return false;
  }

  for (int guard = 0; guard < 400 && out.count < IssPassList::kMax; ++guard) {
    passinfo info;
    if (!sat.nextpass(&info, 30, false, minElDeg)) break;
    const time_t aos = static_cast<time_t>(getUnixFromJulian(info.jdstart));
    const time_t maxT = static_cast<time_t>(getUnixFromJulian(info.jdmax));
    const time_t los = static_cast<time_t>(getUnixFromJulian(info.jdstop));
    if (aos > windowEnd || maxT > windowEnd) break;
    if (los <= startUtc) continue;
    if (info.sight != vis_lighted) continue;
    if (info.maxelevation < minElDeg) continue;

    IssPass p;
    p.aos = aos;
    p.max = maxT;
    p.los = los;
    p.maxEl = static_cast<float>(info.maxelevation);
    p.azStart = static_cast<float>(info.azstart);
    p.azPeak = static_cast<float>(info.azmax);
    p.azStop = static_cast<float>(info.azstop);
    for (int i = 0; i < kIssTrackPoints; ++i) {
      const time_t t = aos + (los - aos) * i / (kIssTrackPoints - 1);
      sat.findsat(static_cast<unsigned long>(t));
      p.az[i] = static_cast<float>(sat.satAz);
      p.el[i] = static_cast<float>(sat.satEl);
    }
    out.passes[out.count++] = p;
  }
  if (elapsedMs) *elapsedMs = nowMs() - t0;
  return out.count > 0;
}
