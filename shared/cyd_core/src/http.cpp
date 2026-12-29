#include "http.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>

namespace cyd {

int httpGet(const String& url, String& body, String& error, uint32_t timeoutMs, size_t maxBytes) {
  body = "";
  error = "";

  // Public read-only feeds: no credentials to leak, and setInsecure saves flash and avoids
  // breaking when a root CA rotates.
  WiFiClientSecure client;
  client.setInsecure();
  client.setHandshakeTimeout(6);

  HTTPClient http;
  http.setTimeout(timeoutMs);
  http.setConnectTimeout(4000);
  if (!http.begin(client, url)) {
    error = "bad url";
    return -1000;
  }
  http.addHeader("Accept", "application/json, text/plain, */*");
  http.setUserAgent("cyd-projects/1.0");

  const int code = http.GET();
  if (code == 200) {
    const int size = http.getSize();
    if (size > static_cast<int>(maxBytes)) {
      error = "response too large";
      http.end();
      return -2;
    }
    body = http.getString();
    if (body.length() > maxBytes) {
      body = "";
      error = "response too large";
      http.end();
      return -2;
    }
  } else if (code > 0) {
    error = String("HTTP ") + code;
  } else {
    error = HTTPClient::errorToString(code);
  }
  http.end();
  return code;
}

}  // namespace cyd
