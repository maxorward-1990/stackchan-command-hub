#include "WakeWord.h"
#include "WakeWordPolicy.h"
#include "Personality.h"
#include "MicroWake.h"
#include <cstdio>
#include <cstring>
#include <cmath>
#include <Arduino.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
extern "C" {
#include "model_path.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
}

namespace WakeWord {
namespace {
srmodel_list_t* models = nullptr;
const esp_wn_iface_t* wn = nullptr;
model_iface_data_t* wnData = nullptr;
char* modelName = nullptr;
int chunk = 0;
uint16_t appliedThresholdMilli = 0;
model_iface_data_t* shadow = nullptr;  // v97 near-miss logger (diagnostic, off by default)
bool appliedNearMiss = false;
uint32_t lastNearMissMs = 0, nearMisses = 0;
constexpr int kBufs = 3;
int16_t* bufs[kBufs] = {};
int head = 0, pending = 0;
bool running = false;
uint32_t failMs = 0, startedMs = 0;
// v106: last completed capture (stall detection), shadow blocked for this boot after it starved the mic,
// and a problem counter the main loop copies to the SD ring log (this file stays Serial-only for host tests).
uint32_t lastCaptureMs = 0, problems = 0;
bool shadowBlocked = false;
const char* problem = "";
void noteProblem(const char* what) { problem = what; ++problems; }

// v106 health: captures processed vs. expected (one 32 ms chunk each) and main-loop gaps while listening,
// summarised when listening ends; the main loop copies it to the SD ring log (deaf-after-USB diagnosis).
uint32_t lastLoopMs = 0, maxGapMs = 0, bigGaps = 0, captures = 0, lastBigGapReport = 0;
bool detectedNow = false;
Summary summary{};
bool summaryReady = false;
uint32_t gapToReport = 0;

bool micOwned = false;  // v107: this module started the mic

// v112 (task 28): owner-trained microWakeWord engine instead of WakeNet when personality "wake_model" is set.
bool micro = false;                 // the loaded engine is MicroWake
char appliedModel[32] = "";
uint32_t appliedRevision = 0;
uint16_t appliedCutoff = 0;
// v120 (F1): a chosen but missing/invalid model falls back to WakeNet "Hi Stack Chan" instead of leaving the
// robot deaf; reported once per model name through noteProblem (main.cpp copies problems to the ring log).
bool microFallbackNoted = false;
bool microSelected() {
  const char* name = Personality::get().wakeModel;
  if (!name[0]) { microFallbackNoted = false; return false; }
  if (MicroWake::ready(name)) { microFallbackNoted = false; return true; }
  if (!microFallbackNoted) {
    microFallbackNoted = true;
    noteProblem("micro_model_missing_using_hi_stack_chan");
    Serial.printf("[WAKE] micro model %s missing/invalid -> WakeNet fallback\n", name);
  }
  return false;
}
const char* currentWord() { return micro ? MicroWake::word() : (wnData ? wn->get_word_name(wnData, 1) : "Hi Stack Chan"); }
bool microSettingsChanged() {
  const auto& p = Personality::get();
  return std::strcmp(appliedModel, p.wakeModel) || appliedRevision != MicroWake::revision() || appliedCutoff != p.wakeCutoffMilli;
}
bool allocBufs() {
  for (auto& buf : bufs) {
    buf = static_cast<int16_t*>(heap_caps_malloc(chunk * WakeWordPolicy::kCaptureChunks * sizeof(int16_t),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!buf) return false;
  }
  return true;
}

void release() {
  if (running) {
    summary.listenedMs = millis() - startedMs; summary.captures = captures; summary.maxGapMs = maxGapMs;
    summary.bigGaps = bigGaps; summary.detected = detectedNow; summaryReady = true;
  }
  lastLoopMs = maxGapMs = bigGaps = captures = 0; detectedNow = false;
  uint32_t t0 = millis();
  while (M5.Mic.isRecording() && millis() - t0 < 300) vTaskDelay(pdMS_TO_TICKS(5));
  if (M5.Mic.isRunning()) M5.Mic.end();
  micOwned = false;
  head = pending = 0;
  running = false;
}
void memoryLog(const char* phase) {
  Serial.printf("[WAKE] memory phase=%s internal_free=%u internal_largest=%u psram_free=%u\n", phase,
    static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
    static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
    static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
}

void unload() {
  // v107: end the mic only if the wake word started it (before load); stop() runs every loop pass while Gemini owns the mic
  if (micOwned && M5.Mic.isRunning()) M5.Mic.end();
  micOwned = false;
  if (shadow) { wn->destroy(shadow); shadow = nullptr; }
  if (wnData) { wn->destroy(wnData); wnData = nullptr; }
  MicroWake::destroy();
  micro = false;
  for (auto& buf : bufs) { if (buf) heap_caps_free(buf); buf = nullptr; }
  chunk = 0;
}

bool load() {
  memoryLog("before_create");
  if (!WakeWordPolicy::hasExternalMemory(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT))) {
    failMs = millis() | 1;
    Serial.println("[WAKE] start blocked: no free PSRAM (retry after 30s)");
    return false;
  }
  if (microSelected()) {
    const auto& p = Personality::get();
    if (MicroWake::create(p.wakeModel, p.wakeCutoffMilli)) {
      micro = true;
      std::snprintf(appliedModel, sizeof appliedModel, "%s", p.wakeModel);
      appliedRevision = MicroWake::revision(); appliedCutoff = p.wakeCutoffMilli;
      chunk = 512;  // 32 ms, same capture timing as WakeNet
      if (allocBufs()) {
        Serial.printf("[WAKE] ready engine=micro model=%s word=%s chunk=%d cutoff=%.3f\n", appliedModel, MicroWake::word(),
                      chunk, MicroWake::cutoff() / 255.0f);
        memoryLog("loaded");
        return true;
      }
    }
    unload();
    failMs = millis() | 1;
    Serial.println("[WAKE] micro model/buffer allocation failed (retry after 30s)");
    memoryLog("create_failed");
    return false;
  }
  if (!wn) { failMs = millis() | 1; return false; }
  wnData = wn->create(modelName, DET_MODE_95);
  if (wnData) {
    appliedThresholdMilli = Personality::get().wakeThresholdMilli;
    const float requested = appliedThresholdMilli / 1000.0f;
    // WakeNet quantizes thresholds: the real robot reads 0.486 for requested 0.490.
    // Allow at most 0.020 rounding error; 0.000001 absorbs float comparison noise only.
    const int accepted = wn->set_det_threshold(wnData, requested, 1);
    const float actual = wn->get_det_threshold(wnData, 1);
    if (!accepted || !std::isfinite(actual) || actual <= 0.0f || actual >= 1.0f || std::fabs(actual - requested) > 0.020001f) {
      unload(); failMs = millis() | 1;
      Serial.printf("[WAKE] threshold apply failed requested=%.3f actual=%.3f\n", requested, actual);
      return false;
    }
    Serial.printf("[WAKE] threshold applied requested=%.3f actual=%.3f\n", requested, actual);
    chunk = wn->get_samp_chunksize(wnData);
    if (chunk > 0 && chunk <= 4096) {
      // v106: each capture holds kCaptureChunks WakeNet chunks (96 ms), in PSRAM: two queued captures cover a
      // 192 ms main-loop pass; with one 32 ms chunk per capture 20-42 % of the audio was lost (loop passes ~120 ms).
      for (auto& buf : bufs) {
        buf = static_cast<int16_t*>(heap_caps_malloc(chunk * WakeWordPolicy::kCaptureChunks * sizeof(int16_t),
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!buf) break;
      }
      if (bufs[kBufs - 1]) {
        appliedNearMiss = Personality::get().wakeNearMissLog;
        const size_t internalFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (appliedNearMiss && shadowBlocked) {
          Serial.println("[WAKE] near-miss skipped for this boot (the mic stalled with it loaded)");
        } else if (appliedNearMiss && !WakeWordPolicy::shadowFits(internalFree)) {
          Serial.printf("[WAKE] near-miss skipped internal_free=%u (needs %u for mic/TLS headroom)\n",
                        static_cast<unsigned>(internalFree), static_cast<unsigned>(WakeWordPolicy::kShadowMinInternalFree));
        } else if (appliedNearMiss) {
          shadow = wn->create(modelName, DET_MODE_95);
          const float t = WakeWordPolicy::kNearMissThresholdMilli / 1000.0f;
          const bool shadowOk = shadow && wn->set_det_threshold(shadow, t, 1);
          const size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
          if (shadowOk && WakeWordPolicy::micHeadroomFits(largest)) {
            Serial.printf("[WAKE] near-miss log on shadow_threshold=%.3f\n", wn->get_det_threshold(shadow, 1));
          } else if (shadowOk) {
            wn->destroy(shadow); shadow = nullptr;
            noteProblem("near_miss_dropped_low_largest");
            Serial.printf("[WAKE] near-miss dropped: internal_largest=%u after shadow (mic DMA needs %u)\n",
                          static_cast<unsigned>(largest), static_cast<unsigned>(WakeWordPolicy::kMicMinLargestBlock));
          } else {
            if (shadow) { wn->destroy(shadow); shadow = nullptr; }
            Serial.println("[WAKE] near-miss shadow unavailable; wake word runs without it");
          }
        }
        Serial.printf("[WAKE] ready model=%s word=%s chunk=%d threshold=%.3f\n", modelName,
          wn->get_word_name(wnData, 1), chunk, wn->get_det_threshold(wnData, 1));
        memoryLog("loaded");
        return true;
      }
    }
  }
  unload();
  failMs = millis() | 1;
  Serial.println("[WAKE] model/buffer allocation failed (retry after 30s)");
  memoryLog("create_failed");
  return false;
}
}

void begin() {
  if (models) return;
  const size_t psramTotal = heap_caps_get_total_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  Serial.printf("[WAKE] psram_total=%u memory_mode=qio_qspi\n", static_cast<unsigned>(psramTotal));
  if (!WakeWordPolicy::hasExternalMemory(psramTotal)) {
    Serial.println("[WAKE] disabled for this boot: PSRAM unavailable; model creation blocked");
    return;
  }
  models = esp_srmodel_init("model");
  modelName = models ? esp_srmodel_filter(models, ESP_WN_PREFIX, "histackchan") : nullptr;
  wn = modelName ? esp_wn_handle_from_name(modelName) : nullptr;
  if (!wn) { Serial.println("[WAKE] model unavailable (flash the v50 wake-word model)"); return; }
  Serial.printf("[WAKE] discovered model=%s (load only while idle)\n", modelName);
  memoryLog("discovered");
}

bool available() {
  if (microSelected()) return true;
  return wn != nullptr && modelName != nullptr;
}

bool listening() { return running; }
bool takeSummary(Summary& out) { if (!summaryReady) return false; out = summary; summaryReady = false; return true; }
uint32_t takeLoopGap() { const uint32_t g = gapToReport; gapToReport = 0; return g; }
uint32_t problemCount() { return problems; }
const char* lastProblem() { return problem; }
uint32_t lastFailureMs() { return failMs; }
void stop() {
  const bool hadModel = wnData != nullptr || micro;
  if (running) release();
  unload();
  if (hadModel) { Serial.println("[WAKE] paused; model released"); memoryLog("released"); }
}

bool loop(bool mayListen) {
  if (!available()) { if (running || wnData || micro) stop(); return false; }
  if (!mayListen) { stop(); return false; }
  if (wnData && (microSelected() || appliedThresholdMilli != Personality::get().wakeThresholdMilli ||
                 appliedNearMiss != Personality::get().wakeNearMissLog)) stop();
  if (micro && (!microSelected() || microSettingsChanged())) stop();
  if (!running) {
    if (M5.Speaker.isPlaying()) return false;
    if (M5.Speaker.isRunning()) M5.Speaker.end();
    // v107 (task 23): start the mic before creating WakeNet so its I2S DMA gets the largest internal block first;
    // after a search or image the model left too little contiguous RAM and the mic failed to start.
    if (!micOwned && !M5.Mic.begin()) { stop(); failMs = millis() | 1; noteProblem("mic_start_failed"); Serial.println("[WAKE] mic start failed"); return false; }
    micOwned = true;
    if (!wnData && !micro && !load()) return false;
    // Do not call WakeNet clean(): this bundled histackchan model crashes in
    // its reset implementation (v50 LoadProhibited). The model
    // instance is recreated after pauses; completed captures below are always fresh.
    running = true; startedMs = millis(); lastCaptureMs = startedMs;
    Serial.printf("[WAKE] listening for \"%s\"\n", currentWord());
  }
  {
    const uint32_t nowLoop = millis();
    if (lastLoopMs) {
      const uint32_t gap = nowLoop - lastLoopMs;
      if (gap > maxGapMs) maxGapMs = gap;
      if (WakeWordPolicy::bigLoopGap(gap)) {
        ++bigGaps;
        if (WakeWordPolicy::gapReportDue(nowLoop, lastBigGapReport)) { lastBigGapReport = nowLoop | 1; gapToReport = gap; }
      }
    }
    lastLoopMs = nowLoop;
  }
  // Keep two captures queued; isRecording() reports how many are still pending.
  while (pending > 0 && static_cast<int>(M5.Mic.isRecording()) < pending) {
    int16_t* capture = bufs[head];
    head = (head + 1) % kBufs; --pending;
    lastCaptureMs = millis();
    for (int part = 0; part < WakeWordPolicy::kCaptureChunks; ++part) {  // v106: WakeNet still gets 32 ms chunks
    int16_t* pcm = capture + part * chunk;
    ++captures;
    uint32_t t0 = micros();
    if (micro) {  // v112: microWakeWord
      const MicroWake::Result m = MicroWake::feed(pcm, chunk);
      const uint32_t us = micros() - t0;
      if (m.detected) {
        int peak = 0;
        for (int i = 0; i < chunk; ++i) { int v = abs(pcm[i]); if (v > peak) peak = v; }
        detectedNow = true;
        release();
        Serial.printf("[WAKE] detected word=%s engine=micro avg=%.3f max=%.3f cutoff=%.3f detect_us=%lu peak=%d listened_ms=%lu\n",
                      MicroWake::word(), m.avg / 255.0f, m.max / 255.0f, MicroWake::cutoff() / 255.0f,
                      static_cast<unsigned long>(us), peak, static_cast<unsigned long>(millis() - startedMs));
        stop();
        return true;
      }
      if (m.nearMiss && Personality::get().wakeNearMissLog && WakeWordPolicy::nearMissLogDue(millis(), lastNearMissMs)) {
        lastNearMissMs = millis() | 1;
        Serial.printf("[WAKE] near-miss engine=micro avg=%.3f max=%.3f cutoff=%.3f count=%lu listened_ms=%lu\n",
                      m.avg / 255.0f, m.max / 255.0f, MicroWake::cutoff() / 255.0f,
                      static_cast<unsigned long>(++nearMisses), static_cast<unsigned long>(millis() - startedMs));
      }
      continue;
    }
    wakenet_state_t r = wn->detect(wnData, pcm);
    uint32_t detectUs = micros() - t0;
    if (r == WAKENET_DETECTED) {
      int peak = 0;
      for (int i = 0; i < chunk; ++i) { int v = abs(pcm[i]); if (v > peak) peak = v; }
      uint32_t d0 = millis();
      detectedNow = true;
      release();
      Serial.printf("[WAKE] detected word=%s threshold=%.3f detect_us=%lu peak=%d listened_ms=%lu release_ms=%lu\n",
                    wn->get_word_name(wnData, 1), wn->get_det_threshold(wnData, 1), static_cast<unsigned long>(detectUs), peak,
                    static_cast<unsigned long>(d0 - startedMs), static_cast<unsigned long>(millis() - d0));
      stop(); // free active model before caller starts Gemini TLS
      return true;
    }
    if (shadow && wn->detect(shadow, pcm) == WAKENET_DETECTED && WakeWordPolicy::nearMissLogDue(millis(), lastNearMissMs)) {
      lastNearMissMs = millis() | 1;
      int peak = 0;
      for (int i = 0; i < chunk; ++i) { int v = abs(pcm[i]); if (v > peak) peak = v; }
      Serial.printf("[WAKE] near-miss shadow=%.3f threshold=%.3f peak=%d count=%lu listened_ms=%lu\n",
                    wn->get_det_threshold(shadow, 1), wn->get_det_threshold(wnData, 1), peak,
                    static_cast<unsigned long>(++nearMisses), static_cast<unsigned long>(millis() - startedMs));
    }
    }  // parts of one capture
  }
  while (pending < 2) {
    int idx = (head + pending) % kBufs;
    if (!M5.Mic.record(bufs[idx], chunk * WakeWordPolicy::kCaptureChunks, 16000)) break;
    ++pending;
  }
  const uint32_t now = millis();
  if (WakeWordPolicy::micStalled(now, lastCaptureMs)) {
    // v106: the mic is "running" but delivers nothing (e.g. no contiguous DMA RAM): never stay silently deaf.
    const bool hadShadow = shadow != nullptr;
    Serial.printf("[WAKE] mic stalled: no capture for %lu ms shadow=%d internal_free=%u internal_largest=%u\n",
                  static_cast<unsigned long>(now - lastCaptureMs), hadShadow ? 1 : 0,
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
    noteProblem(hadShadow ? "mic_stalled_with_near_miss" : "mic_stalled");
    stop();
    if (hadShadow) shadowBlocked = true;  // retry at once without the shadow
    else failMs = now | 1;                // otherwise back off like a start failure
  }
  return false;
}
}
