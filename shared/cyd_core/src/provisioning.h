// WiFi + home location (and optional project field) provisioning through the CYD's own AP.
#pragma once

#include <Arduino.h>

#include <functional>

// Called when the setup AP starts so the screen can show join instructions.
using PortalScreenFn = std::function<void(const char* apName, const char* ip)>;

struct PortalSpec {
  const char* apName = "CYD-Setup";
  const char* hostname = "cyd-setup";
  const char* title = "CYD setup";
  // Optional extra text field shown on the portal page (e.g. medication schedule).
  const char* extraLabel = nullptr;
  int extraLength = 0;
  std::function<void(String&)> loadExtra;
  std::function<void(const char*)> saveExtra;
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
