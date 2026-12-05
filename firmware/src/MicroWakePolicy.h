#pragma once
// v112 (task 28): pure, tested rules for owner-trained microWakeWord models (ESPHome format: a streaming
// TFLite Micro .tflite plus its JSON manifest). The model files live in LittleFS /wake/<name>.tflite|.json,
// uploaded over the robot API, so a new wake word needs no flashing. Personality "wake_model" picks one;
// empty keeps the built-in Espressif WakeNet "Hi Stack Chan".
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace MicroWakePolicy {
constexpr const char* kDir = "/wake";
constexpr size_t kNameMax = 31;
constexpr size_t kMaxModelBytes = 200 * 1024;     // microWakeWord models are ~50-80 KB
constexpr size_t kMaxManifestBytes = 2048;
constexpr int kFeatureSize = 40;                  // preprocessor features per 10 ms slice (all microWakeWord models)
constexpr int kSampleRate = 16000;
// The streaming state is meaningless until the model has seen ~1 s of audio: never detect before that.
constexpr uint16_t kWarmupInvokes = 33;
constexpr uint8_t kMaxWindow = 10;
// Owner override for the model's probability cutoff ("wake_cutoff_milli", 0 = use the manifest).
inline bool validCutoffMilli(long v) { return v == 0 || (v >= 500 && v <= 995); }
// Near-miss log (personality wake_near_miss_log): window average at least this, below the cutoff.
constexpr uint8_t kNearMissProb = 128;             // 0.50
constexpr uint32_t kNearMissGapMs = 2000;

/** Model names: 1-31 of a-z, 0-9, '_' (file names on LittleFS, also the personality value). */
inline bool validName(const char* s) {
  if (!s) return false;
  const size_t n = std::strlen(s);
  if (n == 0 || n > kNameMax) return false;
  for (size_t i = 0; i < n; ++i) {
    const char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}
enum class Kind : uint8_t { Model, Manifest };
/** /wake/<name>.tflite | .json (or .part while uploading). */
inline bool path(const char* name, Kind f, bool part, char* out, size_t cap) {
  if (!validName(name)) return false;
  const int n = std::snprintf(out, cap, "%s/%s.%s", kDir, name, part ? (f == Kind::Model ? "tflite.part" : "json.part")
                                                                     : (f == Kind::Model ? "tflite" : "json"));
  return n > 0 && static_cast<size_t>(n) < cap;
}
inline size_t maxBytes(Kind f) { return f == Kind::Model ? kMaxModelBytes : kMaxManifestBytes; }
/** TFLite flatbuffers carry the file identifier "TFL3" at bytes 4..7. */
inline bool looksLikeTflite(const uint8_t* b, size_t n) {
  return b && n >= 16 && n <= kMaxModelBytes && b[4] == 'T' && b[5] == 'F' && b[6] == 'L' && b[7] == '3';
}

struct Manifest {
  float cutoff = 0;            // micro.probability_cutoff
  uint8_t window = 0;          // micro.sliding_window_size
  uint32_t arenaBytes = 0;     // micro.tensor_arena_size
  uint8_t stepMs = 0;          // micro.feature_step_size
};
constexpr uint32_t kMinArena = 4096, kMaxArena = 128 * 1024;
inline const char* checkManifest(const Manifest& m) {
  if (!(m.cutoff >= 0.5f && m.cutoff <= 0.995f)) return "invalid_cutoff";
  if (m.window < 1 || m.window > kMaxWindow) return "invalid_window";
  if (m.arenaBytes < kMinArena || m.arenaBytes > kMaxArena) return "invalid_arena";
  if (m.stepMs != 10 && m.stepMs != 20) return "invalid_step";
  return nullptr;
}
/** Probabilities are uint8 (0-255) model outputs; the cutoff is compared the same way ESPHome does. */
inline uint8_t cutoffByte(float cutoff, uint16_t overrideMilli) {
  const float c = overrideMilli ? overrideMilli / 1000.0f : cutoff;
  const long v = static_cast<long>(c * 255.0f + 0.5f);
  return static_cast<uint8_t>(v < 1 ? 1 : v > 255 ? 255 : v);
}
/** Arena to allocate: ESPHome measures with an extra margin; take 1.5x the manifest, 16-byte aligned. */
inline size_t arenaAlloc(uint32_t manifestBytes) { return ((static_cast<size_t>(manifestBytes) * 3 / 2) + 15) & ~static_cast<size_t>(15); }

/** Frontend output (roughly 0..670) to the int8 input the models were trained on (ESPHome/TFLM audio frontend). */
inline int8_t quantizeFeature(uint16_t v) {
  const int32_t q = ((static_cast<int32_t>(v) * 256) + 333) / 666 - 128;
  return static_cast<int8_t>(q < -128 ? -128 : q > 127 ? 127 : q);
}

/** Sliding-window detector over successive model outputs. */
struct Detector {
  uint8_t window = 5, cutoff = 250;
  uint8_t probs[kMaxWindow] = {};
  uint8_t next = 0;
  uint16_t invokes = 0;
  uint8_t lastAvg = 0, maxProb = 0;
  void reset(uint8_t windowSize, uint8_t cutoffValue) {
    window = windowSize < 1 ? 1 : windowSize > kMaxWindow ? kMaxWindow : windowSize;
    cutoff = cutoffValue; next = 0; invokes = 0; lastAvg = 0; maxProb = 0;
    for (auto& p : probs) p = 0;
  }
  /** Adds one output; true when the window average exceeds the cutoff after warmup. */
  bool push(uint8_t prob) {
    probs[next] = prob; next = static_cast<uint8_t>((next + 1) % window);
    if (invokes < 0xFFFF) ++invokes;
    if (prob > maxProb) maxProb = prob;
    uint32_t sum = 0;
    for (uint8_t i = 0; i < window; ++i) sum += probs[i];
    lastAvg = static_cast<uint8_t>(sum / window);
    return invokes >= kWarmupInvokes && lastAvg > cutoff;
  }
  bool nearMiss() const { return invokes >= kWarmupInvokes && lastAvg >= kNearMissProb && lastAvg <= cutoff; }
};
}  // namespace MicroWakePolicy
