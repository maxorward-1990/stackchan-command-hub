#include "OfflineVoice.h"
#include "OfflineCommandPolicy.h"
#include "EmotionController.h"
#include "FaceOverlay.h"
#include "RingLog.h"
#include "WakeWord.h"
#include <Arduino.h>
#include <M5Unified.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <esp_rom_crc.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
extern "C" {
#include "model_path.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
}

extern EmotionController emotion;

namespace OfflineVoice {
namespace {
using namespace OfflineCommandPolicy;
constexpr const char* kModelFile = "/offline/models.bin";
constexpr const char* kCommandFile = "/offline/commands.txt";
constexpr size_t kBlock = 65536;

enum class State { Off, Copying, Ready, Cue, Listening, Pause, Replay };
State state = State::Off;
bool sdReady = false;
uint32_t since = 0;

// --- model copy and mapping ---
const esp_partition_t* part = nullptr;
File source;
Header incoming;
uint32_t copied = 0, runningCrc = 0;
uint8_t* block = nullptr;                   // PSRAM; esp_partition_write bounces it through internal RAM
const uint8_t* mapped = nullptr;            // stays mapped until reboot (the model reads weights from flash)
esp_partition_mmap_handle_t mapHandle = 0;
Header mappedHeader;

// --- recognizer ---
const esp_mn_iface_t* mn = nullptr;
model_iface_data_t* model = nullptr;
Phrase* phrases = nullptr;
int phraseCount = 0;

// --- capture: the main loop records the whole command window into one PSRAM block (two queued 160 ms captures
// tolerate a 320 ms loop pass); a worker on core 0 recognizes it. First version ran detect() in the main loop: at
// ~33 ms per 32 ms chunk the loop stalled 430-510 ms and a third of the speech was lost (test 2026-12-16: 9/24).
constexpr int kChunksPerCapture = 5;
constexpr uint32_t kMaxLagMs = 9000;        // the worker may finish this long after the window
constexpr uint32_t kWorkerStack = 8192;
int16_t* pcm = nullptr;
int pending = 0, captured = 0, captureSlots = 0, chunk = 0;
uint32_t lastPass = 0, maxGap = 0;
struct Result { int id = 0; float prob = 0; uint32_t chunks = 0, usSum = 0, usMax = 0, clipped = 0, stackFree = 0; uint16_t peak = 0; char raw[256] = {}; };
Result result;                               // the worker's until workerDone
std::atomic<int> readyChunks{0};
std::atomic<bool> workerDone{true}, workerStop{false}, workerAlive{false};

// --- owner-approved test clips on the SD card: "record" saves one round, "replay" recognizes them without the
// owner, "erase" deletes them. Never recorded outside "record"; header = action + phrase, then 16 kHz PCM.
constexpr const char* kClipDir = "/offline/test";
constexpr int kClipCaptures = 31;           // 5 s
constexpr size_t kClipHeader = sizeof(Phrase::action) + sizeof(Phrase::text);
bool recordOnly = false;
int workerCore = kWorkerCore;
uint32_t ledShown = 0;
void clipPath(int i, char* out, size_t cap) { std::snprintf(out, cap, "%s/%02d.pcm", kClipDir, i); }

// --- test ---
int testRounds = 0, testRound = 0, expected = -1;
Score score;

void memoryLog(const char* phase) {
  Serial.printf("[OFFLINE] memory phase=%s internal_free=%u internal_largest=%u dma_largest=%u psram_free=%u\n", phase,
    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
    unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
    unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)),
    unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
}
void show(const char* text, uint32_t ms) { FaceOverlay::set("none", text, ms); emotion.forceRedraw(); }
bool fail(const char* why) {
  RingLog::note("[OFFLINE] failed: %s\n", why);
  show("Offline: fel, se loggen", kShowMs);
  return false;
}
bool findPartition() {
  if (part) return true;
  const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, "app1");
  const esp_partition_t* run = esp_ota_get_running_partition();
  const esp_partition_t* boot = esp_ota_get_boot_partition();
  if (!run || !boot || !mayWrite(p != nullptr, p && p->address == run->address, p && p->address == boot->address)) return false;
  part = p;
  return true;
}
void closeCopy() {
  if (source) source.close();
  if (block) { heap_caps_free(block); block = nullptr; }
}
void endMic(bool ownMic) {
  if (ownMic) {
    const uint32_t t0 = millis();
    while (M5.Mic.isRecording() && millis() - t0 < 600) vTaskDelay(pdMS_TO_TICKS(5));
    if (M5.Mic.isRunning()) M5.Mic.end();
  }
  pending = 0;
}
/** The model may only be touched by the main loop while no worker runs (at most one detect() call away). */
bool joinWorker() {
  workerStop = true;
  const uint32_t t0 = millis();
  while (workerAlive.load(std::memory_order_acquire) && millis() - t0 < 1000) vTaskDelay(pdMS_TO_TICKS(2));
  return !workerAlive.load(std::memory_order_acquire);
}
void worker(void*) {
  Result r;
  const int total = captureSlots * kChunksPerCapture;
  for (int i = 0; i < total && !workerStop.load();) {
    if (i >= readyChunks.load(std::memory_order_acquire)) { vTaskDelay(pdMS_TO_TICKS(4)); continue; }
    int16_t* s = pcm + size_t(i) * chunk;
    for (int k = 0; k < chunk; ++k) { const int v = abs(s[k]); if (v > r.peak) r.peak = v; if (v >= 32700) ++r.clipped; }
    const uint32_t t0 = micros();
    const esp_mn_state_t st = mn->detect(model, s);
    const uint32_t us = micros() - t0;
    ++i; ++r.chunks; r.usSum += us; if (us > r.usMax) r.usMax = us;
    if (st != ESP_MN_STATE_DETECTING) {
      const esp_mn_results_t* res = mn->get_results(model);
      if (res) std::snprintf(r.raw, sizeof r.raw, "%s", res->raw_string);
      if (st == ESP_MN_STATE_DETECTED && res && res->num > 0) { r.id = res->command_id[0]; r.prob = res->prob[0]; }
      break;
    }
    vTaskDelay(1);  // core 0's idle task (watchdog) and Wi-Fi must run
  }
  r.stackFree = uxTaskGetStackHighWaterMark(nullptr);
  if (!workerStop.load()) result = r;
  workerDone.store(true, std::memory_order_release);
  workerAlive.store(false, std::memory_order_release);
  vTaskDelete(nullptr);
}
void unload() {
  if (!joinWorker()) { Serial.println("[OFFLINE] worker did not stop; model kept"); return; }
  if (model) { esp_mn_commands_free(); mn->destroy(model); model = nullptr; }
  if (pcm) { heap_caps_free(pcm); pcm = nullptr; }
  if (phrases) { heap_caps_free(phrases); phrases = nullptr; }
  phraseCount = 0;
}

