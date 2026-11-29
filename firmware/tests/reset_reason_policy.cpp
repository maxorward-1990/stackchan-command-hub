#include "ResetReasonPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace ResetReasonPolicy;
int main() {
  assert(!std::strcmp(name(1), "power_on") && !unexpected(1));
  assert(!std::strcmp(name(3), "software") && !unexpected(3));
  assert(!std::strcmp(name(4), "panic") && unexpected(4));
  assert(!std::strcmp(name(6), "task_watchdog") && unexpected(6));
  assert(!std::strcmp(name(9), "brownout") && unexpected(9));
  assert(!std::strcmp(name(99), "unknown") && !unexpected(0));
  std::puts("reset_reason_policy ok");
}
