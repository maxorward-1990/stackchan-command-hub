#include "../src/AlarmPolicy.h"
#include <cassert>
using namespace AlarmPolicy;
int main() {
  assert(beepCount(false) == 3 && beepCount(true) == 9);
  assert(beepAt(0) == 0 && beepAt(1) == beepGapMs && beepAt(2) == 2 * beepGapMs);
  assert(beepAt(3) == groupGapMs && beepAt(8) == 2 * groupGapMs + 2 * beepGapMs);
  for (int i = 1; i < 9; ++i) assert(beepAt(i) > beepAt(i - 1));             // strictly ordered
  assert(beepAt(2) + beepMs < beepAt(3));                                        // groups never overlap
  assert(durationMs(false) > beepAt(2) + beepMs && durationMs(true) > beepAt(8) + beepMs);
  assert(durationMs(true) < 3000);                                               // short enough for the loop
  assert(canPlay(false, false, false, false, false));
  assert(!canPlay(true, false, false, false, false));
  assert(!canPlay(false, true, false, false, false));
  assert(!canPlay(false, false, true, false, false));
  assert(!canPlay(false, false, false, true, false));
  assert(!canPlay(false, false, false, false, true));
  assert(keepWaiting(0) && keepWaiting(maxWaitMs - 1) && !keepWaiting(maxWaitMs));
  return 0;
}
