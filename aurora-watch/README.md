# Aurora & Space Weather

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). It shows NOAA SWPC space
weather (planetary K-index now and next 24 hours, solar wind, IMF Bz and latest X-ray
flare class) and a plain-language aurora outlook for the home location combining
geomagnetic latitude, darkness and cloud cover.

| Storm: aurora on the horizon | Quiet night | Dark theme |
| --- | --- | --- |
| ![storm](tools/preview/out_aurora.png) | ![quiet](tools/preview/out_aurora_quiet.png) | ![dark](tools/preview/out_aurora_dark.png) |

## Flash

`aurora-watch-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789 panel),
flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `aurora-watch-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 aurora-watch-2.4.bin`

SHA-256: `d4b8c73aaf4f630e0769176755fffad1ab6033ed1782482dc14ae3576a9bdb82`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration if needed (tap the corner arrows).
2. Join the open Wi-Fi `CYD-Aurora` and open `http://192.168.4.1`; choose your 2.4 GHz
   network and enter home latitude/longitude.
3. The device sets the clock and local time zone and fetches space weather. Data refreshes
   every 10 minutes; after a failure it retries every minute while keeping the last data on
   screen. Tap `CAL` in the top bar to run touch calibration again; tap `DARK` / `LIGHT` to
   switch theme (saved).

## What it shows

- **Planetary K-index (Kp)** now: big value, `G0`-`G5` badge and description (Quiet,
  Unsettled, Active, G1-G5 storm) plus 3-hourly forecast bars for the next 24 hours.
- **At home, next 24 h**: `Unlikely`, `Horizon` or `Overhead` outlook for the next 24-hour
  peak Kp, sky state (Daylight / Twilight / Dark sky), cloud cover and geomagnetic
  latitude, with a "look north" (or "look south") hint.
- **Stats**: solar wind speed (km/s), Bz in GSM coordinates (nT) and the latest GOES X-ray
  flare class.

## How the local outlook works

- Geomagnetic latitude is approximated with a tilted dipole (north geomagnetic pole at
  about 80.7 N, 72.7 W).
- `Overhead` when |geomagnetic latitude| is poleward of `72.65 - 2.1 * Kp`; `Horizon` when
  poleward of `71.0 - 3.2 * Kp`; otherwise `Unlikely`. This is a rough viewing guide, not
  NOAA's official aurora forecast.
- Cloud cover comes from Open-Meteo current conditions; darkness is computed offline from
  the sun's elevation.
- Kp is a 3-hour planetary index; the "next 24 h" value is the highest forecast/observed
  Kp in that window.

## Data and credits

- [NOAA SWPC](https://services.swpc.noaa.gov/) JSON products (public domain):
  `products/noaa-planetary-k-index-forecast.json`, `products/summary/solar-wind-speed.json`,
  `products/summary/solar-wind-mag-field.json`, `json/goes/primary/xray-flares-latest.json`.
- [Open-Meteo](https://open-meteo.com/) current cloud cover (CC BY 4.0, credit shown in the
  footer).
- Sun position and geomagnetic latitude maths from the shared `shared/astro/` and
  `shared/cyd_core/` libraries.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 4 host tests (Kp parsing, summary parsing, outlook)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    -I .pio/libdeps/esp32dev/ArduinoJson/src tools/preview/preview_main.cpp src/ui.cpp ^
    src/aurora_logic.cpp ../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
tools/preview/preview.exe
```
