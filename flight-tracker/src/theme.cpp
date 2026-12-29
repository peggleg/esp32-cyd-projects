#include "theme.h"

namespace {

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
  return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// Light: warm paper, deep teal ink, olive accent, white cards, light map.
const Palette kLight = {
    rgb565(244, 242, 235),  // bg
    rgb565(231, 228, 218),  // panel
    rgb565(236, 233, 223),  // bar
    rgb565(253, 252, 248),  // card
    rgb565(216, 212, 199),  // cardLine
    rgb565(218, 214, 202),  // ring
    rgb565(146, 168, 158),  // ringOut
    rgb565(226, 222, 210),  // grid
    rgb565(22, 62, 58),     // ink
    rgb565(93, 115, 111),   // dim
    rgb565(138, 153, 149),  // faint
    rgb565(44, 80, 75),     // label
    rgb565(95, 143, 47),    // accent
    rgb565(255, 255, 255),  // onAccent
    rgb565(61, 139, 80),    // good
    rgb565(178, 106, 0),    // warn
    rgb565(190, 59, 47),    // bad
    rgb565(251, 249, 243),  // btn
    rgb565(185, 196, 188),  // btnLine
    rgb565(233, 230, 220),  // btnDisabled
    rgb565(168, 176, 168),  // btnDisabledInk
    rgb565(180, 55, 43),    // danger
    rgb565(180, 55, 43),    // dangerLine
    rgb565(195, 204, 195),  // silhouette
    rgb565(236, 233, 223),  // strip
    rgb565(255, 255, 255),  // tagBg
    rgb565(203, 198, 184),  // tagLine
    rgb565(214, 138, 26),   // sun
    rgb565(140, 156, 152),  // cloud
    rgb565(46, 139, 190),   // precip
    rgb565(111, 167, 196),  // mapWater
    rgb565(94, 147, 168),   // mapCoast
    rgb565(181, 174, 196),  // mapBorder
    rgb565(221, 160, 82),   // roadTrunk
    rgb565(199, 193, 175),  // roadPrimary
    rgb565(88, 106, 114),   // runway
    rgb565(111, 130, 136),  // apIcon
    rgb565(63, 92, 98),     // apLabel
    rgb565(127, 143, 146),  // townDot
    rgb565(79, 102, 106),   // townLabel
    {rgb565(108, 122, 128), rgb565(31, 127, 191), rgb565(47, 140, 87), rgb565(194, 122, 18),
     rgb565(197, 60, 104)},
};

// Dark: the original night palette, lightly cleaned up.
const Palette kDark = {
    rgb565(5, 10, 16),      // bg
    rgb565(12, 24, 34),     // panel
    rgb565(7, 14, 20),      // bar
    rgb565(12, 26, 34),     // card
    rgb565(28, 62, 66),     // cardLine
    rgb565(20, 62, 54),     // ring
    rgb565(44, 120, 98),    // ringOut
    rgb565(9, 28, 30),      // grid
    rgb565(216, 232, 236),  // ink
    rgb565(122, 150, 158),  // dim
    rgb565(78, 108, 116),   // faint
    rgb565(170, 198, 206),  // label
    rgb565(255, 214, 92),   // accent
    rgb565(5, 18, 26),      // onAccent
    rgb565(100, 218, 140),  // good
    rgb565(255, 178, 68),   // warn
    rgb565(240, 96, 96),    // bad
    rgb565(16, 38, 46),     // btn
    rgb565(40, 96, 100),    // btnLine
    rgb565(10, 22, 28),     // btnDisabled
    rgb565(66, 88, 96),     // btnDisabledInk
    rgb565(130, 42, 32),    // danger
    rgb565(220, 90, 70),    // dangerLine
    rgb565(34, 78, 72),     // silhouette
    rgb565(2, 6, 12),       // strip
    rgb565(10, 22, 30),     // tagBg
    rgb565(36, 80, 84),     // tagLine
    rgb565(255, 214, 92),   // sun
    rgb565(122, 150, 158),  // cloud
    rgb565(91, 184, 232),   // precip
    rgb565(30, 84, 108),    // mapWater
    rgb565(52, 120, 132),   // mapCoast
    rgb565(84, 86, 116),    // mapBorder
    rgb565(132, 106, 54),   // roadTrunk
    rgb565(74, 66, 44),     // roadPrimary
    rgb565(170, 178, 190),  // runway
    rgb565(104, 122, 134),  // apIcon
    rgb565(134, 152, 164),  // apLabel
    rgb565(118, 130, 140),  // townDot
    rgb565(100, 116, 126),  // townLabel
    {rgb565(158, 170, 180), rgb565(86, 204, 255), rgb565(96, 232, 128), rgb565(255, 202, 74),
     rgb565(255, 120, 168)},
};

const Palette* g_current = &kLight;

}  // namespace

const Palette& palette() { return *g_current; }

void setLightTheme(bool light) { g_current = light ? &kLight : &kDark; }
