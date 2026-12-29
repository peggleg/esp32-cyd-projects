#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "aircraft.h"
#include "geo.h"
#include "overpass.h"
#include "places.h"
#include "roadcodec.h"
#include "settings.h"
#include "timezone.h"
#include "weather.h"

using namespace radar;

// Host side of timezone.h: read the generated time zone blob from the repository root.
static std::vector<uint8_t> g_tzBlob;
const uint8_t* tzBlobData() {
  if (g_tzBlob.empty()) {
    FILE* f = fopen("src/tz_data.bin", "rb");
    if (f) {
      fseek(f, 0, SEEK_END);
      const long n = ftell(f);
      fseek(f, 0, SEEK_SET);
      if (n > 0) {
        g_tzBlob.resize(static_cast<size_t>(n));
        if (fread(g_tzBlob.data(), 1, g_tzBlob.size(), f) != g_tzBlob.size()) g_tzBlob.clear();
      }
      fclose(f);
    }
  }
  return g_tzBlob.empty() ? nullptr : g_tzBlob.data();
}
size_t tzBlobSize() {
  tzBlobData();
  return g_tzBlob.size();
}

namespace {

const float kHomeLat = 51.47f;
const float kHomeLon = -0.45f;

// Trimmed real adsb.fi v3 response (Heathrow, 10 nm), plus extra edge cases.
const char* const kFeed = R"JSON({
 "ac":[
  {"hex":"4ca294","type":"adsb_icao","flight":"EIN836  ","r":"EI-DEN","t":"A320","alt_baro":37000,"alt_geom":37925,"gs":485,"track":99.02,"baro_rate":64,"geom_rate":64,"squawk":"3405","category":"A3","desc":"AIRBUS A-320","ownOp":"Aer Lingus","lat":51.458471,"lon":-0.561905,"seen_pos":0.254,"dst":4.234,"dir":260.7},
  {"hex":"40838d","type":"adsb_icao","flight":"BAW676  ","r":"G-TTSK","t":"A20N","alt_baro":-175,"alt_geom":250,"gs":128,"track":269.55,"baro_rate":64,"squawk":"4726","category":"A3","lat":51.477651,"lon":-0.450363,"seen_pos":3.337},
  {"hex":"425957","type":"adsb_icao","flight":"SQUID32 ","r":"GND","t":"GND","alt_baro":"ground","gs":1.9,"lat":51.475952,"lon":-0.491161,"seen_pos":0.1},
  {"hex":"d00d01","flight":"TEST01","t":"B738","alt_baro":6000,"gs":250,"track":180,"squawk":"7000","category":"A3","lat":51.55,"lon":-0.45},
  {"hex":"a1b2c3","alt_geom":12500,"true_heading":45,"gs":210,"lat":51.40,"lon":-0.45},
  {"hex":"ffffff","flight":"FAR1","alt_baro":33000,"lat":55.0,"lon":0.0,"gs":450,"track":90},
  {"hex":"abc123","flight":"NOPOS","alt_baro":10000,"gs":200}
 ],
 "now":1798268664000,"total":7
})JSON";

void test_distance_and_bearing() {
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, geo::distanceKm(kHomeLat, kHomeLon, kHomeLat, kHomeLon));

  // 1 degree of latitude is ~111.2 km.
  const float north1 = geo::distanceKm(kHomeLat, kHomeLon, kHomeLat + 1.0f, kHomeLon);
  TEST_ASSERT_FLOAT_WITHIN(0.5f, 111.2f, north1);

  // Due north / due south bearings.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, geo::bearingDeg(kHomeLat, kHomeLon, kHomeLat + 0.2f, kHomeLon));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, geo::bearingDeg(kHomeLat, kHomeLon, kHomeLat - 0.2f, kHomeLon));

  // Due east along a parallel: initial bearing is close to 90 deg, never above it.
  const float east = geo::bearingDeg(kHomeLat, kHomeLon, kHomeLat, kHomeLon + 0.2f);
  TEST_ASSERT_TRUE(east > 89.0f && east <= 90.0f);
}

void test_projection() {
  const geo::Point home = geo::projectKm(kHomeLat, kHomeLon, kHomeLat, kHomeLon, 50.0f, 100.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, home.x);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, home.y);

  // 10 km north is 1/5 of a 50 km radius, and north is up (negative y).
  const float lat10km = kHomeLat + 10.0f / 110.574f;
  const geo::Point north = geo::projectKm(lat10km, kHomeLon, kHomeLat, kHomeLon, 50.0f, 100.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, north.x);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, -20.0f, north.y);

  // A point 50 km due east lands on the +x edge of the ring.
  const float lonPerKm = 1.0f / (111.320f * cosf(kHomeLat * 0.0174532925f));
  const geo::Point east = geo::projectKm(kHomeLat, kHomeLon + 50.0f * lonPerKm, kHomeLat, kHomeLon, 50.0f, 100.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.05f, 100.0f, east.x);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, east.y);
}

