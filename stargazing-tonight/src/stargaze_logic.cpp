#include "stargaze_logic.h"

#include <ArduinoJson.h>

#include <astro.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long>(doe) - 719468;
}

time_t parseIsoUtc(const char* s) {
  if (!s) return 0;
  int y, mo, d, h, mi, sec = 0;
  const int n = sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec);
  if (n < 5 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return 0;
  return static_cast<time_t>(daysFromCivil(y, mo, d)) * 86400 + h * 3600 + mi * 60 + sec;
}

void toLocal(time_t t, struct tm& tm) {
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
}

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

float getFloat(JsonArrayConst arr, int i, float fallback) {
  if (i >= static_cast<int>(arr.size()) || arr[i].isNull()) return fallback;
  return arr[i].as<float>();
}

time_t localMidnightForDay(time_t around, int dayOffset) {
  struct tm tm;
  toLocal(around, tm);
  tm.tm_mday += dayOffset;
  tm.tm_hour = 0;
  tm.tm_min = 0;
  tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return mktime(&tm);
}

}  // namespace

bool parseSkyForecast(const char* json, size_t len, SkyForecast& out) {
  out = SkyForecast{};
  if (!json || len == 0) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return false;
  JsonObjectConst hourly = doc["hourly"].as<JsonObjectConst>();
  if (hourly.isNull()) return false;
  JsonArrayConst times = hourly["time"].as<JsonArrayConst>();
  if (times.isNull() || times.size() == 0) return false;
  JsonArrayConst cloud = hourly["cloud_cover"].as<JsonArrayConst>();
  if (cloud.isNull()) return false;
  JsonArrayConst low = hourly["cloud_cover_low"].as<JsonArrayConst>();
  JsonArrayConst mid = hourly["cloud_cover_mid"].as<JsonArrayConst>();
  JsonArrayConst high = hourly["cloud_cover_high"].as<JsonArrayConst>();
  JsonArrayConst vis = hourly["visibility"].as<JsonArrayConst>();
  JsonArrayConst hum = hourly["relative_humidity_2m"].as<JsonArrayConst>();
  JsonArrayConst dew = hourly["dew_point_2m"].as<JsonArrayConst>();
  JsonArrayConst temp = hourly["temperature_2m"].as<JsonArrayConst>();
  JsonArrayConst wind = hourly["wind_speed_10m"].as<JsonArrayConst>();

  const int n = static_cast<int>(times.size());
  for (int i = 0; i < n && out.count < kMaxForecastHours; ++i) {
    if (!times[i].is<const char*>()) continue;
    const time_t t = parseIsoUtc(times[i].as<const char*>());
    if (t == 0) continue;
    SkyHour& h = out.hours[out.count++];
    h.t = t;
    h.cloud = getFloat(cloud, i, 100.0f);
    h.cloudLow = getFloat(low, i, h.cloud);
    h.cloudMid = getFloat(mid, i, h.cloud);
    h.cloudHigh = getFloat(high, i, h.cloud);
    h.visibilityM = getFloat(vis, i, 20000.0f);
    h.humidity = getFloat(hum, i, 70.0f);
    h.dewPoint = getFloat(dew, i, 8.0f);
    h.temp = getFloat(temp, i, 12.0f);
    h.wind = getFloat(wind, i, 8.0f);
  }
  return out.count > 0;
}

float skyScore(const SkyHour& h) {
  const float cloud = fmaxf(0.0f, fminf(100.0f, h.cloud));
  const float low = fmaxf(0.0f, fminf(100.0f, h.cloudLow));
  const float mid = fmaxf(0.0f, fminf(100.0f, h.cloudMid));
  const float high = fmaxf(0.0f, fminf(100.0f, h.cloudHigh));
  // Low cloud blocks the horizon most; high cloud thins the sky least.
  const float skyBlock = 0.55f * cloud + 0.25f * low + 0.12f * mid + 0.08f * high;
  const float cloudScore = clamp01(1.0f - skyBlock / 100.0f);
  const float visKm = fmaxf(0.0f, h.visibilityM / 1000.0f);
  const float visScore = clamp01(visKm / 20.0f);
  const float spread = h.temp - h.dewPoint;
  const float dewScore = clamp01((spread - 1.0f) / 5.0f);
  const float windScore = clamp01(1.0f - fmaxf(0.0f, h.wind - 15.0f) / 35.0f);
  // Clouds gate everything: a clear sky with poor transparency still beats an overcast one.
  return clamp01(cloudScore * (0.70f + 0.10f * visScore + 0.10f * dewScore + 0.10f * windScore));
}

