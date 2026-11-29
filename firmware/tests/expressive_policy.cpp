#include "../src/ExpressivePolicy.h"
#include <cassert>
#include <cstring>
#include <initializer_list>
using namespace ExpressivePolicy;
using PersonalityPolicy::Expressive;
int main() {
  Expressive e = Expressive::Lots;
  assert(PersonalityPolicy::parseExpressive("off", e) && e == Expressive::Off);
  assert(PersonalityPolicy::parseExpressive("little", e) && e == Expressive::Little);
  assert(PersonalityPolicy::parseExpressive("lots", e) && e == Expressive::Lots);
  assert(!PersonalityPolicy::parseExpressive("mycket", e) && !PersonalityPolicy::parseExpressive(nullptr, e));
  assert(!std::strcmp(PersonalityPolicy::expressiveName(Expressive::Little), "little"));
  // Default off, and off changes nothing: no deferral, no prompt text.
  PersonalityPolicy::Settings s; assert(s.expressive == Expressive::Off);
  assert(!active(Expressive::Off, false, false));
  assert(!deferMotion(active(Expressive::Off, false, false), true, true));
  assert(!deferEmotion(false, "happy"));
  assert(instruction(Expressive::Off, true, true)[0] == 0);
  // Never inside robot apps or diagnostics.
  assert(!active(Expressive::Lots, true, false) && !active(Expressive::Lots, false, true));
  assert(active(Expressive::Little, false, false));
  // Only motions Gemini marks with_speech wait for the voice; explicit requests keep the old path.
  assert(deferMotion(true, true, true) && !deferMotion(true, true, false) && !deferMotion(true, false, true));
  assert(fits(0, 100) && fits(2, 767) && !fits(3, 10) && !fits(0, argsBytes));
  assert(deferEmotion(true, "happy") && !deferEmotion(true, "sleep") && !deferEmotion(true, "") && !deferEmotion(true, "averyveryverylongname"));
  // Motion starts only while the voice is audible: not during prefill or before the speaker has audio.
  assert(!voicePlaying(false, false, 1) && !voicePlaying(true, true, 1) && !voicePlaying(true, false, 0));
  assert(voicePlaying(true, false, 1));
  assert(!startMotion(false, false, 99999, true, Expressive::Lots));
  assert(!startMotion(true, true, 99999, true, Expressive::Lots));     // previous motion still moving
  assert(startMotion(true, false, 0, true, Expressive::Little));       // first motion of the turn
  assert(!startMotion(true, false, 3999, false, Expressive::Little) && startMotion(true, false, 4000, false, Expressive::Little));
  assert(!startMotion(true, false, 1199, false, Expressive::Lots) && startMotion(true, false, 1200, false, Expressive::Lots));
  assert(!emotionHoldOver(emotionHoldMs - 1) && emotionHoldOver(emotionHoldMs));
  assert(!waitExpired(maxWaitMs - 1) && waitExpired(maxWaitMs));
  // Prompt text follows the declared tools and always says gestures go with speech.
  for (Expressive l : {Expressive::Little, Expressive::Lots}) {
    const char* both = instruction(l, true, true);
    assert(std::strstr(both, "with_speech=true") && std::strstr(both, "never after you have finished speaking") && std::strstr(both, "set_emotion"));
    assert(!std::strstr(instruction(l, true, false), "set_emotion"));
    assert(!std::strstr(instruction(l, false, true), "servo_gesture"));
    assert(instruction(l, false, false)[0] == 0);
  }
  assert(std::strlen(instruction(Expressive::Lots, true, true)) + std::strlen(kTail) < 1900);
  assert(std::strstr(kTail, "little_dance") && std::strstr(kTail, "never before other tools"));
  // v91b: only small gestures are body language.
  assert(bodyGesture("nod_yes") && bodyGesture("curious_tilt") && bodyGesture("look_at_user"));
  assert(!bodyGesture("little_dance") && !bodyGesture("search_left_wide") && !bodyGesture("center_head") && !bodyGesture("look_left") && !bodyGesture(nullptr));
  assert(smallHeadMotion(2, 10, 5) && !smallHeadMotion(4, 1, 1) && !smallHeadMotion(1, 25, 0) && !smallHeadMotion(1, 0, 16) && !smallHeadMotion(0, 0, 0));
  assert(emptyEmotion("neutral") && emptyEmotion("speaking") && !emptyEmotion("happy") && !emptyEmotion("thinking"));
  // Sync to the call's place in the speech, not to the first audio.
  assert(reached(0, 0) && !reached(23999, 24000) && reached(24000, 24000));
  // Nothing new starts in the last 0.6 s of a finished reply.
  assert(deferListen(true, true, true) && !deferListen(true, true, false) && !deferListen(false, true, true));
  assert(resumeListen(true, true, true, false) && !resumeListen(true, true, true, true) && !resumeListen(false, true, true, false) && !resumeListen(true, false, true, false));
  assert(tooLate(true, 14399) && !tooLate(true, 14400) && !tooLate(false, 0));
  return 0;
}
