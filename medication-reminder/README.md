# Medication Reminder

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). An offline-capable dose
reminder: a large next-dose card, a daily list, TAKEN and SKIP buttons, and an on-device
medication editor (plus an optional phone setup portal). **Reminder only - not a medical
device.** It does not check doses, interactions or refills; always follow your prescriber's
instructions.

| Next dose | Dose due | Alarm pulse | Dark theme |
| --- | --- | --- | --- |
| ![next dose](tools/preview/out_med.png) | ![due](tools/preview/out_med_due.png) | ![alarm](tools/preview/out_med_alarm.png) | ![dark](tools/preview/out_med_dark.png) |

| Medications list | Edit entry | Name keyboard |
| --- | --- | --- |
| ![list](tools/preview/out_med_list.png) | ![edit](tools/preview/out_med_edit.png) | ![name](tools/preview/out_med_name.png) |

| Time keypad | Days picker |
| --- | --- |
| ![time](tools/preview/out_med_time.png) | ![days](tools/preview/out_med_days.png) |

| List page 2 (24 entries) | List page 3 (full) | TODAY page 2 |
| --- | --- | --- |
| ![list page 2](tools/preview/out_med_list_page2.png) | ![list page 3](tools/preview/out_med_list_page3.png) | ![today page 2](tools/preview/out_med_today_page2.png) |

| Dose picker | Amount keypad |
| --- | --- |
| ![dose](tools/preview/out_med_dose.png) | ![amount](tools/preview/out_med_amount.png) |

## Flash

`medication-reminder-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789
panel), flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `medication-reminder-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 medication-reminder-2.4.bin`

SHA-256: `49de1c8b5c61568ca2baca19ef5f101e087749a8a6762fb2b7a9084e1eb88ad7`

A 2.8" (ESP32-2432S028) image is not included yet.

## First boot and setup

1. Touch calibration if needed (tap the corner arrows).
2. Join the open Wi-Fi `Medication Reminder` and open `http://192.168.4.1`. Choose your
   2.4 GHz network and enter home latitude/longitude (used for the local time zone). The
   portal also offers **24 optional medication slots**, each with name, time (`HH:MM`,
   24-hour), days (`daily`, `weekdays`, `weekends`, or a 7-character Monday-to-Sunday mask
   using letters and `-`, e.g. `MTW-F--` for Mon/Tue/Wed/Fri, `S-----S` for weekends) and
   dose (`2 tablets`, `5 ml`, etc.). Saved entries are shown and a **+ Add medication**
   button reveals the next row, up to 24. Leave extra rows blank if you prefer to add
   medications later on the device.
3. The device syncs the clock over NTP and shows the next dose. Wi-Fi is only needed at
   boot for the clock; the schedule and today's TAKEN/SKIP marks are stored in flash.

From the home screen: **MEDS** opens the on-device medication editor; **SETUP** reopens the
portal for Wi-Fi, location and the optional portal fields; **CAL** in the top bar runs touch
calibration again; **DARK** / **LIGHT** switches theme.

## Using it

- The top card shows the next dose: name, dose (e.g. `2 tablets`) underneath, time, and
  countdown, or "overdue" in red once due. Tap **TAKEN** to record it, or **SKIP** when it
  is overdue. Both actions apply to today.
- The **TODAY** card lists today's doses in time order, 4 per page with `<` / `>` and a
  page number (e.g. `2/6`). Upcoming rows show the dose on the right (e.g. `2 tablets`);
  past, taken and skipped rows show `DUE`, `TAKEN` or `SKIPPED`. Tap a pending row to mark
  it taken.
- When all of today's doses are done, the next dose rolls over to the next scheduled day.
- Taken/skipped marks are kept per reminder and local calendar day, and survive restarts.
- If the device is powered off or rebooting, no reminder is shown.

### Alarm and optional speaker

When a dose becomes due/overdue, the **DOSE DUE** card pulses red/white at about 2 Hz and a
triple beep sounds, repeating after a 5-second gap, for up to 5 minutes, or until you tap
**TAKEN** or **SKIP**. The visual pulse runs whether or not a speaker is connected; after
the 5-minute window the card stays in its static red due state until handled.

