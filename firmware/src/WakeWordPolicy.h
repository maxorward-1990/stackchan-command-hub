#pragma once
// v50: pure, tested gate for the local "Hi Stack Chan" wake word. The microphone is
// half-duplex with the speaker and shared with Gemini/diagnostics, so the wake word may
// only listen when the robot is otherwise silent and idle.
#include <cstdint>
#include <cstddef>

namespace WakeWordPolicy {
constexpr uint32_t kQuietAfterConversationMs = 500;  // v107: was 1500; speaker playback is gated separately (speaking)
constexpr uint32_t kRetryAfterFailureMs = 30000;     // mic/model start failure backoff
constexpr uint16_t kDefaultThresholdMilli = 490;
inline bool validThresholdMilli(long value) { return value >= 450 && value <= 750; }
inline bool hasExternalMemory(size_t bytes) { return bytes > 0; }
// v97: WakeNet exposes no score. With personality "wake_near_miss_log" on, a second (shadow) instance runs at
// the lowest allowed threshold and only logs "[WAKE] near-miss" when it fires but the real one does not;
// one log line per utterance (a detection spans several chunks).
constexpr uint16_t kNearMissThresholdMilli = 400;
constexpr uint32_t kNearMissGapMs = 2000;
inline bool nearMissLogDue(uint32_t now, uint32_t lastLogMs) { return !lastLogMs || now - lastLogMs >= kNearMissGapMs; }
// Each WakeNet instance takes ~17 KiB internal RAM (measured on the robot 2026-11-29). With 11 KiB left the
// mic failed to start; only create the shadow if >= 30 KB internal RAM remains after the real model.
constexpr size_t kShadowMinInternalFree = 30000;
inline bool shadowFits(size_t internalFreeAfterModel) { return internalFreeAfterModel >= kShadowMinInternalFree; }
// v106: on 2026-12-02 both models fitted (free >= 30 KB) but left internal_largest at 7412 after the shadow; the mic's
// I2S DMA needs one contiguous block, so the mic delivered nothing and the wake word was silently deaf. Keep the
// shadow only while the largest internal block stays >= 12 KiB (the main-loop start guard needs 8 KiB plus margin).
constexpr size_t kMicMinLargestBlock = 12288;
inline bool micHeadroomFits(size_t internalLargestAfterShadow) { return internalLargestAfterShadow >= kMicMinLargestBlock; }
// v106: a listening mic completes a 32 ms capture continuously; none for 2 s means the I2S/DMA path is dead.
constexpr uint32_t kMicStallMs = 2000;
inline bool micStalled(uint32_t now, uint32_t lastCaptureMs) { return now - lastCaptureMs >= kMicStallMs; }
// v106 health: with two 32 ms captures queued, a main-loop pass longer than ~64 ms loses audio; >= 200 ms is
// logged (at most once per 30 s) so a deaf wake word shows up in the ring log without USB.
constexpr uint32_t kBigLoopGapMs = 200;
constexpr uint32_t kGapReportEveryMs = 30000;
constexpr uint32_t kChunkMs = 32;            // 512 samples at 16 kHz
constexpr int kCaptureChunks = 3;            // WakeNet chunks per mic capture: 2 queued captures = 192 ms of audio
constexpr uint32_t kSummaryMinListenMs = 3000;  // shorter listening periods are not logged
inline bool bigLoopGap(uint32_t gapMs) { return gapMs >= kBigLoopGapMs; }
inline bool gapReportDue(uint32_t now, uint32_t lastReport) { return !lastReport || now - lastReport >= kGapReportEveryMs; }
inline uint32_t expectedCaptures(uint32_t listenedMs) { return listenedMs / kChunkMs; }
inline bool summaryWorthLogging(uint32_t listenedMs, bool detected) { return detected || listenedMs >= kSummaryMinListenMs; }

struct Inputs {
  bool enabled = false;        // personality wake_word (default off)
  bool modelReady = false;     // model partition loaded
  bool recording = false;      // Gemini owns the mic
  bool speaking = false;       // robot speaking / speaker playing
  bool conversation = false;   // continuous conversation or pending tool/reply
  bool camera = false;         // live camera stream
  bool menu = false;           // on-device touch menu
  bool diagnostics = false;    // audio test / stereo probe
  bool search = false;         // Tavily needs WakeNet's internal memory for TLS
  uint32_t sinceConversationEndMs = 0xFFFFFFFFu;
  uint32_t sinceFailureMs = 0xFFFFFFFFu;
};

inline bool mayListen(const Inputs& in) {
  if (!in.enabled || !in.modelReady) return false;
  if (in.recording || in.speaking || in.conversation || in.camera || in.menu || in.diagnostics || in.search) return false;
  if (in.sinceConversationEndMs < kQuietAfterConversationMs) return false;
  return in.sinceFailureMs >= kRetryAfterFailureMs;
}
}
