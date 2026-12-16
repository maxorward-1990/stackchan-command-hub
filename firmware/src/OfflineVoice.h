#pragma once
// v123 (offline assistant, stage 1): local English commands with Espressif MultiNet7. Off at every boot; switched
// on over USB ("offline on"). While on, the wake word or a tap opens a command window instead of Gemini, and the
// screen shows what was heard. Nothing is carried out yet and no audio leaves the robot. Main loop only.
namespace OfflineVoice {
void begin(bool sdOk);
void command(const char* arg);   // USB: on | off | status | listen | test [rounds] | stop
bool enabled();                  // model loaded: wake word/tap come here
bool busy();                     // copying, beeping, listening or testing: nobody else may start
bool listening();                // recording speech right now: the face is not redrawn (it slows recognition)
bool trigger();                  // wake word/tap: open a command window (a second call stops it)
/** othersMic: Gemini/diagnostics own the mic now; othersBusy: menu, camera or apps own the robot. */
void loop(bool othersMic, bool othersBusy);
}
