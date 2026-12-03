#include "NfcTag.h"
#include "NfcTagPolicy.h"
#include "RingLog.h"
#include <M5Unified.h>
#include <M5UnitUnified.h>
#include <M5UnitUnifiedNFC.h>

namespace {
using m5::nfc::EmulationLayerA;

// Refuses every write so nobody can change the robot's link over the air.
class ReadOnlyTag : public EmulationLayerA {
 public:
  using EmulationLayerA::EmulationLayerA;
  State receive_callback(const uint8_t* rx, const uint32_t rx_len) override {
    if (NfcTagPolicy::isWrite(rx, rx_len)) { ++writesRefused; ++s.writes; return State::Idle; }
    if (rx && rx_len) {
      if (rx[0] == 0x30) ++s.reads; else if (rx[0] == 0x3A) ++s.fast; else if (rx[0] == 0x60) ++s.version;
      else if (rx[0] != 0x50) { ++s.other; s.lastOther = rx[0]; }
    }
    const State r = EmulationLayerA::receive_callback(rx, rx_len);
    if (r != State::Active) ++s.unanswered;
    return r;
  }
  struct Stats { uint16_t reads, fast, version, writes, other, unanswered; uint8_t lastOther; };
  Stats s{};
  uint32_t writesRefused = 0;
};

m5::unit::UnitUnified units;
m5::unit::UnitNFC unit{};
ReadOnlyTag* tag = nullptr;
m5::nfc::a::PICC picc{};
uint8_t mem[NfcTagPolicy::kMemBytes];
bool running = false;
EmulationLayerA::State lastState{};
NfcTagPolicy::Taps taps;
uint32_t lastRefused = 0;
bool inSession = false, sessionActive = false;
uint32_t sessionStart = 0, burstMax = 0;
bool fieldNow = false;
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
  running = true;
  RingLog::note("[NFC] emulating NTAG213 uid=%s url_len=%u begin_ms=%lu internal_used=%d\n",
                tag->emulatePICC().uidAsString().c_str(), (unsigned)strlen(url),
                (unsigned long)(millis() - t0), (int)(heap0 - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
  return true;
}

bool present() { return running; }

bool fieldPresent() { return fieldNow; }

bool update(bool paused) {
  if (!running || paused) { fieldNow = false; return false; }
  units.update();
  tag->update();
  // While a reader is present it expects answers within milliseconds: serve it in a tight,
  // bounded loop instead of once per main-loop pass (voice sessions make passes up to ~250 ms).
  const uint32_t t0 = millis();
  bool tapped = false;
  for (;;) {
    const auto st = tag->state();
    const bool field = st != EmulationLayerA::State::Off && st != EmulationLayerA::State::None;
    if (field && !inSession) { inSession = true; sessionActive = false; sessionStart = t0; burstMax = 0; tag->s = {}; }
    if (st == EmulationLayerA::State::Active && lastState != st) {
      sessionActive = true;
      if (taps.accept(millis())) tapped = true;
    }
    lastState = st;
    if (!field) {
      if (inSession) {
        inSession = false;
        const auto& x = tag->s;
        RingLog::note("[NFC] session ms=%lu active=%d reads=%u fast=%u version=%u writes=%u other=%u last_other=%02X unanswered=%u burst_max_ms=%lu\n",
                      (unsigned long)(millis() - sessionStart), sessionActive, x.reads, x.fast, x.version, x.writes, x.other,
                      x.lastOther, x.unanswered, (unsigned long)burstMax);
      }
      break;
    }
    const uint32_t spent = millis() - t0;
    if (spent > burstMax) burstMax = spent;
    if (spent >= NfcTagPolicy::kServeBurstMs) break;
    // A phone left lying on the robot keeps its field on: only the first seconds of a session
    // get tight serving, after that one poll per pass so the main loop is never starved.
    if (millis() - sessionStart > NfcTagPolicy::kSessionBurstWindowMs) break;
    units.update();
    tag->update();
  }
  fieldNow = inSession;
  if (tag->writesRefused != lastRefused) {
    lastRefused = tag->writesRefused;
    RingLog::note("[NFC] write refused (tag is read-only) count=%lu\n", (unsigned long)lastRefused);
  }
  return tapped;
}

const char* stateName() {
  if (!running) return "off";
  static const char* n[] = {"none", "off", "idle", "ready", "active", "halt"};
  const unsigned i = static_cast<unsigned>(tag->state());
  return i < 6 ? n[i] : "?";
}

}  // namespace NfcTag
