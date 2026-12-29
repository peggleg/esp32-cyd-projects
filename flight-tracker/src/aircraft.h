// Aircraft data model + adsb.fi v3 (readsb-style) JSON parsing.
// Pure logic: builds for both the ESP32 firmware and the native test env.
#pragma once

#include <cstddef>
#include <vector>

#include <ArduinoJson.h>

namespace radar {

constexpr size_t kMaxAircraft = 120;

struct Aircraft {
  char hex[8] = {0};       // ICAO hex, lowercase, e.g. "406a3d"
  char callsign[9] = {0};  // trimmed flight id; falls back to upper-case hex
  char reg[10] = {0};      // registration, e.g. "G-EUYT"
  char type[8] = {0};      // ICAO type code, e.g. "A20N"
  char category[3] = {0};  // ADS-B emitter category, e.g. "A3"
  char squawk[5] = {0};
  char desc[28] = {0};     // feed "desc": e.g. "AIRBUS A-320neo"
  char ownOp[24] = {0};    // feed "ownOp": operator name when the feed has it
  float lat = 0.0f;
  float lon = 0.0f;
  float altFt = 0.0f;      // barometric altitude (or geometric if baro absent)
  bool onGround = false;
  bool hasAlt = false;
  float gsKt = 0.0f;
  float trackDeg = 0.0f;
  int baroRateFpm = 0;
  bool hasRate = false;
  float distanceKm = 0.0f;
  float bearingDeg = 0.0f;
};

struct ParseStats {
  size_t inFeed = 0;
  size_t kept = 0;
};

// adsb.fi v3 query URL, radius rounded up to whole nautical miles (their unit).
void buildAdsbUrl(char* out, size_t outLen, const char* base, float lat, float lon, float rangeKm);

// Parses the feed and fills `out` with aircraft inside rangeKm, nearest first.
// Returns false when the payload is not a usable feed document.
bool parseAdsb(const char* json, size_t len, float homeLat, float homeLon, float rangeKm,
               std::vector<Aircraft>& out, ParseStats* stats = nullptr);

// 0 = on ground, 1 = below 5k ft or unknown, 2 = below 15k, 3 = below 30k, 4 = 30k+.
int altitudeBand(bool onGround, bool hasAlt, float altFt);

const Aircraft* findByHex(const std::vector<Aircraft>& list, const char* hex);

}  // namespace radar
