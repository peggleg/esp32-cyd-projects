// Medication Reminder - ESP32-024 (2.4" CYD)
// Offline dose reminders with an on-device medication editor plus an optional phone setup
// portal; keeps time via NTP and the local zone from the home coordinates.
// Reminder only - not a medical device.
#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include <alarm_pattern.h>

#include "cyd_core.h"
#include "med_logic.h"
#include "provisioning.h"
#include "ui.h"

namespace {

TFT_eSPI tft = TFT_eSPI();
medui::Model g_model;
PortalSpec g_portal{"Medication Reminder", "medication-reminder", "Medication Reminder"};

float g_lat = 0.0f;
float g_lon = -0.8130f;
char g_tzName[40] = "UTC";

Schedule g_sched;
uint32_t g_statusDay[kMaxReminders] = {0};
uint8_t g_statusVal[kMaxReminders] = {0};
uint32_t g_lastDrawMs = 0;
String g_drawKey;
char g_serialLine[kScheduleTextLen];
size_t g_serialLen = 0;
bool g_deleteArmed = false;
uint32_t g_deleteArmedUntil = 0;

// Med alarm: triple beep, then a 5 s gap, repeated for up to 5 min; visual pulse always runs.
// LEDC duty near 50% is the loudest AC square wave through the amp; 25/50/100% volume map
// to duties whose fundamental amplitudes are about 0.25/0.5/1.0 of the maximum.
constexpr uint8_t kVolDuty[3] = {21, 43, 128};
constexpr uint8_t kVolPct[3] = {25, 50, 100};
constexpr uint8_t kVolCount = 3;
uint8_t g_volume = 0;

ToneAlarm g_medAlarm;
bool g_alarmKeyValid = false;
int g_alarmKeyIdx = -1;
time_t g_alarmKeyDue = 0;
bool g_toneSounding = false;
bool g_alarmEndLogged = false;

// ---- NVS -------------------------------------------------------------------

void loadSchedule() {
  Preferences prefs;
  if (!prefs.begin("cyd", true)) return;
  const String text = prefs.getString("medsched", "");
  prefs.end();
  if (text.length() > 0) {
    Schedule s;
    if (parseSchedule(text.c_str(), s)) g_sched = s;
  }
}

void saveScheduleText(const String& text) {
  Preferences prefs;
  if (!prefs.begin("cyd", false)) return;
  prefs.putString("medsched", text);
  prefs.end();
}

void loadTaken() {
  Preferences prefs;
  if (!prefs.begin("cyd", true)) return;
  for (int i = 0; i < kMaxReminders; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "md%d", i);
    const uint32_t v = prefs.getUInt(key, 0);
    g_statusDay[i] = v >> 2;
    g_statusVal[i] = static_cast<uint8_t>(v & 3u);
  }
  prefs.end();
}

void saveTaken(int i) {
  if (i < 0 || i >= kMaxReminders) return;
  Preferences prefs;
  if (!prefs.begin("cyd", false)) return;
  char key[8];
  snprintf(key, sizeof(key), "md%d", i);
  prefs.putUInt(key, (g_statusDay[i] << 2) | (g_statusVal[i] & 3u));
  prefs.end();
}

void saveAllTaken() {
  Preferences prefs;
  if (!prefs.begin("cyd", false)) return;
  for (int i = 0; i < kMaxReminders; ++i) {
    char key[8];
    snprintf(key, sizeof(key), "md%d", i);
    prefs.putUInt(key, (g_statusDay[i] << 2) | (g_statusVal[i] & 3u));
  }
  prefs.end();
}

int32_t todayKey() {
  const time_t now = time(nullptr);
  struct tm tm;
#ifdef _WIN32
  localtime_s(&tm, &now);
#else
  localtime_r(&now, &tm);
#endif
  return localDayKey(tm);
}

// ---- Model / schedule ------------------------------------------------------

void refreshModel() {
  g_model.light = cyd::isLight();
  g_model.now = cyd::clockReady() ? time(nullptr) : 0;
  g_model.haveClock = cyd::clockReady();
  g_model.sched = g_sched;
  for (int i = 0; i < kMaxReminders; ++i) {
    g_model.statusDay[i] = g_statusDay[i];
    g_model.statusVal[i] = g_statusVal[i];
  }
  g_model.next = NextDose{};
  g_model.todayCount = 0;
  if (g_model.haveClock) {
    g_model.next = nextDose(g_sched, time(nullptr), g_statusDay, g_statusVal);
    g_model.todayCount = todaysDoses(g_sched, time(nullptr), g_model.todayIdx, kMaxReminders);
  }
  const int todayPages = g_model.todayCount > 0 ? (g_model.todayCount + 3) / 4 : 1;
  if (g_model.todayPage >= todayPages) g_model.todayPage = todayPages - 1;
  if (g_model.todayPage < 0) g_model.todayPage = 0;
  const int listPages = g_sched.count > 0 ? (g_sched.count + 7) / 8 : 1;
  if (g_model.listPage >= listPages) g_model.listPage = listPages - 1;
  if (g_model.listPage < 0) g_model.listPage = 0;
  g_model.volume = g_volume < kVolCount ? g_volume : 0;
  g_model.deleteArmed = g_deleteArmed;
}

