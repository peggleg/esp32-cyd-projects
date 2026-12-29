#include "timer_logic.h"

#include <cstdio>

namespace {

uint32_t addClamp(uint32_t base, uint32_t add) {
  if (base > kTimerMaxMs - add) return kTimerMaxMs;
  return base + add;
}

}  // namespace

void timerAdd(TimerState& t, uint32_t addMs, uint32_t nowMs) {
  if (addMs == 0) return;
  if (t.running) timerTick(t, nowMs);
  t.totalMs = addClamp(t.totalMs, addMs);
  t.remainingMs = addClamp(t.remainingMs, addMs);
  if (t.remainingMs > 0) t.finished = false;
}

void timerToggle(TimerState& t, uint32_t nowMs) {
  if (t.finished) return;
  if (t.running) {
    timerTick(t, nowMs);
    t.running = false;
    return;
  }
  if (t.remainingMs == 0) return;
  t.running = true;
  t.lastTickMs = nowMs;
}

void timerTick(TimerState& t, uint32_t nowMs) {
  if (!t.running) return;
  const uint32_t elapsed = nowMs - t.lastTickMs;
  t.lastTickMs = nowMs;
  if (elapsed >= t.remainingMs) {
    t.remainingMs = 0;
    t.running = false;
    t.finished = true;
  } else {
    t.remainingMs -= elapsed;
  }
}

void timerClear(TimerState& t) {
  t.totalMs = 0;
  t.remainingMs = 0;
  t.running = false;
  t.finished = false;
  t.lastTickMs = 0;
}

void formatTimer(uint32_t remainingMs, char* out, size_t len) {
  if (!out || len == 0) return;
  uint32_t secs = (remainingMs + 999u) / 1000u;
  if (secs >= 3600u) {
    const uint32_t h = secs / 3600u;
    const uint32_t m = (secs % 3600u) / 60u;
    const uint32_t s = secs % 60u;
    snprintf(out, len, "%lu:%02lu:%02lu", static_cast<unsigned long>(h), static_cast<unsigned long>(m),
             static_cast<unsigned long>(s));
  } else {
    const uint32_t m = secs / 60u;
    const uint32_t s = secs % 60u;
    snprintf(out, len, "%02lu:%02lu", static_cast<unsigned long>(m), static_cast<unsigned long>(s));
  }
}
