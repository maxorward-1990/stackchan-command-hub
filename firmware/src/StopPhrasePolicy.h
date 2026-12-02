#pragma once
// v106: pure, tested local recognition of "stop listening" utterances in Gemini's input transcription.
// Gemini needed ~1 s to call end_session and then spoke a ~3.5 s farewell before the robot slept; a whole
// utterance that is only a stop phrase (optionally repeated, with polite filler words) now ends the session
// locally. Anything else ("När ska du sluta lyssna?", "Sluta prata om katter") is left to the model.
#include <cstddef>
#include <string>
#include <vector>

namespace StopPhrasePolicy {
constexpr size_t kMaxChars = 160;     // longer utterances are never treated as a bare stop phrase
constexpr unsigned kSettleMs = 350;   // wait for further transcript chunks of the same utterance

// Lowercase ASCII and Swedish/Norwegian/Danish UTF-8 capitals (Å Ä Ö Æ Ø); split on anything else.
inline std::vector<std::string> tokens(const std::string& text) {
  std::vector<std::string> out; std::string cur;
  auto flush = [&] { if (!cur.empty()) { out.push_back(cur); cur.clear(); } };
  for (size_t i = 0; i < text.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(text[i]);
    if (c >= 'A' && c <= 'Z') { cur += static_cast<char>(c - 'A' + 'a'); continue; }
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { cur += static_cast<char>(c); continue; }
    if (c == 0xC3 && i + 1 < text.size()) {
      unsigned char d = static_cast<unsigned char>(text[i + 1]);
      if (d >= 0x80 && d <= 0x9E && d != 0x97) d = static_cast<unsigned char>(d + 0x20);  // À..Þ -> à..þ
      if (d >= 0xA0 && d <= 0xBF) { cur += static_cast<char>(0xC3); cur += static_cast<char>(d); ++i; continue; }
    }
    flush();
  }
  flush();
  return out;
}

inline bool isFiller(const std::string& t) {
  static const char* const kFillers[] = {"du", "kan", "sa", "jag", "nu", "nej", "okej", "ok", "okay", "tack",
      "men", "och", "bara", "snälla", "please", "thanks", "ja", "stackchan", "stack", "chan", "hörru", "så"};
  for (const char* f : kFillers) if (t == f) return true;
  return false;
}

// Whole utterance (after removing filler words) is one stop phrase, possibly said several times.
inline bool isStopUtterance(const std::string& text) {
  if (text.empty() || text.size() > kMaxChars) return false;
  std::vector<std::string> words;
  for (auto& t : tokens(text)) if (!isFiller(t)) words.push_back(t);
  if (words.empty()) return false;
  static const char* const kPhrases[] = {
      "sluta lyssna", "sluta", "stopp", "stop", "avsluta", "avsluta samtalet", "hejdå", "hej då", "hejdå hejdå",
      "god natt", "godnatt", "gå och sov", "sov", "somna", "det var allt", "ha det bra", "ha det", "hade bra",
      "vi hörs", "slutt å lytte", "slutte å lytte", "stop listening", "bye", "bye bye", "goodbye"};
  for (const char* p : kPhrases) {
    std::vector<std::string> phrase = tokens(p);
    if (words.size() % phrase.size()) continue;
    bool all = true;
    for (size_t i = 0; i < words.size() && all; ++i) all = words[i] == phrase[i % phrase.size()];
    if (all) return true;
  }
  return false;
}
}  // namespace StopPhrasePolicy