void disarmDelete() {
  g_deleteArmed = false;
  g_deleteArmedUntil = 0;
  g_model.deleteArmed = false;
}

void moveTo(medui::Screen screen) {
  disarmDelete();
  g_model.screen = screen;
  g_drawKey = "";
}

void markStatus(int idx, uint8_t status) {
  if (idx < 0 || idx >= kMaxReminders || idx >= g_sched.count) return;
  g_statusDay[idx] = static_cast<uint32_t>(todayKey());
  g_statusVal[idx] = status;
  saveTaken(idx);
  Serial.printf("[med] %s: %s\n", g_sched.items[idx].name, status == 1 ? "taken" : "skipped");
}

// Replaces the schedule, carries today's taken/skipped marks across by matching entries
// (name + time + days), and persists both the schedule and the status slots.
void commitSchedule(const Schedule& next) {
  uint32_t newDay[kMaxReminders] = {0};
  uint8_t newVal[kMaxReminders] = {0};
  remapStatus(g_sched, g_statusDay, g_statusVal, next, newDay, newVal);
  g_sched = next;
  for (int i = 0; i < kMaxReminders; ++i) {
    g_statusDay[i] = newDay[i];
    g_statusVal[i] = newVal[i];
  }
  saveAllTaken();
  char text[kScheduleTextLen] = "";
  if (g_sched.count == 0 || formatSchedule(g_sched, text, sizeof(text))) {
    saveScheduleText(String(text));
  } else {
    snprintf(g_model.message, sizeof(g_model.message), "Schedule too long to save");
  }
  refreshModel();
  g_drawKey = "";
}

void stopTone() {
  if (g_toneSounding) {
    cyd::toneOff();
    g_toneSounding = false;
  }
}

void pauseAlarmForBlocking() {
  g_medAlarm.stop();
  stopTone();
  g_alarmKeyValid = false;
  g_alarmEndLogged = false;
  g_model.alarmActive = false;
  g_model.alarmPhase = false;
}

void updateAlarm(uint32_t nowMs) {
  const bool overdue =
      g_model.haveClock && g_model.next.index >= 0 && g_model.next.overdue && g_model.next.today;
  if (!overdue) {
    stopTone();
    if (g_alarmKeyValid || g_medAlarm.active()) g_medAlarm.stop();
    g_alarmKeyValid = false;
    g_alarmEndLogged = false;
    g_model.alarmActive = false;
    g_model.alarmPhase = false;
    return;
  }

  const bool newKey = !g_alarmKeyValid || g_alarmKeyIdx != g_model.next.index ||
                      g_alarmKeyDue != g_model.next.due;
  if (newKey) {
    g_alarmKeyValid = true;
    g_alarmKeyIdx = g_model.next.index;
    g_alarmKeyDue = g_model.next.due;
    g_alarmEndLogged = false;
    g_medAlarm.start(nowMs);
    const Reminder& r = g_sched.items[g_model.next.index];
    Serial.printf("[alarm] due: %s %02u:%02u - triple beep, 5 s gap, up to 5 min\n", r.name,
                  r.hour, r.minute);
  }

  const bool tone = g_medAlarm.update(nowMs);
  if (tone && !g_toneSounding) {
    cyd::toneOn(kVolDuty[g_volume < kVolCount ? g_volume : 0]);
    g_toneSounding = true;
    Serial.println("[alarm] burst");
  } else if (!tone && g_toneSounding) {
    stopTone();
  }
  g_model.alarmActive = g_medAlarm.active();
  g_model.alarmPhase = g_model.alarmActive && (((nowMs / 500u) & 1u) != 0);
  if (g_alarmKeyValid && !g_medAlarm.active() && !g_alarmEndLogged) {
    g_alarmEndLogged = true;
    Serial.println("[alarm] 5-minute window ended");
  }
}

// ---- Setup portal ----------------------------------------------------------

void showPortal(const char* apName, const char* ip) {
  Serial.printf("[portal] AP '%s' at %s\n", apName ? apName : "?", ip ? ip : "?");
  medui::drawPortal(apName, ip);
}

bool parseTimeStrings(const String& text, uint8_t& hour, uint8_t& minute) {
  const char* s = text.c_str();
  char* end = nullptr;
  const long h = strtol(s, &end, 10);
  if (end == s || *end != ':') return false;
  const char* mStart = end + 1;
  const long m = strtol(mStart, &end, 10);
  if (end == mStart) return false;
  while (*end == ' ') ++end;
  if (*end != 0) return false;
  if (h < 0 || h > 23 || m < 0 || m > 59) return false;
  hour = static_cast<uint8_t>(h);
  minute = static_cast<uint8_t>(m);
  return true;
}

