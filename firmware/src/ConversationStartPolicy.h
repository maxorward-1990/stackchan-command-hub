#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
// Main-loop-only PCM queue. Never overwrite speech while TLS/setup is pending.
namespace ConversationStartPolicy {
constexpr size_t chunkSamples = 2000;
constexpr size_t chunks = 48; // 6 seconds, mono PCM16 at 16 kHz (192,000 bytes PSRAM); covers slow TLS.
constexpr uint32_t warmMs = 60000;
inline bool warmExpired(uint32_t now, uint32_t since) { return now - since >= warmMs; }
// v93: audio buffered while Live connects used to be sent in one burst (many chunks per loop), which Gemini
// transcribed badly ("...bor i Uppsala" -> "Obrigado, Paula"). A backlog drains paced, never as a burst;
// a single queued chunk (normal live capture) is sent at once.
// v97: the pace is owner-tunable (personality.json "start_backlog_speed", 1-8x real time, default 4x).
constexpr uint32_t chunkMs = 125;  // chunkSamples at 16 kHz
constexpr uint8_t defaultBacklogSpeed = 4;
constexpr uint8_t maxBacklogSpeed = 8;
inline bool validBacklogSpeed(long v) { return v >= 1 && v <= maxBacklogSpeed; }
inline uint32_t catchUpIntervalMs(uint8_t speed) {
  return chunkMs / (validBacklogSpeed(speed) ? speed : defaultBacklogSpeed);
}
inline bool sendNow(size_t queued, uint32_t now, uint32_t lastSendMs, uint8_t speed = defaultBacklogSpeed) {
  if (!queued) return false;
  if (queued <= 1) return true;
  return static_cast<int32_t>(now - lastSendMs) >= static_cast<int32_t>(catchUpIntervalMs(speed));
}
// Pace timestamp after a send: keep the schedule (last + interval) so a slow main loop can catch up with a
// second send in the same loop, but never bank more than two intervals of credit (at most two chunks back to back,
// matching the two-sends-per-loop limit; no burst after a stall).
inline uint32_t pacedSendMs(uint32_t now, uint32_t lastSendMs, uint8_t speed = defaultBacklogSpeed) {
  const uint32_t interval = catchUpIntervalMs(speed);
  const uint32_t scheduled = lastSendMs + interval;
  const int32_t behind = static_cast<int32_t>(now - scheduled);
  return (behind < 0 || behind >= static_cast<int32_t>(2 * interval)) ? now : scheduled;
}
struct Queue {
  int16_t* pcm = nullptr;
  size_t head = 0, count = 0;
  void clear() { head = count = 0; }
  bool push(const int16_t* input) {
    if (!pcm || !input || count == chunks) return false;
    std::memcpy(pcm + ((head + count) % chunks) * chunkSamples, input, chunkSamples * sizeof(int16_t));
    ++count; return true;
  }
  const int16_t* front() const { return pcm && count ? pcm + head * chunkSamples : nullptr; }
  void pop() { if (count) { head = (head + 1) % chunks; --count; } }
};
}