#pragma once
// v92: pure, tested rules for owner-defined conversation reactions ("when X happens, show face Y and gesture Z").
// Firmware only knows the events and allowed reactions; all behaviour is data in /reactions.json, edited in
// Command Hub. An empty table (the default) behaves exactly like v90.
#include <cstdint>
#include <cstddef>
#include <cstring>

namespace ReactionPolicy {
enum Event : uint8_t { Heard, Thinking, Answer, Done, Goodbye, Error, EventCount };
constexpr const char* kEventKeys[EventCount] = {"heard", "thinking", "answer", "done", "goodbye", "error"};
// Index 0 = no change. Emotion names are EmotionController names.
constexpr const char* kEmotions[] = {"none", "neutral", "happy", "thinking", "looking", "found", "error", "listening"};
constexpr uint8_t kEmotionCount = sizeof(kEmotions) / sizeof(kEmotions[0]);
// Index 0 = no motion. Small gestures only; "lift" raises the head until the answer starts.
enum Gesture : uint8_t { None, Nod, Shake, Tilt, Lift, LookLeft, LookRight, Center, GestureCount };
constexpr const char* kGestures[GestureCount] = {"none", "nod", "shake", "tilt", "lift", "look_left", "look_right", "center"};
// ServoGestureController names (Lift is handled by GeminiToolBridge::reactionMotion).
constexpr const char* kServoNames[GestureCount] = {"", "nod_yes", "shake_no", "curious_tilt", "", "look_left_small", "look_right_small", "look_at_user"};

struct Reaction { uint8_t emotion = 0; uint8_t gesture = None; };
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
// The head may only be lifted while waiting; it is lowered automatically when the answer starts or the turn ends.
inline bool allowed(Event e, uint8_t gesture) { return gesture < GestureCount && (gesture != Lift || e == Heard || e == Thinking); }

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
