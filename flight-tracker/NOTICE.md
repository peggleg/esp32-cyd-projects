# Notices, licences and credits

## Project code
The firmware source in this project folder is released under the MIT License (see `../LICENSE`).
The MIT License does not replace the terms of the map data or third-party code below.

## Embedded map data (`src/map_data.bin`)
`src/map_data.bin` is built by `tools/mapgen/build_map_data.py` from several public datasets;
each layer keeps its own source terms.

| Layer | Source | Licence |
| --- | --- | --- |
| Coastlines, country borders, rivers, lakes | Natural Earth 1:50m | Public domain |
| Airports and runways | OurAirports | Public domain |
| Roads (built-in motorway/trunk/primary sample around one local centre, fallback only) | (c) OpenStreetMap contributors | Open Database Licence (ODbL) 1.0 |
| Towns and cities | GeoNames (cities15000, plus GB places) | Creative Commons Attribution 4.0 (CC BY 4.0) |

The blob contains a derivative database of OpenStreetMap road data, so that data is
distributed under the ODbL 1.0 (https://opendatacommons.org/licenses/odbl/) and must keep the
attribution "(c) OpenStreetMap contributors" (https://www.openstreetmap.org/copyright). If you
redistribute a modified map blob, keep the attribution and share the database under the same
licence. GeoNames data is used under CC BY 4.0 (https://www.geonames.org/).

## Embedded time zone data (`src/tz_data.bin`)
`src/tz_data.bin` is built by `tools/tzgen/build_tz_data.py`: zone boundaries come from
timezone-boundary-builder's "same since 1970" release (data from OpenStreetMap, (c) OpenStreetMap
contributors, ODbL 1.0 as above); the POSIX TZ rules come from the IANA time zone database
(public domain). The blob is a derivative database of OpenStreetMap data and keeps the ODbL
terms.

## Runtime data and services (not stored in this repository)
- Flight positions are fetched at runtime from the adsb.fi open data API. adsb.fi data is for
  personal, non-commercial use at no more than 1 request/second and requires a visible credit
  (shown in the status bar, list title and detail footer).
- Aircraft photos are fetched at runtime from Airport-Data.com and shown with the
  photographer credit; the photos remain (c) their photographers.
  `tools/preview/sample_photo.jpg` is one such thumbnail, included only so the desktop
  preview can render the detail screen.
- OSM roads for the user's home area are downloaded at runtime from the Overpass API
  (overpass-api.de) and stored on the device (the `roads` flash partition). That data is
  (c) OpenStreetMap contributors under ODbL 1.0; keep the attribution when sharing a road
  cache.
- Weather data is fetched at runtime from Open-Meteo (https://open-meteo.com/) and shown
  under CC BY 4.0 with the credit "Weather data by Open-Meteo.com | CC BY 4.0" on the
  weather screen. Open-Meteo's free API is intended for non-commercial use.
- This project is not affiliated with adsb.fi, Airport-Data.com, Open-Meteo, OpenStreetMap,
  Overpass, Espressif, or the map data providers. All of these are third-party services with
  no SLA.

## Third-party code
The libraries below are fetched at build time by PlatformIO (see `platformio.ini`) or used by
the desktop preview; they are not vendored in this repository and remain under their own
licences.
- TFT_eSPI - MIT, with Adafruit_GFX (BSD) and Adafruit_ILI9341 (MIT) code
- TJpg_Decoder - TJpgDec by ChaN / BSD-style terms
- WiFiManager - MIT
- ArduinoJson - MIT
- Arduino-ESP32 core 2.0.17 - LGPL-2.1
- `tools/preview/stb_image.h`, `tools/preview/stb_image_write.h` - public domain / MIT (Sean Barrett)
- `tools/preview/font5x7.h` - Adafruit_GFX 5x7 font, BSD

If you redistribute the merged binary `flight-tracker-2.4.bin`, ship this NOTICE
(or its credits) with it.
