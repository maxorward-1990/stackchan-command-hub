#include "NfcTagPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
using namespace NfcTagPolicy;
int main() {
  const uint8_t uid[7] = {0x04, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
  uint8_t m[kMemBytes];
  const char* url = "https://maxorward-1990.github.io/stackchan-command-hub/?via=nfc";
  assert(build(m, sizeof m, uid, url));
  assert(m[3] == (0x88 ^ 0x04 ^ 0x11 ^ 0x22) && m[8] == (0x33 ^ 0x44 ^ 0x55 ^ 0x66) && m[9] == 0x48);
  assert(m[12] == 0xE1 && m[13] == 0x10 && m[14] == 0x12 && m[15] == 0x0F);  // read-only CC
  const size_t body = std::strlen(url) - 8;
  assert(m[16] == 0x03 && m[17] == body + 5 && m[18] == 0xD1 && m[19] == 0x01 && m[20] == body + 1);
  assert(m[21] == 'U' && m[22] == 0x04 && std::string((char*)m + 23, body) == std::string(url + 8));
  assert(m[23 + body] == 0xFE && m[167] == 0xFF);

  size_t skip;
  assert(uriPrefix("https://www.x", skip) == 0x02 && skip == 12);
  assert(uriPrefix("http://a", skip) == 0x03 && skip == 7);
  assert(uriPrefix("ftp://a", skip) == 0x00 && skip == 0);

  // bounds: exact fit, one over, empty, spaces/non-ASCII, small buffer, nulls
  std::string fit = "https://" + std::string(kMaxUrlBody, 'a');
  assert(build(m, sizeof m, uid, fit.c_str()) && m[16 + 2 + 4 + 1 + kMaxUrlBody] == 0xFE);
  assert(16 + 2 + 4 + 1 + kMaxUrlBody < 160);  // never reaches the lock/config pages
  uint8_t before[kMemBytes]; std::memcpy(before, m, sizeof m);
  assert(!build(m, sizeof m, uid, (fit + "a").c_str()) && std::memcmp(before, m, sizeof m) == 0);
  assert(!build(m, sizeof m, uid, "https://") && !build(m, sizeof m, uid, "https://a b"));
  assert(!build(m, sizeof m, uid, "https://\xC3\xA4"));
  assert(!build(m, 179, uid, url) && !build(nullptr, 180, uid, url) && !build(m, 180, nullptr, url) && !build(m, 180, uid, nullptr));

  const uint8_t w[] = {0xA2, 4, 1, 2, 3, 4}, cw[] = {0xA0, 4}, rd[] = {0x30, 4}, inc[] = {0xA5, 0};
  assert(isWrite(w, 6) && isWrite(cw, 2) && isWrite(inc, 2) && !isWrite(rd, 2) && !isWrite(w, 0) && !isWrite(nullptr, 3));

  Taps t;
  assert(t.accept(1000) && !t.accept(2000) && !t.accept(6500));  // held against the robot: still one
  assert(t.accept(12000));
  Taps wrap; wrap.accept(0xFFFFF000u); assert(!wrap.accept(0x00000100u));  // millis wrap

  BleWindow b;
  assert(b.tap(0, false) && !b.update(1000, true, false));
  assert(!b.update(kBleWindowMs - 1, true, false) && b.update(kBleWindowMs, true, false));
  assert(!b.update(kBleWindowMs + 5, false, false));            // closed: no longer ours
  BleWindow c;  // a connection keeps it open and restarts the timer
  c.tap(0, false); assert(!c.update(100000, true, true) && !c.update(100000 + kBleWindowMs - 1, true, false));
  assert(c.update(100000 + kBleWindowMs, true, false));
  BleWindow d;  // already on (menu/at boot): never ours to close
  assert(!d.tap(0, true) && !d.update(kBleWindowMs * 3, true, false));
  BleWindow e;  // switched off elsewhere
  e.tap(0, false); assert(!e.update(10, false, false) && !e.ours);
  BleWindow f;  // second tap while our window is open extends it
  f.tap(0, false); assert(!f.tap(100000, true) && !f.update(100000 + kBleWindowMs - 1, true, false));
  Window w1;  // no phone: closes after the full window
  w1.begin(1000); assert(!w1.over(1000) && !w1.over(1000 + kWindowMs - 1) && w1.over(1000 + kWindowMs));
  Window w2;  // a field that never got read does not end it early
  w2.begin(0); w2.sessionEnded(false, 100); assert(!w2.over(100 + kDoneGraceMs));
  w2.sessionEnded(true, 700); assert(!w2.over(700 + kDoneGraceMs - 1) && w2.over(700 + kDoneGraceMs));
  Window w3;  // millis() wrap
  w3.begin(0xFFFFFF00u); assert(!w3.over(0x00000100u) && w3.over(0xFFFFFF00u + kWindowMs));
  Trigger tr;  // ready at boot, cooldowns after a read and after a miss, millis() wrap
  assert(tr.ready(0));
  tr.windowEnded(true, 1000); assert(!tr.ready(1000 + kCooldownAfterReadMs - 1) && tr.ready(1000 + kCooldownAfterReadMs));
  tr.windowEnded(false, 50000); assert(!tr.ready(50000 + kCooldownAfterMissMs - 1) && tr.ready(50000 + kCooldownAfterMissMs));
  Trigger tw; tw.windowEnded(false, 0xFFFFFF00u); assert(!tw.ready(0xFFFFFF10u) && tw.ready(0xFFFFFF00u + kCooldownAfterMissMs));
  FieldGuard g;
  assert(!g.quiet(0));
  g.field(1000); assert(g.quiet(1000) && g.quiet(1000 + kFieldQuietMs - 1) && !g.quiet(1000 + kFieldQuietMs));
  std::puts("nfc_tag_policy ok");
}
