#include "source.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

int fetchAdsb(const char* url, String& body, String& error) {
  body = "";
  error = "";

  // Public, read-only feed: no credentials to leak, and skipping the cert bundle saves
  // flash/RAM and avoids breaking when a root CA rotates.
  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(6);

  HTTPClient http;
  http.setTimeout(7000);
  http.setConnectTimeout(4000);
  if (!http.begin(client, url)) {
    error = "bad url";
    return -1000;
  }
  http.addHeader("Accept", "application/json");
  http.setUserAgent("cyd-radar/1.0");

  const int code = http.GET();
  if (code == 200) {
    body = http.getString();
  } else if (code > 0) {
    error = String("HTTP ") + code;
  } else {
    error = HTTPClient::errorToString(code);
  }
  http.end();
  return code;
}
