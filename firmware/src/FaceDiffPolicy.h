#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// v106: smallest rectangle that differs between two 8-bit frames (row-major, w*h bytes). Lets the face renderer
// push only the changed part of the LCD instead of all 320x240 pixels every frame.
namespace FaceDiffPolicy {
struct Rect { int x0 = 0, y0 = 0, x1 = -1, y1 = -1; };
// Returns false when the frames are identical (nothing to push).
inline bool dirtyRect(const uint8_t* cur, const uint8_t* prev, int w, int h, Rect& out) {
  int y0 = -1, y1 = -1, x0 = w, x1 = -1;
  for (int y = 0; y < h; ++y) {
    const uint8_t* a = cur + static_cast<size_t>(y) * w;
    const uint8_t* b = prev + static_cast<size_t>(y) * w;
    if (!std::memcmp(a, b, static_cast<size_t>(w))) continue;
    if (y0 < 0) y0 = y;
    y1 = y;
    int l = 0, r = w - 1;
    while (a[l] == b[l]) ++l;  // a row that differs has at least one differing byte
    while (a[r] == b[r]) --r;
    if (l < x0) x0 = l;
    if (r > x1) x1 = r;
  }
  if (y0 < 0) return false;
  out.x0 = x0; out.y0 = y0; out.x1 = x1; out.y1 = y1;
  return true;
}
}  // namespace FaceDiffPolicy