String daysToken(uint8_t days) {
  if (days == 0x7F) return "daily";
  if (days == 0x1F) return "weekdays";
  if (days == 0x60) return "weekends";
  char mask[8];
  for (int d = 0; d < 7; ++d) mask[d] = (days & (1u << d)) ? "MTWTFSS"[d] : '-';
  mask[7] = 0;
  return String(mask);
}

void applyPortalFields(const std::vector<String>& values) {
  if (values.size() < static_cast<size_t>(kMaxReminders) * 4) return;
  Schedule tmp;
  for (int i = 0; i < kMaxReminders; ++i) {
    const size_t base = static_cast<size_t>(i) * 4;
    String name = values[base];
    String time = values[base + 1];
    String days = values[base + 2];
    String dose = values[base + 3];
    name.trim();
    time.trim();
    days.trim();
    dose.trim();
    if (name.length() == 0 && time.length() == 0 && days.length() == 0 && dose.length() == 0) continue;
    if (name.length() == 0 || time.length() == 0 || days.length() == 0) {
      snprintf(g_model.message, sizeof(g_model.message), "Medication %d needs name, time and days", i + 1);
      Serial.printf("[med] portal rejected: slot %d incomplete\n", i + 1);
      return;
    }
    uint8_t hour = 0, minute = 0;
    if (!parseTimeStrings(time, hour, minute)) {
      snprintf(g_model.message, sizeof(g_model.message), "Medication %d: time must be HH:MM", i + 1);
      Serial.printf("[med] portal rejected: slot %d bad time '%s'\n", i + 1, time.c_str());
      return;
    }
    const uint8_t mask = daysFromToken(days.c_str());
    if (mask == 0) {
      snprintf(g_model.message, sizeof(g_model.message), "Medication %d: days not recognised", i + 1);
      Serial.printf("[med] portal rejected: slot %d bad days '%s'\n", i + 1, days.c_str());
      return;
    }
    uint16_t doseTenths = 0;
    uint8_t doseUnit = 0;
    if (dose.length() > 0 && !parseDose(dose.c_str(), doseTenths, doseUnit)) {
      snprintf(g_model.message, sizeof(g_model.message), "Medication %d: dose like 2 tablets", i + 1);
      Serial.printf("[med] portal rejected: slot %d bad dose '%s'\n", i + 1, dose.c_str());
      return;
    }
    if (name.length() >= kReminderNameLen) {
      snprintf(g_model.message, sizeof(g_model.message), "Medication %d name is too long (max 21)", i + 1);
      Serial.printf("[med] portal rejected: slot %d name too long\n", i + 1);
      return;
    }
    if (tmp.count >= kMaxReminders) {
      snprintf(g_model.message, sizeof(g_model.message), "Too many medications (max %d)", kMaxReminders);
      return;
    }
    Reminder& r = tmp.items[tmp.count++];
    r = Reminder{};
    snprintf(r.name, sizeof(r.name), "%s", name.c_str());
    r.hour = hour;
    r.minute = minute;
    r.days = mask;
    r.doseTenths = doseTenths;
    r.doseUnit = doseUnit;
    r.enabled = true;
  }
  commitSchedule(tmp);
  Serial.printf("[med] portal schedule saved: %d reminder(s)\n", g_sched.count);
  g_model.message[0] = 0;
  g_drawKey = "";
}

// CSS/JS for the setup portal: only show saved rows (or the first row), and reveal the next
// row on "+ Add medication". All 24*4 inputs stay in the form, hidden ones submit empty.
std::string buildMedPortalHead() {
  char num[8];
  snprintf(num, sizeof(num), "%d", kMaxReminders);
  std::string js;
  js.reserve(2000);
  js += "<style>#med-add{display:block;margin:10px 0;padding:8px 14px;font-size:16px;cursor:pointer;}</style>";
  js += "<script>document.addEventListener('DOMContentLoaded',function(){var MAX=";
  js += num;
  js += ";function el(id){return document.getElementById(id);}";
  js += "function val(id){var e=el(id);return e?e.value.trim():'';}";
  js += "var rows=[];";
  js += "for(var n=1;n<=MAX;n++){";
  js += "var start=document.querySelector(\"label[for='med\"+n+\"n']\");";
  js += "var end=el('med'+n+'q');";
  js += "if(!start||!end)continue;";
  js += "var nodes=[],w=document.createTreeWalker(document.body,NodeFilter.SHOW_ELEMENT),on=false,node;";
  js += "while((node=w.nextNode())){if(node===start)on=true;if(on)nodes.push(node);if(node===end)break;}";
  js += "var keys=['n','t','d','q'],filled=false;";
  js += "for(var j=0;j<4;j++){if(val('med'+n+keys[j]))filled=true;}";
  js += "rows.push({n:n,nodes:nodes,filled:filled});";
  js += "}";
  js += "function show(row,vis){for(var i=0;i<row.nodes.length;i++)row.nodes[i].style.display=vis?'':'none';}";
  js += "var visible=0;for(var i=0;i<rows.length;i++){show(rows[i],false);if(rows[i].filled)visible=i+1;}";
  js += "if(visible<1)visible=1;for(var i=0;i<visible;i++)show(rows[i],true);";
  js += "var last=rows.length?el('med'+rows[rows.length-1].n+'q'):null;";
  js += "if(!last||!last.parentNode)return;";
  js += "var add=document.createElement('button');add.type='button';add.id='med-add';add.textContent='+ Add medication';";
  js += "last.parentNode.insertBefore(add,last.nextSibling);";
  js += "function refresh(){add.style.display=visible<rows.length?'block':'none';}";
  js += "add.addEventListener('click',function(){if(visible>=rows.length)return;show(rows[visible],true);visible++;refresh();var inp=el('med'+rows[visible-1].n+'n');if(inp)inp.focus();});";
  js += "refresh();});</script>";
  return js;
}

