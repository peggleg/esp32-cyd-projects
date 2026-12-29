// Kitchen Timers: countdown timer state (millis-based) and formatting helpers.
#pragma once

#include <cstddef>
#include <cstdint>

constexpr uint32_t kTimerMaxMs = 12UL * 3600UL * 1000UL;

struct TimerState {
  uint32_t totalMs = 0;
  uint32_t remainingMs = 0;
  bool running = false;
  bool finished = false;
  uint32_t lastTickMs = 0;
};

// Adds time to the timer (clamped to 12 hours). Clears the finished alarm when time becomes
// available; a running timer keeps running.
void timerAdd(TimerState& t, uint32_t addMs, uint32_t nowMs);

// Starts a paused/ready timer, or pauses a running one. Does nothing when empty or finished.
void timerToggle(TimerState& t, uint32_t nowMs);

// Advances a running timer to nowMs; flags finished when it reaches zero.
void timerTick(TimerState& t, uint32_t nowMs);

// Stops and zeroes the timer (also acknowledges the alarm).
void timerClear(TimerState& t);

// "MM:SS" below an hour, "H:MM:SS" from an hour up. Rounds remaining time up to whole seconds.
void formatTimer(uint32_t remainingMs, char* out, size_t len);
