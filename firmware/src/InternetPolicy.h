#pragma once
#include <string>
#include <cstddef>
#include <vector>
namespace InternetPolicy {
constexpr size_t maxBytes = 65536;
inline bool allowedUrl(const std::string& url) {
  for (const auto* host : {"sv.wikipedia.org", "en.wikipedia.org", "commons.wikimedia.org", "upload.wikimedia.org", "thumb.wikimedia.org"}) {
    std::string prefix = std::string("https://") + host + "/";
    if (url.compare(0, prefix.size(), prefix) == 0 && url.find('\r') == std::string::npos && url.find('\n') == std::string::npos) return true;
  }
  return false;
}
inline std::string encode(const std::string& value) {
  std::string out;
  constexpr char hex[] = "0123456789ABCDEF";
  for (unsigned char c : value) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out += c;
    else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
  }
  return out;
}
// v118: search_internet_images shows one candidate at once (one handoff instead of two). Pick the title that
// contains most query words (ASCII case-insensitive, words of 3+ bytes); maps, logos, diagrams and coats of
// arms lose a point; ties keep Commons' own ranking (lowest index).
inline std::string lower(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a'); return s; }
inline size_t bestImage(const std::vector<std::string>& titles, const std::string& query) {
  std::vector<std::string> words;
  std::string w;
  for (char c : lower(query) + " ") {
    const bool sep = c == ' ' || c == ',' || c == '.' || c == '-' || c == '_' || c == '(' || c == ')';
    if (!sep) { w += c; continue; }
    if (w.size() >= 3) words.push_back(w);
    w.clear();
  }
  size_t best = 0; int bestScore = -1000;
  for (size_t i = 0; i < titles.size(); ++i) {
    const std::string t = lower(titles[i]);
    int score = 0;
    for (const auto& word : words) if (t.find(word) != std::string::npos) ++score;
    for (const char* bad : {"map", "karta", "logo", "diagram", "coat of arms", "vapen", "flag"})
      if (t.find(bad) != std::string::npos) { --score; break; }
    if (score > bestScore) { bestScore = score; best = i; }
  }
  return best;
}
}
