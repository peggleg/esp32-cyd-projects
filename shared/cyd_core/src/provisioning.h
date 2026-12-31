// WiFi + home location (and optional project fields) provisioning through the CYD's own AP.
#pragma once

#include <Arduino.h>

#include <functional>
#include <string>
#include <vector>

// Called when the setup AP starts so the screen can show join instructions.
using PortalScreenFn = std::function<void(const char* apName, const char* ip)>;

// One extra text input shown on the setup portal page (e.g. a medication entry).
struct PortalField {
  std::string id;     // unique form field id, no spaces
  std::string label;  // text shown above the input
  int length = 64;    // max characters
  std::function<void(String&)> load;  // optional: prefill value
};

struct PortalSpec {
  const char* apName = "CYD-Setup";
  const char* hostname = "cyd-setup";
  const char* title = "CYD setup";
  std::vector<PortalField> fields;
  // Called on portal save with values in the same order as `fields`.
  std::function<void(const std::vector<String>&)> saveFields;
  // Optional raw HTML (style/script) injected into the portal page's <head>. WiFiManager
  // stores the pointer, so keep the PortalSpec alive while the portal runs.
  std::string headHtml;
};

// Home location in NVS. New firmware saves under "cyd"; "radar" is read as a fallback for
// boards previously set up with the flight tracker.
bool loadLocation(float& lat, float& lon);
bool saveLocation(float lat, float lon);

// Boot path: reuses saved WiFi + location when possible, otherwise opens the setup AP and
// blocks until valid values are submitted.
void ensureProvisioned(const PortalSpec& spec, const PortalScreenFn& showPortalScreen);

// Re-opens the setup AP from a settings screen. Blocks until saved or timed out.
bool reopenSetupPortal(const PortalSpec& spec, const PortalScreenFn& showPortalScreen,
                       uint32_t timeoutSec = 180);
