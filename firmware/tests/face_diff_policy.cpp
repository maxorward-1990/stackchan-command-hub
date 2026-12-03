#include "../src/FaceDiffPolicy.h"
#include <cassert>
#include <cstdio>
#include <vector>
int main() {
  const int w = 320, h = 240;
  std::vector<uint8_t> a(w * h, 0), b(w * h, 0);
  FaceDiffPolicy::Rect r;
  assert(!FaceDiffPolicy::dirtyRect(a.data(), b.data(), w, h, r));  // identical: nothing to push
  a[10 * w + 20] = 7;                                                  // one pixel
  assert(FaceDiffPolicy::dirtyRect(a.data(), b.data(), w, h, r));
  assert(r.x0 == 20 && r.x1 == 20 && r.y0 == 10 && r.y1 == 10);
  a[200 * w + 300] = 1; a[50 * w + 5] = 3;                            // union of separate changes
  assert(FaceDiffPolicy::dirtyRect(a.data(), b.data(), w, h, r));
  assert(r.x0 == 5 && r.x1 == 300 && r.y0 == 10 && r.y1 == 200);
  a[0] = 9; a[w * h - 1] = 9;                                          // corners: full frame
  assert(FaceDiffPolicy::dirtyRect(a.data(), b.data(), w, h, r));
  assert(r.x0 == 0 && r.y0 == 0 && r.x1 == w - 1 && r.y1 == h - 1);
  std::puts("face_diff_policy ok");
}
