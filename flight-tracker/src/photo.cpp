#include "photo.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFiClientSecure.h>
#include <esp_partition.h>

#include <cstring>

#include "config.h"

namespace {

constexpr size_t kMinJpeg = 1000;
constexpr size_t kMaxJpeg = 60000;  // sanity cap: thumbnails are ~10-25 KB

String jpgPath(const char* hex) { return String("/") + hex + ".jpg"; }
String txtPath(const char* hex) { return String("/") + hex + ".txt"; }

bool looksLikeJpeg(const uint8_t* d, size_t n) {
  return n >= kMinJpeg && n <= kMaxJpeg && d[0] == 0xFF && d[1] == 0xD8;
}

size_t countCachedJpgs() {
  size_t count = 0;
  File root = LittleFS.open("/");
  if (!root) return 0;
  for (File f = root.openNextFile(); f; f = root.openNextFile()) {
    const String name = f.name();
    if (!f.isDirectory() && name.endsWith(".jpg")) count++;
  }
  return count;
}

void clearCache() {
  std::vector<String> names;
  File root = LittleFS.open("/");
  if (root) {
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
      String name = f.name();
      if (f.isDirectory()) continue;
      if (!name.endsWith(".jpg") && !name.endsWith(".txt")) continue;
      if (!name.startsWith("/")) name = "/" + name;
      names.push_back(name);
    }
    root.close();
  }
  for (const String& n : names) LittleFS.remove(n);
}

void cacheStore(const char* hex, const std::vector<uint8_t>& jpg, const String& photographer) {
  // Lazy cache policy: when full or out of space, drop the whole cache and start again.
  if (countCachedJpgs() >= PHOTO_CACHE_MAX) clearCache();

  const size_t need = jpg.size() + 512;
  const size_t total = LittleFS.totalBytes();
  const size_t used = LittleFS.usedBytes();
  if (total == 0 || total - used < need) {
    clearCache();
    if (total == 0 || total - LittleFS.usedBytes() < need) return;
  }

  File f = LittleFS.open(jpgPath(hex), FILE_WRITE);
  if (f) {
    f.write(jpg.data(), jpg.size());
    f.close();
  }
  File t = LittleFS.open(txtPath(hex), FILE_WRITE);
  if (t) {
    t.print(photographer);
    t.close();
  }
}

// Reads https://... into `out`; returns the HTTP status (200 ok) or a negative error.
int httpGetString(const String& url, String& out, const char* accept) {
  out = "";
  WiFiClientSecure client;
  client.setInsecure();  // public photo data, no credentials involved
  client.setHandshakeTimeout(6);

  HTTPClient http;
  http.setTimeout(8000);
  http.setConnectTimeout(4000);
  if (!http.begin(client, url)) return -1000;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.addHeader("Accept", accept);
  http.setUserAgent("cyd-radar/1.0");
  const int code = http.GET();
  if (code == 200) out = http.getString();
  http.end();
  return code;
}

}  // namespace

bool photoCacheInit() {
  // Firmware before the roads cache used a 896 KB LittleFS partition. A smaller partition
  // cannot grow the old superblock (LittleFS asserts), so wipe it once when the layout
  // version changes; the photo cache refills on demand.
  constexpr uint8_t kFsLayout = 2;
  Preferences prefs;
  if (prefs.begin("radar", false)) {
    if (prefs.getUChar("fs_layout", 0) != kFsLayout) {
      const esp_partition_t* p =
          esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
      if (p) {
        esp_partition_erase_range(p, 0, p->size);
        prefs.putUChar("fs_layout", kFsLayout);
      }
      Serial.println("[fs] layout changed, photo cache erased");
    }
    prefs.end();
  }
  if (!LittleFS.begin(true)) {
    Serial.println("[fs] LittleFS mount failed, photo cache disabled");
    return false;
  }
  Serial.printf("[fs] LittleFS ready, %u of %u bytes used, %u photos cached\n",
                static_cast<unsigned>(LittleFS.usedBytes()), static_cast<unsigned>(LittleFS.totalBytes()),
                static_cast<unsigned>(countCachedJpgs()));
  return true;
}

