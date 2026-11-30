#include "RingLogPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace RingLogPolicy;
int main() {
  assert(keep("[WAKE] detected word=x"));
  assert(keep("GeminiLive: touch interrupted; reconnecting for speech source=head"));
  assert(!keep("[DU] hej robot") && !keep("  [ROBOT] svar") && !keep("") && !keep("\n") && !keep(nullptr));
  assert(urgent("[BOOT] senaste omstart: task_watchdog") && urgent("[LIVE] dropped while active"));
  assert(urgent("[WAKE] mic start failed") && !urgent("[TOUCH] screen x=1 y=2"));

  char out[300];
  size_t n = format(out, sizeof out, 7, 12345, "[TOUCH] a\nb\r\n");
  assert(std::string(out) == "b7 t12.345 [TOUCH] a b\n" && n == std::strlen(out));

  std::string longText(500, 'x');
  format(out, sizeof out, 1, 0, longText.c_str());
  assert(std::strlen(out) == std::strlen("b1 t0.000 ") + kLineMax + 1);

  // UTF-8 "ä" (2 bytes) cut at the limit must be dropped whole.
  std::string utf(kLineMax - 1, 'a'); utf += "\xC3\xA4";
  format(out, sizeof out, 1, 0, utf.c_str());
  assert(std::string(out).find('\xC3') == std::string::npos && out[std::strlen(out) - 1] == '\n');
  std::string utfOk(kLineMax - 2, 'a'); utfOk += "\xC3\xA4";
  format(out, sizeof out, 1, 0, utfOk.c_str());
  assert(std::string(out).find("\xC3\xA4\n") != std::string::npos);
  assert(format(out, 8, 1, 0, "x") == 0);

  assert(!shouldRotate(1000, 100) && shouldRotate(kFileMax - 10, 11));
  assert(clampTail(0) == kDefaultTail && clampTail(-3) == kDefaultTail && clampTail(999) == kMaxTail && clampTail(5) == 5);

  const char* b = "l1\nl2\nl3\n";
  assert(std::string(b + tailStart(b, std::strlen(b), 2, false)) == "l2\nl3\n");
  assert(tailStart(b, std::strlen(b), 9, false) == 0);
  const char* cut = "artial\nl2\nl3\n";
  assert(std::string(cut + tailStart(cut, std::strlen(cut), 9, true)) == "l2\nl3\n");
  assert(tailStart(b, 0, 3, false) == 0 && tailStart(b, 9, 0, false) == 9);
  std::puts("ring_log_policy ok");
}