void test_compass() {
  char out[3];
  struct Case { float deg; const char* want; };
  const Case cases[] = {{0, "N"}, {22, "N"}, {23, "NE"}, {45, "NE"}, {90, "E"}, {135, "SE"}, {180, "S"},
                        {225, "SW"}, {270, "W"}, {315, "NW"}, {337, "NW"}, {338, "N"}, {360, "N"}, {-10, "N"}};
  for (const Case& c : cases) {
    geo::compassPoint(c.deg, out);
    TEST_ASSERT_EQUAL_STRING(c.want, out);
  }
}

void test_valid_location() {
  TEST_ASSERT_TRUE(geo::validLocation(51.47f, -0.45f));
  TEST_ASSERT_TRUE(geo::validLocation(-33.9f, 151.2f));
  TEST_ASSERT_FALSE(geo::validLocation(0.0f, 0.0f));
  TEST_ASSERT_FALSE(geo::validLocation(90.1f, 0.0f));
  TEST_ASSERT_FALSE(geo::validLocation(0.0f, 180.1f));
  TEST_ASSERT_FALSE(geo::validLocation(NAN, 1.0f));
  TEST_ASSERT_FALSE(geo::validLocation(1.0f, INFINITY));
}

void test_url() {
  char url[160];
  buildAdsbUrl(url, sizeof(url), "https://opendata.adsb.fi/api/v3", 51.47f, -0.45f, 50.0f);
  TEST_ASSERT_EQUAL_STRING("https://opendata.adsb.fi/api/v3/lat/51.4700/lon/-0.4500/dist/27", url);

  buildAdsbUrl(url, sizeof(url), "https://x/v2", 1.0f, 2.0f, 0.1f);
  TEST_ASSERT_EQUAL_STRING("https://x/v2/lat/1.0000/lon/2.0000/dist/1", url);

  buildAdsbUrl(url, sizeof(url), "https://x/v2", 1.0f, 2.0f, 1000.0f);
  TEST_ASSERT_EQUAL_STRING("https://x/v2/lat/1.0000/lon/2.0000/dist/250", url);
}

void test_parse_feed() {
  std::vector<Aircraft> list;
  ParseStats stats;
  TEST_ASSERT_TRUE(parseAdsb(kFeed, strlen(kFeed), kHomeLat, kHomeLon, 50.0f, list, &stats));

  TEST_ASSERT_EQUAL_UINT(7, stats.inFeed);
  TEST_ASSERT_EQUAL_UINT(5, stats.kept);
  TEST_ASSERT_EQUAL_UINT(5, list.size());

  // Nearest-first order: 0.97, 2.93, 7.74, 7.86, 8.85 km.
  TEST_ASSERT_EQUAL_STRING("40838d", list[0].hex);
  TEST_ASSERT_EQUAL_STRING("425957", list[1].hex);
  TEST_ASSERT_EQUAL_STRING("a1b2c3", list[2].hex);
  TEST_ASSERT_EQUAL_STRING("4ca294", list[3].hex);
  TEST_ASSERT_EQUAL_STRING("d00d01", list[4].hex);
  for (size_t i = 1; i < list.size(); ++i) {
    TEST_ASSERT_TRUE(list[i - 1].distanceKm <= list[i].distanceKm);
  }

  // BAW676: full airborne record, padded callsign trimmed.
  const Aircraft& baw = list[0];
  TEST_ASSERT_EQUAL_STRING("BAW676", baw.callsign);
  TEST_ASSERT_EQUAL_STRING("G-TTSK", baw.reg);
  TEST_ASSERT_EQUAL_STRING("A20N", baw.type);
  TEST_ASSERT_EQUAL_STRING("4726", baw.squawk);
  TEST_ASSERT_EQUAL_STRING("A3", baw.category);
  TEST_ASSERT_TRUE(baw.hasAlt);
  TEST_ASSERT_FALSE(baw.onGround);
  TEST_ASSERT_EQUAL_FLOAT(-175.0f, baw.altFt);  // baro wins over geom
  TEST_ASSERT_EQUAL_FLOAT(128.0f, baw.gsKt);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 269.55f, baw.trackDeg);
  TEST_ASSERT_TRUE(baw.hasRate);
  TEST_ASSERT_EQUAL_INT(64, baw.baroRateFpm);
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 0.97f, baw.distanceKm);
  // Almost due north, a hair west: bearing wraps just below 360.
  TEST_ASSERT_TRUE(baw.bearingDeg < 2.0f || baw.bearingDeg > 358.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 358.3f, baw.bearingDeg);

  // SQUID32: ground vehicle, alt_baro "ground", no track, type "GND" dropped.
  const Aircraft& squid = list[1];
  TEST_ASSERT_EQUAL_STRING("SQUID32", squid.callsign);
  TEST_ASSERT_TRUE(squid.onGround);
  TEST_ASSERT_FALSE(squid.hasAlt);
  TEST_ASSERT_EQUAL_STRING("", squid.type);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, squid.trackDeg);
  TEST_ASSERT_FLOAT_WITHIN(0.2f, 2.93f, squid.distanceKm);

  // a1b2c3: no callsign -> hex fallback, alt_geom + true_heading used, no rate.
  const Aircraft& odd = list[2];
  TEST_ASSERT_EQUAL_STRING("A1B2C3", odd.callsign);
  TEST_ASSERT_EQUAL_STRING("a1b2c3", odd.hex);
  TEST_ASSERT_TRUE(odd.hasAlt);
  TEST_ASSERT_EQUAL_FLOAT(12500.0f, odd.altFt);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 45.0f, odd.trackDeg);
  TEST_ASSERT_FALSE(odd.hasRate);
  TEST_ASSERT_FLOAT_WITHIN(2.0f, 180.0f, odd.bearingDeg);

  // EIN836: cruising aircraft well inside range, with type description + operator.
  const Aircraft& ein = list[3];
  TEST_ASSERT_EQUAL_STRING("EIN836", ein.callsign);
  TEST_ASSERT_EQUAL_STRING("A320", ein.type);
  TEST_ASSERT_EQUAL_STRING("AIRBUS A-320", ein.desc);
  TEST_ASSERT_EQUAL_STRING("Aer Lingus", ein.ownOp);
  TEST_ASSERT_EQUAL_FLOAT(37000.0f, ein.altFt);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 99.02f, ein.trackDeg);
  TEST_ASSERT_FLOAT_WITHIN(3.0f, 260.0f, ein.bearingDeg);

  // Aircraft without desc/ownOp keep empty strings.
  TEST_ASSERT_EQUAL_STRING("", list[0].desc);
  TEST_ASSERT_EQUAL_STRING("", list[0].ownOp);
}

