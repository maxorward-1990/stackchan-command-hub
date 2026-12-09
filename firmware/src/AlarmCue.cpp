#include "AlarmCue.h"
#include "AlarmPolicy.h"
#include "RingLog.h"
#include "WakeWord.h"
#include <M5Unified.h>
namespace AlarmCue {
static bool playing = false, finished = false;
static int nextBeep = 0;
static uint32_t startedMs = 0;
void start(bool done) {
  WakeWord::stop();  // CoreS3 mic and speaker share I2S (half duplex)
  const uint8_t volume = M5.Speaker.getVolume();
  M5.Speaker.begin();
  M5.Speaker.setVolume(volume);
  M5.Speaker.setAllChannelVolume(volume);
  playing = true; finished = done; nextBeep = 0; startedMs = millis();
  RingLog::note("[TIMER] alarm %s\n", done ? "done" : "phase");
}
void stop() {
  if (!playing) return;
  playing = false;
  M5.Speaker.stop(0);
  M5.Speaker.end();
}
void loop() {
  if (!playing) return;
  if (M5.Touch.getCount() > 0) { Serial.println("[TIMER] alarm silenced by touch"); stop(); return; }
  const uint32_t elapsed = millis() - startedMs;
  if (nextBeep < AlarmPolicy::beepCount(finished) && elapsed >= AlarmPolicy::beepAt(nextBeep)) {
    M5.Speaker.tone(AlarmPolicy::freqHz, AlarmPolicy::beepMs, 0);
    ++nextBeep;
  }
  if (elapsed >= AlarmPolicy::durationMs(finished)) stop();
}
bool active() { return playing; }
}  // namespace AlarmCue
