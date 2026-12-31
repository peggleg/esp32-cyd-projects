// Medication Reminder screen drawing and hit testing (320x240 landscape CYD).
#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "med_logic.h"

namespace medui {

constexpr int W = 320;
constexpr int H = 240;
constexpr int THEME_X = 272, THEME_Y = 3, THEME_W = 42, THEME_H = 18;
constexpr int CAL_X = 176, CAL_Y = 3, CAL_W = 34, CAL_H = 18;
constexpr int MEDS_X = 8, SETUP_X = 68, FOOT_Y = 210, FOOT_W = 54, FOOT_H = 20;
constexpr int TAKEN_X = 236, TAKEN_Y = 84, TAKEN_W = 68, TAKEN_H = 26;
constexpr int SKIP_X = 164, SKIP_Y = 84, SKIP_W = 64, SKIP_H = 26;

enum class Screen { Main, List, Edit, NamePad, TimePad, Days, Dose, DoseAmount };

struct Model {
  bool light = true;
  bool haveClock = false;
  time_t now = 0;
  char message[72] = "";
  Schedule sched;
  NextDose next;
  int todayIdx[kMaxReminders] = {0};
  int todayCount = 0;
  int todayPage = 0;  // 4 rows per page on the TODAY card
  uint32_t statusDay[kMaxReminders] = {0};
  uint8_t statusVal[kMaxReminders] = {0};
  uint8_t volume = 0;  // 0 = 25%, 1 = 50%, 2 = 100%

  // On-device editor state.
  Screen screen = Screen::Main;
  int editIndex = -1;  // -1 while adding a new entry
  int listPage = 0;    // 8 rows per page in the MEDICATIONS list
  Reminder draft;
  char timeDigits[5] = "";    // up to 4 keypad digits for TimePad
  char doseDigits[6] = "";    // up to 4 chars (99.9) for DoseAmount
  bool deleteArmed = false;
  bool shift = true;  // name keyboard: next letter uppercase

  // Alarm state (pulsing due card + audible tone).
  bool alarmActive = false;
  bool alarmPhase = false;
};

void begin(TFT_eSPI* display);
void draw(const Model& m);
void drawBoot(const char* title, const char* subtitle);
void drawPortal(const char* apName, const char* ip);
void drawMessage(const char* title, const char* line1, const char* line2);

bool themeHit(int x, int y);
bool calHit(int x, int y);
bool medsHit(int x, int y);
bool setupHit(int x, int y);
bool volHit(int x, int y);
bool takenHit(int x, int y);
bool skipHit(int x, int y);
// Row index (0..3) of the visible today page at (x, y), or -1.
int todayRowHit(int x, int y);
bool todayPrevHit(int x, int y);
bool todayNextHit(int x, int y);

// Editor screens.
bool backHit(int x, int y);
int listRowHit(int x, int y);  // 0..7 on the visible page, or -1
bool listPrevHit(int x, int y);
bool listNextHit(int x, int y);
bool listAddHit(int x, int y);
bool editNameHit(int x, int y);
bool editTimeHit(int x, int y);
bool editDaysHit(int x, int y);
bool editDoseHit(int x, int y);
bool saveHit(int x, int y);
bool deleteHit(int x, int y);
// Name keyboard: printable char (letters return uppercase; caller applies shift),
// 128 = DEL, 129 = OK, 130 = SHIFT, -1 = none.
int keypadHit(int x, int y);
// Time keypad: 0..9 digit, 10 = DEL, 11 = OK, -1 = none.
int timeKeyHit(int x, int y);
int daysPresetHit(int x, int y);  // 0 daily, 1 weekdays, 2 weekends, -1 none
int daysDayHit(int x, int y);     // 0 Mon .. 6 Sun, -1 none
bool daysDoneHit(int x, int y);
// Dose screen: amount row opens the amount keypad; unit grid returns DoseUnit (1..10).
bool doseAmountHit(int x, int y);
int doseUnitHit(int x, int y);
bool doseDoneHit(int x, int y);
// Amount keypad: 0..9 digit, 10 = '.', 11 = DEL, 12 = OK, -1 = none.
int doseKeyHit(int x, int y);

}  // namespace medui
