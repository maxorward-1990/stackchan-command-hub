#pragma once
// v123 (offline assistant, stage 1): pure, tested rules for local English voice commands (Espressif MultiNet7).
// The phrases live as text on the SD card (/offline/commands.txt, one "action|phrase|phonemes" per line, made by
// tools/offline-pack.mjs from the American CMU dictionary), so wording changes need neither training nor flashing.
// The model (+ the WakeNet model, see OfflineVoice.cpp) is copied from /offline/models.bin into the unused app1
// partition: one 4 KiB header page, written last, then the payload.
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace OfflineCommandPolicy {
constexpr int kMaxPhrases = 120;
constexpr size_t kActionMax = 23, kPhraseMax = 62, kPhonemeMax = 62;  // MultiNet: at most 63 characters
constexpr size_t kMaxFileBytes = 16384;
constexpr uint32_t kMagic = 0x314D4353;  // "SCM1"
constexpr size_t kHeaderPage = 4096;
constexpr uint32_t kMaxPayload = 0x500000;
constexpr uint32_t kListenMs = 7000;      // command window after the beep
constexpr uint32_t kCueMs = 90;
constexpr uint32_t kShowMs = 3500;
constexpr uint32_t kBetweenRoundsMs = 1500;
constexpr int kMaxTestRounds = 60;
// Tuned live 2026-12-16 (22/24 at ~1 m): worker on core 1 (30-40 ms per 32 ms chunk vs 45-57 on core 0) and detection
// threshold 0.020 (0.005 gave two mix-ups in 24 clips). USB "offline core"/"offline threshold" still override until off.
constexpr int kWorkerCore = 1;
constexpr int kThresholdMilli = 20;
constexpr uint32_t kLedStepMs = 250;      // listening sign: LED ring repainted this often (the face is not redrawn)

/** Listening sign on the LED ring: lit LEDs count down the window; after it, -1 - index of one LED that circles
 *  while the recognizer catches up. */
inline int listeningLeds(uint32_t elapsedMs, uint32_t windowMs, int count) {
  if (count <= 0) return 0;
  if (elapsedMs < windowMs) {
    const int lit = int((uint64_t(windowMs - elapsedMs) * count + windowMs - 1) / windowMs);
    return lit < 1 ? 1 : lit > count ? count : lit;
  }
  return -1 - int((elapsedMs - windowMs) / kLedStepMs % uint32_t(count));
}

/** First 16 bytes of models.bin and of the flash copy (little endian). */
struct Header { uint32_t magic = 0, bytes = 0, crc = 0, reserved = 0; };
inline bool validHeader(const Header& h, size_t partitionBytes) {
  return h.magic == kMagic && h.bytes >= 1024 && h.bytes <= kMaxPayload && h.bytes % 16 == 0 &&
         partitionBytes >= kHeaderPage && h.bytes <= partitionBytes - kHeaderPage;
}
inline bool sameModel(const Header& a, const Header& b) { return a.magic == b.magic && a.bytes == b.bytes && a.crc == b.crc; }
/** The copy may only touch a partition that neither runs nor is selected for boot. */
inline bool mayWrite(bool found, bool isRunning, bool isBoot) { return found && !isRunning && !isBoot; }

struct Phrase { char action[kActionMax + 1]; char text[kPhraseMax + 1]; char phonemes[kPhonemeMax + 1]; };

inline bool copyField(const char* from, const char* to, char* out, size_t cap) {
  while (from < to && *from == ' ') ++from;
  while (to > from && (to[-1] == ' ' || to[-1] == '\r')) --to;
  const size_t n = static_cast<size_t>(to - from);
  if (!n || n >= cap) return false;
  std::memcpy(out, from, n); out[n] = 0;
  return true;
}
inline bool validAction(const char* s) {
  if (!(*s >= 'a' && *s <= 'z')) return false;
  for (; *s; ++s) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == ':')) return false;
  return true;
}
inline bool validText(const char* s) {
  for (; *s; ++s) if (!((*s >= 'a' && *s <= 'z') || *s == ' ' || *s == '\'')) return false;
  return true;
}
inline bool validPhonemes(const char* s) {
  for (; *s; ++s) if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == ' ')) return false;
  return true;
}
enum class Line { Empty, Ok, Bad };
/** One line of commands.txt; '#' starts a comment line. */
inline Line parseLine(const char* begin, const char* end, Phrase& out) {
  while (begin < end && (*begin == ' ' || *begin == '\t')) ++begin;
  while (end > begin && (end[-1] == '\r' || end[-1] == ' ')) --end;
  if (begin == end || *begin == '#') return Line::Empty;
  const char* a = static_cast<const char*>(std::memchr(begin, '|', end - begin));
  const char* b = a ? static_cast<const char*>(std::memchr(a + 1, '|', end - a - 1)) : nullptr;
  if (!b || std::memchr(b + 1, '|', end - b - 1)) return Line::Bad;
  if (!copyField(begin, a, out.action, sizeof out.action) || !copyField(a + 1, b, out.text, sizeof out.text) ||
      !copyField(b + 1, end, out.phonemes, sizeof out.phonemes)) return Line::Bad;
  return validAction(out.action) && validText(out.text) && validPhonemes(out.phonemes) ? Line::Ok : Line::Bad;
}
/** Parses the whole file; returns the number of phrases, or -(line number) at the first bad line. */
inline int parseFile(const char* data, size_t n, Phrase* out, int cap) {
  int count = 0, line = 0;
  for (size_t at = 0; at < n;) {
    const char* nl = static_cast<const char*>(std::memchr(data + at, '\n', n - at));
    const size_t end = nl ? static_cast<size_t>(nl - data) : n;
    ++line;
    if (count >= cap) { Phrase extra; if (parseLine(data + at, data + end, extra) != Line::Empty) return -line; }
    else {
      const Line r = parseLine(data + at, data + end, out[count]);
      if (r == Line::Bad) return -line;
      if (r == Line::Ok) ++count;
    }
    at = end + 1;
  }
  return count;
}
/** MultiNet command id (1-based): phrases with the same action share the id of the first one. */
inline int commandId(const Phrase* p, int index) {
  for (int i = 0; i < index; ++i) if (!std::strcmp(p[i].action, p[index].action)) return i + 1;
  return index + 1;
}
/** The n-th distinct action's first phrase (test prompts); wraps around. */
inline int promptIndex(const Phrase* p, int count, int round) {
  int distinct = 0;
  for (int i = 0; i < count; ++i) if (commandId(p, i) == i + 1) ++distinct;
  if (!distinct) return -1;
  int want = round % distinct;
  for (int i = 0; i < count; ++i) if (commandId(p, i) == i + 1 && want-- == 0) return i;
  return -1;
}

struct Score {
  int rounds = 0, right = 0, wrong = 0, silent = 0;
  void add(int expectedId, int heardId) { ++rounds; if (heardId <= 0) ++silent; else if (heardId == expectedId) ++right; else ++wrong; }
  /** Stage 1 goal: at least 9 of 10. */
  bool passed() const { return rounds >= 10 && right * 10 >= rounds * 9; }
};
}  // namespace OfflineCommandPolicy
