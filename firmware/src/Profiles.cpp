#include "Profiles.h"
#include "ProfilePolicy.h"
#include "FaceImages.h"
#include "LiveSetupMemory.h"
#include "Personality.h"
#include "Reactions.h"
#include "RingLog.h"
#include <esp_heap_caps.h>
#include <mbedtls/base64.h>

namespace Profiles {
namespace {
using namespace ProfilePolicy;
constexpr const char* kActivePath = "/profile_active.txt";
fs::FS* g_fs = nullptr;
fs::FS* g_settings = nullptr;
bool g_sd = false;
Hooks g_hooks;
int g_count = 0;
// The index lives in PSRAM: internal RAM is kept for TLS/AES (see AGENTS.md).
using IdRow = char[kIdMax + 1];
using NameRow = char[kNameMax + 1];
IdRow* g_ids = nullptr;
NameRow* g_names = nullptr;
char g_active[kIdMax + 1] = "";

int fail(JsonDocument& out, int code, const char* error) { out["ok"] = false; out["error"] = error; return code; }
int indexOf(const char* id) {
  for (int i = 0; i < g_count; ++i) if (!std::strcmp(g_ids[i], id)) return i;
  return -1;
}
int activeIdx() { return g_active[0] ? indexOf(g_active) : -1; }

/** Parses a stored profile into a PSRAM document; false if missing or invalid. */
bool read(const char* id, JsonDocument& doc) {
  char p[64];
  if (!jsonPath(id, false, p, sizeof p)) return false;
  size_t n = 0;
  uint8_t* b = FaceImages::loadFile(*g_fs, p, kMaxJsonBytes, n);
  if (!b) return false;
  const bool ok = !deserializeJson(doc, reinterpret_cast<const char*>(b), n) && doc.is<JsonObject>();
  heap_caps_free(b);
  return ok;
}
/** Null when doc is an acceptable profile. */
const char* check(const JsonDocument& doc) {
  const char* name = doc["name"] | "";
  JsonVariantConst sys = doc["system"], per = doc["persona"];
  const bool sysOk = sys.isNull() || sys.is<const char*>(), perOk = per.isNull() || per.is<const char*>();
  const char* e = checkFields(name, std::strlen(sys | ""), std::strlen(per | ""), sysOk, perOk);
  if (e) return e;
  if (!doc["reactions"].isNull() && !doc["reactions"].is<JsonObjectConst>()) return "invalid_reactions";
  if (!doc["look"].isNull() && !doc["look"].is<JsonObjectConst>()) return "invalid_look";
  return nullptr;
}
void setName(int i, const char* name) { std::snprintf(g_names[i], sizeof(NameRow), "%s", name); }
void scan() {
  g_count = 0;
  if (!g_ids || !g_names) return;
  File dir = g_fs->open(kDir);
  if (!dir || !dir.isDirectory()) return;
  for (File f = dir.openNextFile(); f && g_count < kMaxProfiles; f = dir.openNextFile()) {
    char id[kIdMax + 1];
    const bool file = !f.isDirectory();
    const String fname = f.name();
    f.close();
    if (!file || !idFromFile(fname.c_str(), id, sizeof id)) continue;
    LiveSetupAllocator allocator;
    JsonDocument doc(&allocator);
    if (!read(id, doc) || check(doc)) { Serial.printf("[PROFILE] skipped invalid %s\n", id); continue; }
    std::snprintf(g_ids[g_count], sizeof(IdRow), "%s", id);
    setName(g_count, doc["name"] | "");
    ++g_count;
  }
  dir.close();
}
void saveActive(const char* id) {
  std::snprintf(g_active, sizeof g_active, "%s", id ? id : "");
  if (!g_settings) return;
  if (!g_active[0]) { g_settings->remove(kActivePath); return; }
  File f = g_settings->open(kActivePath, "w");
  if (f) { f.print(g_active); f.close(); }
}
void facesTo(const char* id) {
  char dir[56];
  if (faceDir(id, dir, sizeof dir)) FaceImages::useSource(*g_fs, dir);
}
void removeProfileFiles(const char* id) {
  char p[80], dir[56];
  if (jsonPath(id, false, p, sizeof p)) g_fs->remove(p);
  if (jsonPath(id, true, p, sizeof p)) g_fs->remove(p);
  if (!faceDir(id, dir, sizeof dir)) return;
  for (int i = 0; i < FaceImagePolicy::kFaceCount; ++i) {
    if (FaceImagePolicy::path(dir, i, false, p, sizeof p) && g_fs->exists(p)) g_fs->remove(p);
    if (FaceImagePolicy::path(dir, i, true, p, sizeof p) && g_fs->exists(p)) g_fs->remove(p);
  }
  g_fs->rmdir(dir);
}
void addFaces(JsonObject o, const char* id) {
  char dir[56], p[80];
  if (!faceDir(id, dir, sizeof dir)) return;
  JsonObject faces = o["faces"].to<JsonObject>();
  for (int i = 0; i < FaceImagePolicy::kFaceCount; ++i) {
    if (!FaceImagePolicy::path(dir, i, false, p, sizeof p) || !g_fs->exists(p)) continue;
    File f = g_fs->open(p, "r");
    if (f) { faces[FaceImagePolicy::kFaces[i]] = static_cast<uint32_t>(f.size()); f.close(); }
  }
}

int put(const char* id, JsonVariantConst in, JsonDocument& out) {
  const bool known = indexOf(id) >= 0;
  if (!known && g_count >= kMaxProfiles) return fail(out, 507, "too_many_profiles");
  char part[64], json[64];
  jsonPath(id, true, part, sizeof part); jsonPath(id, false, json, sizeof json);
  g_fs->mkdir(kDir);
  const int code = FaceImages::writeChunk(*g_fs, part, in, out, &ProfilePolicy::chunk);
  if (code != 200 || !(out["complete"] | false)) return code;
  size_t n = 0;
  uint8_t* b = FaceImages::loadFile(*g_fs, part, kMaxJsonBytes, n);
  LiveSetupAllocator allocator;
  JsonDocument doc(&allocator);
  const bool parsed = b && !deserializeJson(doc, reinterpret_cast<const char*>(b), n) && doc.is<JsonObject>();
  if (b) heap_caps_free(b);
  const char* e = parsed ? check(doc) : "invalid_json";
  if (e) { g_fs->remove(part); out["complete"] = false; return fail(out, 400, e); }
  if (g_fs->exists(json)) g_fs->remove(json);
  if (!g_fs->rename(part, json)) { g_fs->remove(part); return fail(out, 507, "storage_write_failed"); }
  int i = indexOf(id);
  if (i < 0) { i = g_count++; std::snprintf(g_ids[i], sizeof(IdRow), "%s", id); }
  setName(i, doc["name"] | "");
  Serial.printf("[PROFILE] saved id=%s bytes=%u\n", id, static_cast<unsigned>(n));
  return 200;
}

int face(const char* id, JsonVariantConst in, JsonDocument& out) {
  const char* action = in["action"] | "";
  const char* emotion = in["emotion"] | "";
  char dir[56], part[80], jpg[80];
  faceDir(id, dir, sizeof dir);
  const bool active = !std::strcmp(id, g_active);
  if (!std::strcmp(action, "face_delete")) {
    const bool all = !std::strcmp(emotion, "all");
    const int one = FaceImagePolicy::index(emotion);
    if (!all && one < 0) return fail(out, 400, "invalid_emotion");
    for (int i = 0; i < FaceImagePolicy::kFaceCount; ++i) {
      if (!all && i != one) continue;
      if (FaceImagePolicy::path(dir, i, false, jpg, sizeof jpg) && g_fs->exists(jpg)) g_fs->remove(jpg);
    }
    if (active) FaceImages::rescan();
    out["ok"] = true; return 200;
  }
  const int i = FaceImagePolicy::index(emotion);
  if (i < 0) return fail(out, 400, "invalid_emotion");
  FaceImagePolicy::path(dir, i, true, part, sizeof part); FaceImagePolicy::path(dir, i, false, jpg, sizeof jpg);
  if (!std::strcmp(action, "face_get")) {
    File f = g_fs->open(jpg, "r");
    if (!f) return fail(out, 404, "no_face");
    const long total = f.size(), offset = in["offset"] | 0L;
    if (offset < 0 || offset > total || !f.seek(offset)) { f.close(); return fail(out, 400, "invalid_offset"); }
    uint8_t* buf = static_cast<uint8_t*>(heap_caps_malloc(FaceImagePolicy::kChunkBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    char* b64 = static_cast<char*>(heap_caps_malloc(FaceImagePolicy::kChunkBase64Max + 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    size_t n = buf ? f.read(buf, FaceImagePolicy::kChunkBytes) : 0, w = 0;
    f.close();
    const bool ok = buf && b64 && !mbedtls_base64_encode(reinterpret_cast<unsigned char*>(b64), FaceImagePolicy::kChunkBase64Max + 4, &w, buf, n);
    if (ok) { b64[w] = 0; out["ok"] = true; out["total"] = total; out["offset"] = offset; out["data"] = b64; }
    if (buf) heap_caps_free(buf);
    if (b64) heap_caps_free(b64);
    return ok ? 200 : fail(out, 507, "no_memory");
  }
  g_fs->mkdir(kDir); g_fs->mkdir(dir);
  const int code = FaceImages::writeChunk(*g_fs, part, in, out, &FaceImagePolicy::chunk);
  if (code != 200 || !(out["complete"] | false)) return code;
  const int done = FaceImages::installJpeg(*g_fs, part, jpg, out);
  if (done == 200 && active) FaceImages::rescan();
  if (done == 200) Serial.printf("[PROFILE] face id=%s emotion=%s\n", id, emotion);
  return done;
}
}  // namespace

void begin(fs::FS& store, bool onSd, fs::FS& settings) {
  g_ids = static_cast<IdRow*>(heap_caps_calloc(kMaxProfiles, sizeof(IdRow), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  g_names = static_cast<NameRow*>(heap_caps_calloc(kMaxProfiles, sizeof(NameRow), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!g_ids || !g_names) { Serial.println("[PROFILE] no PSRAM for the index; profiles off"); return; }
  g_fs = &store; g_sd = onSd; g_settings = &settings;
  g_fs->mkdir(kDir);
  scan();
  File f = settings.open(kActivePath, "r");
  if (f) { const String id = f.readString(); f.close(); if (validId(id.c_str())) std::snprintf(g_active, sizeof g_active, "%s", id.c_str()); }
  if (activeIdx() >= 0) facesTo(g_active);
  else g_active[0] = 0;
  Serial.printf("[PROFILE] storage=%s count=%d active=%s\n", onSd ? "sd" : "flash", g_count, g_active[0] ? g_active : "-");
}
void setHooks(const Hooks& hooks) { g_hooks = hooks; }
int count() { return g_count; }
String name(int i) { return i >= 0 && i < g_count ? String(g_names[i]) : String(); }
int activeIndex() { return activeIdx(); }

String applyIndex(int i, const char* source) {
  if (!g_fs || i < 0 || i >= g_count) return "Okänd profil";
  LiveSetupAllocator allocator;
  JsonDocument doc(&allocator);
  if (!read(g_ids[i], doc) || check(doc)) return "Profilen kunde inte läsas";
  const bool prompts = g_hooks.prompts && g_hooks.prompts(String(doc["system"] | ""), String(doc["persona"] | ""));
  if (!prompts) return "Instruktionerna kunde inte sparas";
  String warn;
  if (doc["reactions"].is<JsonObjectConst>()) { const String e = Reactions::update(doc["reactions"]); if (e.length()) warn += " reactions=" + e; }
  // v120 (F2): looks are applied key by key, so a profile without wake keys must reset them ("" / 0 = WakeNet
  // "Hi Stack Chan", same as the Hub's withWakeDefaults) or the previous profile's wake word stays.
  JsonDocument look(&allocator);
  if (doc["look"].is<JsonObjectConst>()) look.set(doc["look"]);
  else look.to<JsonObject>();
  if (look["wake_model"].isNull()) look["wake_model"] = "";
  if (look["wake_cutoff_milli"].isNull()) look["wake_cutoff_milli"] = 0;
  if (look["content_mode"].isNull()) look["content_mode"] = "standard";  // v123: no profile inherits "free" from the previous one
  { const String e = Personality::update(look.as<JsonVariantConst>()); if (e.length()) warn += " look=" + e; }
  facesTo(g_ids[i]);
  saveActive(g_ids[i]);
  if (g_hooks.applied) g_hooks.applied();
  RingLog::note("[PROFILE] applied name=%s source=%s%s\n", g_names[i], source ? source : "-", warn.c_str());
  return "";
}

void detach() {
  if (g_active[0]) Serial.println("[PROFILE] detached (faces sent directly)");
  saveActive("");
  FaceImages::useDefault();
}

void list(JsonDocument& out) {
  out["ok"] = true;
  out["storage"] = g_fs ? (g_sd ? "sd" : "flash") : "none";
  out["max"] = kMaxProfiles;
  out["max_json_bytes"] = kMaxJsonBytes;
  if (activeIdx() >= 0) out["active"] = g_active; else out["active"] = nullptr;
  JsonArray arr = out["profiles"].to<JsonArray>();
  for (int i = 0; i < g_count; ++i) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = g_ids[i]; o["name"] = g_names[i];
    addFaces(o, g_ids[i]);
  }
}

int handle(JsonVariantConst in, JsonDocument& out) {
  if (!g_fs) return fail(out, 503, "profiles_unavailable");
  const char* action = in["action"] | "list";
  if (!std::strcmp(action, "list")) { list(out); return 200; }
  const char* id = in["id"] | "";
  if (!validId(id)) return fail(out, 400, "invalid_id");
  if (!std::strcmp(action, "put")) return put(id, in, out);
  const int i = indexOf(id);
  if (i < 0) return fail(out, 404, "unknown_profile");
  if (!std::strncmp(action, "face", 4)) return face(id, in, out);
  if (!std::strcmp(action, "get")) {
    char p[64]; size_t n = 0;
    jsonPath(id, false, p, sizeof p);
    uint8_t* b = FaceImages::loadFile(*g_fs, p, kMaxJsonBytes, n);
    if (!b) return fail(out, 500, "read_failed");
    out["ok"] = true; out["id"] = id; out["json"] = reinterpret_cast<const char*>(b);
    heap_caps_free(b);
    addFaces(out.as<JsonObject>(), id);
    return 200;
  }
  if (!std::strcmp(action, "delete")) {
    if (!std::strcmp(id, g_active)) detach();
    removeProfileFiles(id);
    for (int k = i; k + 1 < g_count; ++k) { std::memcpy(g_ids[k], g_ids[k + 1], sizeof(IdRow)); std::memcpy(g_names[k], g_names[k + 1], sizeof(NameRow)); }
    --g_count;
    Serial.printf("[PROFILE] deleted id=%s\n", id);
    list(out); return 200;
  }
  if (!std::strcmp(action, "apply")) {
    const String e = applyIndex(i, in["source"] | "Command Hub");
    if (e.length()) { out["message"] = e; return fail(out, 500, "apply_failed"); }
    list(out); return 200;
  }
  return fail(out, 400, "invalid_action");
}

bool toolDeclared() { return g_fs && g_count >= 2; }
String toolDescription() {
  String d = "Switch the robot to another of the owner's personality profiles (a whole character: instructions, voice style, "
             "reactions, look and face pictures). Use only when the user explicitly asks to switch/change personality, profile or "
             "character, e.g. 'byt till Michael'. The look changes at once; the new character speaks from the next conversation, so "
             "confirm in one short sentence and also call end_session in the same turn. Profiles: ";
  for (int i = 0; i < g_count; ++i) { if (i) d += "; "; d += g_names[i]; if (i == activeIdx()) d += " (active now)"; }
  return d + ".";
}
int toolCall(JsonVariantConst args, JsonDocument& out) {
  const char* names[kMaxProfiles];
  for (int i = 0; i < g_count; ++i) names[i] = g_names[i];
  const int i = findByName(names, g_count, args["name"] | "");
  if (i < 0) {
    out["ok"] = false; out["error"] = "unknown_profile";
    JsonArray known = out["known_profiles"].to<JsonArray>();
    for (int k = 0; k < g_count; ++k) known.add(g_names[k]);
    return 404;
  }
  const String e = applyIndex(i, "röst");
  if (e.length()) { out["ok"] = false; out["error"] = "apply_failed"; out["message"] = e; return 500; }
  out["ok"] = true; out["profile"] = g_names[i];
  out["message"] = "Switched. Confirm in one short sentence in the new character's language, then call end_session; the new character starts with the next conversation.";
  return 200;
}
}  // namespace Profiles
