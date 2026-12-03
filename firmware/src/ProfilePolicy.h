#pragma once
// v109: pure, tested rules for personality profiles stored on the robot (owner 2026-12-03). A profile is a whole
// character from Command Hub: /profiles/<id>.json (name, system, persona, reactions, look) and its own face
// images /profiles/<id>/<emotion>.jpg, on the SD card when one is present at boot, otherwise in LittleFS.
// Uploaded in base64 chunks like robot apps and faces; applied from Command Hub, the touch menu or by voice.
#include <cstddef>
#include <cstdio>
#include <cstring>
#include "FaceImagePolicy.h"
#include "RobotAppPolicy.h"

namespace ProfilePolicy {
constexpr int kMaxProfiles = 12;
constexpr size_t kIdMax = 36;          // crypto.randomUUID() from Command Hub
constexpr size_t kNameMax = 40;        // bytes, UTF-8
constexpr size_t kPromptMax = 4096;    // same bound as /api/prompts
constexpr size_t kMaxJsonBytes = 16384;
constexpr const char* kDir = "/profiles";

/** Letters, digits, '-' and '_' only, so an id is always a safe single path component. */
inline bool validId(const char* id) {
  if (!id) return false;
  const size_t n = std::strlen(id);
  if (n == 0 || n > kIdMax) return false;
  for (size_t i = 0; i < n; ++i) {
    const char c = id[i];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
  }
  return true;
}
inline bool fits(int n, size_t cap) { return n > 0 && static_cast<size_t>(n) < cap; }
/** "/profiles/<id>.json" (".part" while uploading). */
inline bool jsonPath(const char* id, bool part, char* out, size_t cap) {
  return validId(id) && out && fits(std::snprintf(out, cap, "%s/%s.%s", kDir, id, part ? "part" : "json"), cap);
}
/** "/profiles/<id>": the directory of the profile's face images. */
inline bool faceDir(const char* id, char* out, size_t cap) {
  return validId(id) && out && fits(std::snprintf(out, cap, "%s/%s", kDir, id), cap);
}
/** A stored file name "<id>.json" gives its id; anything else (parts, folders, other files) is not a profile. */
inline bool idFromFile(const char* file, char* out, size_t cap) {
  if (!file || !out) return false;
  const char* base = std::strrchr(file, '/');
  base = base ? base + 1 : file;
  const size_t n = std::strlen(base);
  if (n <= 5 || std::strcmp(base + n - 5, ".json") || n - 5 >= cap) return false;
  std::memcpy(out, base, n - 5); out[n - 5] = 0;
  return validId(out);
}
/** Null when the profile's own fields are acceptable, else the API error. */
inline const char* checkFields(const char* name, size_t systemLen, size_t personaLen, bool systemString, bool personaString) {
  if (!name || !*name || std::strlen(name) > kNameMax) return "invalid_name";
  if (!systemString || systemLen > kPromptMax) return "invalid_system";
  if (!personaString || personaLen > kPromptMax) return "invalid_persona";
  return nullptr;
}
/** A profile chunk: like a face chunk, but bounded by the profile JSON size. */
inline FaceImagePolicy::Chunk chunk(long total, long offset, size_t base64Len, size_t have, size_t decoded) {
  using FaceImagePolicy::Chunk;
  if (total < 2 || static_cast<size_t>(total) > kMaxJsonBytes) return Chunk::Invalid;
  if (offset < 0 || base64Len == 0 || base64Len > FaceImagePolicy::kChunkBase64Max) return Chunk::Invalid;
  if (static_cast<size_t>(offset) != have) return Chunk::WrongOffset;
  if (static_cast<size_t>(offset) + decoded > static_cast<size_t>(total)) return Chunk::PastTotal;
  return Chunk::Ok;
}
/** Spoken profile name: exact normalized name, else the only profile whose name contains the words (or vice versa). */
inline int findByName(const char* const* names, int n, const char* spoken) {
  char s[kNameMax * 2 + 8], a[kNameMax * 2 + 8];
  RobotAppPolicy::normalizeWords(spoken, s, sizeof s);
  if (std::strlen(s) <= 2) return -1;
  int found = -1, hits = 0;
  for (int i = 0; i < n; ++i) {
    RobotAppPolicy::normalizeWords(names[i], a, sizeof a);
    if (!std::strcmp(a, s)) return i;
    if (std::strstr(a, s) || std::strstr(s, a)) { found = i; ++hits; }
  }
  return hits == 1 ? found : -1;
}
}  // namespace ProfilePolicy