void test_parse_rejects_junk() {
  std::vector<Aircraft> list;
  const char* junk = "not json";
  TEST_ASSERT_FALSE(parseAdsb(junk, strlen(junk), kHomeLat, kHomeLon, 50.0f, list));
  const char* noAc = R"({"now":1,"total":0})";
  TEST_ASSERT_FALSE(parseAdsb(noAc, strlen(noAc), kHomeLat, kHomeLon, 50.0f, list));

  const char* empty = R"({"ac":[]})";
  TEST_ASSERT_TRUE(parseAdsb(empty, strlen(empty), kHomeLat, kHomeLon, 50.0f, list));
  TEST_ASSERT_EQUAL_UINT(0, list.size());

  TEST_ASSERT_FALSE(parseAdsb(nullptr, 0, kHomeLat, kHomeLon, 50.0f, list));
}

void test_range_filter() {
  std::vector<Aircraft> list;
  // With a 5 km range only BAW676 (0.97 km) and SQUID32 (2.93 km) remain.
  TEST_ASSERT_TRUE(parseAdsb(kFeed, strlen(kFeed), kHomeLat, kHomeLon, 5.0f, list));
  TEST_ASSERT_EQUAL_UINT(2, list.size());
  TEST_ASSERT_EQUAL_STRING("40838d", list[0].hex);
  TEST_ASSERT_EQUAL_STRING("425957", list[1].hex);
}

void test_altitude_band() {
  TEST_ASSERT_EQUAL_INT(0, altitudeBand(true, false, 0.0f));
  TEST_ASSERT_EQUAL_INT(1, altitudeBand(false, false, 0.0f));
  TEST_ASSERT_EQUAL_INT(1, altitudeBand(false, true, 4999.0f));
  TEST_ASSERT_EQUAL_INT(2, altitudeBand(false, true, 5000.0f));
  TEST_ASSERT_EQUAL_INT(2, altitudeBand(false, true, 14999.0f));
  TEST_ASSERT_EQUAL_INT(3, altitudeBand(false, true, 15000.0f));
  TEST_ASSERT_EQUAL_INT(3, altitudeBand(false, true, 29999.0f));
  TEST_ASSERT_EQUAL_INT(4, altitudeBand(false, true, 30000.0f));
  TEST_ASSERT_EQUAL_INT(4, altitudeBand(false, true, 45000.0f));
}

void test_find_by_hex() {
  std::vector<Aircraft> list;
  TEST_ASSERT_TRUE(parseAdsb(kFeed, strlen(kFeed), kHomeLat, kHomeLon, 50.0f, list));
  TEST_ASSERT_NOT_NULL(findByHex(list, "a1b2c3"));
  TEST_ASSERT_EQUAL_STRING("A1B2C3", findByHex(list, "a1b2c3")->callsign);
  TEST_ASSERT_NULL(findByHex(list, "ffffff"));
}

