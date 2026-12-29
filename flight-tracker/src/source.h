// HTTPS fetch of the ADS-B feed.
#pragma once

#include <Arduino.h>

// Returns the HTTP status code (200 = ok), or a negative HTTPClient error code.
// On failure `error` holds a short printable reason.
int fetchAdsb(const char* url, String& body, String& error);
