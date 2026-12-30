// Non-blocking beep alarm pattern: an immediate burst of short beeps, repeated every
// repeatMs for up to maxMs (or until stopped). Pure logic, host-tested.
#pragma once

#include <cstdint>

struct AlarmConfig {
  uint16_t beepOnMs = 140;
  uint16_t beepOffMs = 120;
  uint8_t beepsPerBurst = 3;
  uint32_t repeatMs = 30000;   // 30 s between bursts
  uint32_t maxMs = 300000;     // stop after 5 minutes
};

class ToneAlarm {
 public:
  void configure(const AlarmConfig& cfg) { cfg_ = cfg; }
  const AlarmConfig& config() const { return cfg_; }

  // Starts (or restarts) the alarm window and queues an immediate beep burst.
  void start(uint32_t nowMs);
  void stop();
  bool active() const { return active_; }

  // Advances the pattern; returns true while the tone should be sounding.
  bool update(uint32_t nowMs);

 private:
  AlarmConfig cfg_{};
  bool active_ = false;
  bool inBurst_ = false;
  uint32_t startMs_ = 0;
  uint32_t nextCycleMs_ = 0;
  uint32_t burstStartMs_ = 0;
};
