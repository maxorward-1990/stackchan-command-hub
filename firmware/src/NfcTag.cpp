#include "NfcTag.h"
#include "NfcTagPolicy.h"
#include "RingLog.h"
#include <M5Unified.h>
#include <M5UnitUnified.h>
#include <M5UnitUnifiedNFC.h>
#include <atomic>
#include <freertos/idf_additions.h>

// The chip's external field detector latches "field on" even with the oscillator off. A worker task polls it
// every few ms and, from a field on, serves nothing but the tag without sleeping (NfcTagPolicy::Pacer).
// Only the worker touches the tag/library state; register reads/writes of the USB console are single
// I2C transactions (M5.In_I2C locks per transaction).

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

// Worker -> main loop. Small fixed records; the main loop formats and logs them.
struct Event {
  enum Kind : uint8_t { Session, Tight } kind;
  bool active;
  uint32_t ms;                    // session length / tight period length
  uint16_t reads, fast, version, writes, other;
  uint8_t lastOther;
  char pta[16];
  uint32_t loops, maxGapUs, slowLoops, sessions;  // Tight only
  uint32_t gapUs, busUs;  // Session: longest pause between passes / longest pass (I2C time incl. bus waits)
};
QueueHandle_t events = nullptr;
std::atomic<bool> pauseLoop{true}, holdCam{false}, parked{true};
std::atomic<uint32_t> lastField{0};
std::atomic<uint8_t> lastState{0};
uint32_t dropped = 0;

void push(const Event& e) { if (xQueueSend(events, &e, 0) != pdTRUE) ++dropped; }