Tap **VOL** on the home screen to cycle the alarm volume between **25%**, **50%** and
**100%** (default 25%). The setting is saved in flash and takes effect on the next beep.
The volume button is on the home screen footer next to **MEDS** and **SETUP**.

The speaker output is optional. Both CYD boards have a small amplifier on GPIO26 leading
to a 2-pin speaker socket (labelled `P4`; 1.25 mm or PH2.0 depending on board revision —
check the pitch before buying a plug). Connect an **8 Ω speaker** there to hear the alarm;
nothing needs to be connected for the firmware to work, and plugging in a speaker later
needs no reflash. Do not connect a speaker directly to a GPIO pin without the amplifier.
All alarm timing is non-blocking, so touch and redraws keep working while it beeps.

### Adding or changing medications on the device

Tap **MEDS** on the home screen. The list shows 8 entries per page (name, dose, time, days)
with `<` / `>` paging and a page number (e.g. `2/3`). Tap a row to edit it, or
**+ ADD MEDICATION** to create one (the list jumps to the new entry's page). The editor has
four rows:

- **Name** — opens an on-screen keyboard: A-Z/a-z, 0-9, space, `-`, `DEL`, `OK`; up to 21
  characters. It has a **SHIFT** key for upper/lower case: new entries start shifted (first
  letter uppercase), typing a letter drops to lowercase, a space shifts the next word and
  SHIFT toggles manually; key labels show the current case and names keep their typed case.
- **Time** — opens a numeric keypad: type four digits in 24-hour form (e.g. `0800`,
  `1230`) and tap `OK`; `OK` only accepts valid times.
- **Days** — presets `Daily`, `Weekdays`, `Weekends`, plus individual Mon-Sun toggles;
  tap `DONE` to return.
- **Dose** — starts blank (no default). Tap **AMOUNT** to type a number from `0.1` to
  `99.9` (up to one decimal, e.g. `0.5`, `2`, `10`) and pick one of ten units:
  `tablet`, `pill`, `capsule`, `ml`, `drop`, `spray`, `puff`, `sachet`, `patch`, `unit`.
  The preview shows the wording that will be used: `1 tablet` / `2 tablets`,
  `1 patch` / `2 patches`, `5 ml` (ml never changes), `0.5 tablets`; the singular is used
  only for exactly 1. Tap **DONE** to return.

**SAVE** stores the entry (and is disabled until name, time, days and dose are set);
**DELETE** removes an existing entry after a second confirming tap. Back discards unsaved
edits. Each row is one dose time, so a medicine taken twice a day uses two rows (same name,
different times). Up to **24 dose entries** can be stored, shared with the portal fields.
Entries saved by older firmware without a dose still load and show no dose; editing them
requires choosing a dose before saving. Taken/skipped marks are carried over for unchanged
entries when you edit the schedule; a changed or new entry starts fresh for the day. Saving
updates the same flash schedule the portal uses.

Serial debug (`115200` baud): `schedule <Name HH:MM days [dose]; ...>` replaces the
schedule (dose optional for legacy entries), `add <Name HH:MM days dose>` appends one
entry (dose required), `delete N` removes entry N, `schedule` prints all entries,
`taken N` / `skip N` mark entry N (1-based) for today. Dose examples: `2 tablets`,
`5 ml`, `0.5 tablets`.

## Data and credits

- No cloud service or account. NTP servers `pool.ntp.org`, `time.cloudflare.com`,
  `time.google.com` set the clock; the time zone comes from the embedded offline blob
  (timezone-boundary-builder, ODbL, (c) OpenStreetMap contributors; IANA tzdata).
- Setup portal runs on WiFiManager (MIT). UI built with TFT_eSPI and the shared
  `shared/cyd_core/` library.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 14 host tests (schedule, next dose, editor, status remap, alarm, case, 24-slot round trip, dose units/parse/amount)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    tools/preview/preview_main.cpp src/ui.cpp src/med_logic.cpp ^
    ../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
tools/preview/preview.exe
```
