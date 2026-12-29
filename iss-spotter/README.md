# ISS Spotter

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). It predicts visible ISS
passes for your home location and shows the next pass countdown, a sky track, and a list
of passes over the next three days. No accounts or API keys are needed.

| Next pass | Pass overhead now | Dark theme |
| --- | --- | --- |
| ![next pass](tools/preview/out_iss.png) | ![visible now](tools/preview/out_iss_now.png) | ![dark](tools/preview/out_iss_dark.png) |

## Flash

`iss-spotter-2.4.bin` is a merged 4 MB image (bootloader, partition table and app) for the
2.4" ESP32-024 CYD (ST7789 panel). Flash it at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `iss-spotter-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 iss-spotter-2.4.bin`

SHA-256: `7d215f456052858b8015bf97190837dd818edabf0ad9e06940ce012a9d702353`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration: tap the four corner arrows if the board has no stored calibration.
2. Join the open Wi-Fi access point `CYD-ISS` from a phone and open `http://192.168.4.1`.
   Pick your 2.4 GHz network and enter your home latitude and longitude in decimal degrees.
3. The device sets its clock and local time zone, downloads the current ISS two-line
   element set, and predicts visible passes. TLE data is refreshed every 6 hours and cached
   in flash for offline restarts; pass times are recalculated every 10 minutes.

Tap the `CAL` chip in the top bar to run the touch calibration again. Tap the `DARK` /
`LIGHT` chip in the top-right corner to switch theme (saved on the device).

## What it shows

- **Next visible pass**: start time and day (local time), countdown, peak elevation and
  compass direction, duration, and a horizon-to-zenith sky track (N/E/S/W with the path).
- **Visible now**: when a pass is in progress the card switches to the current direction
  and elevation, "Look up - ends in N min", and a moving position dot on the sky track.
- Only passes where the ISS is sunlit while your sky is dark and that reach at least 10
  degrees above the horizon are listed, within the next 72 hours.

## Notes and limits

- Pass predictions use the SGP4 model on the latest TLE from wheretheiss.at. A stale TLE
  shifts pass times by seconds to a few minutes; the footer shows TLE age.
- The TLE feed is requested once every 6 hours (wheretheiss.at allows about 1 request per
  second). `wheretheiss.at` is an independent service, not affiliated with NASA.
- Location must be entered once through the setup portal; ocean/edge points fall back to
  UTC if no time zone polygon matches. No pixel-perfect correction for polar day/night is
  needed here: passes are simply predicted for the next 72 hours.

## Data and credits

- ISS TLE: [wheretheiss.at](https://wheretheiss.at/) REST API (keyless).
- Orbit propagation and pass prediction: SparkFun SGP4 Arduino Library (MIT), based on
  Hopperpop's Sgp4-Library and David Vallado's SGP4 reference code; vendored under
  `shared/sgp4/` with its licence file.
- Time zone polygons: timezone-boundary-builder (ODbL, (c) OpenStreetMap contributors) and
  IANA tzdata, embedded via the shared `shared/cyd_core/` library.
- Time display uses NTP (`pool.ntp.org`, `time.cloudflare.com`, `time.google.com`).

## Build and test

From this folder (PlatformIO Core, 2.4" CYD connected):

```bash
pio run -e esp32dev -t upload    # build and flash
pio test -e native               # 3 host tests (SGP4 pass list and filtering)
```

Desktop preview renderer (writes the PNGs above):

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    tools/preview/preview_main.cpp src/ui.cpp ../shared/cyd_core/src/theme.cpp ^
    ../shared/cyd_core/src/geo.cpp -o tools/preview/preview.exe
tools/preview/preview.exe
```

Project files: `src/iss_logic.*` (pass prediction wrapper), `src/ui.*` (screens),
`src/main.cpp` (Wi-Fi, TLE cache and loop), `src/tz_data.bin` (embedded time zone blob),
`tools/preview/` (renders and fixture), `test/` (host tests).
