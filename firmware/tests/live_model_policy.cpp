#include "../src/LiveModelPolicy.h"
#include <cassert>
#include <cstring>
using namespace LiveModelPolicy;
int main() {
  assert(newGeneration("models/gemini-4-live"));
  assert(newGeneration("models/gemini-3.8-live"));
  assert(!newGeneration("models/gemini-3.1-flash-live-preview"));
  assert(!newGeneration("models/gemini-3.8-live-extended-thinking"));
  assert(!newGeneration("models/gemini-4-live-translate"));
  assert(!newGeneration(nullptr));
  assert(blockingTools("models/gemini-4-live") && !blockingTools("models/gemini-3.1-flash-live-preview"));

  assert(voiceLanguage("models/gemini-3.1-flash-live-preview", "sv") == nullptr);
  assert(!std::strcmp(voiceLanguage("models/gemini-4-live", "sv-en"), "sv-SE"));
  assert(!std::strcmp(voiceLanguage("models/gemini-4-live", "sv"), "sv-SE"));
  assert(!std::strcmp(voiceLanguage("models/gemini-4-live", "en"), "en-US"));
  assert(voiceLanguage("models/gemini-4-live", "auto") == nullptr);

  assert(holdSilentTurnComplete(true, true, false, 100));
  assert(!holdSilentTurnComplete(false, true, false, 100));   // 3.1: a silent turn is really finished
  assert(!holdSilentTurnComplete(true, false, false, 100));   // no tool answered this turn
  assert(!holdSilentTurnComplete(true, true, true, 100));     // the answer already speaks
  assert(!holdSilentTurnComplete(true, true, false, asyncTurnWindowMs));

  assert(handleUsable(true, 40, 1000, 500));
  assert(!handleUsable(false, 40, 1000, 500));
  assert(!handleUsable(true, 0, 1000, 500));
  assert(!handleUsable(true, handleMax + 1, 1000, 500));
  assert(!handleUsable(true, 40, 1000, 0));
  assert(!handleUsable(true, 40, 500 + handleLifetimeMs, 500));
  assert(handleUsable(true, 40, 20, UINT32_MAX - 10));          // millis wrap

  assert(autoResume(true, true, false, true, 5000, 0));
  assert(!autoResume(false, true, false, true, 5000, 0));
  assert(!autoResume(true, false, false, true, 5000, 0));       // idle session closed: nothing to resume
  assert(!autoResume(true, true, true, true, 5000, 0));         // the robot closed it itself
  assert(!autoResume(true, true, false, false, 5000, 0));
  assert(!autoResume(true, true, false, true, 5000 + resumeGapMs - 1, 5000));
  assert(autoResume(true, true, false, true, 5000 + resumeGapMs, 5000));
  return 0;
}
