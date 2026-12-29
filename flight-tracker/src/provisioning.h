// WiFi + home location provisioning through a captive portal on the CYD's own AP, plus the
// NVS-backed device settings (keyed in the same "radar" namespace).
#pragma once

#include <Arduino.h>
#include <functional>

#include "settings.h"

// Called when the setup AP starts, so the screen can show join instructions.
using PortalScreenFn = std::function<void(const char* apName, const char* ip)>;

// Home location stored in NVS by the setup portal. False when missing or invalid.
bool loadLocation(float& lat, float& lon);

// Device settings (units, refresh, radar distance). Defaults apply until saved.
settings::Values loadSettings();
void saveSettings(const settings::Values& values);

// Boot path: uses saved WiFi + location when possible, otherwise opens the setup AP and
// blocks until the phone has submitted valid WiFi credentials and a valid location.
void ensureProvisioned(const PortalScreenFn& showPortalScreen);

// Re-opens the setup AP from the settings screen (WiFi button). Blocks until saved.
bool reopenSetupPortal(const PortalScreenFn& showPortalScreen);
