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
inline bool thinkingDue(bool heard, bool thinking, bool answered, uint32_t sinceHeardMs) {
  return heard && !thinking && !answered && sinceHeardMs >= thinkingDelayMs;
}
// After a reply, listening waits for reaction motion (pending or moving) so motor noise never reaches the mic.
inline bool waitBeforeListening(bool pendingGesture, bool motorActive) { return pendingGesture || motorActive; }
// Goodbye/error reactions arrive with a final face (sleep/error) that returns after the hold.
inline bool restoreDue(uint32_t shownMs, bool shown) { return shown && shownMs >= emotionHoldMs; }
inline bool errorEnd(bool intentional, const char* finalEmotion, bool timeout) {
  return !intentional || timeout || (finalEmotion && !std::strcmp(finalEmotion, "error"));
}
}  // namespace ReactionPolicy