void test_settings() {
  settings::Values v;
  // Defaults: km, 5 s refresh, 50 km full scope.
  TEST_ASSERT_FALSE(v.miles);
  TEST_ASSERT_EQUAL_INT(settings::kDefaultRefreshIdx, v.refreshIdx);
  TEST_ASSERT_EQUAL_INT(settings::kDefaultRangeIdx, v.rangeIdx);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 50.0f, settings::rangeKm(v));
  TEST_ASSERT_EQUAL_UINT32(5000, settings::refreshMs(v));
  // Theme and weather units default to light, Celsius, km/h and mm.
  TEST_ASSERT_TRUE(v.light);
  TEST_ASSERT_FALSE(v.fahrenheit);
  TEST_ASSERT_FALSE(v.mph);
  TEST_ASSERT_FALSE(v.inches);

  // Same preset numbers in both units; miles convert to the km scope the feed/map use.
  v.rangeIdx = 1;  // 10
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 10.0f, settings::rangeKm(v));
  v.miles = true;
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 16.09344f, settings::rangeKm(v));
  v.rangeIdx = 3;  // 50 mi
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 80.4672f, settings::rangeKm(v));
  v.refreshIdx = 4;  // 1 min
  TEST_ASSERT_EQUAL_UINT32(60000, settings::refreshMs(v));

  // Out-of-range indices fall back to defaults (corrupt/older NVS).
  v.refreshIdx = 200;
  v.rangeIdx = 9;
  const settings::Values s = settings::sanitize(v);
  TEST_ASSERT_EQUAL_INT(settings::kDefaultRefreshIdx, s.refreshIdx);
  TEST_ASSERT_EQUAL_INT(settings::kDefaultRangeIdx, s.rangeIdx);
  TEST_ASSERT_TRUE(s.miles);

  // Staleness colours scale with the chosen refresh interval.
  TEST_ASSERT_EQUAL_INT(0, settings::ageLevel(10, 5));
  TEST_ASSERT_EQUAL_INT(1, settings::ageLevel(20, 5));
  TEST_ASSERT_EQUAL_INT(2, settings::ageLevel(40, 5));
  TEST_ASSERT_EQUAL_INT(0, settings::ageLevel(60, 60));
  TEST_ASSERT_EQUAL_INT(1, settings::ageLevel(200, 60));
  TEST_ASSERT_EQUAL_INT(2, settings::ageLevel(300, 60));
}

