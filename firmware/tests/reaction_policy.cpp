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
  // v102: new events keep the old indices (old /reactions.json files still load) and have timings.
  assert(eventIndex("heard") == 0 && eventIndex("error") == 5 && eventIndex("follow_up") == FollowUp);
  assert(eventIndex("answer_yes") == AnswerYes && eventIndex("answer_no") == AnswerNo);
  assert(timingIndex("during") == During && timingIndex("before") == Before && timingIndex("after") == After && timingIndex("x") < 0);
  assert(Reaction{}.timing == During);
  assert(effectiveTiming(Done, Before) == After && effectiveTiming(Error, After) == During && effectiveTiming(Answer, Before) == Before);
  // Lift: while waiting, at follow-up, after the answer (look up, then listen) - never during speech.
  assert(allowed(FollowUp, Lift) && allowed(Done, Lift) && allowed(Answer, Lift, After) && allowed(AnswerYes, Lift, After));
  assert(!allowed(Answer, Lift, During) && !allowed(Answer, Lift, Before) && !allowed(Goodbye, Lift, After) && !allowed(Answer, Nod, TimingCount));
  assert(deferred(Answer, After) && deferred(Heard, After) && !deferred(Answer, Before) && !deferred(Done, After) && !deferred(Goodbye, After));
  // follow_up from turn 2, only when set.
  Reaction fu; assert(heardEvent(1, fu) == Heard);
  fu.gesture = Lift; assert(heardEvent(0, fu) == Heard && heardEvent(1, fu) == FollowUp);
  // "before": speech waits for a queued or running motion, at most holdMaxMs.
  assert(holdSpeech(true, true, false, 0) && holdSpeech(true, false, true, holdMaxMs - 1));
  assert(!holdSpeech(true, false, false, 0) && !holdSpeech(false, true, true, 0) && !holdSpeech(true, true, true, holdMaxMs));
  // Yes/no from the first transcribed word.
  assert(firstWordVerdict("Ja, det stämmer.", false) == Verdict::Yes);
  assert(firstWordVerdict("  Nej tyvärr", false) == Verdict::No);
  assert(firstWordVerdict("Nä.", false) == Verdict::No && firstWordVerdict("Absolut!", false) == Verdict::Yes);
  assert(firstWordVerdict("Yes", false) == Verdict::Pending && firstWordVerdict("Yes", true) == Verdict::Yes);
  assert(firstWordVerdict("Jag tror det", false) == Verdict::Other && firstWordVerdict("Ja", false) == Verdict::Pending);
  assert(firstWordVerdict("", false) == Verdict::Pending && firstWordVerdict(nullptr, true) == Verdict::Other);
  assert(firstWordVerdict("Tyvärr inte", false) == Verdict::No && firstWordVerdict("Självklart.", false) == Verdict::Yes);
  assert(firstWordVerdict("Antidisestablishmentarianism is", false) == Verdict::Other);
  Table yt; assert(!wantsVerdict(yt));
  yt.r[Answer] = Reaction{2, Tilt, During};
  yt.r[AnswerYes].gesture = Nod; yt.r[AnswerYes].timing = Before;
  assert(wantsVerdict(yt));
  Reaction m = answerReaction(yt, Verdict::Yes);
  assert(m.gesture == Nod && m.timing == Before && m.emotion == 2);  // face from "answer", motion from "answer_yes"
  m = answerReaction(yt, Verdict::No);
  assert(m.gesture == Tilt && m.timing == During);                  // "answer_no" empty: plain answer
  m = answerReaction(yt, Verdict::Other); assert(m.gesture == Tilt);
  // v120 (F6): still final holds end early; center is skipped when the head is home.
  assert(ReactionPolicy::tailHoldDone(true, false, false, 250));
  assert(!ReactionPolicy::tailHoldDone(true, false, false, 249));   // the move may not have started yet
  assert(!ReactionPolicy::tailHoldDone(false, false, false, 1000)); // steps left
  assert(!ReactionPolicy::tailHoldDone(true, true, false, 1000));   // a follow-up motion waits
  assert(!ReactionPolicy::tailHoldDone(true, false, true, 1000));   // still moving
  assert(!ReactionPolicy::centerNeeded(0, 120, 0, 120) && !ReactionPolicy::centerNeeded(30, 90, 0, 120));
  assert(ReactionPolicy::centerNeeded(31, 120, 0, 120) && ReactionPolicy::centerNeeded(0, 151, 0, 120));
  return 0;
}
