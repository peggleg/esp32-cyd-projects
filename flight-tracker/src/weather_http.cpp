// ESP32 side of weather.h: HTTPS fetch from Open-Meteo (keyless, CC BY 4.0).
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include "weather.h"

bool weather::fetch(float lat, float lon, Data& out) {
  char url[560];
  buildUrl(url, sizeof(url), lat, lon);

  WiFiClientSecure client;
  client.setInsecure();  // read-only public forecast, no credentials
  client.setHandshakeTimeout(6);

  HTTPClient http;
  http.setTimeout(8000);
  http.setConnectTimeout(4000);
  if (!http.begin(client, url)) return false;
  http.addHeader("Accept", "application/json");
  http.setUserAgent("cyd-radar/1.0");
  const int code = http.GET();
  if (code != 200) {
    http.end();
    return false;
  }
  const String body = http.getString();
  http.end();
  return parse(body.c_str(), body.length(), out);
}