void worker(void*) {
  NfcTagPolicy::Pacer pacer;
  bool inSession = false, sessionActive = false;
  uint32_t sessionStart = 0, loops = 0, maxGapUs = 0, slowLoops = 0, sessions = 0, prevUs = micros();
  uint32_t sessGapUs = 0, sessBusUs = 0, maxBusUs = 0;
  char pta[16] = "";
  uint8_t ptaLen = 0, ptaLast = 0xFF;
  St last = St::Off;
  for (;;) {
    if (pauseLoop.load() || holdCam.load()) {
      parked.store(true);
      inSession = false;
      vTaskDelay(pdMS_TO_TICKS(20));
      prevUs = micros();
      continue;
    }
    parked.store(false);
    const uint32_t nowUs = micros();
    if (pacer.tight) {  // timing only matters while a phone may be waiting for an answer
      const uint32_t gapUs = nowUs - prevUs;
      if (gapUs > maxGapUs) maxGapUs = gapUs;
      if (gapUs > 2000) ++slowLoops;
      ++loops;
    }
    if (inSession && nowUs - prevUs > sessGapUs) sessGapUs = nowUs - prevUs;
    units.update();
    const bool eon = unit.fieldIrq();
    tag->update();
    const St st = tag->state();
    lastState.store(static_cast<uint8_t>(st));
    const uint32_t now = millis();
    const bool field = st != St::Off && st != St::None;
    {  // pass time = I2C transactions incl. waiting for the bus (main loop: head touch, LEDs, power)
      const uint32_t busUs = micros() - nowUs;
      if (pacer.tight && busUs > maxBusUs) maxBusUs = busUs;
      if (inSession && busUs > sessBusUs) sessBusUs = busUs;
    }
    if (field || eon) lastField.store(now ? now : 1);
    if (field && !inSession) { inSession = true; sessionActive = false; sessionStart = now; sessGapUs = sessBusUs = 0; tag->s = {}; ptaLen = 0; ptaLast = 0xFF; pta[0] = 0; }
    if (inSession) {
      const uint8_t p = unit.rd(false, 0x21) & 0x0F;
      if (p != ptaLast && ptaLen + 1 < sizeof pta) { pta[ptaLen++] = "0123456789ABCDEF"[p]; pta[ptaLen] = 0; ptaLast = p; }
    }
    if (st == St::Active && last != St::Active) sessionActive = true;
    last = st;
    if (!field && inSession) {
      inSession = false;
      ++sessions;
      Event e{};
      e.kind = Event::Session; e.active = sessionActive; e.ms = now - sessionStart;
      e.reads = tag->s.reads; e.fast = tag->s.fast; e.version = tag->s.version; e.writes = tag->s.writes;
      e.other = tag->s.other; e.lastOther = tag->s.lastOther;
      memcpy(e.pta, pta, sizeof pta);
      e.gapUs = sessGapUs; e.busUs = sessBusUs;
      push(e);
    }
    bool ended = false;
    const uint32_t tightSince = pacer.tightSince;
    const auto act = pacer.next(now, field || eon, ended);
    if (ended) {
      Event e{};
      e.kind = Event::Tight; e.ms = now - tightSince; e.loops = loops; e.maxGapUs = maxGapUs; e.slowLoops = slowLoops; e.busUs = maxBusUs;
      e.sessions = sessions;
      push(e);
      loops = maxGapUs = slowLoops = sessions = maxBusUs = 0;
    }
    prevUs = micros();  // gap = time between passes (preemption), pass time measured above
    if (act == NfcTagPolicy::Pacer::Act::Sleep) vTaskDelay(pdMS_TO_TICKS(NfcTagPolicy::kIdlePollMs));
    else if (act == NfcTagPolicy::Pacer::Act::Yield) { vTaskDelay(1); prevUs = micros(); }  // not counted as a gap
  }
}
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
  // head almost never decoded the answer; 0x0F read it (2026-12-04, sweep 2026-12-05).
  unit.wr(false, 0x29, NfcTagPolicy::kPassiveTargetModulation);
  events = xQueueCreate(16, sizeof(Event));
  TaskHandle_t task = nullptr;
  // Core 0, priority 20: above lwIP (18), below Wi-Fi (23); a first try at 2 had 8-13 ms pauses. Never competes with the main loop (WakeNet, audio). Stack in PSRAM: internal
  // RAM stays for TLS/AES.
  if (!events || xTaskCreatePinnedToCoreWithCaps(worker, "nfc-tag", 4096, nullptr, 20, &task, 0,
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
    RingLog::note("[NFC] worker allocation failed\n");
    return false;
  }
  running = true;
  RingLog::note("[NFC] emulating NTAG213 uid=%s url_len=%u begin_ms=%lu internal_used=%d (worker core 0, idle poll %lu ms)\n",
                tag->emulatePICC().uidAsString().c_str(), (unsigned)strlen(url),
                (unsigned long)(millis() - t0), (int)(heap0 - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                (unsigned long)NfcTagPolicy::kIdlePollMs);
  return true;
}

bool present() { return running; }

void setPaused(bool paused) { pauseLoop.store(paused); }

void holdBus() {
  if (!running) return;
  holdCam.store(true);
  // The worker parks within one pass; a tight pass is a few I2C transactions.
  for (int i = 0; i < 50 && !parked.load(); ++i) delay(1);
  if (!parked.load()) RingLog::note("[NFC] worker did not park before the camera took the bus\n");
}

void releaseBus() { holdCam.store(false); }

uint32_t lastFieldMs() { return lastField.load(); }

bool drainEvents() {
  if (!running) return false;
  bool read = false;
  Event e;
  while (xQueueReceive(events, &e, 0) == pdTRUE) {
    if (e.kind == Event::Session) {
      read |= e.active;
      RingLog::note("[NFC] session ms=%lu gap_us=%lu pass_us=%lu pta=%s active=%d reads=%u fast=%u version=%u writes=%u other=%u last_other=%02X\n",
                    (unsigned long)e.ms, (unsigned long)e.gapUs, (unsigned long)e.busUs, e.pta[0] ? e.pta : "-", e.active, e.reads, e.fast, e.version, e.writes, e.other,
                    e.lastOther);
      if (e.writes) RingLog::note("[NFC] write refused (tag is read-only) count=%u\n", e.writes);
    } else {
      RingLog::note("[NFC] tight ended ms=%lu sessions=%lu loops=%lu max_gap_us=%lu max_pass_us=%lu loops_over_2ms=%lu\n",
                    (unsigned long)e.ms, (unsigned long)e.sessions, (unsigned long)e.loops, (unsigned long)e.maxGapUs, (unsigned long)e.busUs,
                    (unsigned long)e.slowLoops);
    }
  }
  if (dropped) { RingLog::note("[NFC] events dropped=%lu\n", (unsigned long)dropped); dropped = 0; }
  return read;
}

// Experiment console over USB: "nfc w 29 0F" / "nfc w b28 10" / "nfc r 29" / "nfc dump".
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
  } else if (op == "dump") {
    dumpRegisters();
  } else {
    Serial.println("[NFC] usage: nfc w|r <reg|bREG> [val] | nfc dump");
  }
}

const char* stateName() {
  if (!running) return "off";
  static const char* n[] = {"none", "off", "idle", "ready", "active", "halt"};
  const unsigned i = lastState.load();
  return i < 6 ? n[i] : "?";
}

}  // namespace NfcTag