void buildPortalFields() {
  g_portal.fields.clear();
  g_portal.fields.reserve(static_cast<size_t>(kMaxReminders) * 4);
  g_portal.headHtml = buildMedPortalHead();
  for (int i = 0; i < kMaxReminders; ++i) {
    char label[80];
    char id[16];
    PortalField nameField;
    snprintf(id, sizeof(id), "med%dn", i + 1);
    snprintf(label, sizeof(label), "Medication %d name", i + 1);
    nameField.id = id;
    nameField.label = label;
    nameField.length = kReminderNameLen;
    nameField.load = [i](String& out) {
      out = i < g_sched.count ? String(g_sched.items[i].name) : String("");
    };
    g_portal.fields.push_back(nameField);

    PortalField timeField;
    snprintf(id, sizeof(id), "med%dt", i + 1);
    snprintf(label, sizeof(label), "Medication %d time (HH:MM, 24-hour)", i + 1);
    timeField.id = id;
    timeField.label = label;
    timeField.length = 8;
    timeField.load = [i](String& out) {
      if (i < g_sched.count) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%02u:%02u", g_sched.items[i].hour, g_sched.items[i].minute);
        out = buf;
      } else {
        out = "";
      }
    };
    g_portal.fields.push_back(timeField);

    PortalField daysField;
    snprintf(id, sizeof(id), "med%dd", i + 1);
    snprintf(label, sizeof(label), "Medication %d days (daily, weekdays, weekends or MTWTFSS)", i + 1);
    daysField.id = id;
    daysField.label = label;
    daysField.length = 12;
    daysField.load = [i](String& out) {
      out = i < g_sched.count ? daysToken(g_sched.items[i].days) : String("");
    };
    g_portal.fields.push_back(daysField);

    PortalField doseField;
    snprintf(id, sizeof(id), "med%dq", i + 1);
    snprintf(label, sizeof(label), "Medication %d dose (e.g. 1 tablet, 2 tablets, 5 ml)", i + 1);
    doseField.id = id;
    doseField.label = label;
    doseField.length = 16;
    doseField.load = [i](String& out) {
      if (i < g_sched.count) {
        char buf[32];
        formatDose(g_sched.items[i].doseTenths, g_sched.items[i].doseUnit, buf, sizeof(buf));
        out = buf;
      } else {
        out = "";
      }
    };
    g_portal.fields.push_back(doseField);
  }
  g_portal.saveFields = [](const std::vector<String>& values) { applyPortalFields(values); };
}

void applyPortalSchedule(const char* text) {
  Schedule tmp;
  const bool empty = !text || !*text;
  if (!empty && !parseSchedule(text, tmp)) {
    Serial.printf("[med] schedule text not understood: %s\n", text ? text : "");
    snprintf(g_model.message, sizeof(g_model.message), "Schedule not understood - unchanged");
    return;
  }
  commitSchedule(empty ? Schedule{} : tmp);
  Serial.printf("[med] schedule saved: %d reminder(s)\n", g_sched.count);
  g_model.message[0] = 0;
  g_drawKey = "";
}

bool openSetup() {
  g_model.message[0] = 0;
  moveTo(medui::Screen::Main);
  const bool ok = reopenSetupPortal(g_portal, showPortal, 180);
  float lat = 0.0f, lon = 0.0f;
  if (loadLocation(lat, lon)) {
    g_lat = lat;
    g_lon = lon;
    snprintf(g_tzName, sizeof(g_tzName), "%s", cyd::applyTimezone(g_lat, g_lon));
  }
  loadSchedule();
  refreshModel();
  Serial.printf("[setup] portal closed (ok=%d), %d reminder(s)\n", ok ? 1 : 0, g_sched.count);
  g_drawKey = "";
  return ok;
}

// ---- On-device editor ------------------------------------------------------

