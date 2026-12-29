# ESP32 CYD Projects

Firmware projects for the ESP32 "Cheap Yellow Display" (CYD) boards. Each project lives in
its own folder with its own `README.md`, source, tests and a prebuilt flash image.

## Projects

| Project | Board | Image | What it does |
| --- | --- | --- | --- |
| [Flight Tracker](flight-tracker/) | 2.4" ESP32-024 | `flight-tracker-2.4.bin` | Live aircraft radar with vector map, flight details and photos, and local weather |
| [ISS Spotter](iss-spotter/) | 2.4" ESP32-024 | `iss-spotter-2.4.bin` | Countdown, sky track and pass list for visible ISS passes at your location |
| [Aurora Watch](aurora-watch/) | 2.4" ESP32-024 | `aurora-watch-2.4.bin` | NOAA space weather (Kp, solar wind, Bz, flares) with a local aurora outlook |
| [Medication Reminder](medication-reminder/) | 2.4" ESP32-024 | `medication-reminder-2.4.bin` | Offline dose reminders with TAKEN / SKIP and a setup portal (reminder only, not a medical device) |
| [Kitchen Timers](kitchen-timers/) | 2.4" ESP32-024 | `kitchen-timers-2.4.bin` | Three offline countdown timers plus oven, weight and volume converters |
| [Stargazing Tonight](stargazing-tonight/) | 2.4" ESP32-024 | `stargazing-tonight-2.4.bin` | Tonight's stargazing verdict from cloud/visibility forecast, darkness and moon |
| [Marine & Surf](marine-surf/) | 2.4" ESP32-024 | `marine-surf-2.4.bin` | Waves, swell, sea temperature, wind and a 5-day wave outlook for a coastal spot |

Each project's README covers flashing, first-time setup, data sources, credits and build
steps. All images are merged 4 MB flash images for offset `0x0` on the 2.4" ESP32-024 CYD;
2.8" (ESP32-2432S028) images are not included yet.

The code is MIT licensed; see [LICENSE](LICENSE) and each project's README for third-party
data and library credits.
