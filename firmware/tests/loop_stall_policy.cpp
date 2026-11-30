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
  return 0;
}
