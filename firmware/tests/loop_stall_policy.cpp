#include "../src/LoopStallPolicy.h"
#include <cassert>
#include <cstring>
using namespace LoopStallPolicy;
int main() {
  Tracker t; const char* n; uint32_t ms;
  t.mark("ignored_first", 100);  // no window yet: nothing measured
  assert(t.worstMs == 0);
  t.mark("emotion", 150); t.mark("setup_memory", 1050); t.mark("web", 1060);
  assert(t.take(960, true, 1060, n, ms) && !std::strcmp(n, "setup_memory") && ms == 900);
  assert(t.worstMs == 0 && t.lastMs == 1060);  // new window
  t.mark("web", 1100);
  assert(!t.take(299, true, 1100, n, ms) && ms == 40);   // short gap: not reported
  assert(!t.take(5000, false, 7000, n, ms));             // not connecting: not reported
  assert(t.take(400, true, 7400, n, ms) && !std::strcmp(n, "unknown") && ms == 0);  // no marks in window
  t.lastMs = 0xFFFFFF00u; t.mark("wrap", 0x100u); assert(t.worstMs == 0x200u);    // millis() wrap
  // v106: per-step totals while the wake word listens; top three by total time, name identity by pointer.
  LoopStallPolicy::StepStats st;
  static const char* kLcd = "emotion"; static const char* kGap = "loop_start"; static const char* kWake = "wake";
  st.add(kLcd, 42000); st.add(kGap, 50000); st.add(kWake, 8000); st.add(kLcd, 40000); st.add("serial", 100);
  char buf[96];
  assert(!std::strcmp(st.top(buf, sizeof buf), "emotion:82/42,loop_start:50/50,wake:8/8"));
  assert(!std::strcmp(st.top(buf, sizeof buf, 1), "emotion:82/42"));
  char tiny[12]; st.top(tiny, sizeof tiny); assert(!std::strcmp(tiny, ""));  // never overflows
  for (int i = 0; i < 40; ++i) st.add(reinterpret_cast<const char*>(i + 1000), 1);  // bounded table
  assert(st.n == LoopStallPolicy::StepStats::kMax);
  st.reset(); assert(st.n == 0 && !std::strcmp(st.top(buf, sizeof buf), ""));
  st.add(kWake, 3000); assert(!std::strcmp(st.top(buf, sizeof buf), "wake:3/3"));  // totals restart after reset
  return 0;
}
