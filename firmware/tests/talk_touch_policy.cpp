#include "../src/TalkTouchPolicy.h"
#include <cassert>
using namespace TalkTouchPolicy;
int main() {
  assert(onTap(false, false, false) == Action::Start);          // tap 1: start listening
  assert(onTap(true, false, true) == Action::SendTurn);         // tap 2: stop listening, answer now
  assert(onTap(true, true, false) == Action::Interrupt);        // tap while it talks: interrupt
  assert(onTap(true, false, false) == Action::SendTurn);            // startup tap is retained
  assert(onTap(true, false, true, false) == Action::SendTurn); // quiet speech never becomes an end-conversation tap
  assert(onLongPress(true) == Action::EndConversation);         // hold: end conversation
  assert(onLongPress(false) == Action::OpenMenu);               // hold when idle: menu as before
  assert(onLongPress(false, 200) == Action::None);              // hold racing a timeout: no menu
  assert(onLongPress(false, 1500) == Action::OpenMenu);         // after the cooldown the menu works
  assert(holdThresholdMs(true) == 1000);                        // v59: ending a chat needs a 1 s hold
  assert(tapSilencePadMs(900) == 1200);
  assert(tapSilencePadMs(5000) == 2000);
  SilenceTail tail; tail.start(100, 900);
  assert(tail.due(100)); tail.sent(100);
  assert(!tail.due(224) && tail.due(225));
  for (uint32_t now = 225; now <= 1225; now += 125) { assert(tail.due(now)); tail.sent(now); }
  assert(!tail.due(1350) && !tail.done(1349) && tail.done(1350));
  tail.start(0xFFFFFFF0u, 900); tail.sent(0xFFFFFFF0u);
  assert(!tail.due(50) && tail.due(109)); // clock rollover
  tail.cancel(); assert(tail.remainingMs == 0 && !tail.due(1000));
  tail.start(2000, 900); assert(tail.remainingMs == 1200 && tail.due(2000));
  assert(holdThresholdMs(false) == 900);                        // menu keeps 0.9 s
  assert(!heardSpeech(249) && heardSpeech(250));
  { // v98 speaking touch: blips ignored, confirmed touch silences, release = listen, 1 s hold = end
    using E = SpeechTouch::Event;
    SpeechTouch s;
    assert(s.update(true, 1000, true) == E::None);
    assert(s.update(true, 1059, true) == E::None);
    assert(s.update(false, 1059, true) == E::Blip && s.lastPressMs == 59);   // phantom: never interrupts
    assert(s.update(true, 2000, true) == E::None);
    assert(s.update(true, 2060, true) == E::Begin);
    assert(s.update(true, 2500, true) == E::None);
    assert(s.update(false, 2600, true) == E::Released && s.lastPressMs == 600);
    assert(s.update(true, 3000, true) == E::None && s.update(true, 3070, true) == E::Begin);
    assert(s.update(true, 3999, true) == E::None && s.update(true, 4000, true) == E::Held);
    assert(s.update(true, 5000, true) == E::None);                          // still held: nothing more
    assert(s.update(false, 5100, false) == E::None);                        // release after the end
    assert(s.update(true, 6000, false) == E::None && s.update(true, 6200, false) == E::None);
    assert(s.update(false, 6300, false) == E::None);                        // not speaking: main loop owns taps
    s.reset(true, 7000);                                                    // finger already down at start
    assert(s.update(true, 9000, true) == E::None && s.update(false, 9100, true) == E::None);
    s.reset(false, 0);
    assert(s.update(true, UINT32_MAX - 20, true) == E::None && s.update(true, 40, true) == E::Begin);  // wrap
    SpeechTouch slow; slow.confirmMs = 150;                                  // confirm time is per instance
    assert(slow.update(true, 0, true) == E::None && slow.update(true, 149, true) == E::None);
    assert(slow.update(false, 149, true) == E::Blip && slow.lastPressMs == 149);
    // head sensor: ignored while it speaks (only the screen interrupts), apps keep it, idle taps start
    assert(headIgnoredWhileSpeaking(true, false) && !headIgnoredWhileSpeaking(true, true) && !headIgnoredWhileSpeaking(false, false));
  }
}
