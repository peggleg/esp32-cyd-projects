# Stargazing Tonight

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). It answers one question -
is tonight good for stargazing? - with a verdict, the best viewing window, an hourly
viewing score, sunset/sunrise, astronomical darkness and moon details for your location.
No accounts or API keys are needed.

| Dark theme | Planning from daytime | Light theme |
| --- | --- | --- |
| ![tonight](tools/preview/out_stars.png) | ![day](tools/preview/out_stars_day.png) | ![light](tools/preview/out_stars_light.png) |

## Flash

`stargazing-tonight-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789
panel), flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `stargazing-tonight-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 stargazing-tonight-2.4.bin`

SHA-256: `75c6ce38a8a490bdacdfb88e84a4c3521875969f58cd46d9d9317bc08dc869a0`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration if needed (tap the corner arrows).
2. Join the open Wi-Fi `CYD-Stars` and open `http://192.168.4.1`; pick your 2.4 GHz network
   and enter home latitude/longitude.
3. The device sets its clock and local time zone, fetches the hourly forecast and shows
   tonight's plan. The forecast refreshes every 30 minutes; after a failure it retries
   every minute and keeps the last plan on screen.

The screen starts in the dark theme (easier on night vision); tap `LIGHT` / `DARK` in the
top-right corner to switch (saved on the device). Tap `CAL` in the top bar to run the
touch calibration again.

## What it shows and how it is scored

- **Verdict**: `Great`, `Good`, `Fair` or `Poor` from the best hourly viewing score in the
  next dark hours, with the best contiguous window (`Best 22:00 - 01:00`). `No night` when
  the sun stays above -6 degrees for the next 20 hours (polar day).
- **Hourly viewing score** (0-1): the weather-only score is
  `cloudScore * (0.70 + 0.10*visibility + 0.10*dew + 0.10*wind)` where `cloudScore` is 1
  minus a weighted cloud cover (55% total, 25% low, 12% mid, 8% high), visibility is
  scaled to 20 km, dew uses the temperature-dew-point spread (0 at 1 C, 1 at 6 C) and wind
  loses points above 15 km/h up to 50 km/h. Bars are drawn for each dark hour from the
  current/next night; taller and greener is clearer.
- **Tonight** = today's local sunset to tomorrow's sunrise. Twilight/darkness, sunset,
  sunrise, moon phase, illumination, moonrise and moonset are computed offline; the
  moon disc reflects the illuminated fraction (waxing lit on the right).
- Verdict thresholds: score >= 0.72 Great, >= 0.50 Good, >= 0.30 Fair, otherwise Poor.

## Notes and limits

- It is a planning guide, not a guarantee: Open-Meteo's model cloud cover can differ from
  the sky over your head, and it does not model local light pollution.
- Sun and moon positions use low-precision astronomical algorithms (fine for rise/set and
  twilight to a minute or two); high-latitude polar day/night is handled by reporting no
  sunrise/sunset or no darkness rather than showing wrong times.
- The forecast needs internet access to `api.open-meteo.com`.

## Data and credits

- Hourly forecast: [Open-Meteo](https://open-meteo.com/) (CC BY 4.0; credit shown on
  screen): cloud cover total/low/mid/high, visibility, humidity, dew point, temperature,
  wind.
- Sun/moon maths: `shared/astro/` (original code in this repository, MIT).
- Time zone: embedded offline blob from timezone-boundary-builder (ODbL, (c)
  OpenStreetMap contributors) and IANA tzdata.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 4 host tests (forecast parsing, scoring, night plan)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    -I ../shared/astro/src -I .pio/libdeps/esp32dev/ArduinoJson/src ^
    tools/preview/preview_main.cpp src/ui.cpp src/stargaze_logic.cpp ^
    ../shared/astro/src/astro.cpp ../shared/cyd_core/src/theme.cpp ^
    -o tools/preview/preview.exe
tools/preview/preview.exe
```
