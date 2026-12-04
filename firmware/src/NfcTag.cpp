#include "NfcTag.h"
#include "NfcTagPolicy.h"
#include "RingLog.h"
#include <M5Unified.h>
#include <M5UnitUnified.h>
#include <M5UnitUnifiedNFC.h>

// The chip's external field detector latches "field on" even with the oscillator off; the main loop reads
// the flags once per pass (fieldWaiting) and on a field calls serveWindow(), which blocks the loop and
// polls nothing but the tag (see NfcTagPolicy::kWindowMs for why).

namespace {
using m5::nfc::EmulationLayerA;
using St = EmulationLayerA::State;

struct Stats { uint16_t reads, fast, version, writes, other; uint8_t lastOther; };

// Refuses every write so nobody can change the robot's link over the air.
class ReadOnlyTag : public EmulationLayerA {
 public:
  using EmulationLayerA::EmulationLayerA;
  State receive_callback(const uint8_t* rx, const uint32_t rx_len) override {
    if (NfcTagPolicy::isWrite(rx, rx_len)) { ++s.writes; return State::Idle; }
    if (rx && rx_len) {
      if (rx[0] == 0x30) ++s.reads; else if (rx[0] == 0x3A) ++s.fast; else if (rx[0] == 0x60) ++s.version;
      else if (rx[0] != 0x50) { ++s.other; s.lastOther = rx[0]; }
    }
    return EmulationLayerA::receive_callback(rx, rx_len);
  }
  Stats s{};
};

m5::unit::UnitUnified units;
// Exposes register reads for the window diagnostics (dump, passive-target state).
class DiagNFC : public m5::unit::UnitST25R3916 {
 public:
  bool wr(bool spaceB, uint8_t a, uint8_t v) { return spaceB ? write_register8(uint16_t(a), v) : write_register8(uint8_t(a), v); }
  uint8_t rd(bool spaceB, uint8_t a) { uint8_t v = 0; spaceB ? read_register8(uint16_t(a), v) : read_register8(uint8_t(a), v); return v; }
  // A short phone burst can come and go inside one update(); the latched field-on interrupt is its trace.
  bool fieldIrq() const { return _stored_irq & m5::unit::st25r3916::regval::I_eon32; }
};
DiagNFC unit{};
bool dumped = false;
bool radioOff = false;  // experiment: Wi-Fi stopped while the window is open
void dumpRegisters() {
  for (int b = 0; b < 2; ++b) {
    String o = b ? "[NFC] dumpB" : "[NFC] dumpA";
    for (uint8_t i = 0; i < 0x40; ++i) { char t[4]; snprintf(t, sizeof t, " %02X", unit.rd(b, i)); o += t; }
    Serial.println(o);
  }
}
ReadOnlyTag* tag = nullptr;
m5::nfc::a::PICC picc{};
uint8_t mem[NfcTagPolicy::kMemBytes];
bool running = false;
}  // namespace

