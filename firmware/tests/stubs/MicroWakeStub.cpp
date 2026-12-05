// Host stub for WakeWord.cpp tests: no microWakeWord model installed (WakeNet path only).
#include "MicroWake.h"
namespace MicroWake {
void begin(fs::FS&) {}
bool ready(const char*) { return false; }
bool create(const char*, uint16_t) { return false; }
void destroy() {}
bool created() { return false; }
Result feed(const int16_t*, size_t) { return {}; }
const char* word() { return ""; }
uint8_t cutoff() { return 0; }
uint32_t revision() { return 1; }
}