void test_timezone() {
  TEST_ASSERT_NOT_NULL(tzBlobData());
  struct Case {
    float lat, lon;
    const char* name;
    const char* posix;
  };
  const Case cases[] = {
      {51.8161f, -0.8130f, "Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"},
      {40.7128f, -74.0060f, "America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
      {28.6139f, 77.2090f, "Asia/Kolkata", "IST-5:30"},
      {-33.8688f, 151.2093f, "Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
      {-43.9535f, -176.5597f, "Pacific/Chatham", nullptr},
      {27.7172f, 85.3240f, "Asia/Kathmandu", "<+0545>-5:45"},
      {35.6762f, 139.6503f, "Asia/Tokyo", "JST-9"},
      {22.3193f, 114.1694f, "Asia/Hong_Kong", "HKT-8"},
  };
  for (const Case& c : cases) {
    const TimezoneHit h = tz::lookup(c.lat, c.lon);
    TEST_ASSERT_NOT_NULL_MESSAGE(h.name, c.name);
    TEST_ASSERT_EQUAL_STRING(c.name, h.name);
    if (c.posix) TEST_ASSERT_EQUAL_STRING(c.posix, h.posix);
  }
  // Mid-ocean: no zone; the caller falls back to UTC.
  const TimezoneHit ocean = tz::lookup(30.0f, -40.0f);
  TEST_ASSERT_NULL(ocean.name);
  TEST_ASSERT_NULL(ocean.posix);
}

struct MemorySink : roads::Sink {
  std::vector<uint8_t> data;
  bool erase(uint32_t size) override {
    data.assign(size, 0);
    return true;
  }
  bool write(uint32_t offset, const uint8_t* src, uint32_t len) override {
    if ((offset & 3u) || (len & 3u) || offset + len > data.size()) return false;
    std::memcpy(data.data() + offset, src, len);
    return true;
  }
};

void test_roads_codec() {
  using namespace roads;
  uint8_t buf[64];
  uint8_t* p = buf;
  putVarint(p, 0);
  putVarint(p, 127);
  putVarint(p, 128);
  putVarint(p, 0x12345678u);
  putVarintZz(p, -123456);
  putVarintZz(p, 1800000);
  const uint8_t* q = buf;
  TEST_ASSERT_EQUAL_UINT32(0, getVarint(q));
  TEST_ASSERT_EQUAL_UINT32(127, getVarint(q));
  TEST_ASSERT_EQUAL_UINT32(128, getVarint(q));
  TEST_ASSERT_EQUAL_UINT32(0x12345678u, getVarint(q));
  TEST_ASSERT_EQUAL_INT32(-123456, getVarintZz(q));
  TEST_ASSERT_EQUAL_INT32(1800000, getVarintZz(q));
  TEST_ASSERT_EQUAL_PTR(buf + 16, q);

  // Near-collinear points are dropped; the single bend survives.
  GeoPoint line[] = {{51.0f, -0.8f}, {51.001f, -0.7995f}, {51.002f, -0.799f}, {51.02f, -0.78f}};
  GeoPoint simp[8];
  const size_t kept = simplifyPath(line, 4, 0.28f, simp, 8);
  TEST_ASSERT_EQUAL_UINT(2, kept);
  TEST_ASSERT_FLOAT_WITHIN(1e-5f, 51.0f, simp[0].lat);
  TEST_ASSERT_FLOAT_WITHIN(1e-5f, 51.02f, simp[1].lat);

  // Way record round trip.
  GeoPoint pts[] = {{51.8161f, -0.8130f}, {51.8200f, -0.8000f}, {51.8300f, -0.7900f}};
  uint8_t rec[64];
  const size_t rl = encodeWay(1, pts, 3, rec, sizeof(rec));
  TEST_ASSERT_GREATER_THAN(0, static_cast<int>(rl));
  uint8_t cls = 255;
  QPoint qp[4];
  size_t cnt = 0;
  const uint8_t* np = decodeWay(rec, rec + rl, cls, qp, 4, cnt);
  TEST_ASSERT_EQUAL_PTR(rec + rl, np);
  TEST_ASSERT_EQUAL_UINT8(1, cls);
  TEST_ASSERT_EQUAL_UINT(3, cnt);
  TEST_ASSERT_EQUAL_INT32(518161, qp[0].lat);
  TEST_ASSERT_EQUAL_INT32(-8130, qp[0].lon);
  TEST_ASSERT_EQUAL_INT32(518200, qp[1].lat);
  TEST_ASSERT_EQUAL_INT32(-8000, qp[1].lon);
  TEST_ASSERT_EQUAL_INT32(518300, qp[2].lat);
  TEST_ASSERT_EQUAL_INT32(-7900, qp[2].lon);

  // Blob writer: 5 ways with 2 ways per chunk gives 3 chunks.
  MemorySink sink;
  Writer w(sink, 16384, 51.8161f, -0.8130f, 50.0f, 2);
  TEST_ASSERT_TRUE(w.begin());
  for (int i = 0; i < 5; ++i) {
    GeoPoint way[3] = {{51.80f + i * 0.01f, -0.82f}, {51.805f + i * 0.01f, -0.81f}, {51.81f + i * 0.01f, -0.80f}};
    TEST_ASSERT_TRUE(w.addWay(i % 2 == 0 ? 0 : 1, way, 3));
  }
  TEST_ASSERT_TRUE(w.finish());
  TEST_ASSERT_FALSE(w.failed());
  TEST_ASSERT_FALSE(w.truncated());
  TEST_ASSERT_EQUAL_UINT32(5, w.wayCount());
  TEST_ASSERT_EQUAL_UINT32(3, w.chunkCount());
  Header h;
  TEST_ASSERT_TRUE(decodeHeader(sink.data.data(), sink.data.size(), h));
  TEST_ASSERT_EQUAL_UINT8(0, h.flags);
  TEST_ASSERT_EQUAL_UINT16(2, h.chunkWays);
  TEST_ASSERT_EQUAL_INT32(5181610, h.centerLatE5);
  TEST_ASSERT_EQUAL_INT32(-81300, h.centerLonE5);
  TEST_ASSERT_EQUAL_UINT16(500, h.radiusKm10);
  TEST_ASSERT_EQUAL_UINT32(5, h.wayCount);
  TEST_ASSERT_EQUAL_UINT32(3, h.chunkCount);
  TEST_ASSERT_EQUAL_UINT32(w.totalBytes(), h.totalBytes);
  TEST_ASSERT_TRUE(h.totalBytes <= sink.data.size());
  int waysFound = 0;
  for (uint32_t c = 0; c < h.chunkCount; ++c) {
    const ChunkEntry ce = decodeChunk(sink.data.data() + 48 + c * 16);
    TEST_ASSERT_TRUE(ce.offset >= h.dataOffset);
    TEST_ASSERT_TRUE(ce.offset + ce.byteLen <= h.totalBytes);
    TEST_ASSERT_TRUE(ce.minLat100 <= ce.maxLat100 && ce.minLon100 <= ce.maxLon100);
    const uint8_t* rp = sink.data.data() + ce.offset;
    const uint8_t* re = rp + ce.byteLen;
    while (rp < re) {
      uint8_t c2 = 255;
      QPoint pts2[8];
      size_t n2 = 0;
      rp = decodeWay(rp, re, c2, pts2, 8, n2);
      TEST_ASSERT_NOT_NULL(rp);
      TEST_ASSERT_TRUE(n2 >= 2);
      waysFound++;
    }
  }
  TEST_ASSERT_EQUAL_INT(5, waysFound);

  // Chunk tails are padded to 4 bytes so aligned sinks (flash writes) accept them even when a
  // way record has an odd length (one way per chunk here).
  MemorySink alignedSink;
  Writer w3(alignedSink, 16384, 51.8f, -0.8f, 5.0f, 1);
  TEST_ASSERT_TRUE(w3.begin());
  for (int i = 0; i < 7; ++i) {
    GeoPoint way[2] = {{51.80f + i * 0.001f, -0.82f}, {51.81f + i * 0.001f, -0.81f}};
    TEST_ASSERT_TRUE(w3.addWay(1, way, 2));
  }
  TEST_ASSERT_TRUE(w3.finish());
  TEST_ASSERT_FALSE(w3.failed());
  TEST_ASSERT_EQUAL_UINT32(7, w3.wayCount());
  TEST_ASSERT_EQUAL_UINT32(7, w3.chunkCount());
  Header h3;
  TEST_ASSERT_TRUE(decodeHeader(alignedSink.data.data(), alignedSink.data.size(), h3));
  TEST_ASSERT_EQUAL_UINT32(7, h3.wayCount);

  // Tiny partition: ways that do not fit are dropped and the blob is flagged truncated.
  MemorySink small;
  Writer w2(small, 8192 + 48, 51.8f, -0.8f, 10.0f, 256);
  TEST_ASSERT_TRUE(w2.begin());
  bool stopped = false;
  for (int i = 0; i < 20 && !stopped; ++i) {
    GeoPoint way[3] = {{51.80f + i * 0.01f, -0.82f}, {51.805f + i * 0.01f, -0.81f}, {51.81f + i * 0.01f, -0.80f}};
    if (!w2.addWay(1, way, 3)) stopped = true;
  }
  TEST_ASSERT_TRUE(stopped);
  TEST_ASSERT_TRUE(w2.truncated());
  TEST_ASSERT_TRUE(w2.finish());
  Header h2;
  TEST_ASSERT_TRUE(decodeHeader(small.data.data(), small.data.size(), h2));
  TEST_ASSERT_TRUE((h2.flags & kFlagTruncated) != 0);
  TEST_ASSERT_TRUE(h2.wayCount > 0 && h2.wayCount < 20);
  TEST_ASSERT_TRUE(h2.totalBytes <= small.data.size());
}

struct ParsedWay {
  uint8_t cls;
  std::vector<std::pair<float, float>> pts;
};
struct ParseCtx {
  std::vector<ParsedWay> ways;
};
static void collectWay(void* ctx, uint8_t cls, roads::GeoPoint* pts, size_t n) {
  ParseCtx* c = static_cast<ParseCtx*>(ctx);
  ParsedWay w;
  w.cls = cls;
  for (size_t i = 0; i < n; ++i) w.pts.push_back({pts[i].lat, pts[i].lon});
  c->ways.push_back(w);
}

const char* const kOverpassFixture = R"JSON({
  "version": 0.6,
  "generator": "Overpass API",
  "osm3s": {"timestamp_osm_base": "2026-12-28T07:00:00Z", "copyright": "The data included in this document is from www.openstreetmap.org. The data is made available under ODbL."},
  "elements": [
    {"type":"way","id":1,"geometry":{"type":"LineString","coordinates":[[-0.8758276,51.8023197],[-0.8763882,51.8022592],[-0.8770767,51.8021585]]},"tags":{"highway":"trunk"}},
    {"type":"way","id":2,"geometry":{"type":"LineString","coordinates":[[-0.8,51.8],[-0.81,51.81]]},"tags":{"highway":"primary"}},
    {"type":"way","id":3,"geometry":{"type":"LineString","coordinates":[[-0.8,51.8],[-0.81,51.81]]},"tags":{"highway":"residential"}},
    {"type":"way","id":4,"geometry":{"type":"LineString","coordinates":[[-0.8,51.8],[-0.81,51.81]]}},
    {"type":"way","id":5,"tags":{"highway":"motorway"},"geometry":{"type":"LineString","coordinates":[[-0.7,51.7],[-0.71,51.71],[-0.72,51.72]]}},
    {"type":"way","id":6,"bounds":{"minlat":51.0,"minlon":-1.0,"maxlat":51.1,"maxlon":-0.9},"geometry":{"type":"LineString","coordinates":[[-0.6,51.6],[-0.61,51.61]]},"tags":{"highway":"primary","name":"A \"quoted\" road"}}
  ]
})JSON";

