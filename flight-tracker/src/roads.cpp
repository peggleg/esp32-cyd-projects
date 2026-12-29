#include "roads.h"

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <esp_partition.h>

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "overpass.h"
#include "roadcodec.h"

namespace roads {
namespace {

constexpr const char* kHost = "overpass-api.de";
constexpr const char* kPath = "/api/interpreter";
constexpr uint32_t kHeaderIdleMs = 60000;  // Overpass may think for a while before replying
constexpr uint32_t kBodyIdleMs = 30000;    // stall timeout once the body is streaming
constexpr uint32_t kOverallMs = 300000;    // five minute cap for one fetch
constexpr uint32_t kProgressEveryBytes = 4096;
constexpr uint8_t kRoadsSubtype = 0x40;

// ---- flash partition + mapping -------------------------------------------------------------

const esp_partition_t* g_part = nullptr;
bool g_partSearched = false;
const uint8_t* g_mapped = nullptr;
size_t g_mappedSize = 0;
spi_flash_mmap_handle_t g_mmap = 0;
bool g_mapTried = false;

const esp_partition_t* partition() {
  if (!g_partSearched) {
    g_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, static_cast<esp_partition_subtype_t>(kRoadsSubtype),
                                      "roads");
    g_partSearched = true;
  }
  return g_part;
}

void unmap() {
  if (g_mapped) {
    spi_flash_munmap(g_mmap);
    g_mapped = nullptr;
    g_mappedSize = 0;
    g_mmap = 0;
  }
}

void remap() {
  unmap();
  g_mapTried = true;
  const esp_partition_t* p = partition();
  if (!p) return;
  const void* ptr = nullptr;
  if (esp_partition_mmap(p, 0, p->size, SPI_FLASH_MMAP_DATA, &ptr, &g_mmap) != ESP_OK) return;
  Header h;
  if (!decodeHeader(static_cast<const uint8_t*>(ptr), p->size, h)) {
    spi_flash_munmap(g_mmap);
    g_mmap = 0;
    return;
  }
  g_mapped = static_cast<const uint8_t*>(ptr);
  g_mappedSize = h.totalBytes;
}

bool header(Header& h) {
  const uint8_t* b = blob();
  return b && decodeHeader(b, blobSize(), h);
}

bool centreMatches(const Header& h, float lat, float lon) {
  return fabsf(lat - static_cast<float>(h.centerLatE5) / 100000.0f) <= 0.01f &&
         fabsf(lon - static_cast<float>(h.centerLonE5) / 100000.0f) <= 0.01f;
}

// ---- flash sink ----------------------------------------------------------------------------

class PartitionSink : public Sink {
 public:
  explicit PartitionSink(const esp_partition_t* p) : p_(p) {}
  bool erase(uint32_t size) override { return esp_partition_erase_range(p_, 0, size) == ESP_OK; }
  bool write(uint32_t offset, const uint8_t* data, uint32_t len) override {
    return esp_partition_write(p_, offset, data, len) == ESP_OK;
  }

 private:
  const esp_partition_t* p_;
};

// ---- HTTP response reader ------------------------------------------------------------------

struct ResponseReader {
  WiFiClientSecure* c = nullptr;
  uint8_t buf[512];
  size_t len = 0;
  size_t pos = 0;
  bool timedOut = false;
  uint32_t idleMs = kHeaderIdleMs;

  bool fill() {
    if (pos < len) return true;
    pos = len = 0;
    const uint32_t start = millis();
    for (;;) {
      const int avail = c->available();
      if (avail > 0) {
        const size_t want = static_cast<size_t>(avail) < sizeof(buf) ? static_cast<size_t>(avail) : sizeof(buf);
        const int n = c->read(buf, want);
        if (n > 0) {
          len = static_cast<size_t>(n);
          pos = 0;
          return true;
        }
      }
      if (!c->connected() && c->available() == 0) {
        timedOut = false;
        return false;
      }
      if (static_cast<uint32_t>(millis() - start) >= idleMs) {
        timedOut = true;
        return false;
      }
      delay(2);
    }
  }