bool photoIsCached(const char* hex) { return hex && *hex && LittleFS.exists(jpgPath(hex)); }

void photoDropCache(const char* hex) {
  if (!hex || !*hex) return;
  LittleFS.remove(jpgPath(hex));
  LittleFS.remove(txtPath(hex));
}

PhotoResult getPhoto(const char* hex, std::vector<uint8_t>& jpg, String& photographer) {
  jpg.clear();
  photographer = "";
  if (!hex || !*hex) return PhotoResult::ERROR;

  // 1. Cache hit? (exists() first: opening a missing file read-only logs a VFS error)
  File f;
  if (LittleFS.exists(jpgPath(hex))) f = LittleFS.open(jpgPath(hex), FILE_READ);
  if (f) {
    const size_t sz = f.size();
    if (sz >= kMinJpeg && sz <= kMaxJpeg) {
      jpg.resize(sz);
      const size_t got = f.read(jpg.data(), sz);
      f.close();
      if (got == sz && looksLikeJpeg(jpg.data(), jpg.size())) {
        File t;
        if (LittleFS.exists(txtPath(hex))) t = LittleFS.open(txtPath(hex), FILE_READ);
        if (t) {
          photographer = t.readString();
          t.close();
        }
        return PhotoResult::OK;
      }
    } else {
      f.close();
    }
    // Corrupt entry: drop it and fetch fresh.
    jpg.clear();
    LittleFS.remove(jpgPath(hex));
    LittleFS.remove(txtPath(hex));
  }

  Serial.printf("[photo] %s fetching, free heap %u\n", hex, static_cast<unsigned>(ESP.getFreeHeap()));

  // 2. Look up the airframe's photo metadata.
  String payload;
  const String infoUrl = String(PHOTO_API_BASE) + hex;
  int code = httpGetString(infoUrl, payload, "application/json");
  Serial.printf("[photo] %s lookup HTTP %d\n", hex, code);
  if (code != 200) return code == 404 ? PhotoResult::NONE : PhotoResult::ERROR;

  JsonDocument filter;
  filter["data"][0]["image"] = true;
  filter["data"][0]["photographer"] = true;
  JsonDocument doc;
  const DeserializationError err =
      deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  payload = String();  // release before the next TLS handshake
  if (err) {
    Serial.printf("[photo] %s json error: %s\n", hex, err.c_str());
    return PhotoResult::ERROR;
  }

  const JsonArrayConst photos = doc["data"].as<JsonArrayConst>();
  if (photos.isNull() || photos.size() == 0) {
    Serial.printf("[photo] %s has no photo\n", hex);
    return PhotoResult::NONE;
  }

  const char* src = photos[0]["image"] | "";
  if (strncmp(src, "https://", 8) != 0) return PhotoResult::NONE;
  const String photoUrl(src);
  photographer = photos[0]["photographer"] | "";
  doc.clear();

  // 3. Download the thumbnail (baseline JPEG, ~150 px, a few KB).
  String bytes;
  code = httpGetString(photoUrl, bytes, "image/jpeg");
  if (code != 200) {
    Serial.printf("[photo] %s image HTTP %d\n", hex, code);
    return PhotoResult::ERROR;
  }
  if (bytes.length() < kMinJpeg || bytes.length() > kMaxJpeg) {
    Serial.printf("[photo] %s image size %u out of range\n", hex, static_cast<unsigned>(bytes.length()));
    return PhotoResult::ERROR;
  }

  jpg.assign(reinterpret_cast<const uint8_t*>(bytes.c_str()),
             reinterpret_cast<const uint8_t*>(bytes.c_str()) + bytes.length());
  bytes = String();
  if (!looksLikeJpeg(jpg.data(), jpg.size())) {
    Serial.printf("[photo] %s not a JPEG\n", hex);
    jpg.clear();
    return PhotoResult::ERROR;
  }

  cacheStore(hex, jpg, photographer);
  Serial.printf("[photo] %s ok, %u bytes, photo by %s\n", hex, static_cast<unsigned>(jpg.size()),
                photographer.c_str());
  return PhotoResult::OK;
}