void beginAdd() {
  g_model.message[0] = 0;
  if (g_sched.count >= kMaxReminders) {
    snprintf(g_model.message, sizeof(g_model.message), "%d entries max", kMaxReminders);
    refreshModel();
    g_drawKey = "";
    return;
  }
  g_model.editIndex = -1;
  g_model.draft = Reminder{};
  g_model.draft.hour = 8;
  g_model.draft.minute = 0;
  g_model.draft.days = 0x7F;
  g_model.draft.name[0] = 0;
  g_model.timeDigits[0] = 0;
  g_model.doseDigits[0] = 0;
  g_model.shift = true;  // start new names with a capital
  moveTo(medui::Screen::Edit);
}

void beginEdit(int idx) {
  if (idx < 0 || idx >= g_sched.count) return;
  g_model.message[0] = 0;
  g_model.editIndex = idx;
  g_model.draft = g_sched.items[idx];
  g_model.draft.enabled = true;
  g_model.timeDigits[0] = 0;
  g_model.doseDigits[0] = 0;
  g_model.shift = false;
  moveTo(medui::Screen::Edit);
}

void saveDraft() {
  Reminder r = g_model.draft;
  trimName(r.name);
  if (!validReminder(r)) {
    snprintf(g_model.message, sizeof(g_model.message), "Enter a name, dose and at least one day");
    refreshModel();
    g_drawKey = "";
    return;
  }
  Schedule tmp = g_sched;
  if (!setScheduleEntry(tmp, g_model.editIndex, r)) {
    snprintf(g_model.message, sizeof(g_model.message), "Could not save entry (max %d)", kMaxReminders);
    refreshModel();
    g_drawKey = "";
    return;
  }
  const bool adding = g_model.editIndex < 0;
  commitSchedule(tmp);
  g_model.message[0] = 0;
  Serial.printf("[med] %s: %s %02u:%02u days=0x%02X (%d total)\n", adding ? "added" : "updated",
                r.name, r.hour, r.minute, r.days, g_sched.count);
  if (adding && g_sched.count > 0) g_model.listPage = (g_sched.count - 1) / 8;
  g_model.editIndex = -1;
  moveTo(medui::Screen::List);
  refreshModel();
}

void deleteDraft() {
  if (g_model.editIndex < 0 || g_model.editIndex >= g_sched.count) return;
  const int idx = g_model.editIndex;
  Schedule tmp = g_sched;
  const char* name = g_sched.items[idx].name;
  deleteScheduleEntry(tmp, idx);
  commitSchedule(tmp);
  Serial.printf("[med] deleted #%d %s (%d total)\n", idx + 1, name, g_sched.count);
  g_model.editIndex = -1;
  g_model.message[0] = 0;
  moveTo(medui::Screen::List);
  refreshModel();
}

// ---- Serial console (debug / tests) ---------------------------------------

void processSerialLine(const char* line) {
  if (strncmp(line, "schedule ", 9) == 0) {
    applyPortalSchedule(line + 9);
  } else if (strncmp(line, "add ", 4) == 0) {
    Schedule one;
    if (!parseSchedule(line + 4, one) || one.count != 1) {
      Serial.println("[med] add syntax: add Name HH:MM days");
    } else {
      Schedule tmp = g_sched;
      if (setScheduleEntry(tmp, -1, one.items[0])) {
        commitSchedule(tmp);
        Serial.printf("[med] added: %s %02u:%02u (%d total)\n", one.items[0].name,
                      one.items[0].hour, one.items[0].minute, g_sched.count);
      } else {
        Serial.println("[med] add failed (invalid or full)");
      }
    }
  } else if (strncmp(line, "delete ", 7) == 0) {
    const int idx = atoi(line + 7) - 1;
    Schedule tmp = g_sched;
    if (deleteScheduleEntry(tmp, idx)) {
      commitSchedule(tmp);
      Serial.printf("[med] deleted #%d (%d total)\n", idx + 1, g_sched.count);
    } else {
      Serial.println("[med] delete failed (bad index)");
    }
  } else if (strncmp(line, "taken ", 6) == 0 || strncmp(line, "skip ", 5) == 0) {
    const bool isTaken = line[0] == 't';
    const int n = atoi(isTaken ? line + 6 : line + 5);
    const int idx = n - 1;
    if (idx >= 0 && idx < g_sched.count) {
      markStatus(idx, isTaken ? 1 : 2);
      refreshModel();
      g_drawKey = "";
    }
  } else if (strcmp(line, "schedule") == 0) {
    char buf[kScheduleTextLen] = "";
    formatSchedule(g_sched, buf, sizeof(buf));
    Serial.printf("[med] schedule: %s\n", buf[0] ? buf : "(empty)");
    for (int i = 0; i < g_sched.count; ++i) {
      char days[24];
      daysLabel(g_sched.items[i].days, days, sizeof(days));
      Serial.printf("[med] #%d %s %02u:%02u %s\n", i + 1, g_sched.items[i].name,
                    g_sched.items[i].hour, g_sched.items[i].minute, days);
    }
  }
}

