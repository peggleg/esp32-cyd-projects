# Medication Reminder

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). An offline-capable dose
reminder: a large next-dose card, a daily list, TAKEN and SKIP buttons, and a phone setup
portal for entering reminders. **Reminder only - not a medical device.** It does not check
doses, interactions or refills; always follow your prescriber's instructions.

| Next dose | Dose due | Dark theme |
| --- | --- | --- |
| ![next dose](tools/preview/out_med.png) | ![due](tools/preview/out_med_due.png) | ![dark](tools/preview/out_med_dark.png) |

## Flash

`medication-reminder-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789
panel), flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `medication-reminder-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 medication-reminder-2.4.bin`

SHA-256: `fb9ff87c01e60facaa55436358f6ce3cc03144f6d18c698d3e7e64e2198c8e75`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration if needed (tap the corner arrows).
2. Join the open Wi-Fi `CYD-Meds` and open `http://192.168.4.1`. Choose your 2.4 GHz
   network and enter home latitude/longitude (used for the local time zone). Below that
   the portal has **8 medication slots**, each with three fields:
   - **name** (up to 21 characters),
   - **time** in 24-hour `HH:MM` (for example `08:00`),
   - **days**: `daily`, `weekdays`, `weekends`, or a 7-character Monday-to-Sunday mask
     using letters and `-` (for example `MTW-F--` for Mon/Tue/Wed/Fri, `S-----S` for
     weekends).

   Leave a whole row blank if unused. Each row is one dose time: a medicine taken twice a
   day uses two rows (same name, different times). Up to **8 entries** total. Rows with a
   missing or invalid name/time/days, or a name that is too long, are rejected and the
   previous schedule is kept.
3. The device syncs the clock over NTP and shows the next dose. Wi-Fi is only needed at
   boot for the clock; the schedule and today's TAKEN/SKIP marks are stored in flash.

Tap **SETUP** in the bottom-left corner to reopen the portal and edit Wi-Fi or the
medication fields (the current rows are pre-filled). **CAL** in the top bar runs the touch
calibration again. **DARK** / **LIGHT** in the top-right corner switches theme.

## Using it

- The top card shows the next dose: name, time, countdown, or "overdue" in red once due.
  Tap **TAKEN** to record it, or **SKIP** when it is overdue. Both actions apply to today.
- The **TODAY** card lists today's doses in time order with `UPCOMING`, `DUE`, `TAKEN` or
  `SKIPPED`; tap a pending row to mark it taken.
- When all of today's doses are done, the next dose rolls over to the next scheduled day.
- Taken/skipped marks are kept per reminder and local calendar day, and survive restarts.
- No audible alarm is produced by the 2.4" build (visual reminder only). If the device is
  powered off or rebooting, no reminder is shown.

Serial debug (`115200` baud): `schedule <Name HH:MM days; ...>` saves a schedule,
`schedule` prints it, `taken N` / `skip N` mark entry N (1-based) for today.

## Data and credits

- No cloud service or account. NTP servers `pool.ntp.org`, `time.cloudflare.com`,
  `time.google.com` set the clock; the time zone comes from the embedded offline blob
  (timezone-boundary-builder, ODbL, (c) OpenStreetMap contributors; IANA tzdata).
- Setup portal runs on WiFiManager (MIT). UI built with TFT_eSPI and the shared
  `shared/cyd_core/` library.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 4 host tests (schedule parsing, next dose, labels)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    tools/preview/preview_main.cpp src/ui.cpp src/med_logic.cpp ^
    ../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
tools/preview/preview.exe
```
