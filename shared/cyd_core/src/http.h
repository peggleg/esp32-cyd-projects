// Shared HTTPS GET for public read-only APIs.
#pragma once

#include <Arduino.h>

namespace cyd {

// Returns the HTTP status code, or a negative HTTPClient error. Body is only filled on 200.
int httpGet(const String& url, String& body, String& error, uint32_t timeoutMs = 9000,
            size_t maxBytes = 120000);

}  // namespace cyd
