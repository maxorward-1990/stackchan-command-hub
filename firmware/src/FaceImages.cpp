#include "FaceImages.h"
#include "FaceImagePolicy.h"
#include <M5GFX.h>
#include <esp_heap_caps.h>
#include <mbedtls/base64.h>

namespace FaceImages {
namespace {
using namespace FaceImagePolicy;
fs::FS* g_fs = nullptr;
fs::FS* g_defaultFs = nullptr;  // LittleFS /faces (Command Hub "Använd" before v109)
char g_dir[56] = "/faces";      // v109: or the active profile's /profiles/<id> (SD or LittleFS)
uint16_t g_present = 0;
uint32_t g_revision = 1;

int fail(JsonDocument& out, int code, const char* error) { out["ok"] = false; out["error"] = error; return code; }
uint8_t* psram(size_t n) { return static_cast<uint8_t*>(heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)); }

uint8_t* load(const char* p, size_t& n) { return loadFile(*g_fs, p, kMaxBytes, n); }
bool facePath(int i, bool part, char* out, size_t cap) { return path(g_dir, i, part, out, cap); }
void scan() {
  g_present = 0;
  char p[80];
  for (int i = 0; i < kFaceCount; ++i) {
    if (!facePath(i, false, p, sizeof p) || !g_fs->exists(p)) continue;
    File f = g_fs->open(p, "r");
    if (f && f.size() > 0 && f.size() <= kMaxBytes) g_present |= 1u << i;
    if (f) f.close();
  }
}
void removeFace(int i) {
  char p[80];
  if (facePath(i, false, p, sizeof p) && g_fs->exists(p)) g_fs->remove(p);
  if (facePath(i, true, p, sizeof p) && g_fs->exists(p)) g_fs->remove(p);
  g_present &= ~(1u << i);
}

int upload(JsonVariantConst in, JsonDocument& out) {
  const int i = index(in["emotion"] | "");
  if (i < 0) return fail(out, 400, "invalid_emotion");
  char part[80], jpg[80];
  facePath(i, true, part, sizeof part); facePath(i, false, jpg, sizeof jpg);
  g_fs->mkdir(g_dir);
  const int code = writeChunk(*g_fs, part, in, out, &FaceImagePolicy::chunk);
  if (code != 200 || !(out["complete"] | false)) return code;
  const int done = installJpeg(*g_fs, part, jpg, out);
  if (done != 200) return done;
  g_present |= 1u << i; ++g_revision;
  Serial.printf("[FACE] image installed emotion=%s\n", kFaces[i]);
  return 200;
}
}  // namespace

void begin(fs::FS& fs) {
  g_fs = g_defaultFs = &fs;
  g_fs->mkdir(kDir);
  scan();
  Serial.printf("[FACE] custom images present=0x%03x\n", g_present);
}
void useSource(fs::FS& fs, const char* dir) {
  g_fs = &fs;
  std::snprintf(g_dir, sizeof g_dir, "%s", dir && *dir ? dir : kDir);
  scan(); ++g_revision;
  Serial.printf("[FACE] source=%s present=0x%03x\n", g_dir, g_present);
}
void useDefault() { if (g_defaultFs && (g_fs != g_defaultFs || std::strcmp(g_dir, kDir))) useSource(*g_defaultFs, kDir); }
const char* sourceDir() { return g_dir; }

uint8_t* loadFile(fs::FS& fs, const char* p, size_t maxBytes, size_t& n) {
  n = 0;
  File f = fs.open(p, "r");
  if (!f || f.isDirectory() || f.size() == 0 || f.size() > maxBytes) { if (f) f.close(); return nullptr; }
  uint8_t* b = psram(f.size() + 1);
  if (b) { n = f.read(b, f.size()); if (n != f.size()) { heap_caps_free(b); b = nullptr; n = 0; } else b[n] = 0; }
  f.close();
  return b;
}

int writeChunk(fs::FS& fs, const char* part, JsonVariantConst in, JsonDocument& out, ChunkRule rule) {
  const long total = in["total"] | 0L, offset = in["offset"] | -1L;
  const char* data = in["data"] | "";
  const size_t len = std::strlen(data);
  size_t have = 0;
  if (offset > 0) { File f = fs.open(part, "r"); if (f) { have = f.size(); f.close(); } }
  if (len == 0 || len > kChunkBase64Max) return fail(out, 400, "invalid_chunk");
  uint8_t* buf = psram(kChunkBytes);
  if (!buf) return fail(out, 507, "no_memory");
  size_t n = 0;
  const bool decoded = mbedtls_base64_decode(buf, kChunkBytes, &n, reinterpret_cast<const unsigned char*>(data), len) == 0;
  const Chunk c = decoded ? rule(total, offset, len, have, n) : Chunk::Invalid;
  if (c != Chunk::Ok) {
    heap_caps_free(buf);
    if (c == Chunk::WrongOffset) { out["expected_offset"] = have; return fail(out, 409, "wrong_offset"); }
    return fail(out, 400, !decoded ? "invalid_base64" : c == Chunk::PastTotal ? "chunk_past_total" : "invalid_chunk");
  }
  File f = fs.open(part, offset == 0 ? "w" : "a");
  const size_t w = f ? f.write(buf, n) : 0;
  if (f) f.close();
  heap_caps_free(buf);
  if (w != n) { fs.remove(part); return fail(out, 507, "storage_full"); }
  const long received = offset + static_cast<long>(n);
  out["ok"] = true; out["received"] = received; out["complete"] = received == total;
  return 200;
}

int installJpeg(fs::FS& fs, const char* part, const char* jpg, JsonDocument& out) {
  size_t size = 0;
  uint8_t* whole = loadFile(fs, part, kMaxBytes, size);
  const bool valid = whole && validJpeg(whole, size);
  if (whole) heap_caps_free(whole);
  if (!valid) { fs.remove(part); out["complete"] = false; return fail(out, 400, "invalid_image"); }
  if (fs.exists(jpg)) fs.remove(jpg);
  if (!fs.rename(part, jpg)) { fs.remove(part); return fail(out, 507, "storage_write_failed"); }
  return 200;
}
void rescan() { scan(); ++g_revision; }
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
  char p[80];
  if (!g_fs || !(g_present & (1u << i)) || !facePath(i, false, p, sizeof p)) return false;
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
