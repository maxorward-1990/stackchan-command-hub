#include "../src/MicroWakePolicy.h"
#include <cassert>
#include <cstring>
using namespace MicroWakePolicy;
int main() {
  // Names become file names and a personality value: lower-case letters, digits, underscore, 1-31 chars.
  assert(validName("hey_michael") && validName("hey_jarvis") && validName("a") && validName("x2"));
  assert(!validName(nullptr) && !validName("") && !validName("Hey") && !validName("hey michael") && !validName("../x"));
  assert(!validName("a/b") && !validName("hey-michael") && !validName("abcdefghijabcdefghijabcdefghij12"));
  assert(validName("abcdefghijabcdefghijabcdefghij1"));
  char p[64];
  assert(path("hey_michael", Kind::Model, false, p, sizeof p) && !std::strcmp(p, "/wake/hey_michael.tflite"));
  assert(path("hey_michael", Kind::Manifest, true, p, sizeof p) && !std::strcmp(p, "/wake/hey_michael.json.part"));
  assert(!path("Bad", Kind::Model, false, p, sizeof p) && !path("hey_michael", Kind::Model, false, p, 10));
  assert(maxBytes(Kind::Model) == 200 * 1024 && maxBytes(Kind::Manifest) == 2048);
  uint8_t tfl[16] = {0x1c, 0, 0, 0, 'T', 'F', 'L', '3'};
  assert(looksLikeTflite(tfl, 16) && !looksLikeTflite(tfl, 15) && !looksLikeTflite(nullptr, 16));
  tfl[7] = '2'; assert(!looksLikeTflite(tfl, 16));
  // ESPHome hey_jarvis v2 manifest passes; each bound is enforced.
  Manifest m{0.97f, 5, 22860, 10};
  assert(!checkManifest(m));
  Manifest b = m; b.cutoff = 0.49f; assert(!std::strcmp(checkManifest(b), "invalid_cutoff"));
  b = m; b.cutoff = 0.996f; assert(checkManifest(b));
  b = m; b.window = 0; assert(!std::strcmp(checkManifest(b), "invalid_window"));
  b = m; b.window = 11; assert(checkManifest(b));
  b = m; b.arenaBytes = 4095; assert(!std::strcmp(checkManifest(b), "invalid_arena"));
  b = m; b.arenaBytes = 128 * 1024 + 1; assert(checkManifest(b));
  b = m; b.stepMs = 15; assert(!std::strcmp(checkManifest(b), "invalid_step"));
  b = m; b.stepMs = 20; assert(!checkManifest(b));
  // Cutoff: manifest value unless the owner overrides it (0 = manifest).
  assert(cutoffByte(0.97f, 0) == 247 && cutoffByte(0.97f, 500) == 128 && cutoffByte(0.97f, 995) == 254);
  assert(validCutoffMilli(0) && validCutoffMilli(500) && validCutoffMilli(995) && !validCutoffMilli(499) && !validCutoffMilli(996));
  assert(arenaAlloc(22860) == 34304 && arenaAlloc(22860) % 16 == 0);
  // Feature quantization matches ESPHome: 0 -> -128, 666 -> 128 clamped to 127, 333 -> 0.
  assert(quantizeFeature(0) == -128 && quantizeFeature(333) == 0 && quantizeFeature(666) == 127 && quantizeFeature(2000) == 127);
  // Detector: no detection during warmup even at full probability; then the window average decides.
  Detector d; d.reset(5, 247);
  for (int i = 0; i < kWarmupInvokes - 1; ++i) assert(!d.push(255));
  assert(d.push(255));
  d.reset(5, 247);
  for (int i = 0; i < 100; ++i) assert(!d.push(10));
  assert(!d.push(255) && !d.push(255) && !d.push(255) && !d.push(255));  // 4 of 5 high: avg 206
  assert(d.push(255));                                                       // 5 of 5: avg 255 > 247
  d.reset(5, 247);
  for (int i = 0; i < 100; ++i) d.push(0);
  for (int i = 0; i < 5; ++i) d.push(247);
  assert(d.lastAvg == 247 && !d.push(247) && d.nearMiss());               // equal to cutoff is not a detection
  d.reset(3, 200);
  for (int i = 0; i < 40; ++i) d.push(0);
  d.push(150); d.push(150); d.push(150);
  assert(d.nearMiss() && d.maxProb == 150);
  d.push(0); d.push(0); d.push(0);
  assert(!d.nearMiss());
  d.reset(0, 200); assert(d.window == 1);
  d.reset(50, 200); assert(d.window == kMaxWindow);
  return 0;
}
