#include "../src/ReactionPolicy.h"
#include <cassert>
#include <cstring>
using namespace ReactionPolicy;
int main() {
  Table t;
  assert(t.empty() && !active(t, false, false));  // default: behaves exactly like v90
  t.r[Heard].gesture = Nod;
  assert(!t.empty() && active(t, false, false));
  assert(!active(t, true, false) && !active(t, false, true));  // never in apps or diagnostics
  assert(eventIndex("thinking") == Thinking && eventIndex("goodbye") == Goodbye && eventIndex("x") < 0 && eventIndex(nullptr) < 0);
  assert(emotionIndex("none") == 0 && emotionIndex("thinking") > 0 && emotionIndex("sleep") < 0);
  assert(gestureIndex("lift") == Lift && gestureIndex("little_dance") < 0);
  for (uint8_t g = 1; g < GestureCount; ++g) assert(g == Lift || kServoNames[g][0]);
  // Lift only while waiting.
  assert(allowed(Thinking, Lift) && allowed(Heard, Lift) && !allowed(Answer, Lift) && !allowed(Goodbye, Lift));
  assert(allowed(Goodbye, Nod) && !allowed(Done, GestureCount));
  // Never move with the mic open or over another motion.
  assert(canMove(false, false) && !canMove(true, false) && !canMove(false, true));
  assert(!thinkingDue(true, false, false, thinkingDelayMs - 1) && thinkingDue(true, false, false, thinkingDelayMs));
  assert(!thinkingDue(false, false, false, 9999) && !thinkingDue(true, true, false, 9999) && !thinkingDue(true, false, true, 9999));
  assert(waitBeforeListening(true, false) && waitBeforeListening(false, true) && !waitBeforeListening(false, false));
  assert(!restoreDue(emotionHoldMs - 1, true) && restoreDue(emotionHoldMs, true) && !restoreDue(99999, false));
  assert(errorEnd(false, "sleep", false) && errorEnd(true, "error", false) && errorEnd(true, "sleep", true) && !errorEnd(true, "sleep", false));
  return 0;
}
