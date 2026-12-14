#pragma once
// v50: pure, tested gate for the local "Hi Stack Chan" wake word. The microphone is
// half-duplex with the speaker and shared with Gemini/diagnostics, so the wake word may
// only listen when the robot is otherwise silent and idle.
#include <cstdint>
#include <cstddef>
#include <initializer_list>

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
  bool dmaGuard = false;       // v121: start-only guard, largest internal DMA block < 8 KiB (was folded into search)
  bool touched = false;        // v121: a touch is starting a conversation this pass
  uint32_t sinceConversationEndMs = 0xFFFFFFFFu;
  uint32_t sinceFailureMs = 0xFFFFFFFFu;
};

inline bool mayListen(const Inputs& in) {
  if (!in.enabled || !in.modelReady) return false;
  if (in.recording || in.speaking || in.conversation || in.camera || in.menu || in.diagnostics || in.search || in.dmaGuard ||
      in.touched) return false;
  if (in.sinceConversationEndMs < kQuietAfterConversationMs) return false;
  return in.sinceFailureMs >= kRetryAfterFailureMs;
}
// v121: why the wake word may not listen (first match, same order as mayListen); "" when it may.
inline const char* blockedReason(const Inputs& in) {
  if (!in.enabled) return "disabled";
  if (!in.modelReady) return "model_unavailable";
  if (in.recording) return "recording";
  if (in.speaking) return "speaking";
  if (in.conversation) return "conversation";
  if (in.camera) return "camera";
  if (in.menu) return "menu";
  if (in.diagnostics) return "diagnostics_or_motion";
  if (in.search) return "search";
  if (in.dmaGuard) return "dma_guard";
  if (in.touched) return "touched";
  if (in.sinceConversationEndMs < kQuietAfterConversationMs) return "after_conversation";
  if (in.sinceFailureMs < kRetryAfterFailureMs) return "failure_backoff";
  return "";
}
// Reasons that are expected to last (the owner switched it off, or someone is using the robot) are never reported.
inline bool expectedBlock(const char* reason) {
  for (const char* r : {"disabled", "recording", "speaking", "conversation", "camera", "menu"}) {
    const char *a = reason, *b = r;
    while (*a && *a == *b) { ++a; ++b; }
    if (!*a && !*b) return true;
  }
  return false;
}
// v121: 2026-12-10 the wake word went silently deaf after ~40 min (wake_word_listening=false, no log said why).
// While it is enabled but not listening for an unexpected reason (or allowed but still not listening, e.g. starts
// keep failing) for kBlockedReportMs, one ring-log line names the reason; repeated every kBlockedRepeatMs.
constexpr uint32_t kBlockedReportMs = 60000;
constexpr uint32_t kBlockedRepeatMs = 600000;
struct BlockedWatch {
  uint32_t since = 0, lastReport = 0;
  bool active = false;
  // Call every pass; returns true when a report line is due.
  bool poll(uint32_t now, bool problem) {
    if (!problem) { active = false; lastReport = 0; return false; }
    if (!active) { active = true; since = now; return false; }
    if (now - since < kBlockedReportMs) return false;
    if (lastReport && now - lastReport < kBlockedRepeatMs) return false;
    lastReport = now;
    return true;
  }
  uint32_t blockedMs(uint32_t now) const { return active ? now - since : 0; }
};
}
