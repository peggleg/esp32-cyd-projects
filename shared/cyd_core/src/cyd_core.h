// Shared core for the ESP32-024 (2.4" CYD) firmware projects.
// Display bring-up, touch calibration, light/dark theme persistence and NVS helpers.
#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include <cstddef>
#include <cstdint>
#include <ctime>

namespace cyd {

constexpr int kWidth = 320;
constexpr int kHeight = 240;
constexpr int kRotation = 1;
constexpr const char* kNvsSettings = "cyd";
constexpr const char* kNvsTouch = "touch";

// Initialises the display and touch. Runs the four-corner calibration when no stored
// calibration exists for this board rotation. darkDefault picks the theme on a fresh device.
void initDisplay(TFT_eSPI* display, bool darkDefault = false);
TFT_eSPI* tft();

// Persisted light/dark theme (NVS key "light" in the "cyd" namespace).
bool isLight();
void setLight(bool light, bool persist = true);

// Runs the four-corner touch calibration again (CAL button) and saves it to NVS.
bool recalibrateTouch();

// Speaker/tone output on GPIO26 (CYD onboard SC8002B/FM8002A amplifier to the P4 socket).
// Safe with no speaker attached; fixed 2.2 kHz tone, volume via 8-bit LEDC duty (0..255).
void toneOn(uint8_t duty = 24);
void toneOff();

// Display backlight on/off (TFT_BL pin); touch polling keeps working while off.
void setBacklight(bool on);

// Edge-detected tap; suppresses repeated triggers while a finger rests on the glass.
bool tap(int& x, int& y);
void suppressTouch(uint32_t ms = 240);

// Small NVS helpers (namespace "cyd").
uint8_t nvsU8(const char* key, uint8_t def);
void setNvsU8(const char* key, uint8_t value);
uint32_t nvsU32(const char* key, uint32_t def);
void setNvsU32(const char* key, uint32_t value);

// Offline time zone lookup from the embedded blob + NTP sync. Returns the zone name.
const char* applyTimezone(float lat, float lon);
bool clockReady();
bool localNow(struct tm& out);

}  // namespace cyd