namespace NfcTag {

bool begin(const char* url) {
  const uint64_t mac = ESP.getEfuseMac();
  const uint8_t uid[7] = {0x04, uint8_t(mac >> 40), uint8_t(mac >> 32), uint8_t(mac >> 24),
                          uint8_t(mac >> 16), uint8_t(mac >> 8), uint8_t(mac)};
  if (!NfcTagPolicy::build(mem, sizeof mem, uid, url)) {
    RingLog::note("[NFC] url does not fit (max %u chars after the scheme)\n", (unsigned)NfcTagPolicy::kMaxUrlBody);
    return false;
  }
  auto cfg = unit.config();
  cfg.emulation = true;
  cfg.mode = m5::nfc::NFC::A;
  unit.config(cfg);
  const uint32_t t0 = millis();
  const size_t heap0 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (!units.add(unit, M5.In_I2C) || !units.begin()) {
    RingLog::note("[NFC] chip not found at 0x50 (begin failed)\n");
    return false;
  }
  tag = new ReadOnlyTag(unit);
  if (!picc.emulate(m5::nfc::a::Type::NTAG_213, uid, sizeof uid) || !tag->begin(picc, mem, sizeof mem)) {
    RingLog::note("[NFC] emulation start failed\n");
    return false;
  }
  // Strongest passive-target load modulation (ptm 0, pt High-Z): with the default 0x5F a phone lying on the
  // head (detuning the antenna) almost never decoded the answer; 0x0F read it (2026-12-04).
  unit.wr(false, 0x29, NfcTagPolicy::kPassiveTargetModulation);
  running = true;
  RingLog::note("[NFC] emulating NTAG213 uid=%s url_len=%u begin_ms=%lu internal_used=%d (served after a head touch)\n",
                tag->emulatePICC().uidAsString().c_str(), (unsigned)strlen(url),
                (unsigned long)(millis() - t0), (int)(heap0 - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
  return true;
}

bool present() { return running; }

bool fieldWaiting() {
  if (!running) return false;
  units.update();
  const bool eon = unit.fieldIrq();
  tag->update();
  const St st = tag->state();
  return eon || (st != St::Off && st != St::None);
}

bool serveWindow() {
  if (!running) return false;
  NfcTagPolicy::Window w;
  const uint32_t t0 = millis();
  w.begin(t0);
  bool tapped = false, inSession = false, sessionActive = false;
  uint32_t sessionStart = 0, sessions = 0, loops = 0, maxGapUs = 0, slowLoops = 0;
  uint32_t prevUs = micros();
  if (!dumped) { dumped = true; dumpRegisters(); }
  char pta[24] = "";
  uint8_t ptaLen = 0, ptaLast = 0xFF;
  St last = tag->state();
  for (;;) {
    const uint32_t nowUs = micros();
    const uint32_t gapUs = nowUs - prevUs;
    prevUs = nowUs;
    if (gapUs > maxGapUs) maxGapUs = gapUs;
    if (gapUs > 2000) ++slowLoops;
    ++loops;
    units.update();
    tag->update();
    const St st = tag->state();
    const uint32_t now = millis();
    const bool field = st != St::Off && st != St::None;
    if (field && !inSession) { inSession = true; sessionActive = false; sessionStart = now; tag->s = {}; ptaLen = 0; ptaLast = 0xFF; pta[0] = 0; }
    if (inSession) {
      const uint8_t p = unit.rd(false, 0x21) & 0x0F;
      if (p != ptaLast && ptaLen + 1 < sizeof pta) { pta[ptaLen++] = "0123456789ABCDEF"[p]; pta[ptaLen] = 0; ptaLast = p; }
    }
    if (st == St::Active && last != St::Active) { sessionActive = true; tapped = true; }
    last = st;
    if (!field && inSession) {
      inSession = false;
      ++sessions;
      w.sessionEnded(sessionActive, now);
      const auto& x = tag->s;
      RingLog::note("[NFC] session ms=%lu pta=%s active=%d reads=%u fast=%u version=%u writes=%u other=%u last_other=%02X\n",
                    (unsigned long)(now - sessionStart), pta, sessionActive, x.reads, x.fast, x.version, x.writes, x.other,
                    x.lastOther);
      if (x.writes) RingLog::note("[NFC] write refused (tag is read-only) count=%u\n", x.writes);
    }
    if (!inSession && w.over(now)) break;
    if (now - w.start > NfcTagPolicy::kWindowMs + 3000) break;  // a reader that never leaves
  }
  RingLog::note("[NFC] window closed ms=%lu sessions=%lu phone_read=%d loops=%lu max_gap_us=%lu loops_over_2ms=%lu\n",
                (unsigned long)(millis() - t0), (unsigned long)sessions, tapped, (unsigned long)loops,
                (unsigned long)maxGapUs, (unsigned long)slowLoops);
  return tapped;
}

bool wifiOffInWindow() { return radioOff; }

// Experiment console over USB: "nfc w 29 0F" / "nfc w b28 10" / "nfc r 29" / "nfc wifi 0|1" / "nfc dump".
void console(const String& line) {
  if (!running) { Serial.println("[NFC] not running"); return; }
  String rest = line.substring(3); rest.trim();
  const int sp = rest.indexOf(' ');
  const String op = sp < 0 ? rest : rest.substring(0, sp);
  String args = sp < 0 ? "" : rest.substring(sp + 1); args.trim();
  const int sp2 = args.indexOf(' ');
  String a1 = sp2 < 0 ? args : args.substring(0, sp2);
  const String a2 = sp2 < 0 ? "" : args.substring(sp2 + 1);
  const bool b = a1.startsWith("b");
  if (b) a1 = a1.substring(1);
  const uint8_t addr = uint8_t(strtol(a1.c_str(), nullptr, 16)) & 0x3F;
  if (op == "w" && a1.length() && a2.length()) {
    const uint8_t v = uint8_t(strtol(a2.c_str(), nullptr, 16));
    const bool ok = unit.wr(b, addr, v);
    Serial.printf("[NFC] wrote %s%02X=%02X ok=%d now=%02X\n", b ? "b" : "", addr, v, ok, unit.rd(b, addr));
  } else if (op == "r" && a1.length()) {
    Serial.printf("[NFC] reg %s%02X=%02X\n", b ? "b" : "", addr, unit.rd(b, addr));
  } else if (op == "wifi") {
    radioOff = a1 == "0";
    Serial.printf("[NFC] wifi during window=%s\n", radioOff ? "off" : "on");
  } else if (op == "dump") {
    dumpRegisters();
  } else {
    Serial.println("[NFC] usage: nfc w|r <reg|bREG> [val] | nfc wifi 0|1 | nfc dump");
  }
}

const char* stateName() {
  if (!running) return "off";
  static const char* n[] = {"none", "off", "idle", "ready", "active", "halt"};
  const unsigned i = static_cast<unsigned>(tag->state());
  return i < 6 ? n[i] : "?";
}

}  // namespace NfcTag
