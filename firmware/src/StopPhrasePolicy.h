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
      "men", "och", "bara", "snälla", "please", "thanks", "ja", "stackchan", "stack", "chan", "hörru", "så",
      // v108: praise before the stop (2026-12-03: "Perfekt, du kan sluta lyssna" went to the model, 3.9 s)
      "perfekt", "bra", "toppen", "jättebra", "kanon", "utmärkt"};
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
      "god natt", "godnatt", "gå och sov", "sov", "somna", "det var allt", "ha det", "hade",
      "vi hörs", "slutt å lytte", "slutte å lytte", "stop listening", "bye", "bye bye", "goodbye"};
  // v106: the utterance is any sequence of stop phrases ("du kan sluta lyssna, godnatt", "hejdå hejdå"), so
  // ok[i] = words[0..i) splits into whole phrases. Every word must belong to a phrase; fillers are already gone.
  std::vector<bool> ok(words.size() + 1, false);
  ok[0] = true;
  for (size_t i = 0; i < words.size(); ++i) {
    if (!ok[i]) continue;
    for (const char* p : kPhrases) {
      std::vector<std::string> phrase = tokens(p);
      if (i + phrase.size() > words.size()) continue;
      bool match = true;
      for (size_t k = 0; k < phrase.size() && match; ++k) match = words[i + k] == phrase[k];
      if (match) ok[i + phrase.size()] = true;
    }
  }
  return ok[words.size()];
}
}  // namespace StopPhrasePolicy
