#include "../src/StopPhrasePolicy.h"
#include <cassert>
#include <string>
using StopPhrasePolicy::isStopUtterance;
int main() {
  // Real transcripts from the 2026-12-02 logs.
  assert(isStopUtterance("Sluta lyssna."));
  assert(isStopUtterance("Du kan sluta lyssna."));
  assert(isStopUtterance("Nej, du kan sluta lyssna."));
  assert(isStopUtterance("Nej, du kan sluta lyssna. Du kan sluta lyssna."));
  assert(isStopUtterance("Du kan sluta lyssna. Du kan sluta lyssna, sa jag."));
  assert(!isStopUtterance("Nu lyssnar du. Sluta lyssna. Sluta lyssna."));  // "lyssnar" is not filler: model decides
  assert(!isStopUtterance("När började du lyssna? Varför då?"));
  // Other farewells, case and Swedish capitals.
  assert(isStopUtterance("Hejdå!") && isStopUtterance("Hej då.") && isStopUtterance("HEJDÅ") && isStopUtterance("Tack, hejdå."));
  assert(isStopUtterance("Okej, god natt.") && isStopUtterance("Stopp!") && isStopUtterance("Det var allt, tack."));
  assert(isStopUtterance("Slutt å lytte.") && isStopUtterance("Stop listening.") && isStopUtterance("Goodbye!"));
  assert(isStopUtterance("Sluta, sluta, sluta!"));
  // Questions, longer requests, greetings and empty input stay with Gemini.
  assert(!isStopUtterance("När ska du sluta lyssna?"));
  assert(!isStopUtterance("Sluta prata om katter och berätta om hundar."));
  assert(!isStopUtterance("Hej!") && !isStopUtterance("Hej hej"));
  assert(!isStopUtterance("Tack!") && !isStopUtterance("Nej tack.") && !isStopUtterance("Okej.") && !isStopUtterance(""));
  assert(!isStopUtterance("Sluta lyssna på musiken"));
  assert(isStopUtterance("Hejdå sluta"));  // v106: any sequence of stop phrases
  assert(isStopUtterance("Du kan sluta lyssna, godnatt."));  // 2026-12-02 camera test: was 3.3 s slower
  assert(isStopUtterance("Okej, sluta lyssna. Hejdå!"));
  assert(!isStopUtterance("Sluta lyssna på musiken"));  // every word must be part of a stop phrase
  // v108 (2026-12-03 camera test): praise before the stop; "bra" is filler, farewells still match.
  assert(isStopUtterance("Perfekt, du kan sluta lyssna.") && isStopUtterance("Toppen, tack, hejdå!"));
  assert(isStopUtterance("Ha det bra!") && isStopUtterance("Hade bra.") && isStopUtterance("Ha det."));
  assert(!isStopUtterance("Bra!") && !isStopUtterance("Perfekt, tack."));
  assert(!isStopUtterance(std::string(200, 'a')));
  assert(!isStopUtterance(std::string("sluta lyssna ") + std::string(150, ' ')));  // over kMaxChars
  // Tokenizer keeps å/ä/ö and folds Å/Ä/Ö.
  auto t = StopPhrasePolicy::tokens("ÅÄÖ åäö, Hej-Då");
  assert(t.size() == 4 && t[0] == "åäö" && t[1] == "åäö" && t[2] == "hej" && t[3] == "då");
}