void test_overpass_parser() {
  // One byte at a time exercises every chunk boundary.
  ParseCtx ctx;
  OverpassParser p(&collectWay, &ctx);
  const size_t len = std::strlen(kOverpassFixture);
  for (size_t i = 0; i < len; ++i) p.feed(kOverpassFixture + i, 1);
  TEST_ASSERT_TRUE(p.finish());
  TEST_ASSERT_EQUAL_UINT32(4, p.waysEmitted());
  TEST_ASSERT_EQUAL_UINT(4, ctx.ways.size());
  TEST_ASSERT_EQUAL_UINT8(0, ctx.ways[0].cls);
  TEST_ASSERT_EQUAL_UINT(3, ctx.ways[0].pts.size());
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 51.8023197f, ctx.ways[0].pts[0].first);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, -0.8758276f, ctx.ways[0].pts[0].second);
  TEST_ASSERT_EQUAL_UINT8(1, ctx.ways[1].cls);
  TEST_ASSERT_EQUAL_UINT(2, ctx.ways[1].pts.size());
  TEST_ASSERT_EQUAL_UINT8(0, ctx.ways[2].cls);  // tags before geometry
  TEST_ASSERT_EQUAL_UINT(3, ctx.ways[2].pts.size());
  TEST_ASSERT_EQUAL_UINT8(1, ctx.ways[3].cls);  // extra bounds object + escaped string
  TEST_ASSERT_EQUAL_UINT(2, ctx.ways[3].pts.size());

  // Whole document in one feed gives the same result.
  ParseCtx ctx2;
  OverpassParser p2(&collectWay, &ctx2);
  p2.feed(kOverpassFixture, len);
  TEST_ASSERT_TRUE(p2.finish());
  TEST_ASSERT_EQUAL_UINT(4, ctx2.ways.size());

  // Truncated document (e.g. connection dropped mid-response) is not accepted as complete.
  ParseCtx ctx3;
  OverpassParser p3(&collectWay, &ctx3);
  p3.feed(kOverpassFixture, len / 2);
  TEST_ASSERT_FALSE(p3.finish());
  TEST_ASSERT_TRUE(ctx3.ways.size() <= 4);
}