const char* verdictName(int v) {
  switch (v) {
    case 3: return "Great";
    case 2: return "Good";
    case 1: return "Fair";
    case 0: return "Poor";
    default: return "No night";
  }
}

void buildNightPlan(const SkyForecast& f, float lat, float lon, time_t now, NightPlan& out) {
  out = NightPlan{};
  out.moonIllum = astro::moonIllumination(now);
  snprintf(out.moonPhase, sizeof(out.moonPhase), "%s", astro::moonPhaseName(now));

  // Tonight = the night that starts on today's local date: today's sunset to tomorrow's
  // sunrise. (During the night after sunset these are still the current night's times.)
  const time_t todayMid = localMidnightForDay(now, 0);
  const time_t tomorrowMid = localMidnightForDay(now, 1);
  time_t r0 = 0, s0 = 0, r1 = 0, s1 = 0;
  const bool ok0 = astro::sunRiseSet(todayMid, lat, lon, r0, s0);
  const bool ok1 = astro::sunRiseSet(tomorrowMid, lat, lon, r1, s1);
  if (ok0 && ok1) {
    out.haveSun = true;
    out.sunset = s0;
    out.sunrise = r1;
  }

  // Astronomical darkness for tonight, then moonrise/moonset for today's local date.
  if (ok0) {
    const astro::Window w = astro::darknessWindow(todayMid + 12 * 3600, lat, lon, -18.0f);
    if (w.valid) {
      out.haveAstroDark = true;
      out.darkStart = w.start;
      out.darkEnd = w.end;
    }
    time_t mr = 0, ms = 0;
    if (astro::moonRiseSet(todayMid, lat, lon, mr, ms)) {
      out.haveMoonRise = true;
      out.haveMoonSet = true;
      out.moonrise = mr;
      out.moonset = ms;
    }
  }

  // Collect hourly forecast points from now through the coming night.
  const time_t horizon = now + 20 * 3600;
  int firstDark = -1;
  // Find the next run of dark hours (sun below -6 degrees) within the horizon.
  for (int i = 0; i < f.count; ++i) {
    const time_t t = f.hours[i].t;
    if (t < now - 1800 || t > horizon) continue;
    const float sunEl = astro::sunElevation(t, lat, lon);
    if (sunEl < -6.0f) {
      firstDark = i;
      break;
    }
  }
  if (firstDark < 0) {
    out.valid = false;
    return;
  }
  int runEnd = firstDark;
  while (runEnd < f.count && out.barCount < kMaxPlanBars) {
    const SkyHour& h = f.hours[runEnd];
    if (h.t > horizon) break;
    const float sunEl = astro::sunElevation(h.t, lat, lon);
    if (sunEl >= -6.0f && runEnd > firstDark) break;
    SkyBar& b = out.bars[out.barCount++];
    b.t = h.t;
    b.dark = sunEl < -6.0f;
    b.score = b.dark ? skyScore(h) : 0.0f;
    ++runEnd;
  }
  if (out.barCount == 0) return;

  // Best score and contiguous window within 0.12 of it.
  int bestI = 0;
  for (int i = 1; i < out.barCount; ++i) {
    if (out.bars[i].score > out.bars[bestI].score) bestI = i;
  }
  const float best = out.bars[bestI].score;
  int lo = bestI, hi = bestI;
  while (lo > 0 && out.bars[lo - 1].dark && out.bars[lo - 1].score >= best - 0.12f &&
         out.bars[lo].t - out.bars[lo - 1].t <= 3600) {
    --lo;
  }
  while (hi + 1 < out.barCount && out.bars[hi + 1].dark && out.bars[hi + 1].score >= best - 0.12f &&
         out.bars[hi + 1].t - out.bars[hi].t <= 3600) {
    ++hi;
  }
  out.valid = true;
  out.bestScore = best;
  out.bestStart = out.bars[lo].t;
  out.bestEnd = out.bars[hi].t + 3600;
  if (best >= 0.72f) out.verdict = 3;
  else if (best >= 0.50f) out.verdict = 2;
  else if (best >= 0.30f) out.verdict = 1;
  else out.verdict = 0;
}
