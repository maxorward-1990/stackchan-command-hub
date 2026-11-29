#pragma once
// v50: pure, tested gate for the local "Hi Stack Chan" wake word. The microphone is
// half-duplex with the speaker and shared with Gemini/diagnostics, so the wake word may
// only listen when the robot is otherwise silent and idle.
#include <cstdint>
#include <cstddef>

namespace WakeWordPolicy {
constexpr uint32_t kQuietAfterConversationMs = 1500; // let speaker/I2S settle after a session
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