const char* const kWeatherFixture = R"JSON({
  "latitude": 51.816, "longitude": -0.813, "utc_offset_seconds": 0, "timezone": "Europe/London",
  "current": {"time":"2026-12-28T12:15","interval":900,"temperature_2m":7.4,"relative_humidity_2m":86,
              "apparent_temperature":5.1,"is_day":1,"precipitation":0.2,"weather_code":3,
              "wind_speed_10m":14.8,"wind_direction_10m":225},
  "hourly": {
    "time": ["2026-12-28T10:00","2026-12-28T11:00","2026-12-28T12:00","2026-12-28T13:00",
             "2026-12-28T14:00","2026-12-28T15:00","2026-12-28T16:00"],
    "temperature_2m": [5.0,6.1,7.4,8.2,8.6,8.0,7.1],
    "weather_code": [3,3,3,61,61,80,3],
    "precipitation_probability": [10,20,30,55,70,40,15],
    "is_day": [1,1,1,1,1,1,0]
  },
  "daily": {"time":["2026-12-28","2026-12-29"],"temperature_2m_max":[9.3,8.9],
            "temperature_2m_min":[2.1,1.4],"sunrise":["2026-12-28T08:08","2026-12-29T08:09"],
            "sunset":["2026-12-28T16:01","2026-12-29T16:02"]}
})JSON";

void test_weather() {
  using namespace weather;
  char url[600];
  buildUrl(url, sizeof(url), 51.8161f, -0.8130f);
  TEST_ASSERT_NOT_NULL(strstr(url, "api.open-meteo.com/v1/forecast"));
  TEST_ASSERT_NOT_NULL(strstr(url, "latitude=51.8161"));
  TEST_ASSERT_NOT_NULL(strstr(url, "longitude=-0.8130"));
  TEST_ASSERT_NOT_NULL(strstr(url, "forecast_days=2"));
  TEST_ASSERT_NOT_NULL(strstr(url, "timezone=auto"));

  Data d;
  TEST_ASSERT_TRUE(parse(kWeatherFixture, strlen(kWeatherFixture), d));
  TEST_ASSERT_TRUE(d.valid);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 7.4f, d.tempC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 5.1f, d.feelsC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 86.0f, d.humidity);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, d.rainMm);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 14.8f, d.windKmh);
  TEST_ASSERT_EQUAL_INT(225, d.windDirDeg);
  TEST_ASSERT_EQUAL_INT(3, d.code);
  TEST_ASSERT_TRUE(d.isDay);
  TEST_ASSERT_EQUAL_INT(12, d.updatedH);
  TEST_ASSERT_EQUAL_INT(15, d.updatedM);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 9.3f, d.maxC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.1f, d.minC);
  TEST_ASSERT_EQUAL_INT(8, d.sunriseH);
  TEST_ASSERT_EQUAL_INT(8, d.sunriseM);
  TEST_ASSERT_EQUAL_INT(16, d.sunsetH);
  TEST_ASSERT_EQUAL_INT(1, d.sunsetM);
  TEST_ASSERT_EQUAL_UINT8(3, d.hours);
  TEST_ASSERT_EQUAL_UINT8(13, d.hour[0]);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.2f, d.hourTempC[0]);
  TEST_ASSERT_EQUAL_INT(61, d.hourCode[0]);
  TEST_ASSERT_EQUAL_UINT8(14, d.hour[1]);
  TEST_ASSERT_EQUAL_UINT8(15, d.hour[2]);
  TEST_ASSERT_TRUE(d.hourIsDay[2]);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 70.0f, d.rainProb);

  // Bad input is rejected and clears the result.
  TEST_ASSERT_FALSE(parse("not json", 8, d));
  TEST_ASSERT_FALSE(d.valid);
  TEST_ASSERT_FALSE(parse("{}", 2, d));

  // WMO code mapping.
  TEST_ASSERT_EQUAL_STRING("Overcast", conditionText(3));
  TEST_ASSERT_EQUAL_STRING("Rain showers", conditionText(80));
  TEST_ASSERT_EQUAL_STRING("Thunderstorm, hail", conditionText(99));
  TEST_ASSERT_EQUAL_INT(kClearDay, iconFor(0, true));
  TEST_ASSERT_EQUAL_INT(kClearNight, iconFor(0, false));
  TEST_ASSERT_EQUAL_INT(kPartlyDay, iconFor(2, true));
  TEST_ASSERT_EQUAL_INT(kPartlyNight, iconFor(2, false));
  TEST_ASSERT_EQUAL_INT(kCloud, iconFor(3, true));
  TEST_ASSERT_EQUAL_INT(kFog, iconFor(45, true));
  TEST_ASSERT_EQUAL_INT(kDrizzle, iconFor(53, true));
  TEST_ASSERT_EQUAL_INT(kRain, iconFor(63, true));
  TEST_ASSERT_EQUAL_INT(kSnow, iconFor(73, true));
  TEST_ASSERT_EQUAL_INT(kStorm, iconFor(95, true));
  char dir[3];
  windDirText(225, dir);
  TEST_ASSERT_EQUAL_STRING("SW", dir);
  windDirText(350, dir);
  TEST_ASSERT_EQUAL_STRING("N", dir);

  // Unit conversions for the independent weather unit settings.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 32.0f, toFahrenheit(0.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 212.0f, toFahrenheit(100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -40.0f, toFahrenheit(-40.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 62.14f, toMph(100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, toInches(25.4f));
}

