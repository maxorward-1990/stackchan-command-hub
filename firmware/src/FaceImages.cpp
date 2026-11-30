#include "FaceImages.h"
#include "FaceImagePolicy.h"
#include <M5GFX.h>
#include <esp_heap_caps.h>
#include <mbedtls/base64.h>

namespace FaceImages {
namespace {
using namespace FaceImagePolicy;
fs::FS* g_fs = nullptr;
uint16_t g_present = 0;
uint32_t g_revision = 1;

int fail(JsonDocument& out, int code, const char* error) { out["ok"] = false; out["error"] = error; return code; }
uint8_t* psram(size_t n) { return static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)); }

/** Reads a whole face file into a new PSRAM buffer (caller frees); nullptr if missing/too large. */
uint8_t* load(const char* p, size_t& n) {
  n = 0;
  File f = g_fs->open(p, "r");
  if (!f || f.isDirectory() || f.size() == 0 || f.size() > kMaxBytes) { if (f) f.close(); return nullptr; }
  uint8_t* b = psram(f.size());
  if (b) { n = f.read(b, f.size()); if (n != f.size()) { heap_caps_free(b); b = nullptr; n = 0; } }
  f.close();
  return b;
}
void scan() {
  g_present = 0;
  char p[40];
  for (int i = 0; i < kFaceCount; ++i) {
    if (!path(i, false, p, sizeof p) || !g_fs->exists(p)) continue;
    File f = g_fs->open(p, "r");
    if (f && f.size() > 0 && f.size() <= kMaxBytes) g_present |= 1u << i;
    if (f) f.close();
  }
}
void removeFace(int i) {
  char p[40];
  if (path(i, false, p, sizeof p) && g_fs->exists(p)) g_fs->remove(p);
  if (path(i, true, p, sizeof p) && g_fs->exists(p)) g_fs->remove(p);
  g_present &= ~(1u << i);
}

int upload(JsonVariantConst in, JsonDocument& out) {
  const int i = index(in["emotion"] | "");
  if (i < 0) return fail(out, 400, "invalid_emotion");
  const long total = in["total"] | 0L, offset = in["offset"] | -1L;
  const char* data = in["data"] | "";
  const size_t len = std::strlen(data);
  char part[40], jpg[40];
  path(i, true, part, sizeof part); path(i, false, jpg, sizeof jpg);
  size_t have = 0;
  if (offset > 0) { File f = g_fs->open(part, "r"); if (f) { have = f.size(); f.close(); } }
  if (len == 0 || len > kChunkBase64Max) return fail(out, 400, "invalid_chunk");
  uint8_t* buf = psram(kChunkBytes);
  if (!buf) return fail(out, 507, "no_memory");
  size_t n = 0;
  const bool decoded = mbedtls_base64_decode(buf, kChunkBytes, &n, reinterpret_cast<const unsigned char*>(data), len) == 0;
  const Chunk c = decoded ? chunk(total, offset, len, have, n) : Chunk::Invalid;
  if (c != Chunk::Ok) {
    heap_caps_free(buf);
    if (c == Chunk::WrongOffset) { out["expected_offset"] = have; return fail(out, 409, "wrong_offset"); }
    return fail(out, 400, !decoded ? "invalid_base64" : c == Chunk::PastTotal ? "chunk_past_total" : "invalid_chunk");
  }
  g_fs->mkdir(kDir);
  File f = g_fs->open(part, offset == 0 ? "w" : "a");
  const size_t w = f ? f.write(buf, n) : 0;
  if (f) f.close();
  heap_caps_free(buf);
  if (w != n) { g_fs->remove(part); return fail(out, 507, "storage_full"); }
  const long received = offset + static_cast<long>(n);
  out["ok"] = true; out["received"] = received; out["complete"] = received == total;
  if (received != total) return 200;
  size_t size = 0;
  uint8_t* whole = load(part, size);
  const bool valid = whole && validJpeg(whole, size);
  if (whole) heap_caps_free(whole);
  if (!valid) { g_fs->remove(part); out["complete"] = false; return fail(out, 400, "invalid_image"); }
  if (g_fs->exists(jpg)) g_fs->remove(jpg);
  if (!g_fs->rename(part, jpg)) { g_fs->remove(part); return fail(out, 507, "storage_write_failed"); }
  g_present |= 1u << i; ++g_revision;
  Serial.printf("[FACE] image installed emotion=%s bytes=%u\n", kFaces[i], static_cast<unsigned>(size));
  return 200;
}
}  // namespace

void begin(fs::FS& fs) {
  g_fs = &fs;
  g_fs->mkdir(kDir);
  scan();
  Serial.printf("[FACE] custom images present=0x%03x\n", g_present);
}
uint16_t present() { return g_present; }
uint32_t revision() { return g_revision; }

void status(JsonDocument& out) {
  out["ok"] = true; out["supported"] = g_fs != nullptr;
  out["max_bytes"] = kMaxBytes; out["chunk_base64_max"] = kChunkBase64Max;
  JsonArray names = out["emotions"].to<JsonArray>(), faces = out["faces"].to<JsonArray>();
  for (int i = 0; i < kFaceCount; ++i) { names.add(kFaces[i]); if (g_present & (1u << i)) faces.add(kFaces[i]); }
}

int handle(JsonVariantConst in, JsonDocument& out) {
  if (!g_fs) return fail(out, 503, "faces_unavailable");
  const char* action = in["action"] | "";
  if (!std::strcmp(action, "upload")) return upload(in, out);
  if (!std::strcmp(action, "delete")) {
    const char* e = in["emotion"] | "";
    if (!std::strcmp(e, "all")) { for (int i = 0; i < kFaceCount; ++i) removeFace(i); }
    else { const int i = index(e); if (i < 0) return fail(out, 400, "invalid_emotion"); removeFace(i); }
    ++g_revision;
    status(out);
    return 200;
  }
  return fail(out, 400, "invalid_action");
}

bool draw(int i, M5Canvas& sprite) {
  char p[40];
  if (!g_fs || !(g_present & (1u << i)) || !path(i, false, p, sizeof p)) return false;
  size_t n = 0;
  uint8_t* b = load(p, n);
  bool ok = b && validJpeg(b, n);
  if (ok) {
    sprite.fillSprite(TFT_BLACK);
    ok = sprite.drawJpg(b, n, 0, 0, sprite.width(), sprite.height(), 0, 0, 0.0f, 0.0f, datum_t::middle_center);
  }
  if (b) heap_caps_free(b);
  if (!ok) Serial.printf("[FACE] image draw failed emotion=%s\n", kFaces[i]);
  return ok;
}
}  // namespace FaceImages