bool loadPhrases() {
  File f = SD.open(kCommandFile, FILE_READ);
  if (!f) return fail("commands.txt saknas pa SD");
  const size_t n = f.size();
  if (!n || n > kMaxFileBytes) { f.close(); return fail("commands.txt har fel storlek"); }
  char* text = static_cast<char*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM));
  phrases = static_cast<Phrase*>(heap_caps_calloc(kMaxPhrases, sizeof(Phrase), MALLOC_CAP_SPIRAM));
  const bool read = text && phrases && f.read(reinterpret_cast<uint8_t*>(text), n) == n;
  f.close();
  phraseCount = read ? parseFile(text, n, phrases, kMaxPhrases) : 0;
  if (text) heap_caps_free(text);
  if (phraseCount > 0) return true;
  Serial.printf("[OFFLINE] commands.txt result=%d (negative = bad line)\n", phraseCount);
  phraseCount = 0;
  return fail("commands.txt kunde inte lasas");
}

bool mapModel(const Header& h) {
  if (mapped) return true;
  const void* base = nullptr;
  if (esp_partition_mmap(part, 0, kHeaderPage + h.bytes, ESP_PARTITION_MMAP_DATA, &base, &mapHandle) != ESP_OK) return fail("mmap");
  const uint8_t* payload = static_cast<const uint8_t*>(base) + kHeaderPage;
  const uint32_t t0 = millis();
  if (esp_rom_crc32_le(0, payload, h.bytes) != h.crc) {
    esp_partition_munmap(mapHandle);
    return fail("modellen i flash ar skadad (CRC)");
  }
  Serial.printf("[OFFLINE] model crc ok bytes=%u ms=%lu\n", unsigned(h.bytes), static_cast<unsigned long>(millis() - t0));
  mapped = payload; mappedHeader = h;
  return true;
}

