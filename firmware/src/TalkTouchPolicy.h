#pragma once
#include <cstdint>
// Pure rules for screen taps during voice chat (v29 manual turn control, v30 timing fixes):
//   tap  -> start listening / send what was said / interrupt the reply
//   hold -> end the conversation (opens the menu only when no conversation runs)
namespace TalkTouchPolicy {
enum class Action { Start, SendTurn, Interrupt, EndConversation, OpenMenu, None };

constexpr uint32_t kEndHoldMs = 1000;     // deliberate hold to end a running conversation
constexpr uint32_t kMenuHoldMs = 900;      // hold when idle to open the menu
constexpr uint32_t kMenuCooldownMs = 1500; // no menu right after a conversation ended
constexpr uint16_t kSpeechRms = 250;       // below this the whole turn counts as silence

inline uint32_t holdThresholdMs(bool conversation) { return conversation ? kEndHoldMs : kMenuHoldMs; }

// A listening/startup tap always finishes input; volume is not a touch permission.
inline Action onTap(bool conversation, bool canInterrupt, bool recording, bool heardSpeech = true) {
  (void)recording; (void)heardSpeech;
  if (canInterrupt) return Action::Interrupt;
  return conversation ? Action::SendTurn : Action::Start;
}

// msSinceConversationEnd: time since the conversation stopped (large value if never).
// A hold that races a timeout must not pop up the menu under the finger.
inline Action onLongPress(bool conversation, uint32_t msSinceConversationEnd = 0xFFFFFFFFu) {
  if (conversation) return Action::EndConversation;
  return msSinceConversationEnd < kMenuCooldownMs ? Action::None : Action::OpenMenu;
}
// v59: silence padding sent before audioStreamEnd so server VAD closes the turn.
inline uint32_t tapSilencePadMs(uint16_t vadSilenceMs) { uint32_t m = vadSilenceMs + 300u; return m > 2000u ? 2000u : m; }
// One 125 ms packet per main-loop deadline; never flood the bounded WS queue.
struct SilenceTail {
  uint32_t remainingMs = 0, nextMs = 0;
  void cancel() { remainingMs = 0; nextMs = 0; }
  void start(uint32_t now, uint16_t vadMs) { remainingMs = tapSilencePadMs(vadMs); nextMs = now; }
  bool due(uint32_t now) const { return remainingMs && static_cast<int32_t>(now - nextMs) >= 0; }
  void sent(uint32_t now) { remainingMs = remainingMs > 125 ? remainingMs - 125 : 0; nextMs = now + 125; }
  bool done(uint32_t now) const { return !remainingMs && static_cast<int32_t>(now - nextMs) >= 0; }
};
inline bool heardSpeech(uint16_t turnPeakRms) { return turnPeakRms >= kSpeechRms; }

// v98: screen touch while the robot speaks. v97 interrupted on the first raw touch sample, and the robot
// cut itself off twice from phantom touches. Now a touch must last kInterruptConfirmMs (shorter = logged
// "blip"); a confirmed touch silences the robot at once (Begin), release then interrupts and listens
// (Released), and a kEndHoldMs hold ends the conversation without listening again (Held, owner task 1).
constexpr uint32_t kInterruptConfirmMs = 60;
// The head sensor (Si12T) also interrupted a long answer by itself (owner, 2026-11-29), and real quick taps
// already read as 150+ ms at full intensity, so while the robot speaks the head is ignored (owner's choice);
// a running robot app keeps its head touch. Idle head taps still start at once.
inline bool headIgnoredWhileSpeaking(bool canInterrupt, bool robotAppRunning) { return canInterrupt && !robotAppRunning; }
struct SpeechTouch {
  enum class Event { None, Blip, Begin, Released, Held };
  bool down = false;     // finger on the screen (as last seen)
  bool fired = false;    // this press already began an interrupt (or predates the conversation)
  bool holding = false;  // Begin happened, waiting for release or the end hold
  uint32_t downSince = 0, lastPressMs = 0;
  uint32_t confirmMs = kInterruptConfirmMs;
  // A press that is already down when a conversation starts never interrupts it.
  void reset(bool pressed, uint32_t now) { down = pressed; fired = pressed; holding = false; downSince = now; }
  Event update(bool pressed, uint32_t now, bool mayInterrupt) {
    if (pressed && !down) { down = true; fired = false; holding = false; downSince = now; return Event::None; }
    if (!pressed && down) {
      down = false; lastPressMs = now - downSince;
      if (holding) { holding = false; return Event::Released; }
      return (!fired && lastPressMs < confirmMs) ? Event::Blip : Event::None;
    }
    if (!pressed) return Event::None;
    const uint32_t held = now - downSince;
    if (!fired && mayInterrupt && held >= confirmMs) { fired = true; holding = true; return Event::Begin; }
    if (holding && held >= kEndHoldMs) { holding = false; return Event::Held; }
    return Event::None;
  }
};
}
