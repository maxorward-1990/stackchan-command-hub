#include <cassert>
#include "../src/Rc6Policy.h"
using namespace Rc6Policy;
int main() {
  Pulse p[maxPulses];
  size_t n = encode(0, 12, false, p, maxPulses);
  assert(n > 0 && n <= maxPulses);
  assert(p[0].mark && p[0].us == 6 * unitUs);   // leader mark
  assert(!p[1].mark && p[1].us == 2 * unitUs);  // leader space
  assert(p[2].mark && p[2].us == unitUs);       // start bit "1": mark then space
  for (size_t i = 1; i < n; ++i) assert(p[i].mark != p[i - 1].mark);
  assert(p[n - 1].mark);
  // Total frame length: leader 8t + start 2t + mode 6t + trailer 4t + 16 bits * 2t = 52t, minus a final space if any.
  unsigned total = 0; for (size_t i = 0; i < n; ++i) total += p[i].us;
  assert(total <= 52u * unitUs && total >= 51u * unitUs);
  // Toggle changes the frame; the same toggle repeats it exactly.
  Pulse q[maxPulses]; size_t m = encode(0, 12, true, q, maxPulses);
  assert(m > 0);
  bool differs = m != n;
  for (size_t i = 0; !differs && i < n; ++i) differs = p[i].us != q[i].us || p[i].mark != q[i].mark;
  assert(differs);
  Pulse r[maxPulses]; assert(encode(0, 12, false, r, maxPulses) == n);
  // Overflow is reported, never truncated.
  Pulse small[4]; assert(encode(0, 12, false, small, 4) == 0);
  return 0;
}
