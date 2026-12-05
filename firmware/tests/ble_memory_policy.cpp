#include "../src/BleMemoryPolicy.h"
#include <cassert>
using namespace BleMemoryPolicy;
int main() {
  // Memory is kept only on request: normal boots give the RAM back (TLS, wake word).
  assert(!keepMemory(false, 0) && !keepMemory(false, 0xDEADBEEF) && !keepMemory(false, kRestartMagic + 1));
  assert(keepMemory(true, 0) && keepMemory(false, kRestartMagic) && keepMemory(true, kRestartMagic));
  // Switching on: start directly if the memory is there, otherwise restart with it kept.
  assert(enable(true) == Action::Start && enable(false) == Action::Restart);
  // Boot: nothing wanted -> nothing, even if memory happens to be kept.
  assert(boot(false, false, false) == Action::None && boot(false, false, true) == Action::None);
  assert(boot(true, false, true) == Action::Start && boot(false, true, true) == Action::Start);
  // at_boot from an older firmware without the NVS mirror: one restart.
  assert(boot(true, false, false) == Action::Restart);
  // A restart that did not keep the memory must not loop.
  assert(boot(true, true, false) == Action::Fail && boot(false, true, false) == Action::Fail);
  return 0;
}
