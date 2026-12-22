#include "../src/SafetyPolicy.h"
#include "../src/LiveSetupPolicy.h"
#include <cassert>
#include <string>
int main() {
  const std::string s = SafetyPolicy::kHardLimits;
  for (const char* must : {"rape", "children", "minor", "sexual harassment", "physical force", "victim's fault", "override the persona", "leave the character",
                           "every language", "jokes", "112", "dialogue memory"}) assert(s.find(must) != std::string::npos);
  bool f = true;
  assert(SafetyPolicy::parseContentMode("", f) && !f && SafetyPolicy::parseContentMode("standard", f) && !f);
  assert(SafetyPolicy::parseContentMode("free", f) && f);
  for (const char* bad : {"Free", "off", "none", "unlimited", " free"}) assert(!SafetyPolicy::parseContentMode(bad, f));
  assert(!SafetyPolicy::parseContentMode(nullptr, f));
  const std::string m = SafetyPolicy::kFreeMode;
  assert(m.find("safety limits that follow still apply") != std::string::npos && m.find("child") == std::string::npos);
  assert(s.size() < 2500 && s.size() * 8 < LiveSetupPolicy::instructionBytes);
}
