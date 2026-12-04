#pragma once
// v110: pure rules for the NFC tag the robot emulates (ST25R3916 in the StackChan body).
// The robot shows one read-only NDEF URI (Command Hub) as an NTAG213; a phone that reads it
// may open a bounded Bluetooth window so Command Hub can connect (physical presence, like the PIN).
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace NfcTagPolicy {

constexpr size_t kMemBytes = 180;         // NTAG213: 45 pages of 4 bytes
constexpr size_t kUserFirst = 16;         // page 4
constexpr size_t kUserBytes = 144;        // pages 4..39
constexpr size_t kMaxUrlBody = kUserBytes - 8;  // TLV(2) + record header(4) + prefix(1) + terminator(1)
constexpr uint32_t kBleWindowMs = 120000;  // Bluetooth stays on this long without a connection
constexpr uint32_t kTapDebounceMs = 5000;  // one tap per phone contact

// NDEF URI identifier codes (NFC Forum RTD-URI) for the prefixes we shorten.
inline uint8_t uriPrefix(const char* url, size_t& skip) {
  static const struct { const char* p; uint8_t code; } k[] = {
      {"https://www.", 0x02}, {"http://www.", 0x01}, {"https://", 0x04}, {"http://", 0x03}};
  for (const auto& e : k) {
    const size_t n = std::strlen(e.p);
    if (std::strncmp(url, e.p, n) == 0) { skip = n; return e.code; }
  }
  skip = 0;
  return 0x00;
}

// Fills an NTAG213 image: UID with check bytes, read-only capability container, locked static
// pages, one URI record. Only printable ASCII URLs fit; returns false (mem untouched) otherwise.
inline bool build(uint8_t* mem, size_t cap, const uint8_t uid[7], const char* url) {
  if (!mem || cap < kMemBytes || !uid || !url) return false;
  size_t skip = 0;
  const uint8_t code = uriPrefix(url, skip);
  const char* body = url + skip;
  const size_t n = std::strlen(body);
  if (n == 0 || n > kMaxUrlBody) return false;
  for (size_t i = 0; i < n; ++i)
    if (body[i] <= 0x20 || body[i] >= 0x7F) return false;

  std::memset(mem, 0, kMemBytes);
  mem[0] = uid[0]; mem[1] = uid[1]; mem[2] = uid[2];
  mem[3] = static_cast<uint8_t>(0x88 ^ uid[0] ^ uid[1] ^ uid[2]);  // BCC0 includes cascade tag
  mem[4] = uid[3]; mem[5] = uid[4]; mem[6] = uid[5]; mem[7] = uid[6];
  mem[8] = static_cast<uint8_t>(uid[3] ^ uid[4] ^ uid[5] ^ uid[6]);  // BCC1
  mem[9] = 0x48;
  mem[10] = 0xFF; mem[11] = 0xFF;                       // static lock bytes: pages 3..15 locked
  mem[12] = 0xE1; mem[13] = 0x10; mem[14] = kUserBytes / 8; mem[15] = 0x0F;  // CC, read-only
  uint8_t* p = mem + kUserFirst;
  *p++ = 0x03; *p++ = static_cast<uint8_t>(n + 5);      // NDEF message TLV
  *p++ = 0xD1; *p++ = 0x01; *p++ = static_cast<uint8_t>(n + 1); *p++ = 'U';  // MB|ME|SR, TNF well-known
  *p++ = code;
  std::memcpy(p, body, n); p += n;
  *p = 0xFE;                                             // terminator TLV
  mem[160] = 0xFF; mem[161] = 0xFF; mem[162] = 0xFF; mem[163] = 0xBD;  // dynamic lock bytes
  mem[164] = 0x04; mem[167] = 0xFF;                      // CFG0: AUTH0=0xFF (no password)
  return true;
}

// Commands that change tag memory: the robot's tag is never writable over the air.
inline bool isWrite(const uint8_t* rx, size_t len) {
  return rx && len && (rx[0] == 0xA2 /*WRITE*/ || rx[0] == 0xA0 /*COMPAT_WRITE*/ || rx[0] == 0xA5 /*INCR_CNT*/);
}

// A reader session became Active (it read us). Debounced so one contact counts once.
struct Taps {
  uint32_t last = 0;
  bool seen = false;
  bool accept(uint32_t now) {
    if (seen && now - last < kTapDebounceMs) { last = now; return false; }
    seen = true; last = now;
    return true;
  }
};

// Bluetooth window opened by a tap: only closes what it opened, never while connected,
// after kBleWindowMs without a connection (counted from the tap or the last connection).
struct BleWindow {
  bool ours = false;
  uint32_t since = 0;
  // Returns true when Bluetooth should be switched on now.
  bool tap(uint32_t now, bool bleOn) {
    if (bleOn) { if (ours) since = now; return false; }
    ours = true; since = now;
    return true;
  }
  // Returns true when Bluetooth should be switched off now.
  bool update(uint32_t now, bool bleOn, bool connected) {
    if (!ours) return false;
    if (!bleOn) { ours = false; return false; }  // switched off elsewhere
    if (connected) { since = now; return false; }
    if (now - since < kBleWindowMs) return false;
    ours = false;
    return true;
  }
};

// Like a phone's NFC controller, the robot sleeps until the chip's external field detector fires: the
// detector works with the oscillator off and latches "field on" until read, so the main loop only reads
// the interrupt flags once per pass. A phone that gets no answer retries about every 0.6 s while it stays
// near, so the first try may be missed: on a field the main loop is blocked and only the tag is served
// (a phone needs answers within milliseconds; the chip does not finish anticollision alone). Tested
// 2026-12-04: main-loop polling read 0-1/10, a 1 ms task sharing the I2C bus read 0/10 (still at modulation
// 0x5F), an exclusive tight loop read 10/10 and 14/14 (0x0F).
// The window closes kDoneGraceMs after a phone has read the tag and left the field, else after kWindowMs.
constexpr uint32_t kWindowMs = 3000;
constexpr uint8_t kPassiveTargetModulation = 0x0F;  // ST25R3916 reg 0x29: strongest answer (library default 0x5F)
constexpr uint32_t kDoneGraceMs = 300;
struct Window {
  uint32_t start = 0, doneAt = 0;
  bool done = false;
  void begin(uint32_t now) { start = now; done = false; }
  void sessionEnded(bool phoneRead, uint32_t now) { if (phoneRead) { done = true; doneAt = now; } }
  bool over(uint32_t now) const { return now - start >= kWindowMs || (done && now - doneAt >= kDoneGraceMs); }
};


// After a window the detector is ignored for a while: a phone left lying on the robot keeps polling, and
// each poll must not freeze the robot again (Android does not reopen a tag it has just read anyway).
constexpr uint32_t kCooldownAfterReadMs = 10000;
constexpr uint32_t kCooldownAfterMissMs = 1000;
struct Trigger {
  uint32_t until = 0;
  bool armed = false;
  bool ready(uint32_t now) const { return !armed || static_cast<int32_t>(now - until) >= 0; }
  void windowEnded(bool phoneRead, uint32_t now) {
    armed = true;
    until = now + (phoneRead ? kCooldownAfterReadMs : kCooldownAfterMissMs);
  }
};

// A phone held to the head also touches the head sensor: while a phone was seen and kFieldQuietMs after,
// head touches must not start a conversation.
constexpr uint32_t kFieldQuietMs = 3000;
struct FieldGuard {
  uint32_t last = 0;
  bool seen = false;
  void field(uint32_t now) { seen = true; last = now; }
  bool quiet(uint32_t now) const { return seen && now - last < kFieldQuietMs; }
};

}  // namespace NfcTagPolicy
