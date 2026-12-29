// Colour palette shared by the UI and the map layer. Two schemes: light (paper / teal ink /
// olive accent, the default) and dark. Pure data, usable on ESP32, host preview and tests.
#pragma once

#include <cstdint>

struct Palette {
  // Chrome and text.
  uint16_t bg, panel, bar, card, cardLine;
  uint16_t ring, ringOut, grid;
  uint16_t ink, dim, faint, label;
  uint16_t accent, onAccent, good, warn, bad;
  uint16_t btn, btnLine, btnDisabled, btnDisabledInk;
  uint16_t danger, dangerLine;
  uint16_t silhouette, strip;
  uint16_t tagBg, tagLine;
  uint16_t sun, cloud, precip;  // weather icon colours
  // Map layers (the map background is bg).
  uint16_t mapWater, mapCoast, mapBorder, roadTrunk, roadPrimary;
  uint16_t runway, apIcon, apLabel, townDot, townLabel;
  // Altitude bands: 0 ground, 1 below 5k ft, 2 below 15k, 3 below 30k, 4 above 30k.
  uint16_t bands[5];
};

const Palette& palette();
void setLightTheme(bool light);
