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
  assert(!restoreDue(99999, true, true));                 // goodbye: sleep face only after the nod
  assert(!restoreDue(uint32_t(-5), true));                // timestamp newer than now: not due
  assert(errorEnd(false, "sleep") && errorEnd(true, "error") && !errorEnd(true, "sleep") && !errorEnd(true, nullptr));
  assert(!thinkingDue(true, false, false, 9999, true));   // never "thinking" while saying goodbye
  // Queue: nod then lift both play, in order; repeats collapse; a third replaces the last.
  Queue q; assert(q.empty() && q.front() == None);
  q.push(Nod); q.push(Lift); assert(q.n == 2 && q.front() == Nod);
  q.pop(); assert(q.front() == Lift); q.pop(); assert(q.empty());
  q.push(Nod); q.push(Nod); assert(q.n == 1);
  q.push(Lift); q.push(Shake); assert(q.n == 2 && q.g[1] == Shake);
  q.push(None); q.push(GestureCount); assert(q.n == 2);
  q.clear(); q.push(Lift); q.push(Nod); q.dropLift(); assert(q.n == 1 && q.front() == Nod);
  q.clear(); q.push(Nod); q.push(Lift); q.dropLift(); assert(q.n == 1 && q.front() == Nod && q.g[1] == 0);
  // v92 bug: the pending time was read before the gesture was queued and wrapped to "expired".
  assert(!waitedTooLong(1000, 1005) && !waitedTooLong(7000, 1000) && waitedTooLong(7001, 1000));
  // v101: one motion when heard and answer coincide.
  assert(answerMotion(Nod, false, false) == AnswerMotion::Queue);
  assert(answerMotion(Nod, true, false) == AnswerMotion::ReplaceWaiting);
  assert(answerMotion(Nod, true, true) == AnswerMotion::Skip && answerMotion(Nod, false, true) == AnswerMotion::Skip);
  assert(answerMotion(None, true, true) == AnswerMotion::Queue);  // nothing to add: the waiting heard gesture plays
  return 0;
}
