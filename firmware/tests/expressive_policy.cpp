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
  assert(std::strlen(instruction(Expressive::Lots, true, true)) < 1400);
  return 0;
}
