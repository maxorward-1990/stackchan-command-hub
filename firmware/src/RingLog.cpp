#include "RingLog.h"
#include <SD.h>
#include <cstdarg>
#include "esp_heap_caps.h"
#include "Personality.h"
#include "RingLogPolicy.h"

namespace RingLog {
namespace {
constexpr const char* kDir = "/log";
constexpr const char* kCurrent = "/log/ring0.txt";
constexpr const char* kPrevious = "/log/ring1.txt";
constexpr const char* kBootFile = "/log/boot.txt";
constexpr size_t kSlot = RingLogPolicy::kLineMax + 32;

bool gSd = false;
uint32_t gBoot = 0;
char* gQueue = nullptr;  // PSRAM: kQueueLines * kSlot
size_t gHead = 0, gCount = 0;
uint32_t gDropped = 0, gLastFlush = 0, gWritten = 0;
bool gUrgent = false;
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;

bool enabled() { return gSd && gQueue && Personality::get().sdLog; }

void push(const char* line) {
  portENTER_CRITICAL(&gMux);
  if (gCount < RingLogPolicy::kQueueLines) {
    char* slot = gQueue + ((gHead + gCount) % RingLogPolicy::kQueueLines) * kSlot;
    std::strncpy(slot, line, kSlot - 1);
    slot[kSlot - 1] = 0;
    ++gCount;
    if (RingLogPolicy::urgent(line)) gUrgent = true;
  } else {
    ++gDropped;
  }
  portEXIT_CRITICAL(&gMux);
}

bool pop(char* dst) {
  bool got = false;
  portENTER_CRITICAL(&gMux);
  if (gCount) {
    std::memcpy(dst, gQueue + gHead * kSlot, kSlot);
    gHead = (gHead + 1) % RingLogPolicy::kQueueLines;
    --gCount;
    got = true;
  }
  portEXIT_CRITICAL(&gMux);
  return got;
}

void appendFile(const char* data, size_t n) {
  File cur = SD.open(kCurrent, FILE_READ);
  const size_t size = cur ? cur.size() : 0;
  if (cur) cur.close();
  if (RingLogPolicy::shouldRotate(size, n)) {
    SD.remove(kPrevious);
    SD.rename(kCurrent, kPrevious);
  }
  File f = SD.open(kCurrent, FILE_APPEND);
  if (!f) return;
  f.write(reinterpret_cast<const uint8_t*>(data), n);
  f.close();
  gWritten += n;
}

void flush() {
  char line[kSlot];
  static char text[kSlot + 48];
  String batch;
  uint32_t dropped = 0;
  portENTER_CRITICAL(&gMux);
  dropped = gDropped; gDropped = 0; gUrgent = false;
  portEXIT_CRITICAL(&gMux);
  if (dropped) {
    char msg[64]; snprintf(msg, sizeof msg, "[RINGLOG] queue full, dropped %lu lines", static_cast<unsigned long>(dropped));
    if (RingLogPolicy::format(text, sizeof text, gBoot, millis(), msg)) batch += text;
  }
  while (pop(line)) batch += line;
  if (batch.length()) appendFile(batch.c_str(), batch.length());
}

// Reads the last `want` bytes of a file into dst; returns bytes read.
size_t readTail(const char* path, char* dst, size_t want, bool& cut) {
  File f = SD.open(path, FILE_READ);
  cut = false;
  if (!f) return 0;
  const size_t size = f.size();
  const size_t n = size < want ? size : want;
  cut = size > n;
  f.seek(size - n);
  const size_t got = f.read(reinterpret_cast<uint8_t*>(dst), n);
  f.close();
  return got;
}
}  // namespace

void begin(bool sdOk) {
  gSd = sdOk;
  if (!gSd) return;
  gQueue = static_cast<char*>(heap_caps_malloc(RingLogPolicy::kQueueLines * kSlot, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!gQueue) { Serial.println("[RINGLOG] no PSRAM for queue; SD log off"); return; }
  if (!SD.exists(kDir)) SD.mkdir(kDir);
  File b = SD.open(kBootFile, FILE_READ);
  if (b) { gBoot = static_cast<uint32_t>(b.parseInt()); b.close(); }
  ++gBoot;
  b = SD.open(kBootFile, FILE_WRITE);
  if (b) { b.print(gBoot); b.close(); }
  Serial.printf("[RINGLOG] SD key-event log boot=%lu file=%s\n", static_cast<unsigned long>(gBoot), kCurrent);
}

void note(const char* fmt, ...) {
  char raw[kSlot + 64];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(raw, sizeof raw, fmt, ap);
  va_end(ap);
  Serial.print(raw);
  if (!enabled() || !RingLogPolicy::keep(raw)) return;
  char line[kSlot + 48];
  if (RingLogPolicy::format(line, sizeof line, gBoot, millis(), raw)) push(line);
}

void loop() {
  if (!gSd || !gQueue) return;
  const uint32_t now = millis();
  bool due;
  portENTER_CRITICAL(&gMux);
  due = (gCount || gDropped) && (gUrgent || now - gLastFlush >= RingLogPolicy::kFlushIntervalMs);
  portEXIT_CRITICAL(&gMux);
  if (!due) return;
  gLastFlush = now;
  flush();
}

int handle(JsonDocument& in, JsonDocument& out) {
  out["sd"] = gSd;
  out["enabled"] = enabled();
  out["boot"] = gBoot;
  if (!gSd || !gQueue) { out["ok"] = false; out["error"] = "no_sd_card"; return 200; }
  flush();  // main loop / route handler: include lines not yet written
  if (in["clear"] | false) {
    SD.remove(kCurrent);
    SD.remove(kPrevious);
    out["ok"] = true; out["cleared"] = true;
    return 200;
  }
  const int lines = RingLogPolicy::clampTail(in["lines"] | 0L);
  const size_t cap = RingLogPolicy::kTailBytes;
  char* buf = static_cast<char*>(heap_caps_malloc(cap + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!buf) { out["ok"] = false; out["error"] = "no_memory"; return 503; }
  bool cutCur = false, cutPrev = false;
  // Current file's tail at the end of buf; fill the front with the previous file's tail.
  char* tmp = static_cast<char*>(heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  size_t curN = tmp ? readTail(kCurrent, tmp, cap, cutCur) : 0;
  size_t prevN = 0;
  if (!cutCur && curN < cap) prevN = readTail(kPrevious, buf, cap - curN, cutPrev);
  if (tmp) { std::memcpy(buf + prevN, tmp, curN); heap_caps_free(tmp); }
  const size_t len = prevN + curN;
  buf[len] = 0;
  const size_t start = RingLogPolicy::tailStart(buf, len, lines, prevN ? cutPrev : cutCur);
  out["ok"] = true;
  out["log"] = static_cast<char*>(buf + start);  // char*: ArduinoJson copies it
  File cur = SD.open(kCurrent, FILE_READ);
  out["file_bytes"] = cur ? cur.size() : 0;
  if (cur) cur.close();
  heap_caps_free(buf);
  return 200;
}
}  // namespace RingLog
