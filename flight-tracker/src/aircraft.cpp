#include "aircraft.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "geo.h"

namespace radar {

namespace {

void copyTrim(char* dst, size_t dstLen, const char* src) {
  if (!src) {
    dst[0] = 0;
    return;
  }
  while (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n') src++;
  size_t n = strlen(src);
  while (n > 0 && (src[n - 1] == ' ' || src[n - 1] == '\t' || src[n - 1] == '\r' || src[n - 1] == '\n')) n--;
  if (n >= dstLen) n = dstLen - 1;
  memcpy(dst, src, n);
  dst[n] = 0;
}

void copyUpper(char* dst, size_t dstLen, const char* src) {
  copyTrim(dst, dstLen, src);
  for (char* p = dst; *p; ++p) {
    if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 'a' + 'A');
  }
}

void copyLower(char* dst, size_t dstLen, const char* src) {
  copyTrim(dst, dstLen, src);
  for (char* p = dst; *p; ++p) {
    if (*p >= 'A' && *p <= 'Z') *p = static_cast<char>(*p - 'A' + 'a');
  }
}

// Feeds encode numbers either as JSON numbers or occasionally as digit strings.
bool number(const JsonVariantConst& v, float& out) {
  if (v.is<float>()) {
    out = v.as<float>();
    return true;
  }
  if (v.is<long>()) {
    out = static_cast<float>(v.as<long>());
    return true;
  }
  return false;
}

}  // namespace

void buildAdsbUrl(char* out, size_t outLen, const char* base, float lat, float lon, float rangeKm) {
  int nm = static_cast<int>(ceilf(rangeKm / 1.852f));
  if (nm < 1) nm = 1;
  if (nm > 250) nm = 250;
  snprintf(out, outLen, "%s/lat/%.4f/lon/%.4f/dist/%d", base, lat, lon, nm);
}

bool parseAdsb(const char* json, size_t len, float homeLat, float homeLon, float rangeKm,
               std::vector<Aircraft>& out, ParseStats* stats) {
  out.clear();
  if (stats) *stats = ParseStats{};
  if (!json || len == 0) return false;

  JsonDocument filter;
  static const char* const kFields[] = {"hex",   "flight",     "r",          "t",
                                        "alt_baro", "alt_geom", "gs",         "track",
                                        "true_heading", "baro_rate", "geom_rate", "squawk",
                                        "category", "desc", "ownOp", "lat",      "lon"};
  for (const char* k : kFields) filter["ac"][0][k] = true;

  JsonDocument doc;
  const DeserializationError err =
      deserializeJson(doc, json, len, DeserializationOption::Filter(filter));
  if (err) return false;

  const JsonVariantConst acVar = doc["ac"];
  if (!acVar.is<JsonArrayConst>()) return false;
  const JsonArrayConst ac = acVar.as<JsonArrayConst>();

  for (const JsonObjectConst a : ac) {
    if (stats) stats->inFeed++;

    float lat = 0.0f, lon = 0.0f;
    if (!number(a["lat"], lat) || !number(a["lon"], lon)) continue;
    if (!(lat >= -90.0f && lat <= 90.0f) || !(lon >= -180.0f && lon <= 180.0f)) continue;

    const float dist = geo::distanceKm(homeLat, homeLon, lat, lon);
    if (dist > rangeKm) continue;
    if (out.size() >= kMaxAircraft) break;

    Aircraft ac;
    copyLower(ac.hex, sizeof(ac.hex), a["hex"] | "");
    if (ac.hex[0] == 0) continue;

    copyTrim(ac.callsign, sizeof(ac.callsign), a["flight"] | "");
    if (ac.callsign[0] == 0) copyUpper(ac.callsign, sizeof(ac.callsign), ac.hex);
    copyTrim(ac.reg, sizeof(ac.reg), a["r"] | "");

    const char* type = a["t"] | "";
    if (strcmp(type, "GND") != 0) copyTrim(ac.type, sizeof(ac.type), type);

    copyTrim(ac.category, sizeof(ac.category), a["category"] | "");
    copyTrim(ac.squawk, sizeof(ac.squawk), a["squawk"] | "");
    copyTrim(ac.desc, sizeof(ac.desc), a["desc"] | "");
    copyTrim(ac.ownOp, sizeof(ac.ownOp), a["ownOp"] | "");

    const JsonVariantConst altBaro = a["alt_baro"];
    float v = 0.0f;
    if (altBaro.is<const char*>()) {
      if (strcmp(altBaro.as<const char*>(), "ground") == 0) ac.onGround = true;
    } else if (number(altBaro, v)) {
      ac.altFt = v;
      ac.hasAlt = true;
    }
    if (!ac.onGround && !ac.hasAlt && number(a["alt_geom"], v)) {
      ac.altFt = v;
      ac.hasAlt = true;
    }

    if (number(a["gs"], v)) ac.gsKt = v;
    if (number(a["track"], v)) {
      ac.trackDeg = v;
    } else if (number(a["true_heading"], v)) {
      ac.trackDeg = v;
    }
    if (number(a["baro_rate"], v) || number(a["geom_rate"], v)) {
      ac.baroRateFpm = static_cast<int>(lroundf(v));
      ac.hasRate = true;
    }

    ac.lat = lat;
    ac.lon = lon;
    ac.distanceKm = dist;
    ac.bearingDeg = geo::bearingDeg(homeLat, homeLon, lat, lon);
    out.push_back(ac);
  }

  std::sort(out.begin(), out.end(),
            [](const Aircraft& l, const Aircraft& r) { return l.distanceKm < r.distanceKm; });

  if (stats) stats->kept = out.size();
  return true;
}

int altitudeBand(bool onGround, bool hasAlt, float altFt) {
  if (onGround) return 0;
  if (!hasAlt || altFt < 5000.0f) return 1;
  if (altFt < 15000.0f) return 2;
  if (altFt < 30000.0f) return 3;
  return 4;
}

const Aircraft* findByHex(const std::vector<Aircraft>& list, const char* hex) {
  for (const Aircraft& a : list) {
    if (strcmp(a.hex, hex) == 0) return &a;
  }
  return nullptr;
}

}  // namespace radar
