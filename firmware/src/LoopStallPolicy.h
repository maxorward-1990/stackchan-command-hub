#pragma once
// v101 (task 5): names the slowest main-loop step between two microphone services while a Live session
// connects (loop_gap_max_ms reached ~1 s). Pure and tested; main.cpp/GeminiLiveProbe only call mark()/take().
#include <cstdint>
#include <cstdio>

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

// v106: time per main-loop step while the wake word listens (a pass took ~104 ms; LCD ~42 ms, rest unknown).
// Steps are identified by their string-literal name; "loop_start" is the time between two passes (delay +
// other tasks on the loop core). top() formats the three largest totals as name:total_ms/max_ms.
struct StepStats {
  static constexpr int kMax = 24;
  const char* names[kMax] = {};
  uint32_t totalUs[kMax] = {}, maxUs[kMax] = {};
  int n = 0;
  uint32_t passes = 0;
  void add(const char* name, uint32_t us) {
    int i = 0;
    while (i < n && names[i] != name) ++i;
    if (i == n) { if (n == kMax) return; names[n++] = name; }
    totalUs[i] += us;
    if (us > maxUs[i]) maxUs[i] = us;
  }
  void reset() { for (int i = 0; i < n; ++i) totalUs[i] = maxUs[i] = 0; n = 0; passes = 0; }
  // Writes "a:12/40,b:5/9,c:1/2" (ms) into out; returns out.
  char* top(char* out, int size, int count = 3) const {
    bool used[kMax] = {};
    int len = 0; out[0] = 0;
    for (int k = 0; k < count && k < n; ++k) {
      int best = -1;
      for (int i = 0; i < n; ++i) if (!used[i] && (best < 0 || totalUs[i] > totalUs[best])) best = i;
      if (best < 0) break;
      used[best] = true;
      int w = snprintf(out + len, size - len, "%s%s:%lu/%lu", k ? "," : "", names[best],
                       static_cast<unsigned long>(totalUs[best] / 1000), static_cast<unsigned long>(maxUs[best] / 1000));
      if (w < 0 || w >= size - len) { out[len] = 0; break; }
      len += w;
    }
    return out;
  }
};
inline StepStats& wakeSteps() { static StepStats s; return s; }
}  // namespace LoopStallPolicy
