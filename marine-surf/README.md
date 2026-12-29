# Marine & Surf

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). For a coastal spot it shows
current wave height and period, swell, sea surface temperature, wind and a 5-day maximum
wave outlook, plus a simple surf rating. No accounts or API keys are needed.

| Coastal spot | Flat day | Dark theme |
| --- | --- | --- |
| ![surf](tools/preview/out_marine.png) | ![flat](tools/preview/out_marine_flat.png) | ![dark](tools/preview/out_marine_dark.png) |

## Flash

`marine-surf-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789 panel),
flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `marine-surf-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 marine-surf-2.4.bin`

SHA-256: `e9edeb7ed1cc0931496d8867e2e3f4177a1886d81f010d69e6151fe0f19536e0`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration if needed (tap the corner arrows).
2. Join the open Wi-Fi `CYD-Marine` and open `http://192.168.4.1`; pick your 2.4 GHz
   network and enter the **coastal** latitude and longitude you want (a surf break, beach
   or harbour; inland points have no wave data). Open-Meteo uses 0.08-degree marine model
   cells, so the nearest sea cell is used.
3. The device sets its clock and local time zone, fetches marine and wind data, and
   refreshes every 15 minutes. On failure it retries every minute and keeps the last data.
   `CAL` in the top bar runs the touch calibration again; `DARK` / `LIGHT` in the top-right
   corner switches theme (saved).

## What it shows

- **Surf now**: rating (`Clean`, `Fun`, `Small`, `Choppy`, `Big`, `Flat`) from wave height,
  period and wind, big wave height in metres with feet in brackets, wave period, swell
  height/direction/period and a note when the location has no sea data.
- **Sea / wind**: sea surface temperature in °C and °F, wind direction and speed in km/h
  with knots and gusts underneath.
- **5-day max wave height**: one bar per day with the daily maximum in metres and weekday
  labels (Today, then weekdays).
- Units are shown in both metric and imperial; there is no units settings screen.

### Rating guide

- No wave data: `No sea data`.
- Wave height < 0.3 m: `Flat`.
- Wind >= 28 km/h: `Choppy`.
- Wave height >= 3.0 m: `Big`.
- Wave height >= 0.8 m, period >= 8 s and wind <= 18 km/h: `Clean`.
- Wave height < 0.8 m: `Small`; otherwise `Fun`.

This is a simple guide from model data, not a safety or surf forecast; check local
conditions and warnings before entering the water. The marine API is a global wave model
with roughly 9-25 km resolution and may not capture local beach shape or shelter.

## Data and credits

- Waves, swell, sea surface temperature and daily maxima: Open-Meteo Marine Weather API
  (CC BY 4.0, credit shown on screen).
- Wind, gusts and air temperature: Open-Meteo Weather Forecast API (CC BY 4.0).
- Compass point helper from `shared/cyd_core/`; offline time zone blob from
  timezone-boundary-builder (ODbL, (c) OpenStreetMap contributors) and IANA tzdata.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 4 host tests (marine/wind parsing, rating, units)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    -I .pio/libdeps/esp32dev/ArduinoJson/src tools/preview/preview_main.cpp src/ui.cpp ^
    src/marine_logic.cpp ../shared/cyd_core/src/geo.cpp ../shared/cyd_core/src/theme.cpp ^
    -o tools/preview/preview.exe
tools/preview/preview.exe
```
