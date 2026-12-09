#pragma once
// v118: non-blocking timer alarm on the speaker (AlarmPolicy pattern); touch silences it.
namespace AlarmCue {
void start(bool done);
void loop();
void stop();
bool active();
}
