#include "../src/ConversationStartPolicy.h"
#include <cassert>
#include <vector>
using namespace ConversationStartPolicy;
int main() {
  static_assert(chunkSamples * chunks * sizeof(int16_t) == 192000);
  std::vector<int16_t> storage(chunkSamples * chunks), input(chunkSamples);
  Queue q; q.pcm = storage.data();
  for (size_t i = 0; i < chunks; ++i) { input[0] = i + 1; assert(q.push(input.data())); }
  input[0] = 99; assert(!q.push(input.data())); // no silent overwrite at 6s
  for (size_t i = 0; i < chunks; ++i) { assert(q.front() && q.front()[0] == int(i + 1)); q.pop(); }
  assert(!q.front());
  assert(q.push(input.data())); q.clear(); assert(!q.front() && q.count == 0);
  assert(!warmExpired(59999, 0)); assert(warmExpired(60000, 0));
  assert(warmExpired(59989, UINT32_MAX - 10)); // millis wrap
  // v93 pacing: live chunk at once, backlog paced (never a burst), wrap-safe. 2x keeps the v93 timing.
  assert(!sendNow(0, 1000, 0));
  assert(sendNow(1, 1000, 999));
  assert(!sendNow(8, 1000, 990, 2) && sendNow(8, 1062, 1000, 2) && !sendNow(8, 1061, 1000, 2));
  assert(sendNow(8, 5, UINT32_MAX - 60, 2));    // wrap: 66 ms elapsed
  assert(!sendNow(8, 1000, 1010));              // timestamp newer than now: wait
  // v97: owner-tunable speed 1..8x, default 4x (31 ms); invalid values fall back to the default.
  assert(catchUpIntervalMs(1) == 125 && catchUpIntervalMs(2) == 62 && catchUpIntervalMs(4) == 31 && catchUpIntervalMs(8) == 15);
  assert(catchUpIntervalMs(0) == 31 && catchUpIntervalMs(9) == 31);
  assert(validBacklogSpeed(1) && validBacklogSpeed(8) && !validBacklogSpeed(0) && !validBacklogSpeed(9) && !validBacklogSpeed(-1));
  assert(sendNow(8, 1031, 1000) && !sendNow(8, 1030, 1000));         // default 4x
  assert(sendNow(8, 1125, 1000, 1) && !sendNow(8, 1124, 1000, 1));  // 1x = real time
  // pacedSendMs keeps the schedule within two intervals of lag, resets otherwise (no burst after a stall).
  assert(pacedSendMs(1040, 1000) == 1031);     // 9 ms late: keep schedule
  assert(pacedSendMs(1031, 1000) == 1031);
  assert(pacedSendMs(1080, 1000) == 1031);     // 49 ms late: still on schedule
  assert(pacedSendMs(1100, 1000) == 1100);     // stalled >= 2 intervals: no banked credit
  assert(pacedSendMs(1010, 1000) == 1010);     // live chunk sent early: restart from now
  assert(pacedSendMs(10, UINT32_MAX - 30) == 0);  // wrap: scheduled = 0, 10 ms late
  { // at most two sends per loop -> a 2 s backlog at 4x drains in ~0.5 s even with a 40 ms loop
    uint32_t now = 0, last = 0; size_t queued = 16; int sent = 0;
    while (queued > 1 && now < 2000) {
      for (int i = 0; i < 2 && sendNow(queued, now, last); ++i) { last = pacedSendMs(now, last); --queued; ++sent; }
      now += 40;
    }
    assert(queued <= 1 && now <= 600 && sent >= 15);
  }
}