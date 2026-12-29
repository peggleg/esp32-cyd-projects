#include "aurora_logic.h"

#include <ArduinoJson.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

// Days since 1970-01-01 from a proleptic Gregorian civil date (Howard Hinnant's algorithm).
long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long>(doe) - 719468;
}

}  // namespace

time_t parseIsoUtc(const char* s) {
  if (!s) return 0;
  int y, mo, d, h, mi, sec = 0;
  const int n = sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec);
  if (n < 5 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return 0;
  return static_cast<time_t>(daysFromCivil(y, mo, d)) * 86400 + h * 3600 + mi * 60 + sec;
}

bool parseKpForecast(const char* json, size_t len, time_t now, KpData& out) {
  out = KpData{};
  if (!json || len == 0) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return false;
  if (!doc.is<JsonArrayConst>()) return false;
  for (JsonObjectConst row : doc.as<JsonArrayConst>()) {
    if (out.count >= 32) break;
    const char* tag = row["time_tag"] | "";
    const time_t t = parseIsoUtc(tag);
    if (t == 0) continue;
    const float kp = row["kp"] | -1.0f;
    if (kp < 0.0f) continue;
    const char* state = row["observed"] | "";
    KpPoint& p = out.pts[out.count++];
    p.t = t;
    p.kp = kp;
    p.observed = strcmp(state, "observed") == 0;
  }
  if (out.count == 0) return false;

  for (int i = 0; i < out.count; ++i) {
    const KpPoint& p = out.pts[i];
    if (p.observed && p.t >= out.currentTime) {
      out.currentTime = p.t;
      out.currentKp = p.kp;
    }
  }
  // Max Kp over the next 24 hours from now (observed rows in the recent past are ignored).
  for (int i = 0; i < out.count; ++i) {
    const KpPoint& p = out.pts[i];
    if (p.t >= now - 1800 && p.t <= now + 24 * 3600) {
      if (out.next24MaxTime == 0 || p.kp > out.next24MaxKp) {
        out.next24MaxKp = p.kp;
        out.next24MaxTime = p.t;
      }
    }
  }
  if (out.next24MaxTime == 0) {
    // Forecast clock skew fallback: use the largest predicted value in the file.
    for (int i = 0; i < out.count; ++i) {
      const KpPoint& p = out.pts[i];
      if (p.kp > out.next24MaxKp) {
        out.next24MaxKp = p.kp;
        out.next24MaxTime = p.t;
      }
    }
  }
  return true;
}

float parseSummaryValue(const char* json, size_t len, const char* key) {
  if (!json || !key) return NAN;
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return NAN;
  if (!doc.is<JsonArrayConst>()) return NAN;
  JsonArrayConst arr = doc.as<JsonArrayConst>();
  if (arr.size() == 0) return NAN;
  JsonObjectConst row = arr[0].as<JsonObjectConst>();
  if (row.isNull() || (!row[key].is<float>() && !row[key].is<int>())) return NAN;
  return row[key].as<float>();
}

bool parseSummaryString(const char* json, size_t len, const char* key, char* out, size_t outLen) {
  if (!json || !key || !out || outLen == 0) return false;
  out[0] = 0;
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return false;
  if (!doc.is<JsonArrayConst>()) return false;
  JsonArrayConst arr = doc.as<JsonArrayConst>();
  if (arr.size() == 0) return false;
  JsonObjectConst row = arr[0].as<JsonObjectConst>();
  if (row.isNull() || !row[key].is<const char*>()) return false;
  snprintf(out, outLen, "%s", row[key].as<const char*>());
  return out[0] != 0;
}

float geomagneticLatitude(float lat, float lon) {
  constexpr double kDeg = 0.017453292519943295;
  const double poleLat = 80.7 * kDeg;
  const double poleLon = -72.7 * kDeg;
  const double latR = lat * kDeg;
  const double lonR = lon * kDeg;
  const double s = sin(latR) * sin(poleLat) + cos(latR) * cos(poleLat) * cos(lonR - poleLon);
  return static_cast<float>(asin(fmax(-1.0, fmin(1.0, s))) / kDeg);
}

AuroraOutlook outlookFor(float geomagLatDeg, float kp) {
  if (kp < 0.0f) kp = 0.0f;
  const float m = fabsf(geomagLatDeg);
  const float overheadLat = 72.65f - 2.1f * kp;
  const float viewlineLat = 71.0f - 3.2f * kp;
  if (m >= overheadLat) return AuroraOutlook::Overhead;
  if (m >= viewlineLat) return AuroraOutlook::Horizon;
  return AuroraOutlook::Unlikely;
}

const char* outlookName(AuroraOutlook outlook) {
  switch (outlook) {
    case AuroraOutlook::Overhead:
      return "Overhead possible";
    case AuroraOutlook::Horizon:
      return "Low on horizon";
    default:
      return "Unlikely";
  }
}

const char* gScaleFor(float kp) {
  if (kp >= 8.5f) return "G5";
  if (kp >= 8.0f) return "G4";
  if (kp >= 7.0f) return "G3";
  if (kp >= 6.0f) return "G2";
  if (kp >= 5.0f) return "G1";
  return "G0";
}

const char* kpDescription(float kp) {
  if (kp >= 9.0f) return "Extreme storm";
  if (kp >= 8.0f) return "Severe storm";
  if (kp >= 7.0f) return "Strong storm";
  if (kp >= 6.0f) return "Moderate storm";
  if (kp >= 5.0f) return "Minor storm";
  if (kp >= 4.0f) return "Active";
  if (kp >= 3.0f) return "Unsettled";
  return "Quiet";
}
