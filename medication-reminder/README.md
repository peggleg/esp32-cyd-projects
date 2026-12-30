# Medication Reminder

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). An offline-capable dose
reminder: a large next-dose card, a daily list, TAKEN and SKIP buttons, and an on-device
medication editor (plus an optional phone setup portal). **Reminder only - not a medical
device.** It does not check doses, interactions or refills; always follow your prescriber's
instructions.

| Next dose | Dose due | Dark theme |
| --- | --- | --- |
| ![next dose](tools/preview/out_med.png) | ![due](tools/preview/out_med_due.png) | ![dark](tools/preview/out_med_dark.png) |

| Medications list | Edit entry | Name keyboard |
| --- | --- | --- |
| ![list](tools/preview/out_med_list.png) | ![edit](tools/preview/out_med_edit.png) | ![name](tools/preview/out_med_name.png) |

| Time keypad | Days picker |
| --- | --- |
| ![time](tools/preview/out_med_time.png) | ![days](tools/preview/out_med_days.png) |

## Flash

`medication-reminder-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789
panel), flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `medication-reminder-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 medication-reminder-2.4.bin`

SHA-256: `ea75bbb3ffe0e751dd19a230281f65eae70f2966bb3f34015e177e0a5d85f02c`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration if needed (tap the corner arrows).
2. Join the open Wi-Fi `CYD-Meds` and open `http://192.168.4.1`. Choose your 2.4 GHz
   network and enter home latitude/longitude (used for the local time zone). The portal
   also offers **8 optional medication slots**, each with name, time (`HH:MM`, 24-hour)
   and days (`daily`, `weekdays`, `weekends`, or a 7-character Monday-to-Sunday mask using
   letters and `-`, e.g. `MTW-F--` for Mon/Tue/Wed/Fri, `S-----S` for weekends). Leave the
   rows blank if you prefer to add medications later on the device.
3. The device syncs the clock over NTP and shows the next dose. Wi-Fi is only needed at
   boot for the clock; the schedule and today's TAKEN/SKIP marks are stored in flash.

From the home screen: **MEDS** opens the on-device medication editor; **SETUP** reopens the
portal for Wi-Fi, location and the optional portal fields; **CAL** in the top bar runs touch
calibration again; **DARK** / **LIGHT** switches theme.

## Using it

- The top card shows the next dose: name, time, countdown, or "overdue" in red once due.
  Tap **TAKEN** to record it, or **SKIP** when it is overdue. Both actions apply to today.
- The **TODAY** card lists today's doses in time order with `UPCOMING`, `DUE`, `TAKEN` or
  `SKIPPED`; tap a pending row to mark it taken.
- When all of today's doses are done, the next dose rolls over to the next scheduled day.
- Taken/skipped marks are kept per reminder and local calendar day, and survive restarts.
- No audible alarm is produced by the 2.4" build (visual reminder only). If the device is
  powered off or rebooting, no reminder is shown.

### Adding or changing medications on the device

Tap **MEDS** on the home screen. The list shows every entry (name, time, days). Tap a row
to edit it, or **+ ADD MEDICATION** to create one. The editor has three rows:

- **Name** — opens an on-screen keyboard: A-Z, 0-9, space, `-`, `DEL`, `OK`; up to 21
  characters.
- **Time** — opens a numeric keypad: type four digits in 24-hour form (e.g. `0800`,
  `1230`) and tap `OK`; `OK` only accepts valid times.
- **Days** — presets `Daily`, `Weekdays`, `Weekends`, plus individual Mon-Sun toggles;
  tap `DONE` to return.

**SAVE** stores the entry (and is disabled until the entry is valid); **DELETE** removes an
existing entry after a second confirming tap. Back discards unsaved edits. Each row is one
dose time, so a medicine taken twice a day uses two rows (same name, different times).
Up to **8 dose entries** can be stored, shared with the portal fields. Taken/skipped marks
are carried over for unchanged entries when you edit the schedule; a changed or new entry
starts fresh for the day. Saving updates the same flash schedule the portal uses.

Serial debug (`115200` baud): `schedule <Name HH:MM days; ...>` replaces the schedule,
`add <Name HH:MM days>` appends one entry, `delete N` removes entry N, `schedule` prints
all entries, `taken N` / `skip N` mark entry N (1-based) for today.

## Data and credits

- No cloud service or account. NTP servers `pool.ntp.org`, `time.cloudflare.com`,
  `time.google.com` set the clock; the time zone comes from the embedded offline blob
  (timezone-boundary-builder, ODbL, (c) OpenStreetMap contributors; IANA tzdata).
- Setup portal runs on WiFiManager (MIT). UI built with TFT_eSPI and the shared
  `shared/cyd_core/` library.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 8 host tests (schedule, next dose, editor validation, status remap)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    tools/preview/preview_main.cpp src/ui.cpp src/med_logic.cpp ^
    ../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
tools/preview/preview.exe
```
