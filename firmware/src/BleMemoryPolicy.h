#pragma once
// Task 27 (v111): the Arduino core frees the Bluetooth controller's internal RAM at boot unless
// bleInUse() says otherwise, and NimBLE-Arduino 1.4 never says so -> btdm_controller_init panicked.
// The memory cannot come back without a restart, so it is kept only when Bluetooth is wanted at
// boot (NVS mirror of "start at boot") or a one-shot restart request asked for it. Switching
// Bluetooth on while the memory is gone restarts the robot with it kept (owner's choice 2026-12-05:
// no RAM lost in normal use). Pure and host-tested.
#include <cstdint>

namespace BleMemoryPolicy {

constexpr uint32_t kRestartMagic = 0xB1E0B007u;  // RTC no-init word: "start Bluetooth after this restart"
constexpr uint32_t kRestartDelayMs = 1200;        // lets the API/menu answer reach the caller first

// Called from bleInUse() during initArduino (NVS is ready, LittleFS is not).
inline bool keepMemory(bool atBootNvs, uint32_t rtcWord) { return atBootNvs || rtcWord == kRestartMagic; }

enum class Action { None, Start, Restart, Fail };

// What a request to switch Bluetooth on must do.
inline Action enable(bool memoryKept) { return memoryKept ? Action::Start : Action::Restart; }

// At the end of setup: wantAtBoot comes from the LittleFS flag, restartRequested from the RTC word.
// A restart that still left the memory released fails instead of looping.
inline Action boot(bool wantAtBoot, bool restartRequested, bool memoryKept) {
  if (!wantAtBoot && !restartRequested) return Action::None;
  if (memoryKept) return Action::Start;
  return restartRequested ? Action::Fail : Action::Restart;  // at_boot set by an older firmware: NVS mirror missing
}

}  // namespace BleMemoryPolicy