void test_places() {
  // Synthetic map blob with two places in section 5 (16-byte entries + names block).
  std::vector<uint8_t> blob(72 + 32 + 16, 0);
  auto put32 = [&](size_t off, uint32_t v) {
    blob[off] = v & 0xFF;
    blob[off + 1] = (v >> 8) & 0xFF;
    blob[off + 2] = (v >> 16) & 0xFF;
    blob[off + 3] = (v >> 24) & 0xFF;
  };
  const uint32_t count = 2, offset = 72;
  put32(8 + 5 * 8, count);
  put32(12 + 5 * 8, offset);
  auto putPlace = [&](int i, float lat, float lon, uint32_t nameOff, uint16_t popK) {
    const size_t e = offset + i * 16;
    put32(e, static_cast<uint32_t>(static_cast<int32_t>(lroundf(lat * 10000.0f))));
    put32(e + 4, static_cast<uint32_t>(static_cast<int32_t>(lroundf(lon * 10000.0f))));
    put32(e + 8, nameOff);
    blob[e + 12] = popK & 0xFF;
    blob[e + 13] = popK >> 8;
  };
  putPlace(0, 51.8161f, -0.8130f, 0, 60);       // Aylesbury
  putPlace(1, 51.7900f, -0.6600f, 10, 12);      // Tring
  memcpy(blob.data() + offset + 32, "Aylesbury", 10);
  memcpy(blob.data() + offset + 32 + 10, "Tring", 6);

  float dist = 0.0f;
  const char* near = nearestPlaceName(blob.data(), blob.size(), 51.80f, -0.80f, 25.0f, &dist);
  TEST_ASSERT_NOT_NULL(near);
  TEST_ASSERT_EQUAL_STRING("Aylesbury", near);
  TEST_ASSERT_TRUE(dist > 1.0f && dist < 4.0f);
  TEST_ASSERT_EQUAL_STRING("Tring", nearestPlaceName(blob.data(), blob.size(), 51.79f, -0.67f, 10.0f));
  TEST_ASSERT_NULL(nearestPlaceName(blob.data(), blob.size(), 51.80f, -0.80f, 1.0f));
  TEST_ASSERT_NULL(nearestPlaceName(nullptr, 0, 51.8f, -0.8f, 25.0f));

  // Real generated map blob: Aylesbury's own coordinates resolve to a nearby place name.
  FILE* f = fopen("src/map_data.bin", "rb");
  TEST_ASSERT_NOT_NULL(f);
  fseek(f, 0, SEEK_END);
  const long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  std::vector<uint8_t> real(static_cast<size_t>(n));
  TEST_ASSERT_EQUAL_UINT(real.size(), fread(real.data(), 1, real.size(), f));
  fclose(f);
  float realDist = 0.0f;
  const char* realName = nearestPlaceName(real.data(), real.size(), 51.8161f, -0.8130f, 25.0f, &realDist);
  TEST_ASSERT_NOT_NULL(realName);
  TEST_ASSERT_TRUE(realDist >= 0.0f && realDist <= 25.0f);
  TEST_ASSERT_TRUE(strlen(realName) > 0);
}

}  // namespace

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_distance_and_bearing);
  RUN_TEST(test_projection);
  RUN_TEST(test_compass);
  RUN_TEST(test_valid_location);
  RUN_TEST(test_url);
  RUN_TEST(test_parse_feed);
  RUN_TEST(test_parse_rejects_junk);
  RUN_TEST(test_range_filter);
  RUN_TEST(test_altitude_band);
  RUN_TEST(test_find_by_hex);
  RUN_TEST(test_settings);
  RUN_TEST(test_timezone);
  RUN_TEST(test_roads_codec);
  RUN_TEST(test_overpass_parser);
  RUN_TEST(test_weather);
  RUN_TEST(test_places);
  return UNITY_END();
}
