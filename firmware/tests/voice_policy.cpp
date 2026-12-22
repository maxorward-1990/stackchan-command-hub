#include "../src/VoicePolicy.h"
#include <cassert>
#include <cstring>
using namespace VoicePolicy;
int main() {
  assert(valid("") && valid("Puck") && valid("Leda") && valid("Zubenelgenubi") && valid("Orus"));
  assert(!valid(nullptr) && !valid("puck") && !valid("Puck ") && !valid("Robert") && !valid("../x"));
  for (const char* v : kVoices) assert(std::strlen(v) <= kNameMax && valid(v));
  assert(!std::strcmp(effective("Orus", "Leda"), "Orus"));
  assert(!std::strcmp(effective("", "Leda"), "Leda") && !std::strcmp(effective(nullptr, "Leda"), "Leda"));
  assert(!std::strcmp(effective("Bogus", "Leda"), "Leda"));
  return 0;
}