  size_t readUpTo(uint8_t* out, size_t n) {
    size_t got = 0;
    while (got < n) {
      if (pos >= len && !fill()) break;
      size_t take = len - pos;
      if (take > n - got) take = n - got;
      memcpy(out + got, buf + pos, take);
      pos += take;
      got += take;
    }
    return got;
  }

  // One line without its CR/LF terminator; false on timeout/eof before the terminator.
  bool readLine(char* out, size_t cap) {
    size_t n = 0;
    for (;;) {
      if (pos >= len && !fill()) return false;
      const char ch = static_cast<char>(buf[pos++]);
      if (ch == '\n') {
        if (n > 0 && out[n - 1] == '\r') n--;
        out[n] = 0;
        return true;
      }
      if (n + 1 < cap) out[n++] = ch;
    }
  }
};

bool startsWithNoCase(const char* s, const char* prefix) {
  while (*prefix) {
    if (tolower(static_cast<unsigned char>(*s++)) != tolower(static_cast<unsigned char>(*prefix++))) return false;
  }
  return true;
}

bool containsNoCase(const char* s, const char* needle) {
  const size_t n = strlen(needle);
  for (; *s; ++s) {
    size_t i = 0;
    while (i < n && tolower(static_cast<unsigned char>(s[i])) == tolower(static_cast<unsigned char>(needle[i]))) ++i;
    if (i == n) return true;
  }
  return false;
}

void urlEncode(const char* s, String& out) {
  static const char kHex[] = "0123456789ABCDEF";
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p; ++p) {
    const unsigned char c = *p;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += kHex[c >> 4];
      out += kHex[c & 0x0F];
    }
  }
}

void buildQuery(char* out, size_t len, float lat, float lon, float radiusKm) {
  const long meters = lroundf(radiusKm * 1000.0f);
  snprintf(out, len,
           "[out:json][timeout:120];way[\"highway\"~\"^(motorway|trunk|primary)$\"]"
           "(around:%ld,%.5f,%.5f);convert way ::geom=geom(),highway=t[\"highway\"];out geom qt;",
           meters, static_cast<double>(lat), static_cast<double>(lon));
}

struct WaySink {
  Writer* writer = nullptr;
  uint32_t seen = 0;
  bool full = false;
};

void onWay(void* ctx, uint8_t cls, GeoPoint* pts, size_t n) {
  WaySink* s = static_cast<WaySink*>(ctx);
  if (s->full) return;
  s->seen++;
  if (!s->writer->addWay(cls, pts, n)) s->full = true;
}

}  // namespace

const uint8_t* blob() {
  if (!g_mapTried) remap();
  return g_mapped;
}

size_t blobSize() { return g_mappedSize; }

bool coversLocation(float lat, float lon) {
  Header h;
  return header(h) && centreMatches(h, lat, lon);
}

bool matches(float lat, float lon, float radiusKm) {
  Header h;
  return header(h) && centreMatches(h, lat, lon) &&
         h.radiusKm10 + 1 >= static_cast<int>(lroundf(radiusKm * 10.0f));
}

bool statusText(float lat, float lon, float needRadiusKm, char* out, size_t outLen) {
  Header h;
  if (!header(h)) {
    snprintf(out, outLen, "OSM roads: not downloaded - tap ROADS");
    return true;
  }
  const float storedKm = static_cast<float>(h.radiusKm10) / 10.0f;
  const unsigned kb = static_cast<unsigned>(h.totalBytes / 1024u);
  if (!centreMatches(h, lat, lon)) {
    snprintf(out, outLen, "OSM roads: for another location - tap ROADS");
    return true;
  }
  if (h.radiusKm10 + 1 < static_cast<int>(lroundf(needRadiusKm * 10.0f))) {
    snprintf(out, outLen, "OSM roads: %g km only - tap ROADS to update", storedKm);
    return true;
  }
  if ((h.flags & kFlagTruncated) != 0) {
    snprintf(out, outLen, "OSM roads: %g km, %u ways, %u KB (partial)", storedKm, static_cast<unsigned>(h.wayCount),
             kb);
    return true;
  }
  snprintf(out, outLen, "OSM roads: %g km, %u ways, %u KB", storedKm, static_cast<unsigned>(h.wayCount), kb);
  return false;
}

