#pragma once
#include <cstdint>
// v118: timer/pomodoro alarm pattern (pure, host-tested). A phase change beeps 3 times, a finished timer
// 3 groups of 3. Played by AlarmCue on the main loop without blocking; only when no conversation runs.
namespace AlarmPolicy {
constexpr uint16_t freqHz = 1760;
constexpr uint16_t beepMs = 160;
constexpr uint32_t beepGapMs = 260;   // start-to-start inside a group
constexpr uint32_t groupGapMs = 1100; // start-to-start between groups
inline int beepCount(bool done) { return done ? 9 : 3; }
inline uint32_t beepAt(int i) { return static_cast<uint32_t>(i / 3) * groupGapMs + static_cast<uint32_t>(i % 3) * beepGapMs; }
inline uint32_t durationMs(bool done) { return beepAt(beepCount(done) - 1) + beepMs + 60; }
// Play only when the speaker and mic are free; otherwise wait up to maxWaitMs (the screen shows it meanwhile).
inline bool canPlay(bool recording, bool speaking, bool connecting, bool diagnostics, bool camera) {
  return !recording && !speaking && !connecting && !diagnostics && !camera;
}
// A busy alarm waits for the speaker (e.g. the robot is still confirming the timer) up to this long.
constexpr uint32_t maxWaitMs = 60000;
inline bool keepWaiting(uint32_t waitedMs) { return waitedMs < maxWaitMs; }
}  // namespace AlarmPolicy
