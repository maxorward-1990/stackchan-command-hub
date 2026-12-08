#pragma once
#include <cstddef>
#include <cstdint>
// TV/IR phase 0: pure RC6 mode-0 encoder (Philips TVs; standby = address 0, command 12).
// Frame: leader mark 6t + space 2t, start bit 1, mode 000, trailer (toggle) bit of double width,
// 8 address bits, 8 command bits, MSB first. t = 444 us. RC6 "1" = mark then space, "0" = space then mark.
// Same-level halves are merged, so the output alternates mark/space and starts with a mark.
namespace Rc6Policy {
inline constexpr uint16_t unitUs = 444;
inline constexpr size_t maxPulses = 48;
struct Pulse { bool mark; uint16_t us; };
class Builder {
 public:
  Pulse* out; size_t cap; size_t n = 0; bool ok = true;
  Builder(Pulse* o, size_t c) : out(o), cap(c) {}
  void add(bool mark, uint16_t us) {
    if (n && out[n - 1].mark == mark) { out[n - 1].us = static_cast<uint16_t>(out[n - 1].us + us); return; }
    if (n >= cap) { ok = false; return; }
    out[n++] = {mark, us};
  }
  void addBit(bool one, uint16_t width) {
    add(one, width); add(!one, width);
  }
};
// Returns the number of pulses (0 on overflow). A trailing space is not included.
inline size_t encode(uint8_t address, uint8_t command, bool toggle, Pulse* out, size_t cap) {
  Builder b(out, cap);
  b.add(true, 6 * unitUs); b.add(false, 2 * unitUs);
  b.addBit(true, unitUs);                                  // start bit
  for (int i = 0; i < 3; ++i) b.addBit(false, unitUs);     // mode 0
  b.addBit(toggle, 2 * unitUs);                            // trailer / toggle bit
  for (int i = 7; i >= 0; --i) b.addBit((address >> i) & 1, unitUs);
  for (int i = 7; i >= 0; --i) b.addBit((command >> i) & 1, unitUs);
  if (b.n && !b.out[b.n - 1].mark) --b.n;               // drop the final space
  return b.ok ? b.n : 0;
}
}