void pollSerial() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c == '\n') {
      g_serialLine[g_serialLen] = 0;
      if (g_serialLen > 0) processSerialLine(g_serialLine);
      g_serialLen = 0;
    } else if (g_serialLen + 1 < sizeof(g_serialLine)) {
      g_serialLine[g_serialLen++] = c;
    }
  }
}

// ---- Touch -----------------------------------------------------------------

void handleTap() {
  int x = 0, y = 0;
  if (!cyd::tap(x, y)) return;
  refreshModel();
  if (medui::calHit(x, y)) {
    pauseAlarmForBlocking();
    cyd::recalibrateTouch();
    cyd::suppressTouch(350);
    refreshModel();
    g_drawKey = "";
    return;
  }
  if (medui::themeHit(x, y)) {
    cyd::setLight(!cyd::isLight());
    cyd::suppressTouch(240);
    refreshModel();
    g_drawKey = "";
    return;
  }

  switch (g_model.screen) {
    case medui::Screen::Main: {
      if (medui::medsHit(x, y)) {
        cyd::suppressTouch(220);
        moveTo(medui::Screen::List);
        return;
      }
      if (medui::setupHit(x, y)) {
        cyd::suppressTouch(240);
        pauseAlarmForBlocking();
        openSetup();
        return;
      }
      if (medui::volHit(x, y)) {
        g_volume = static_cast<uint8_t>((g_volume + 1) % kVolCount);
        cyd::setNvsU8("medvol", g_volume);
        cyd::suppressTouch(200);
        refreshModel();
        g_drawKey = "";
        return;
      }
      if (!g_model.haveClock || g_sched.count == 0) return;
      const int todayPages = g_model.todayCount > 0 ? (g_model.todayCount + 3) / 4 : 1;
      if (medui::todayPrevHit(x, y)) {
        if (g_model.todayPage > 0) {
          --g_model.todayPage;
          g_drawKey = "";
        }
        cyd::suppressTouch(200);
        return;
      }
      if (medui::todayNextHit(x, y)) {
        if (g_model.todayPage + 1 < todayPages) {
          ++g_model.todayPage;
          g_drawKey = "";
        }
        cyd::suppressTouch(200);
        return;
      }
      if (g_model.next.index >= 0 && g_model.next.today) {
        if (medui::takenHit(x, y)) {
          markStatus(g_model.next.index, 1);
          cyd::suppressTouch(240);
          refreshModel();
          g_drawKey = "";
          return;
        }
        if (g_model.next.overdue && medui::skipHit(x, y)) {
          markStatus(g_model.next.index, 2);
          cyd::suppressTouch(240);
          refreshModel();
          g_drawKey = "";
          return;
        }
      }
      const int row = medui::todayRowHit(x, y);
      const int pos = g_model.todayPage * 4 + row;
      if (row >= 0 && pos < g_model.todayCount) {
        const int ri = g_model.todayIdx[pos];
        const int32_t key = todayKey();
        const uint8_t st = g_model.statusDay[ri] == static_cast<uint32_t>(key) ? g_model.statusVal[ri] : 0;
        if (st == 0) {
          markStatus(ri, 1);
          cyd::suppressTouch(240);
          refreshModel();
          g_drawKey = "";
        }
      }
      return;
    }
    case medui::Screen::List: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(220);
        moveTo(medui::Screen::Main);
        return;
      }
      const int pages = g_sched.count > 0 ? (g_sched.count + 7) / 8 : 1;
      if (medui::listPrevHit(x, y)) {
        if (g_model.listPage > 0) {
          --g_model.listPage;
          g_drawKey = "";
        }
        cyd::suppressTouch(200);
        return;
      }
      if (medui::listNextHit(x, y)) {
        if (g_model.listPage + 1 < pages) {
          ++g_model.listPage;
          g_drawKey = "";
        }
        cyd::suppressTouch(200);
        return;
      }
      const int row = medui::listRowHit(x, y);
      if (row >= 0) {
        const int idx = g_model.listPage * 8 + row;
        if (idx < g_sched.count) {
          cyd::suppressTouch(220);
          beginEdit(idx);
        }
        return;
      }
      if (medui::listAddHit(x, y)) {
        cyd::suppressTouch(220);
        beginAdd();
        return;
      }
      return;
    }
    case medui::Screen::Edit: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(220);
        g_model.editIndex = -1;
        moveTo(medui::Screen::List);
        return;
      }
      if (medui::editNameHit(x, y)) {
        cyd::suppressTouch(160);
        moveTo(medui::Screen::NamePad);
        return;
      }
      if (medui::editTimeHit(x, y)) {
        cyd::suppressTouch(160);
        g_model.timeDigits[0] = 0;
        moveTo(medui::Screen::TimePad);
        return;
      }
      if (medui::editDaysHit(x, y)) {
        cyd::suppressTouch(160);
        moveTo(medui::Screen::Days);
        return;
      }
      if (medui::editDoseHit(x, y)) {
        cyd::suppressTouch(160);
        moveTo(medui::Screen::Dose);
        return;
      }
      if (medui::saveHit(x, y)) {
        cyd::suppressTouch(240);
        saveDraft();
        return;
      }
      if (g_model.editIndex >= 0 && medui::deleteHit(x, y)) {
        if (!g_deleteArmed) {
          g_deleteArmed = true;
          g_deleteArmedUntil = millis() + 3000;
          refreshModel();
          g_drawKey = "";
        } else {
          cyd::suppressTouch(240);
          deleteDraft();
        }
      }
      return;
    }
    case medui::Screen::NamePad: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(160);
        moveTo(medui::Screen::Edit);
        return;
      }
      const int k = medui::keypadHit(x, y);
      if (k < 0) return;
      if (k == 130) {
        g_model.shift = !g_model.shift;  // SHIFT toggles upper/lower case
      } else if (k == 129) {
        moveTo(medui::Screen::Edit);
      } else if (k == 128) {
        const size_t n = strlen(g_model.draft.name);
        if (n > 0) g_model.draft.name[n - 1] = 0;
      } else if (k >= 32 && k < 127) {
        char ch = static_cast<char>(k);
        if (ch >= 'A' && ch <= 'Z' && !g_model.shift) ch = static_cast<char>(ch - 'A' + 'a');
        const size_t n = strlen(g_model.draft.name);
        if (n < kReminderNameLen - 1) {
          g_model.draft.name[n] = ch;
          g_model.draft.name[n + 1] = 0;
          // Phone-style case: a letter drops to lowercase, a space re-shifts the next word.
          if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) g_model.shift = false;
          else if (ch == ' ') g_model.shift = true;
        }
      }
      cyd::suppressTouch(110);
      g_drawKey = "";
      return;
    }
    case medui::Screen::TimePad: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(160);
        moveTo(medui::Screen::Edit);
        return;
      }
      const int k = medui::timeKeyHit(x, y);
      if (k < 0) return;
      if (k == 11) {
        uint8_t h = 0, m = 0;
        if (parseTimeDigits(g_model.timeDigits, h, m)) {
          g_model.draft.hour = h;
          g_model.draft.minute = m;
          moveTo(medui::Screen::Edit);
        }
      } else if (k == 10) {
        const size_t n = strlen(g_model.timeDigits);
        if (n > 0) g_model.timeDigits[n - 1] = 0;
      } else if (k >= 0 && k <= 9) {
        const size_t n = strlen(g_model.timeDigits);
        if (n < 4) {
          g_model.timeDigits[n] = static_cast<char>('0' + k);
          g_model.timeDigits[n + 1] = 0;
        }
      }
      cyd::suppressTouch(110);
      g_drawKey = "";
      return;
    }
    case medui::Screen::Days: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(150);
        moveTo(medui::Screen::Edit);
        return;
      }
      const int p = medui::daysPresetHit(x, y);
      if (p == 0) g_model.draft.days = 0x7F;
      else if (p == 1) g_model.draft.days = 0x1F;
      else if (p == 2) g_model.draft.days = 0x60;
      const int d = medui::daysDayHit(x, y);
      if (d >= 0) g_model.draft.days ^= static_cast<uint8_t>(1u << d);
      if (medui::daysDoneHit(x, y) && g_model.draft.days != 0) {
        cyd::suppressTouch(150);
        moveTo(medui::Screen::Edit);
        return;
      }
      cyd::suppressTouch(120);
      g_drawKey = "";
      return;
    }
    case medui::Screen::Dose: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(150);
        moveTo(medui::Screen::Edit);
        return;
      }
      if (medui::doseAmountHit(x, y)) {
        cyd::suppressTouch(150);
        if (g_model.draft.doseTenths > 0) formatDoseAmount(g_model.draft.doseTenths, g_model.doseDigits, sizeof(g_model.doseDigits));
        else g_model.doseDigits[0] = 0;
        moveTo(medui::Screen::DoseAmount);
        return;
      }
      const int u = medui::doseUnitHit(x, y);
      if (u >= 1) {
        g_model.draft.doseUnit = static_cast<uint8_t>(u);
        cyd::suppressTouch(120);
        g_drawKey = "";
        return;
      }
      if (medui::doseDoneHit(x, y)) {
        cyd::suppressTouch(150);
        moveTo(medui::Screen::Edit);
        return;
      }
      return;
    }
    case medui::Screen::DoseAmount: {
      if (medui::backHit(x, y)) {
        cyd::suppressTouch(150);
        moveTo(medui::Screen::Dose);
        return;
      }
      const int k = medui::doseKeyHit(x, y);
      if (k < 0) return;
      if (k == 12) {
        uint16_t tenths = 0;
        if (parseDoseAmountDigits(g_model.doseDigits, tenths)) {
          g_model.draft.doseTenths = tenths;
          moveTo(medui::Screen::Dose);
        }
      } else if (k == 11) {
        const size_t n = strlen(g_model.doseDigits);
        if (n > 0) g_model.doseDigits[n - 1] = 0;
      } else if (k == 10) {
        const size_t n = strlen(g_model.doseDigits);
        if (n > 0 && n < 4 && !strchr(g_model.doseDigits, '.')) {
          g_model.doseDigits[n] = '.';
          g_model.doseDigits[n + 1] = 0;
        }
      } else if (k >= 0 && k <= 9) {
        const size_t n = strlen(g_model.doseDigits);
        if (n < 4) {
          g_model.doseDigits[n] = static_cast<char>('0' + k);
          g_model.doseDigits[n + 1] = 0;
        }
      }
      cyd::suppressTouch(110);
      g_drawKey = "";
      return;
    }
  }
}

