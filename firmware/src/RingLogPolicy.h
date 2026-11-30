#pragma once
// v100 (task 13): pure rules for the optional SD ring log of key events (wake detections, touch
// interrupts, boot/reset reasons, dropped sessions, conversation starts), readable afterwards over
// USB/BLE/HTTP (/api/log). Host-tested in tests/ring_log_policy.cpp.
// Privacy: transcript lines ([DU] user speech, [ROBOT] replies) are never stored.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace RingLogPolicy {
constexpr size_t kLineMax = 200;              // stored text per line (without prefix/newline)
constexpr size_t kFileMax = 256 * 1024;       // two files: current + previous
constexpr size_t kQueueLines = 24;            // RAM queue between flushes
constexpr uint32_t kFlushIntervalMs = 5000;
constexpr int kDefaultTail = 60;
constexpr int kMaxTail = 150;
constexpr size_t kTailBytes = 12 * 1024;      // response bound (USB line, BLE)

inline bool startsWith(const char* s, const char* p) { return std::strncmp(s, p, std::strlen(p)) == 0; }

// Transcript and empty lines are never kept, whatever the caller passes.
inline bool keep(const char* line) {
  if (!line) return false;
  while (*line == ' ' || *line == '\t') ++line;
  if (!*line || *line == '\n' || *line == '\r') return false;
  return !startsWith(line, "[DU]") && !startsWith(line, "[ROBOT]");
}

// Lines that should reach SD at once (a crash may follow before the next periodic flush).
inline bool urgent(const char* line) {
  return line && (startsWith(line, "[BOOT]") || startsWith(line, "[LIVE]") || std::strstr(line, "failed") != nullptr);
}

// "b<boot> t<seconds>.<ms> <text>\n": newlines/control characters become spaces, text is cut at
// kLineMax (never inside a UTF-8 sequence), trailing spaces dropped. Returns bytes written.
inline size_t format(char* out, size_t cap, uint32_t boot, uint32_t ms, const char* text) {
  if (!out || cap < 32) return 0;
  int n = std::snprintf(out, cap, "b%lu t%lu.%03lu ", static_cast<unsigned long>(boot),
                        static_cast<unsigned long>(ms / 1000), static_cast<unsigned long>(ms % 1000));
  if (n < 0 || static_cast<size_t>(n) >= cap) return 0;
  size_t o = static_cast<size_t>(n), used = 0;
  const size_t limit = cap - 1;  // room for '\n'
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text ? text : ""); *p && used < kLineMax && o < limit; ++p, ++used) {
    out[o++] = *p < 0x20 || *p == 0x7F ? ' ' : static_cast<char>(*p);
  }
  // Do not end on a cut UTF-8 sequence.
  size_t back = o;
  while (back > static_cast<size_t>(n) && (static_cast<unsigned char>(out[back - 1]) & 0xC0) == 0x80) --back;
  if (back > static_cast<size_t>(n) && (static_cast<unsigned char>(out[back - 1]) & 0xC0) == 0xC0) {
    const unsigned char lead = static_cast<unsigned char>(out[back - 1]);
    const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
    if (o - (back - 1) < need) o = back - 1;
  }
  while (o > static_cast<size_t>(n) && out[o - 1] == ' ') --o;
  out[o++] = '\n';
  out[o] = 0;
  return o;
}

inline bool shouldRotate(size_t currentBytes, size_t addBytes) { return currentBytes + addBytes > kFileMax; }

inline int clampTail(long requested) {
  if (requested <= 0) return kDefaultTail;
  return requested > kMaxTail ? kMaxTail : static_cast<int>(requested);
}

// Offset in buf where the last `lines` complete lines begin. A partial first line (cut by a
// bounded read) is skipped when `cutStart` is true.
inline size_t tailStart(const char* buf, size_t len, int lines, bool cutStart) {
  if (!buf || len == 0 || lines <= 0) return len;
  size_t end = len;
  if (buf[end - 1] == '\n') --end;
  int seen = 0;
  for (size_t i = end; i > 0; --i) {
    if (buf[i - 1] == '\n' && ++seen == lines) return i;
  }
  if (!cutStart) return 0;
  const char* nl = static_cast<const char*>(std::memchr(buf, '\n', len));
  return nl ? static_cast<size_t>(nl - buf) + 1 : len;
}
}  // namespace RingLogPolicy
