# Kitchen Timers & Converter

Firmware for the ESP32-024 2.4" "Cheap Yellow Display" (CYD). Three independent countdown
timers plus a kitchen converter. It works fully offline; no Wi-Fi setup is needed.

| Timers | Running timer | Converter |
| --- | --- | --- |
| ![timers](tools/preview/out_timers_home.png) | ![running](tools/preview/out_timers_running.png) | ![converter](tools/preview/out_converter_temp.png) |

| Alarm pulse (home) | Alarm pulse (timer) |
| --- | --- |
| ![alarm home](tools/preview/out_timers_alarm.png) | ![alarm timer](tools/preview/out_timers_alarm_timer.png) |

| Sleep setting |
| --- |
| ![sleep](tools/preview/out_timers_sleep.png) |

## Flash

`kitchen-timers-2.4.bin` is a merged 4 MB image for the 2.4" ESP32-024 CYD (ST7789 panel),
flashed at offset `0x0`:

- Browser (desktop Chrome/Edge/Firefox 151+): open
  <https://espressif.github.io/esptool-js/>, connect the board's port, add
  `kitchen-timers-2.4.bin` at flash address `0x0` and click Program.
- Command line: `esptool.py --chip esp32 --port COMx write_flash 0x0 kitchen-timers-2.4.bin`

SHA-256: `19bef924bd8d1af05f6c1287ff8c36f40819e2c970b9003884aadc7e1f49436e`

A 2.8" (ESP32-2432S028) image is not included yet.

## Using it

- **Home:** three timer cards show state (`READY`, `RUNNING`, `PAUSED`, `TIME'S UP`),
  remaining time and a progress bar. Tap a card to open that timer. `CONVERT` in the top
  bar or `CONVERTER` on a timer opens the unit converter. `DARK` / `LIGHT` toggles theme
  (saved on the device).
- **Timer screen:** big remaining time and progress bar; `+1m`, `+5m`, `+10m`, `+30m`,
  `+1h` presets; `START` / `PAUSE`; `CLEAR`; `CUSTOM TIME` opens the keypad (digits 0-9,
  DEL, OK, tap the unit to switch `MIN` / `SEC` / `HRS`). Each timer can hold up to 12
  hours. When a timer reaches zero the card shows `TIME'S UP` in red and the timer screen
  offers `STOP ALARM`; adding time clears the alarm. Timers keep running while you use
  other screens.
- **Converter:** choose `TEMP` (°C ↔ °F), `WEIGHT` (g ↔ oz) or `VOLUME` (ml ↔ US cup);
  type a value on the keypad; `SWAP` reverses the direction; results update as you type.
  Constants: 1 oz = 28.3495 g, 1 US cup = 236.588 ml.

### Alarm and optional speaker

When a timer finishes, the finished card and `TIME'S UP` / `STOP ALARM` pulse at about 2 Hz
and a triple beep sounds, repeating after a 5-second gap, for up to 5 minutes, or until you
tap **STOP ALARM** / **CLEAR** (adding time clears the finished state too). If another timer
finishes while the alarm is running, the 5-minute window restarts and it beeps immediately.
After the 5-minute window the card stays in its static red `TIME'S UP` state until stopped.
The visual pulse runs whether or not a speaker is connected.

Tap **VOL** in the bottom-right of the home screen to cycle the alarm volume between
**25%**, **50%** and **100%** (default 25%). The setting is saved in flash and takes effect
on the next beep.

### Screen sleep

When no timer has any time set or left, the screen turns off after **5 minutes** by
default. Tap **SLEEP** next to **VOL** on the home screen to change the timeout between
**1 and 30 minutes** in 1-minute steps; **DONE** (or Back) returns home and the setting is
saved in flash. Any timer that is running, paused with time left, or showing `TIME'S UP`
keeps the screen on. Touching the screen wakes it; the first tap only wakes the screen and
does not press the control underneath.

The speaker output is optional. Both CYD boards have a small amplifier on GPIO26 leading
to a 2-pin speaker socket (labelled `P4`; 1.25 mm or PH2.0 depending on board revision —
check the pitch before buying a plug). Connect an **8 Ω speaker** there to hear the alarm.
Nothing needs to be connected for the firmware to work, and plugging in a speaker later
needs no reflash. Do not connect a speaker directly to a GPIO pin without the amplifier.
All alarm timing is non-blocking, so touch and countdowns keep working while it beeps.

Touch calibration runs on first boot (tap the four corner arrows). Tap **CAL** in the top
bar on any screen to run the calibration again. Timers are kept in RAM and reset if the
board loses power or is restarted; the theme choice and alarm volume persist in flash. No
personal data or network access is involved.

Serial debug (`115200` baud): `timer <1-3> <seconds>` starts a timer for the test (e.g.
`timer 1 5`), `clear <1-3>` stops it, `vol` prints the current volume while `vol 25`,
`vol 50` or `vol 100` sets it, and `sleep` / `sleep <1-30>` prints or sets the screen
sleep timeout in minutes.

## Build and test

```bash
pio run -e esp32dev -t upload    # build and flash (2.4" CYD)
pio test -e native               # 6 host tests (timer flow, formatting, conversions, alarm pattern)
```

Desktop preview renderer:

```bash
g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
    tools/preview/preview_main.cpp src/ui.cpp src/timer_logic.cpp src/converters.cpp ^
    ../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
tools/preview/preview.exe
```

Built with TFT_eSPI and the shared `shared/cyd_core/` board/theme helpers (MIT).
