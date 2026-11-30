#pragma once
// v101 (task 5): names the slowest main-loop step between two microphone services while a Live session
// connects (loop_gap_max_ms reached ~1 s). Pure and tested; main.cpp/GeminiLiveProbe only call mark()/take().
#include <cstdint>

namespace LoopStallPolicy {
inline constexpr uint32_t reportGapMs = 300;  // a mic gap this long while connecting is logged once

struct Tracker {
  uint32_t lastMs = 0;
  uint32_t worstMs = 0;
  const char* worst = "";
  // A step named `name` ended at `now`: it took now - lastMs (wrap-safe).
  void mark(const char* name, uint32_t now) {
    if (lastMs) {
      const uint32_t d = now - lastMs;
      if (d > worstMs) { worstMs = d; worst = name; }
    }
    lastMs = now;
  }
  // Called at each mic service: true when the gap should be reported; always starts a new window.
  bool take(uint32_t gapMs, bool connecting, uint32_t now, const char*& name, uint32_t& ms) {
    const bool report = connecting && gapMs >= reportGapMs;
    name = worst[0] ? worst : "unknown"; ms = worstMs;
    worstMs = 0; worst = ""; lastMs = now;
    return report;
  }
};
inline Tracker& tracker() { static Tracker t; return t; }
}  // namespace LoopStallPolicy
