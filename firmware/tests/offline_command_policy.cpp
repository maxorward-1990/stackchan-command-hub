#include "../src/OfflineCommandPolicy.h"
#include <cassert>
#include <string>
using namespace OfflineCommandPolicy;
static Line one(const std::string& s, Phrase& p) { return parseLine(s.data(), s.data() + s.size(), p); }
int main() {
  Phrase p;
  assert(one("timer:5|set a timer for five minutes|SfT c TiMk FeR FiV MgNcTS\r", p) == Line::Ok);
  assert(!std::strcmp(p.action, "timer:5") && !std::strcmp(p.text, "set a timer for five minutes") && !std::strcmp(p.phonemes, "SfT c TiMk FeR FiV MgNcTS"));
  assert(one("  # comment | x", p) == Line::Empty && one("", p) == Line::Empty && one(" \r", p) == Line::Empty);
  for (const char* bad : {"joke|tell me a joke", "joke||TfL", "joke|tell me|", "|tell me|TfL", "joke|a|b|c", "Joke|tell me|TfL",
                          "joke|Tell me|TfL", "timer|set 5|TfL", "joke|tell me|T3L"}) assert(one(bad, p) == Line::Bad);
  assert(one("joke|" + std::string(62, 'a') + "|T", p) == Line::Ok && one("joke|" + std::string(63, 'a') + "|T", p) == Line::Bad);
  assert(one("joke|a|" + std::string(63, 'T'), p) == Line::Bad && one(std::string(24, 'a') + "|a|T", p) == Line::Bad);

  static Phrase all[4];
  const std::string f = "# US English\ntime|what time is it|WcT TiM gZ gT\njoke|tell me a joke|TfL Mm c qbK\n\ntime|what's the time|WcTS jc TiM";
  assert(parseFile(f.data(), f.size(), all, 4) == 3);
  assert(commandId(all, 0) == 1 && commandId(all, 1) == 2 && commandId(all, 2) == 1);
  assert(promptIndex(all, 3, 0) == 0 && promptIndex(all, 3, 1) == 1 && promptIndex(all, 3, 2) == 0 && promptIndex(all, 0, 0) == -1);
  assert(parseFile(f.data(), f.size(), all, 2) == -5);  // too many phrases is an error, never a silent cut
  const std::string bad = "time|a|T\nbroken\n";
  assert(parseFile(bad.data(), bad.size(), all, 4) == -2);

  Header h{kMagic, 3041792, 7, 0};
  assert(validHeader(h, 0x5C0000) && !validHeader(h, 0x80000) && !validHeader(h, 100));
  Header x = h; x.magic = 0xFFFFFFFF; assert(!validHeader(x, 0x5C0000));
  x = h; x.bytes += 1; assert(!validHeader(x, 0x5C0000));
  x = h; x.bytes = 0xFFFFFFF0; assert(!validHeader(x, 0x5C0000));
  x = h; assert(sameModel(h, x)); x.crc = 8; assert(!sameModel(h, x));
  assert(mayWrite(true, false, false) && !mayWrite(false, false, false) && !mayWrite(true, true, false) && !mayWrite(true, false, true));

  assert(listeningLeds(0, 7000, 12) == 12 && listeningLeds(6999, 7000, 12) == 1 && listeningLeds(3500, 7000, 12) == 6);
  assert(listeningLeds(7000, 7000, 12) == -1 && listeningLeds(7000 + kLedStepMs, 7000, 12) == -2);
  assert(listeningLeds(7000 + 12 * kLedStepMs, 7000, 12) == -1 && listeningLeds(10, 7000, 0) == 0);
  for (uint32_t t = 0; t < 20000; t += 37) { const int v = listeningLeds(t, 7000, 12); assert(v != 0 && v >= -12 && v <= 12); }
  assert(kWorkerCore == 1 && kThresholdMilli == 20);

  Score s;
  for (int i = 0; i < 9; ++i) s.add(1, 1);
  assert(!s.passed());
  s.add(1, 0); assert(s.passed() && s.silent == 1);
  s.add(1, 2); assert(!s.passed() && s.wrong == 1 && s.rounds == 11);
  return 0;
}
