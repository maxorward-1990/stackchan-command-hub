#include "MicroWake.h"
#include "MicroWakeApi.h"
#include "MicroWakePolicy.h"
#include "FaceImages.h"
#include "Personality.h"
#include <Arduino.h>
#include <FS.h>
#include <esp_heap_caps.h>
#include <new>
#include <tensorflow/lite/micro/micro_interpreter.h>
#include <tensorflow/lite/micro/micro_mutable_op_resolver.h>
#include <tensorflow/lite/micro/micro_allocator.h>
#include <tensorflow/lite/micro/micro_resource_variable.h>
#include <tensorflow/lite/micro/schema/schema_generated.h>
extern "C" {
#include <frontend.h>
#include <frontend_util.h>
}

using namespace MicroWakePolicy;

namespace MicroWake {
namespace {
constexpr size_t kVarArenaBytes = 1024;  // resource variables of the streaming model (ESPHome uses the same)
using Resolver = tflite::MicroMutableOpResolver<20>;

fs::FS* g_fs = nullptr;
uint32_t g_revision = 1;
// Cached model (PSRAM) for one name; failures are cached too so available() stays cheap every loop pass.
char g_name[kNameMax + 1] = "";
uint32_t g_cachedRevision = 0;
bool g_ok = false;
uint8_t* g_model = nullptr;
size_t g_modelBytes = 0;
Manifest g_manifest;
char g_word[41] = "";
// Live engine (only while the wake word listens).
Resolver* g_resolver = nullptr;
uint8_t* g_arena = nullptr;
uint8_t* g_varArena = nullptr;
tflite::MicroInterpreter* g_interp = nullptr;
FrontendState g_frontend;
bool g_frontendOk = false;
int g_stride = 0, g_step = 0;
Detector g_detector;

void* psram(size_t n, size_t align = 16) { return heap_caps_aligned_alloc(align, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

bool parseManifest(const uint8_t* b, size_t n, Manifest& m, char* word, size_t wordCap) {
  JsonDocument doc;
  if (deserializeJson(doc, reinterpret_cast<const char*>(b), n) || !doc.is<JsonObject>()) return false;
  JsonVariantConst micro = doc["micro"];
  m.cutoff = micro["probability_cutoff"] | -1.0f;
  m.window = static_cast<uint8_t>(micro["sliding_window_size"] | 0);
  m.arenaBytes = micro["tensor_arena_size"] | 0u;
  m.stepMs = static_cast<uint8_t>(micro["feature_step_size"] | 0);
  if (word) std::snprintf(word, wordCap, "%s", doc["wake_word"] | "");
  return true;
}

void dropCache() {
  if (g_model) heap_caps_free(g_model);
  g_model = nullptr; g_modelBytes = 0; g_ok = false; g_word[0] = 0;
}

bool loadCache(const char* name) {
  dropCache();
  std::snprintf(g_name, sizeof g_name, "%s", name);
  g_cachedRevision = g_revision;
  char p[64];
  if (!g_fs || !path(name, Kind::Manifest, false, p, sizeof p)) return false;
  size_t n = 0;
  uint8_t* mb = FaceImages::loadFile(*g_fs, p, kMaxManifestBytes, n);
  const bool parsed = mb && parseManifest(mb, n, g_manifest, g_word, sizeof g_word);
  if (mb) heap_caps_free(mb);
  const char* err = parsed ? checkManifest(g_manifest) : "manifest_missing_or_invalid";
  if (err) { Serial.printf("[WAKE] micro model=%s unusable: %s\n", name, err); return false; }
  path(name, Kind::Model, false, p, sizeof p);
  g_model = FaceImages::loadFile(*g_fs, p, kMaxModelBytes, g_modelBytes);  // PSRAM, NUL-padded
  if (!g_model || !looksLikeTflite(g_model, g_modelBytes)) {
    Serial.printf("[WAKE] micro model=%s unusable: model_missing_or_invalid\n", name);
    dropCache(); return false;
  }
  g_ok = true;
  Serial.printf("[WAKE] micro model=%s word=\"%s\" bytes=%u cutoff=%.3f window=%u arena=%u step_ms=%u\n", name, g_word,
                unsigned(g_modelBytes), g_manifest.cutoff, unsigned(g_manifest.window), unsigned(g_manifest.arenaBytes),
                unsigned(g_manifest.stepMs));
  return true;
}

bool addOps(Resolver& r) {
  return r.AddCallOnce() == kTfLiteOk && r.AddVarHandle() == kTfLiteOk && r.AddReshape() == kTfLiteOk &&
         r.AddReadVariable() == kTfLiteOk && r.AddStridedSlice() == kTfLiteOk && r.AddConcatenation() == kTfLiteOk &&
         r.AddAssignVariable() == kTfLiteOk && r.AddConv2D() == kTfLiteOk && r.AddMul() == kTfLiteOk &&
         r.AddAdd() == kTfLiteOk && r.AddMean() == kTfLiteOk && r.AddFullyConnected() == kTfLiteOk &&
         r.AddLogistic() == kTfLiteOk && r.AddQuantize() == kTfLiteOk && r.AddDepthwiseConv2D() == kTfLiteOk &&
         r.AddAveragePool2D() == kTfLiteOk && r.AddMaxPool2D() == kTfLiteOk && r.AddPad() == kTfLiteOk &&
         r.AddPack() == kTfLiteOk && r.AddSplitV() == kTfLiteOk;
}

int fail(JsonDocument& out, int code, const char* error) { out["ok"] = false; out["error"] = error; return code; }
FaceImagePolicy::Chunk rule(long total, long offset, size_t len, size_t have, size_t n, size_t max) {
  using C = FaceImagePolicy::Chunk;
  if (total < 16 || static_cast<size_t>(total) > max || offset < 0 || len == 0 || len > FaceImagePolicy::kChunkBase64Max) return C::Invalid;
  if (static_cast<size_t>(offset) != have) return C::WrongOffset;
  if (static_cast<size_t>(offset) + n > static_cast<size_t>(total)) return C::PastTotal;
  return C::Ok;
}
FaceImagePolicy::Chunk modelRule(long t, long o, size_t l, size_t h, size_t n) { return rule(t, o, l, h, n, kMaxModelBytes); }
FaceImagePolicy::Chunk manifestRule(long t, long o, size_t l, size_t h, size_t n) { return rule(t, o, l, h, n, kMaxManifestBytes); }
}  // namespace

void begin(fs::FS& storage) {
  g_fs = &storage;
  g_fs->mkdir(kDir);
}

bool ready(const char* name) {
  if (!validName(name)) return false;
  if (g_cachedRevision != g_revision || std::strcmp(g_name, name)) {
    if (created()) destroy();
    loadCache(name);
  }
  return g_ok;
}

bool created() { return g_interp != nullptr; }

void destroy() {
  if (g_interp) { g_interp->~MicroInterpreter(); heap_caps_free(g_interp); g_interp = nullptr; }
  if (g_arena) { heap_caps_free(g_arena); g_arena = nullptr; }
  if (g_varArena) { heap_caps_free(g_varArena); g_varArena = nullptr; }
  if (g_frontendOk) { FrontendFreeStateContents(&g_frontend); g_frontendOk = false; }
  g_stride = g_step = 0;
}

bool create(const char* name, uint16_t cutoffOverrideMilli) {
  destroy();
  if (!ready(name)) return false;
  if (!g_resolver) {
    void* mem = psram(sizeof(Resolver), alignof(Resolver));
    if (!mem) { Serial.println("[WAKE] micro create failed: resolver"); return false; }
    g_resolver = new (mem) Resolver();
    if (!addOps(*g_resolver)) { Serial.println("[WAKE] micro create failed: ops"); return false; }
  }
  FrontendConfig cfg;
  cfg.window.size_ms = 30; cfg.window.step_size_ms = g_manifest.stepMs;
  cfg.filterbank.num_channels = kFeatureSize; cfg.filterbank.lower_band_limit = 125.0f; cfg.filterbank.upper_band_limit = 7500.0f;
  cfg.noise_reduction.smoothing_bits = 10; cfg.noise_reduction.even_smoothing = 0.025f;
  cfg.noise_reduction.odd_smoothing = 0.06f; cfg.noise_reduction.min_signal_remaining = 0.05f;
  cfg.pcan_gain_control.enable_pcan = 1; cfg.pcan_gain_control.strength = 0.95f;
  cfg.pcan_gain_control.offset = 80.0f; cfg.pcan_gain_control.gain_bits = 21;
  cfg.log_scale.enable_log = 1; cfg.log_scale.scale_shift = 6;
  if (!FrontendPopulateState(&cfg, &g_frontend, kSampleRate)) { Serial.println("[WAKE] micro create failed: frontend"); return false; }
  g_frontendOk = true;
  const size_t arenaBytes = arenaAlloc(g_manifest.arenaBytes);
  g_arena = static_cast<uint8_t*>(psram(arenaBytes));
  g_varArena = static_cast<uint8_t*>(psram(kVarArenaBytes));
  void* im = psram(sizeof(tflite::MicroInterpreter), alignof(tflite::MicroInterpreter));
  if (!g_arena || !g_varArena || !im) {
    if (im) heap_caps_free(im);
    Serial.println("[WAKE] micro create failed: arena"); destroy(); return false;
  }
  tflite::MicroAllocator* ma = tflite::MicroAllocator::Create(g_varArena, kVarArenaBytes);
  tflite::MicroResourceVariables* mrv = ma ? tflite::MicroResourceVariables::Create(ma, 20) : nullptr;
  const tflite::Model* model = tflite::GetModel(g_model);
  if (!mrv || model->version() != TFLITE_SCHEMA_VERSION) {
    heap_caps_free(im); Serial.println("[WAKE] micro create failed: schema/variables"); destroy(); return false;
  }
  g_interp = new (im) tflite::MicroInterpreter(model, *g_resolver, g_arena, arenaBytes, mrv);
  if (g_interp->AllocateTensors() != kTfLiteOk) { Serial.println("[WAKE] micro create failed: allocate_tensors"); destroy(); return false; }
  TfLiteTensor* in = g_interp->input(0);
  TfLiteTensor* out = g_interp->output(0);
  if (in->dims->size != 3 || in->dims->data[0] != 1 || in->dims->data[2] != kFeatureSize || in->type != kTfLiteInt8 ||
      in->dims->data[1] < 1 || out->type != kTfLiteUInt8) {
    Serial.println("[WAKE] micro create failed: unexpected tensors"); destroy(); return false;
  }
  g_stride = in->dims->data[1]; g_step = 0;
  g_detector.reset(g_manifest.window, cutoffByte(g_manifest.cutoff, cutoffOverrideMilli));
  Serial.printf("[WAKE] micro ready model=%s arena_used=%u of %u stride=%d cutoff=%.3f\n", name,
                unsigned(g_interp->arena_used_bytes()), unsigned(arenaBytes), g_stride, g_detector.cutoff / 255.0f);
  return true;
}

Result feed(const int16_t* pcm, size_t samples) {
  Result r;
  if (!g_interp) return r;
  TfLiteTensor* in = g_interp->input(0);
  while (samples > 0) {
    size_t used = 0;
    const FrontendOutput f = FrontendProcessSamples(&g_frontend, pcm, samples, &used);
    if (used == 0 && f.size == 0) break;
    pcm += used; samples -= used;
    if (f.size != static_cast<size_t>(kFeatureSize)) continue;
    int8_t* dst = tflite::GetTensorData<int8_t>(in) + kFeatureSize * g_step;
    for (int i = 0; i < kFeatureSize; ++i) dst[i] = quantizeFeature(f.values[i]);
    if (++g_step < g_stride) continue;
    g_step = 0;
    if (g_interp->Invoke() != kTfLiteOk) { Serial.println("[WAKE] micro invoke failed"); continue; }
    const bool hit = g_detector.push(g_interp->output(0)->data.uint8[0]);
    r.avg = g_detector.lastAvg; r.max = g_detector.maxProb;
    if (g_detector.nearMiss()) r.nearMiss = true;
    if (hit) { r.detected = true; return r; }
  }
  return r;
}

const char* word() { return g_ok ? g_word : ""; }
uint8_t cutoff() { return g_detector.cutoff; }
uint32_t revision() { return g_revision; }

void list(JsonDocument& out) {
  out["ok"] = true;
  out["active"] = Personality::get().wakeModel;
  out["max_model_bytes"] = kMaxModelBytes;
  out["chunk_base64_max"] = FaceImagePolicy::kChunkBase64Max;
  JsonArray arr = out["models"].to<JsonArray>();
  if (!g_fs) return;
  File dir = g_fs->open(kDir);
  if (!dir || !dir.isDirectory()) return;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String n = f.name();
    const int slash = n.lastIndexOf('/');
    if (slash >= 0) n = n.substring(slash + 1);
    const size_t size = f.size();
    f.close();
    if (!n.endsWith(".tflite")) continue;
    n.remove(n.length() - 7);
    if (!validName(n.c_str())) continue;
    JsonObject m = arr.add<JsonObject>();
    m["name"] = n; m["model_bytes"] = size;
    char p[64]; size_t mn = 0;
    path(n.c_str(), Kind::Manifest, false, p, sizeof p);
    uint8_t* mb = FaceImages::loadFile(*g_fs, p, kMaxManifestBytes, mn);
    Manifest man; char w[41] = "";
    const bool parsed = mb && parseManifest(mb, mn, man, w, sizeof w);
    if (mb) heap_caps_free(mb);
    const char* err = parsed ? checkManifest(man) : "manifest_missing_or_invalid";
    m["valid"] = !err;
    if (err) m["error"] = err; else { m["word"] = w; m["cutoff"] = man.cutoff; m["window"] = man.window; }
  }
  dir.close();
}

int handle(JsonVariantConst in, JsonDocument& out) {
  if (!g_fs) return fail(out, 503, "storage_unavailable");
  const char* action = in["action"] | "";
  const char* name = in["name"] | "";
  if (!validName(name)) return fail(out, 400, "invalid_name");
  char live[64], part[64];
  if (!std::strcmp(action, "delete")) {
    for (Kind f : {Kind::Model, Kind::Manifest}) {
      path(name, f, false, live, sizeof live); g_fs->remove(live);
      path(name, f, true, part, sizeof part); g_fs->remove(part);
    }
    ++g_revision;
    Serial.printf("[WAKE] micro model=%s deleted\n", name);
    out["ok"] = true; return 200;
  }
  if (std::strcmp(action, "put")) return fail(out, 400, "invalid_action");
  const char* which = in["file"] | "";
  const bool model = !std::strcmp(which, "model");
  if (!model && std::strcmp(which, "manifest")) return fail(out, 400, "invalid_file");
  const Kind kind = model ? Kind::Model : Kind::Manifest;
  path(name, kind, true, part, sizeof part);
  path(name, kind, false, live, sizeof live);
  g_fs->mkdir(kDir);
  const int code = FaceImages::writeChunk(*g_fs, part, in, out, model ? &modelRule : &manifestRule);
  if (code != 200 || !(out["complete"] | false)) return code;
  size_t n = 0;
  uint8_t* b = FaceImages::loadFile(*g_fs, part, maxBytes(kind), n);
  const char* err = nullptr;
  if (model) err = looksLikeTflite(b, n) ? nullptr : "not_a_tflite_model";
  else { Manifest m; err = b && parseManifest(b, n, m, nullptr, 0) ? checkManifest(m) : "invalid_json"; }
  if (b) heap_caps_free(b);
  if (err) { g_fs->remove(part); out["complete"] = false; return fail(out, 400, err); }
  g_fs->remove(live);
  if (!g_fs->rename(part, live)) { g_fs->remove(part); return fail(out, 507, "storage_error"); }
  ++g_revision;
  Serial.printf("[WAKE] micro model=%s %s installed bytes=%u\n", name, model ? "model" : "manifest", unsigned(n));
  return 200;
}
}  // namespace MicroWake