bool packHasFile(const srmodel_list_t* list, const char* model, const char* file) {
  for (int i = 0; i < list->num; ++i) {
    if (std::strcmp(list->model_name[i], model)) continue;
    const srmodel_data_t* d = list->model_data[i];
    for (int f = 0; f < d->num; ++f) if (!std::strcmp(d->files[f], file)) return true;
  }
  return false;
}
bool load(const Header& h) {
  WakeWord::stop();
  memoryLog("before_load");
  if (!mapModel(h) || !loadPhrases()) { unload(); return false; }
  // esp-sr keeps ONE global model list, which WakeNet also looks its model up in. models.bin therefore also holds
  // wn9_histackchan_tts3, so "Hi Stack Chan" keeps working after the list is replaced.
  static srmodel_list_t* list = nullptr;
  if (!list) list = srmodel_load(mapped);
  char* name = list ? esp_srmodel_filter(list, ESP_MN_PREFIX, ESP_MN_ENGLISH) : nullptr;
  // MultiNet7 reads fst/commands_en.txt while it is created and crashes on a null path if the pack lacks it (2026-12-16).
  if (name && !packHasFile(list, "fst", "commands_en.txt")) { unload(); return fail("models.bin saknar fst/commands_en.txt"); }
  mn = name ? esp_mn_handle_from_name(name) : nullptr;
  if (!mn) { unload(); return fail("ingen engelsk modell i models.bin"); }
  const uint32_t t0 = millis();
  model = mn->create(name, kListenMs);
  if (!model) { unload(); return fail("modellen fick inte plats i minnet"); }
  Serial.printf("[OFFLINE] model=%s create_ms=%lu\n", name, static_cast<unsigned long>(millis() - t0));
  chunk = mn->get_samp_chunksize(model);
  if (chunk <= 0 || chunk > 2048 || mn->get_samp_rate(model) != 16000) { unload(); return fail("ovantat ljudformat"); }
  esp_mn_commands_alloc(mn, model);
  int added = 0;
  for (int i = 0; i < phraseCount; ++i) {
    // The library drops a second phrase with the same string, so the (unique) phonemes are also the string:
    // otherwise the reduced variants ("to" as "tuh", "for" as "fer") would silently disappear.
    if (esp_mn_commands_phoneme_add(commandId(phrases, i), phrases[i].phonemes, phrases[i].phonemes) == ESP_OK) ++added;
    else Serial.printf("[OFFLINE] phrase refused: %s (%s)\n", phrases[i].text, phrases[i].phonemes);
  }
  const esp_mn_error_t* errors = esp_mn_commands_update();
  if (!added || errors) {
    Serial.printf("[OFFLINE] commands added=%d of %d rejected=%d\n", added, phraseCount, errors ? errors->num : 0);
    unload(); return fail("fraserna godkandes inte");
  }
  // After the phrases, as the live tuning did (USB "offline threshold" still overrides until off/reboot).
  Serial.printf("[OFFLINE] threshold=%.3f result=%d core=%d\n", kThresholdMilli / 1000.0f,
                mn->set_det_threshold(model, kThresholdMilli / 1000.0f), workerCore);
  captureSlots = int(kListenMs * 16 / (uint32_t(chunk) * kChunksPerCapture)) + 2;
  pcm = static_cast<int16_t*>(heap_caps_malloc(size_t(captureSlots) * kChunksPerCapture * chunk * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!pcm) { unload(); return fail("ljudbuffert"); }
  RingLog::note("[OFFLINE] ready phrases=%d\n", added);
  memoryLog("loaded");
  state = State::Ready;
  show("Offline: redo", kShowMs);
  return true;
}

void switchOn() {
  if (state != State::Off) { Serial.println("CMD offline: already on"); return; }
  if (!findPartition()) { fail("app1 ar inte ledig"); return; }
  if (!sdReady) { fail("inget SD-kort vid start"); return; }
  Header stored;
  if (esp_partition_read(part, 0, &stored, sizeof stored) != ESP_OK) { fail("flash gar inte att lasa"); return; }
  const bool haveStored = validHeader(stored, part->size);
  incoming = Header{};
  source = SD.open(kModelFile, FILE_READ);
  const bool haveFile = source && source.read(reinterpret_cast<uint8_t*>(&incoming), sizeof incoming) == sizeof incoming &&
                        validHeader(incoming, part->size) && source.size() == kHeaderPage + incoming.bytes;
  if (source && !haveFile) Serial.println("[OFFLINE] models.bin on SD is not valid");
  if (haveStored && (!haveFile || sameModel(stored, incoming))) { closeCopy(); load(stored); return; }
  if (!haveFile) { closeCopy(); fail("models.bin saknas eller ar trasig"); return; }
  if (mapped) { closeCopy(); fail("ny modell: starta om roboten forst"); return; }
  block = static_cast<uint8_t*>(heap_caps_malloc(kBlock, MALLOC_CAP_SPIRAM));
  if (!block || !source.seek(kHeaderPage) || esp_partition_erase_range(part, 0, kHeaderPage) != ESP_OK) {  // invalid until done
    closeCopy(); fail("kopieringen kunde inte starta"); return;
  }
  WakeWord::stop();
  copied = 0; runningCrc = 0; state = State::Copying; since = millis();
  RingLog::note("[OFFLINE] copying model to app1 bytes=%u\n", unsigned(incoming.bytes));
}
void copyStep() {
  // Flash layout: page 0 = header, payload from page 1. One 64 KiB piece per main-loop pass.
  const size_t n = std::min<size_t>(kBlock, incoming.bytes - copied);
  const size_t at = kHeaderPage + copied, erase = (n + 4095) & ~size_t(4095);
  if (source.read(block, n) != n || esp_partition_erase_range(part, at, erase) != ESP_OK ||
      esp_partition_write(part, at, block, n) != ESP_OK) {
    closeCopy(); state = State::Off; fail("kopieringen avbrots"); return;
  }
  runningCrc = esp_rom_crc32_le(runningCrc, block, n);
  copied += n;
  static uint32_t lastShown = 0;
  if (millis() - lastShown > 1000) {
    lastShown = millis();
    char t[40]; std::snprintf(t, sizeof t, "Kopierar modell %u %%", unsigned(uint64_t(copied) * 100 / incoming.bytes));
    show(t, 5000);
  }
  if (copied < incoming.bytes) return;
  closeCopy(); state = State::Off;
  if (runningCrc != incoming.crc) { fail("models.bin har fel CRC"); return; }
  if (esp_partition_write(part, 0, &incoming, sizeof incoming) != ESP_OK) { fail("huvudet kunde inte skrivas"); return; }
  RingLog::note("[OFFLINE] model copied ms=%lu\n", static_cast<unsigned long>(millis() - since));
  load(incoming);
}

void startCue() {
  WakeWord::stop();
  if (M5.Mic.isRunning()) M5.Mic.end();
  const uint8_t volume = M5.Speaker.getVolume();
  M5.Speaker.begin();
  M5.Speaker.setVolume(volume); M5.Speaker.setAllChannelVolume(volume);
  M5.Speaker.tone(1320, kCueMs, 0);
  emotion.setEmotion("listening");
  if (!testRounds) show("Listening...", kListenMs + 1500);  // drawn now; the face then stands still while listening
  state = State::Cue; since = millis();
}
bool startWorker();
void startListening() {
  M5.Speaker.stop(0); M5.Speaker.end();
  if (!M5.Mic.begin()) { state = State::Ready; testRounds = 0; emotion.setEmotion("neutral"); fail("mikrofonen startade inte"); return; }
  pending = captured = 0; maxGap = 0; readyChunks = 0;
  if (recordOnly ? !joinWorker() : !startWorker()) {
    M5.Mic.end(); state = State::Ready; testRounds = 0; emotion.setEmotion("neutral"); fail("igenkanningen startade inte"); return;
  }
  lastPass = since = millis();
  ledShown = 0;
  emotion.listeningRing(listeningLeds(0, kListenMs, 12));
  state = State::Listening;
  Serial.println("[OFFLINE] listening");
}
void nextRound() {
  expected = promptIndex(phrases, phraseCount, testRound);
  char t[kPhraseMax + 8]; std::snprintf(t, sizeof t, "%s", phrases[expected].text);
  show(t, kListenMs + 2000);
  Serial.printf("[OFFLINE] test %d/%d say: \"%s\"\n", testRound + 1, testRounds, phrases[expected].text);
  startCue();
}
/** Shows the worker's result; id 0 = nothing recognized. */
void finish() {
  endMic(true);
  const int id = result.id; const float prob = result.prob;
  emotion.setEmotion("neutral");
  const bool known = id > 0 && id <= phraseCount;
  const char* action = known ? phrases[id - 1].action : "-";
  RingLog::note("[OFFLINE] heard action=%s prob=%.2f after_ms=%lu detect_ms_avg=%.1f max=%.1f chunks=%lu recorded=%d gap_max_ms=%lu peak=%u clipped=%lu stack_free=%lu\n",
    action, prob, static_cast<unsigned long>(millis() - since), result.chunks ? result.usSum / 1000.0f / result.chunks : 0.0f,
    result.usMax / 1000.0f, static_cast<unsigned long>(result.chunks), captured * kChunksPerCapture, static_cast<unsigned long>(maxGap), result.peak,
    static_cast<unsigned long>(result.clipped), static_cast<unsigned long>(result.stackFree));
  if (result.raw[0]) Serial.printf("[OFFLINE] phonemes: %s\n", result.raw);  // USB only, never in the SD log
  char t[48];
  if (known) std::snprintf(t, sizeof t, "%s  %d %%", action, int(prob * 100 + 0.5f)); else std::snprintf(t, sizeof t, "Didn't catch that");
  show(t, kShowMs);
  if (testRounds) {
    const int want = commandId(phrases, expected);
    score.add(want, known ? id : 0);
    Serial.printf("[OFFLINE] test %d/%d %s expected=%s heard=%s\n", testRound + 1, testRounds,
                  known && id == want ? "RIGHT" : known ? "WRONG" : "SILENT", phrases[expected].action, action);
    ++testRound;
  }
  state = State::Pause; since = millis();
}
bool saveClip() {
  char path[32]; clipPath(testRound, path, sizeof path);
  File f = SD.open(path, FILE_WRITE);
  if (!f) return false;
  const size_t n = size_t(captured) * kChunksPerCapture * chunk * sizeof(int16_t);
  const bool ok = f.write(reinterpret_cast<const uint8_t*>(phrases[expected].action), sizeof(Phrase::action)) == sizeof(Phrase::action) &&
                  f.write(reinterpret_cast<const uint8_t*>(phrases[expected].text), sizeof(Phrase::text)) == sizeof(Phrase::text) &&
                  f.write(reinterpret_cast<const uint8_t*>(pcm), n) == n;
  f.close();
  return ok;
}
bool startWorker() {
  if (!joinWorker()) return false;
  mn->clean(model);
  result = Result{}; workerStop = false; workerDone = false; workerAlive = true;
  // Internal stack, only during a window: the wake word's buffers are released then, so its memory is not missed.
  if (xTaskCreatePinnedToCore(worker, "offline_mn", kWorkerStack, nullptr, workerCore ? 1 : 2, nullptr, workerCore) == pdPASS) return true;
  workerAlive = false; workerDone = true;
  return false;
}
/** Loads clip testRound and recognizes it; false when there is no such clip. */
bool replayClip() {
  char path[32]; clipPath(testRound, path, sizeof path);
  if (!SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  char action[sizeof(Phrase::action)] = {}, text[sizeof(Phrase::text)] = {};
  const size_t cap = size_t(captureSlots) * kChunksPerCapture * chunk * sizeof(int16_t);
  bool ok = f && f.size() > kClipHeader && f.size() - kClipHeader <= cap &&
            f.read(reinterpret_cast<uint8_t*>(action), sizeof action) == sizeof action && f.read(reinterpret_cast<uint8_t*>(text), sizeof text) == sizeof text;
  if (ok) {
    const size_t n = f.size() - kClipHeader;
    joinWorker();
    std::memset(pcm, 0, cap);               // silence after the clip
    ok = f.read(reinterpret_cast<uint8_t*>(pcm), n) == n;
  }
  if (f) f.close();
  action[sizeof action - 1] = text[sizeof text - 1] = 0;
  expected = -1;
  for (int i = 0; ok && i < phraseCount; ++i) if (!std::strcmp(phrases[i].action, action)) { expected = i; break; }
  if (expected < 0) return false;
  Serial.printf("[OFFLINE] replay %d \"%s\"\n", testRound + 1, text);
  readyChunks.store(captureSlots * kChunksPerCapture, std::memory_order_release);
  if (!startWorker()) return false;
  state = State::Replay; since = millis();
  return true;
}
void replayStep() {
  if (!workerDone.load(std::memory_order_acquire)) return;
  const int want = commandId(phrases, expected), id = result.id;
  const bool known = id > 0 && id <= phraseCount;
  score.add(want, known ? id : 0);
  Serial.printf("[OFFLINE] replay %d %s expected=%s heard=%s prob=%.3f at_chunk=%lu ms_per_chunk=%.1f peak=%u\n", testRound + 1,
                known && id == want ? "RIGHT" : known ? "WRONG" : "SILENT", phrases[expected].action, known ? phrases[id - 1].action : "-",
                result.prob, static_cast<unsigned long>(result.chunks), result.chunks ? result.usSum / 1000.0f / result.chunks : 0.0f, result.peak);
  ++testRound;
  if (replayClip()) return;
  Serial.printf("[OFFLINE] replay done clips=%d right=%d wrong=%d silent=%d goal=%s\n", score.rounds, score.right, score.wrong, score.silent, score.passed() ? "yes" : "no");
  testRounds = 0; state = State::Ready;
}
void listenStep() {
  const uint32_t now = millis();
  if (now - lastPass > maxGap) maxGap = now - lastPass;
  lastPass = now;
  if (!recordOnly && now - since - ledShown >= kLedStepMs) {  // sign of life: the ring counts the window down
    ledShown = now - since;
    emotion.listeningRing(listeningLeds(ledShown, kListenMs, 12));
  }
  while (pending > 0 && static_cast<int>(M5.Mic.isRecording()) < pending) {
    --pending; ++captured;
    readyChunks.store(captured * kChunksPerCapture, std::memory_order_release);
  }
  if (recordOnly && captured >= kClipCaptures) {
    endMic(true);
    emotion.setEmotion("neutral");
    const bool ok = saveClip();
    Serial.printf("[OFFLINE] clip %d/%d %s \"%s\"\n", testRound + 1, testRounds, ok ? "saved" : "NOT SAVED", phrases[expected].text);
    if (!ok) testRounds = testRound + 1;
    ++testRound; state = State::Pause; since = millis();
    return;
  }
  if (!recordOnly && workerDone.load(std::memory_order_acquire)) { finish(); return; }
  if (now - since > kListenMs + kMaxLagMs) { workerStop = true; result = Result{}; finish(); return; }  // a dead mic must not hold the robot
  while (pending < 2 && captured + pending < (recordOnly ? kClipCaptures : captureSlots)) {
    if (!M5.Mic.record(pcm + size_t(captured + pending) * kChunksPerCapture * chunk, chunk * kChunksPerCapture, 16000)) break;
    ++pending;
  }
}
void cancel(bool ownMic) {
  if (state == State::Cue) { M5.Speaker.stop(0); if (ownMic) M5.Speaker.end(); }
  if (state == State::Listening) { joinWorker(); endMic(ownMic); }
  if (state == State::Replay) joinWorker();
  if (state == State::Cue || state == State::Listening || state == State::Pause || state == State::Replay) {
    if (ownMic) emotion.setEmotion("neutral");
    Serial.println("[OFFLINE] stopped");
    state = State::Ready;
  }
  testRounds = 0; recordOnly = false;
}
}  // namespace

void begin(bool sdOk) { sdReady = sdOk; }
bool enabled() { return model != nullptr; }
bool busy() { return state != State::Off && state != State::Ready; }
bool listening() { return state == State::Listening; }
bool trigger() {
  if (!enabled()) return false;
  if (busy()) { cancel(true); return false; }
  startCue();
  return true;
}
void command(const char* arg) {
  if (!std::strcmp(arg, "on")) { switchOn(); return; }
  if (!std::strcmp(arg, "off")) {
    if (state == State::Copying) { Serial.println("CMD offline: copying, wait"); return; }
    cancel(true); unload(); state = State::Off; memoryLog("released");
    show("Offline: av", kShowMs); return;
  }
  if (!std::strcmp(arg, "stop")) { if (state != State::Copying) cancel(true); return; }
  if (!std::strcmp(arg, "status")) {
    Serial.printf("CMD offline: enabled=%d busy=%d phrases=%d sd=%d\n", enabled(), busy(), phraseCount, sdReady);
    memoryLog("status"); return;
  }
  if (!enabled()) { Serial.println("CMD offline: not on (send 'offline on' first)"); return; }
  if (busy()) { Serial.println("CMD offline: busy"); return; }
  if (!std::strcmp(arg, "listen")) { startCue(); return; }
  if (!std::strncmp(arg, "add ", 4)) {  // try a pronunciation without moving the SD card; gone after "offline off"/reboot
    Phrase p;
    if (phraseCount >= kMaxPhrases || parseLine(arg + 4, arg + std::strlen(arg), p) != Line::Ok || !joinWorker()) { Serial.println("CMD offline: add refused"); return; }
    phrases[phraseCount] = p;
    const bool added = esp_mn_commands_phoneme_add(commandId(phrases, phraseCount), p.phonemes, p.phonemes) == ESP_OK;
    if (added) ++phraseCount;
    const bool ok = added && !esp_mn_commands_update();
    Serial.printf("CMD offline: add %s phrases=%d\n", ok ? "ok" : "failed", phraseCount); return;
  }
  if (!std::strncmp(arg, "bench ", 6)) {  // speed per loader mode on synthetic noise; the mode stays selected
    if (!joinWorker() || !mn->switch_loader_mode) { Serial.println("CMD offline: bench not possible"); return; }
    WakeWord::stop();
    model_iface_data_t* m = mn->switch_loader_mode(model, static_cast<esp_mn_loader_mode_t>(arg[6] - '0'));
    if (m) model = m;
    for (int i = 0; i < chunk * 5; ++i) pcm[i] = static_cast<int16_t>(esp_random() % 1200) - 600;
    mn->clean(model);
    const uint32_t t0 = micros();
    for (int i = 0; i < 60; ++i) mn->detect(model, pcm + (i % 5) * chunk);
    Serial.printf("[OFFLINE] bench loader=%c switched=%d ms_per_chunk=%.1f\n", arg[6], m != nullptr, (micros() - t0) / 60000.0f);
    mn->clean(model);
    memoryLog("bench"); return;
  }
  if (!std::strncmp(arg, "threshold ", 10)) {
    const float t = std::atoi(arg + 10) / 1000.0f;
    Serial.printf("[OFFLINE] threshold=%.3f result=%d\n", t, mn->set_det_threshold(model, t)); return;
  }
  if (!std::strncmp(arg, "core ", 5)) { workerCore = arg[5] == '1'; Serial.printf("[OFFLINE] worker core=%d\n", workerCore); return; }
  if (!std::strcmp(arg, "erase")) {
    int gone = 0, left = 0;
    for (int i = 0; i < kMaxTestRounds; ++i) { char path[32]; clipPath(i, path, sizeof path); if (SD.exists(path)) { if (SD.remove(path)) ++gone; else ++left; } }
    Serial.printf("[OFFLINE] clips erased=%d left=%d\n", gone, left); return;
  }
  if (!std::strcmp(arg, "replay")) {
    WakeWord::stop();
    testRound = 0; score = Score{};
    if (!replayClip()) Serial.println("[OFFLINE] no clips to replay");
    return;
  }
  if (!std::strcmp(arg, "record")) {
    if (!SD.exists(kClipDir) && !SD.mkdir(kClipDir)) { fail("testmappen pa SD"); return; }
    recordOnly = true; testRounds = 24; testRound = 0;
    nextRound(); return;
  }
  int rounds = std::atoi(arg + 4);  // "test" or "test N" (checked by SerialCommandPolicy)
  testRounds = rounds < 1 ? 24 : rounds > kMaxTestRounds ? kMaxTestRounds : rounds;
  testRound = 0; score = Score{};
  nextRound();
}
void loop(bool othersMic, bool othersBusy) {
  if (state == State::Off || state == State::Ready) return;
  if (state == State::Copying) { copyStep(); return; }
  if (othersMic || othersBusy) { cancel(!othersMic); return; }
  switch (state) {
    case State::Cue:
      if (millis() - since >= kCueMs + 60) startListening();
      break;
    case State::Listening: listenStep(); break;
    case State::Replay: replayStep(); break;
    case State::Pause:
      if (!testRounds) { state = State::Ready; break; }
      if (millis() - since < kBetweenRoundsMs) break;
      if (testRound < testRounds) { nextRound(); break; }
      if (recordOnly) {
        Serial.printf("[OFFLINE] record done clips=%d\n", testRound); show("Recorded, thank you!", 8000);
        recordOnly = false; testRounds = 0; state = State::Ready; break;
      }
      RingLog::note("[OFFLINE] test done rounds=%d right=%d wrong=%d silent=%d goal=%s\n", score.rounds, score.right, score.wrong,
                    score.silent, score.passed() ? "yes" : "no");
      { char t[48]; std::snprintf(t, sizeof t, "Test: %d av %d", score.right, score.rounds); show(t, 10000); }
      testRounds = 0; state = State::Ready;
      break;
    default: break;
  }
}
}  // namespace OfflineVoice
