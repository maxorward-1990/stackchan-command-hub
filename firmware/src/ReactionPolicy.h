#pragma once
// v92: pure, tested rules for owner-defined conversation reactions ("when X happens, show face Y and gesture Z").
// Firmware only knows the events and allowed reactions; all behaviour is data in /reactions.json, edited in
// Command Hub. An empty table (the default) behaves exactly like v90.
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace ReactionPolicy {
// v102: FollowUp = "heard" in turn 2+ of one conversation; AnswerYes/AnswerNo = the answer's first word is yes/no.
enum Event : uint8_t { Heard, Thinking, Answer, Done, Goodbye, Error, FollowUp, AnswerYes, AnswerNo, EventCount };
constexpr const char* kEventKeys[EventCount] = {"heard", "thinking", "answer", "done", "goodbye", "error",
                                                "follow_up", "answer_yes", "answer_no"};
// v102: when the reaction runs relative to the robot's speech. During = as before v102; Before = the motion
// first, speech is held until it settled; After = after the answer has been played, before listening.
enum Timing : uint8_t { During, Before, After, TimingCount };
constexpr const char* kTimings[TimingCount] = {"during", "before", "after"};
// Index 0 = no change. Emotion names are EmotionController names.
constexpr const char* kEmotions[] = {"none", "neutral", "happy", "thinking", "looking", "found", "error", "listening"};
constexpr uint8_t kEmotionCount = sizeof(kEmotions) / sizeof(kEmotions[0]);
// Index 0 = no motion. Small gestures only; "lift" raises the head until the answer starts.
enum Gesture : uint8_t { None, Nod, Shake, Tilt, Lift, LookLeft, LookRight, Center, GestureCount };
constexpr const char* kGestures[GestureCount] = {"none", "nod", "shake", "tilt", "lift", "look_left", "look_right", "center"};
// ServoGestureController names (Lift is handled by GeminiToolBridge::reactionMotion).
constexpr const char* kServoNames[GestureCount] = {"", "nod_yes", "shake_no", "curious_tilt", "", "look_left_small", "look_right_small", "look_at_user"};

struct Reaction { uint8_t emotion = 0; uint8_t gesture = None; uint8_t timing = During; };
struct Table {
  Reaction r[EventCount];
  bool empty() const { for (const auto& x : r) if (x.emotion || x.gesture) return false; return true; }
};

inline constexpr uint32_t thinkingDelayMs = 600;   // heard but no voice yet: show "thinking"
inline constexpr uint32_t emotionHoldMs = 1500;    // goodbye/error face before the normal end face returns
inline constexpr uint16_t liftUnits = 100;         // 10 degrees up, servo units are 0.1 degree
inline constexpr uint32_t pendingMaxMs = 6000;     // a reaction gesture that never got a free motor is dropped

inline int find(const char* const* list, uint8_t n, const char* s) {
  if (!s) return -1;
  for (uint8_t i = 0; i < n; ++i) if (!std::strcmp(list[i], s)) return i;
  return -1;
}
inline int emotionIndex(const char* s) { return find(kEmotions, kEmotionCount, s); }
inline int gestureIndex(const char* s) { return find(kGestures, GestureCount, s); }
inline int eventIndex(const char* s) { return find(kEventKeys, EventCount, s); }
inline int timingIndex(const char* s) { return find(kTimings, TimingCount, s); }
// Done is always after the answer and Error has no speech of its own: their timing is fixed.
inline Timing effectiveTiming(Event e, uint8_t timing) {
  if (e == Done) return After;
  if (e == Error || timing >= TimingCount) return During;
  return static_cast<Timing>(timing);
}
// The head may only be lifted while waiting, or after the answer (look up, then listen). It is lowered
// automatically when the next answer starts or the conversation ends.
inline bool allowed(Event e, uint8_t gesture, uint8_t timing = During) {
  if (gesture >= GestureCount || timing >= TimingCount) return false;
  if (gesture != Lift) return true;
  if (e == Heard || e == Thinking || e == FollowUp || e == Done) return true;
  return timing == After && (e == Answer || e == AnswerYes || e == AnswerNo);
}
// An "after" reaction of a speech event waits for the end of the answer; Goodbye "after" keeps the pre-v96 path.
inline bool deferred(Event e, uint8_t timing) {
  return effectiveTiming(e, timing) == After && e != Done && e != Goodbye && e != Error;
}
// Turn 2+ of one conversation uses "follow_up" when the owner set it, else "heard".
inline Event heardEvent(uint16_t turnsDone, const Reaction& followUp) {
  return turnsDone > 0 && (followUp.emotion || followUp.gesture) ? FollowUp : Heard;
}
// Speech held for a "before" motion is released once the motion settled, or after holdMaxMs.
inline constexpr uint32_t holdMaxMs = 2500;
inline bool holdSpeech(bool requested, bool gestureWaiting, bool moving, uint32_t heldMs) {
  return requested && (gestureWaiting || moving) && heldMs < holdMaxMs;
}
// Yes/no answers: the first answer audio waits (at most verdictWaitMs) for the first transcribed word.
inline constexpr uint32_t verdictWaitMs = 1500;
enum class Verdict : uint8_t { Pending, Yes, No, Other };
inline bool isWordChar(unsigned char c) { return c >= 0x80 || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z'); }
// final = no more text will be waited for (timeout or the turn ended): an unterminated word is classified as is.
inline Verdict firstWordVerdict(const char* text, bool final) {
  static constexpr const char* kYes[] = {"ja", "jaa", "japp", "jajamen", "javisst", "jo", "joo", "visst", "absolut", "precis",
                                         "exakt", "självklart", "definitivt", "korrekt", "stämmer", "yes", "yeah", "yep", "sure",
                                         "absolutely", "correct", "exactly", "definitely", "indeed", "certainly", "of"};
  static constexpr const char* kNo[] = {"nej", "nä", "nää", "nix", "nope", "no", "nah", "tyvärr", "icke", "inte", "aldrig",
                                        "unfortunately", "not", "never"};
  if (!text) return final ? Verdict::Other : Verdict::Pending;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
  while (*p && !isWordChar(*p)) ++p;
  if (!*p) return final ? Verdict::Other : Verdict::Pending;
  char word[16]; size_t n = 0;
  while (*p && isWordChar(*p)) {
    if (n + 1 >= sizeof(word)) return Verdict::Other;  // long first word: never yes/no
    word[n++] = static_cast<char>(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p);
    ++p;
  }
  word[n] = 0;
  if (!*p && !final) return Verdict::Pending;  // the word may continue in the next transcript chunk
  for (const char* y : kYes) if (!std::strcmp(word, y)) return Verdict::Yes;
  for (const char* x : kNo) if (!std::strcmp(word, x)) return Verdict::No;
  return Verdict::Other;
}
// The yes/no reaction replaces the plain answer reaction field by field; its timing goes with its gesture.
inline Reaction answerReaction(const Table& t, Verdict v) {
  Reaction r = t.r[Answer];
  if (v != Verdict::Yes && v != Verdict::No) return r;
  const Reaction& s = t.r[v == Verdict::Yes ? AnswerYes : AnswerNo];
  if (s.emotion) r.emotion = s.emotion;
  if (s.gesture) { r.gesture = s.gesture; r.timing = s.timing; }
  return r;
}
inline bool wantsVerdict(const Table& t) {
  return t.r[AnswerYes].emotion || t.r[AnswerYes].gesture || t.r[AnswerNo].emotion || t.r[AnswerNo].gesture;
}

// Reactions never run inside robot apps (they own head, face and voice) or diagnostics.
inline bool active(const Table& t, bool appRunning, bool diagnostic) { return !t.empty() && !appRunning && !diagnostic; }
// Motors move only when the microphone is closed, one motion at a time.
inline bool canMove(bool recording, bool motorActive) { return !recording && !motorActive; }
// No "thinking" while the robot is already saying goodbye (end_session requested).
inline bool thinkingDue(bool heard, bool thinking, bool answered, uint32_t sinceHeardMs, bool ending = false) {
  return heard && !thinking && !answered && !ending && sinceHeardMs >= thinkingDelayMs;
}
// Two waiting gestures, played in order (e.g. nod, then lift). A third replaces the last; repeats collapse.
struct Queue {
  uint8_t g[2] = {0, 0};
  uint8_t n = 0;
  void push(uint8_t x) {
    if (!x || x >= GestureCount || (n && g[n - 1] == x)) return;
    if (n < 2) g[n++] = x; else g[1] = x;
  }
  uint8_t front() const { return n ? g[0] : 0; }
  bool empty() const { return n == 0; }
  void pop() { if (!n) return; g[0] = g[1]; g[1] = 0; --n; }
  void clear() { g[0] = g[1] = 0; n = 0; }
  void dropLift() {  // the voice started: never raise the head afterwards
    uint8_t k = 0;
    for (uint8_t i = 0; i < n; ++i) if (g[i] != Lift) g[k++] = g[i];
    for (uint8_t i = k; i < 2; ++i) g[i] = 0;
    n = k;
  }
};
// v101: "heard" and "answer" close together give one motion, not two. A reaction gesture still waiting
// (heard/thinking, not started) is replaced by the answer gesture; while a reaction motion is still running
// (incl. lowering a lift) the answer gesture is skipped. No answer gesture leaves the waiting one alone.
enum class AnswerMotion : uint8_t { Queue, ReplaceWaiting, Skip };
inline AnswerMotion answerMotion(uint8_t answerGesture, bool reactionWaiting, bool reactionMoving) {
  if (!answerGesture) return AnswerMotion::Queue;
  if (reactionMoving) return AnswerMotion::Skip;
  return reactionWaiting ? AnswerMotion::ReplaceWaiting : AnswerMotion::Queue;
}
// Wrap-safe: a timestamp taken after `now` (same loop) is never "expired".
inline bool waitedTooLong(uint32_t now, uint32_t since) {
  return static_cast<int32_t>(now - since) > static_cast<int32_t>(pendingMaxMs);
}
// After a reply, listening waits for reaction motion (pending or moving) so motor noise never reaches the mic.
// v120 (F6): a gesture's last step keeps the controller "active" for its whole hold even when the head is
// already still (tilt+center after an answer: ~1.1 s of pure waiting before the mic opened). Once every step
// is issued, nothing follows and the motor has been still for a moment, the hold may end early.
constexpr uint32_t kTailMinMs = 250;  // the motor may report "not moving" right after a move command
inline bool tailHoldDone(bool allIssued, bool hasFollowUp, bool moving, uint32_t sinceLastIssueMs) {
  return allIssued && !hasFollowUp && !moving && sinceLastIssueMs >= kTailMinMs;
}
// v120 (F6): "center" right after an answer is a no-op motion (+700 ms hold) when the head is already home.
constexpr int kCenterToleranceUnits = 30;  // 3 degrees in BSP units
inline bool centerNeeded(int x, int y, int homeX, int homeY) {
  const int dx = x - homeX, dy = y - homeY;
  return dx > kCenterToleranceUnits || dx < -kCenterToleranceUnits || dy > kCenterToleranceUnits || dy < -kCenterToleranceUnits;
}
inline bool waitBeforeListening(bool pendingGesture, bool motorActive) { return pendingGesture || motorActive; }
// Goodbye/error faces: the session's end face (sleep/error) returns after the hold AND after the reaction motion.
inline bool restoreDue(uint32_t shownMs, bool shown, bool motionBusy = false) {
  return shown && !motionBusy && static_cast<int32_t>(shownMs) >= static_cast<int32_t>(emotionHoldMs);
}
// Only a disconnect that ends on the error face counts. last_error_ text is not used: it can be stale
// (e.g. an earlier tool timeout) and would turn an ordinary goodbye into an error reaction.
inline bool errorEnd(bool intentional, const char* finalEmotion) {
  return !intentional || (finalEmotion && !std::strcmp(finalEmotion, "error"));
}
}  // namespace ReactionPolicy
