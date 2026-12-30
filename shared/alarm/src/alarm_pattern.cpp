#include "alarm_pattern.h"

namespace {
bool reached(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}
}  // namespace

void ToneAlarm::start(uint32_t nowMs) {
  active_ = true;
  inBurst_ = false;
  startMs_ = nowMs;
  nextCycleMs_ = nowMs;  // first update() triggers the immediate burst
  burstStartMs_ = nowMs;
}

void ToneAlarm::stop() {
  active_ = false;
  inBurst_ = false;
}

bool ToneAlarm::update(uint32_t nowMs) {
  if (!active_) return false;
  if (nowMs - startMs_ >= cfg_.maxMs) {
    active_ = false;
    inBurst_ = false;
    return false;
  }

  const uint32_t period = static_cast<uint32_t>(cfg_.beepOnMs) + cfg_.beepOffMs;
  if (inBurst_) {
    const uint32_t elapsed = nowMs - burstStartMs_;
    const uint32_t total = period * cfg_.beepsPerBurst;
    if (elapsed >= total) {
      inBurst_ = false;
    } else if (period > 0) {
      return (elapsed % period) < cfg_.beepOnMs;
    }
  }

  if (!inBurst_ && reached(nowMs, nextCycleMs_)) {
    burstStartMs_ = nowMs;
    nextCycleMs_ = nowMs + cfg_.repeatMs;
    inBurst_ = true;
    return cfg_.beepOnMs > 0;
  }
  return false;
}
