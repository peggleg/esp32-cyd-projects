// Airport-Data.com aircraft photos with a LittleFS cache.
// GET https://www.airport-data.com/api/ac_thumb.json?m={hex} returns a ~150 px baseline
// JPEG thumbnail plus the photographer credit. Keep the credit on the rendered photo.
#pragma once

#include <Arduino.h>
#include <vector>

enum class PhotoResult {
  OK,     // jpg + photographer filled
  NONE,   // the database has no photo for this airframe
  ERROR,  // network / decode error
};

bool photoCacheInit();
bool photoIsCached(const char* hex);
void photoDropCache(const char* hex);
PhotoResult getPhoto(const char* hex, std::vector<uint8_t>& jpg, String& photographer);
