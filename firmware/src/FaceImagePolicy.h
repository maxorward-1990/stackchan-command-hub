#pragma once
// v103 (task 17 part 2): pure, tested rules for the owner's own face image per emotion.
// One JPEG per emotion in LittleFS /faces/<emotion>.jpg, sent from a Command Hub profile in base64 chunks;
// an emotion with an image shows it instead of the drawn face. Bounded so a full set fits beside the apps.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace FaceImagePolicy {
// Order is the bit order of the "present" mask. "speaking" is the face while the robot talks (no mouth on an image).
constexpr const char* kFaces[] = {"neutral", "listening", "thinking", "looking", "speaking", "happy", "found", "angry", "error", "sleep"};
constexpr int kFaceCount = sizeof(kFaces) / sizeof(kFaces[0]);
constexpr size_t kMaxBytes = 40960;        // one 320x240 JPEG
constexpr size_t kChunkBase64Max = 4096;   // same chunk size as robot apps (one USB api line)
constexpr size_t kChunkBytes = kChunkBase64Max / 4 * 3;
constexpr const char* kDir = "/faces";

inline int index(const char* name) {
  if (!name) return -1;
  for (int i = 0; i < kFaceCount; ++i) if (!std::strcmp(name, kFaces[i])) return i;
  return -1;
}
/** "<dir>/<name>.jpg" (or ".part" while uploading); false for an unknown index or a too small buffer.
 *  v109: dir is "/faces" or an active profile's "/profiles/<id>". */
inline bool path(const char* dir, int i, bool part, char* out, size_t cap) {
  if (!dir || i < 0 || i >= kFaceCount || !out) return false;
  const int n = std::snprintf(out, cap, "%s/%s.%s", dir, kFaces[i], part ? "part" : "jpg");
  return n > 0 && static_cast<size_t>(n) < cap;
}
inline bool path(int i, bool part, char* out, size_t cap) { return path(kDir, i, part, out, cap); }
/** A chunk is acceptable when sizes are bounded and it continues exactly where the stored part ends. */
enum class Chunk : uint8_t { Ok, Invalid, WrongOffset, PastTotal };
inline Chunk chunk(long total, long offset, size_t base64Len, size_t have, size_t decoded) {
  if (total < 4 || static_cast<size_t>(total) > kMaxBytes || offset < 0 || base64Len == 0 || base64Len > kChunkBase64Max) return Chunk::Invalid;
  if (static_cast<size_t>(offset) != have) return Chunk::WrongOffset;
  if (static_cast<size_t>(offset) + decoded > static_cast<size_t>(total)) return Chunk::PastTotal;
  return Chunk::Ok;
}
/** Baseline/progressive JPEG start and end markers, bounded size. */
inline bool validJpeg(const uint8_t* b, size_t n) {
  return b && n >= 4 && n <= kMaxBytes && b[0] == 0xFF && b[1] == 0xD8 && b[n - 2] == 0xFF && b[n - 1] == 0xD9;
}
/** Which image (if any) the face shows: none while the robot draws its talking mouth over a non-speaking emotion. */
inline int shown(uint16_t present, int emotionIndex) {
  return emotionIndex >= 0 && emotionIndex < kFaceCount && (present >> emotionIndex) & 1u ? emotionIndex : -1;
}
}  // namespace FaceImagePolicy