const char* errorText(FetchError error, int httpCode, char* out, size_t outLen) {
  switch (error) {
    case FetchError::None:
      snprintf(out, outLen, "ok");
      break;
    case FetchError::NoPartition:
      snprintf(out, outLen, "Roads partition missing (reflash the firmware)");
      break;
    case FetchError::Connect:
      snprintf(out, outLen, "Could not reach Overpass");
      break;
    case FetchError::Http:
      if (httpCode == 429) snprintf(out, outLen, "Overpass busy (HTTP 429)");
      else snprintf(out, outLen, "Overpass returned HTTP %d", httpCode);
      break;
    case FetchError::Timeout:
      snprintf(out, outLen, "Overpass timed out");
      break;
    case FetchError::Parser:
      snprintf(out, outLen, "Incomplete response from Overpass");
      break;
    case FetchError::Storage:
      snprintf(out, outLen, "Flash write failed");
      break;
  }
  return out;
}

FetchResult fetch(float lat, float lon, float radiusKm, ProgressFn progress, void* ctx) {
  FetchResult res;
  const uint32_t t0 = millis();
  const esp_partition_t* part = partition();
  if (!part) {
    res.error = FetchError::NoPartition;
    return res;
  }
  if (radiusKm > kMaxFetchRadiusKm) radiusKm = kMaxFetchRadiusKm;
  if (radiusKm < 1.0f) radiusKm = 1.0f;

  char query[256];
  buildQuery(query, sizeof(query), lat, lon, radiusKm);
  String body = "data=";
  urlEncode(query, body);

  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(10);
  if (!client.connect(kHost, 443, 10000)) {
    res.error = FetchError::Connect;
    res.elapsedMs = millis() - t0;
    return res;
  }
  client.print("POST ");
  client.print(kPath);
  client.print(" HTTP/1.1\r\nHost: ");
  client.print(kHost);
  client.print("\r\nUser-Agent: cyd-radar/1.0\r\nAccept: application/json\r\n");
  client.print("Content-Type: application/x-www-form-urlencoded\r\nContent-Length: ");
  client.print(body.length());
  client.print("\r\nConnection: close\r\n\r\n");
  client.print(body);
  body = String();

  ResponseReader rd;
  rd.c = &client;
  rd.idleMs = kHeaderIdleMs;
  char line[160];
  if (!rd.readLine(line, sizeof(line))) {
    res.error = rd.timedOut ? FetchError::Timeout : FetchError::Connect;
    res.elapsedMs = millis() - t0;
    client.stop();
    return res;
  }
  int status = 0;
  if (sscanf(line, "HTTP/%*d.%*d %d", &status) != 1) status = 0;
  bool chunked = false;
  long contentLength = -1;
  while (rd.readLine(line, sizeof(line)) && line[0] != 0) {
    if (startsWithNoCase(line, "transfer-encoding:") && containsNoCase(line, "chunked")) chunked = true;
    else if (startsWithNoCase(line, "content-length:")) contentLength = strtol(line + 15, nullptr, 10);
  }
  if (status != 200) {
    res.error = FetchError::Http;
    res.httpCode = status;
    res.elapsedMs = millis() - t0;
    client.stop();
    return res;
  }

  unmap();  // the partition is about to be erased
  PartitionSink sink(part);
  Writer* writer = new Writer(sink, part->size, lat, lon, radiusKm);
  WaySink waySink;
  waySink.writer = writer;
  OverpassParser* parser = new OverpassParser(&onWay, &waySink);
  auto failWith = [&](FetchError e) -> FetchResult {
    res.ok = false;
    res.error = e;
    res.elapsedMs = millis() - t0;
    delete parser;
    delete writer;
    client.stop();
    return res;
  };
  if (!writer->begin()) return failWith(FetchError::Storage);
  if (progress) progress(ctx, 0, 0);

  uint32_t lastReport = 0;
  auto consume = [&](const uint8_t* data, size_t n) {
    parser->feed(reinterpret_cast<const char*>(data), n);
    res.bytesRead += static_cast<uint32_t>(n);
    if (progress && res.bytesRead - lastReport >= kProgressEveryBytes && !waySink.full) {
      lastReport = res.bytesRead;
      progress(ctx, res.bytesRead, writer->wayCount());
    }
  };

  uint8_t block[512];
  bool stopEarly = false;
  rd.idleMs = kBodyIdleMs;
  if (chunked) {
    while (!stopEarly) {
      if (static_cast<uint32_t>(millis() - t0) > kOverallMs) return failWith(FetchError::Timeout);
      if (!rd.readLine(line, sizeof(line))) return failWith(rd.timedOut ? FetchError::Timeout : FetchError::Parser);
      char* s = line;
      while (*s == ' ' || *s == '\t') s++;
      for (char* c = s; *c; ++c) {
        if (*c == ';' || *c == ' ' || *c == '\t') {
          *c = 0;
          break;
        }
      }
      char* endp = nullptr;
      const unsigned long chunk = strtoul(s, &endp, 16);
      if (endp == s) return failWith(FetchError::Parser);
      if (chunk == 0) {
        while (rd.readLine(line, sizeof(line)) && line[0] != 0) {
        }
        break;
      }
      unsigned long remaining = chunk;
      while (remaining > 0) {
        const size_t want = remaining > sizeof(block) ? sizeof(block) : static_cast<size_t>(remaining);
        const size_t got = rd.readUpTo(block, want);
        if (got == 0) return failWith(rd.timedOut ? FetchError::Timeout : FetchError::Parser);
        consume(block, got);
        remaining -= got;
        if (waySink.full) {
          stopEarly = true;
          break;
        }
      }
      if (!stopEarly && !rd.readLine(line, sizeof(line))) {
        return failWith(rd.timedOut ? FetchError::Timeout : FetchError::Parser);
      }
    }
  } else if (contentLength >= 0) {
    long remaining = contentLength;
    while (remaining > 0 && !stopEarly) {
      if (static_cast<uint32_t>(millis() - t0) > kOverallMs) return failWith(FetchError::Timeout);
      const size_t want = remaining > static_cast<long>(sizeof(block)) ? sizeof(block) : static_cast<size_t>(remaining);
      const size_t got = rd.readUpTo(block, want);
      if (got == 0) return failWith(rd.timedOut ? FetchError::Timeout : FetchError::Parser);
      consume(block, got);
      remaining -= static_cast<long>(got);
      if (waySink.full) stopEarly = true;
    }
  } else {
    for (;;) {
      if (static_cast<uint32_t>(millis() - t0) > kOverallMs) return failWith(FetchError::Timeout);
      const size_t got = rd.readUpTo(block, sizeof(block));
      if (got == 0) {
        if (rd.timedOut) return failWith(FetchError::Timeout);
        break;
      }
      consume(block, got);
      if (waySink.full) {
        stopEarly = true;
        break;
      }
    }
  }

  if (writer->failed()) return failWith(FetchError::Storage);
  if (stopEarly) {
    if (!writer->truncated()) return failWith(FetchError::Storage);
  } else if (!parser->finish()) {
    return failWith(FetchError::Parser);
  }
  const uint32_t storedWays = writer->wayCount();
  const bool truncated = writer->truncated();
  const bool wrote = writer->finish();
  const uint32_t storedBytes = writer->totalBytes();
  delete parser;
  delete writer;
  client.stop();
  if (!wrote) {
    res.error = FetchError::Storage;
    res.elapsedMs = millis() - t0;
    return res;
  }
  remap();
  res.ok = true;
  res.truncated = truncated;
  res.ways = storedWays;
  res.storedBytes = storedBytes;
  res.elapsedMs = millis() - t0;
  if (progress) progress(ctx, res.bytesRead, res.ways);
  return res;
}

}  // namespace roads