void drawIfNeeded(bool force = false) {
  // 24 status pairs plus the other fields need ~600 chars.
  char key[768];
  size_t off = 0;
  auto add = [&](const char* fmt, auto... args) {
    if (off >= sizeof(key)) return;
    const int w = snprintf(key + off, sizeof(key) - off, fmt, args...);
    if (w > 0) {
      off += static_cast<size_t>(w);
      if (off >= sizeof(key)) off = sizeof(key) - 1;
    }
  };
  add("%ld|%d|%d|%d|%d|%ld|%d|%d|%d|%d|%d|%d|%d|%s", static_cast<long>(g_model.now / 60),
      g_model.haveClock ? 1 : 0, g_model.light ? 1 : 0, g_model.sched.count, g_model.next.index,
      static_cast<long>(g_model.next.due), g_model.next.overdue ? 1 : 0, g_model.todayCount,
      g_model.todayPage, g_model.listPage, static_cast<int>(g_model.screen),
      g_model.alarmActive ? 1 : 0, g_model.alarmPhase ? 1 : 0, g_model.message);
  add("|%d|%d|%d|%s|%u|%u|%u|%u|%u|%s|%s", g_model.editIndex, g_model.deleteArmed ? 1 : 0,
      g_model.shift ? 1 : 0, g_model.draft.name, g_model.draft.hour, g_model.draft.minute,
      g_model.draft.days, g_model.draft.doseTenths, g_model.draft.doseUnit, g_model.timeDigits,
      g_model.doseDigits);
  for (int i = 0; i < kMaxReminders; ++i) {
    add("|%u:%u", g_model.statusDay[i], g_model.statusVal[i]);
  }
  const uint32_t nowMs = millis();
  if (!force && g_drawKey == key) return;
  g_drawKey = key;
  g_lastDrawMs = nowMs;
  medui::draw(g_model);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[boot] Medication Reminder (2.4 CYD)");

  cyd::initDisplay(&tft, false);
  medui::begin(&tft);
  loadSchedule();
  buildPortalFields();
  loadTaken();
  g_volume = cyd::nvsU8("medvol", 0);
  if (g_volume >= kVolCount) g_volume = 0;
  AlarmConfig alarmCfg;
  alarmCfg.repeatMs = 5000UL + 3UL * (alarmCfg.beepOnMs + alarmCfg.beepOffMs);
  alarmCfg.maxMs = 300000UL;
  g_medAlarm.configure(alarmCfg);
  refreshModel();
  medui::drawBoot("Medication Reminder", "Connecting to Wi-Fi...");

  ensureProvisioned(g_portal, showPortal);
  if (!loadLocation(g_lat, g_lon)) Serial.println("[boot] location missing after provisioning");
  snprintf(g_tzName, sizeof(g_tzName), "%s", cyd::applyTimezone(g_lat, g_lon));
  Serial.printf("[wifi] connected, ip %s, home %.5f, %.5f, tz %s\n",
                WiFi.localIP().toString().c_str(), static_cast<double>(g_lat),
                static_cast<double>(g_lon), g_tzName);
  // A schedule submitted during initial provisioning was saved by the portal callback.
  loadSchedule();
  loadTaken();

  medui::drawBoot("Medication Reminder", "Setting the clock...");
  const uint32_t clockStart = millis();
  while (!cyd::clockReady() && millis() - clockStart < 12000) delay(250);
  Serial.printf("[clock] ready=%d now=%ld\n", cyd::clockReady() ? 1 : 0,
                static_cast<long>(time(nullptr)));

  refreshModel();
  drawIfNeeded(true);
  Serial.printf("[med] loaded %d reminder(s), free heap %u\n", g_sched.count,
                static_cast<unsigned>(ESP.getFreeHeap()));
}

void loop() {
  pollSerial();
  handleTap();
  if (g_deleteArmed && static_cast<int32_t>(millis() - g_deleteArmedUntil) >= 0) {
    disarmDelete();
    g_drawKey = "";
  }
  const bool wasClock = g_model.haveClock;
  refreshModel();
  if (wasClock != g_model.haveClock) g_drawKey = "";
  updateAlarm(millis());
  drawIfNeeded();
  delay(20);
}
