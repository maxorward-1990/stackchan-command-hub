#include "BleBridge.h"
#include <NimBLEDevice.h>
#include <esp_random.h>
#include <esp_attr.h>
#include <esp_system.h>
#include <nvs.h>
#include "BleMemoryPolicy.h"

namespace {
const char* kSvc = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
const char* kRx  = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";  // phone -> robot (write)
const char* kTx  = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";  // robot -> phone (notify)
constexpr size_t kMaxLine = 6144, kMaxQueued = 4;

bool g_enabled = false;
volatile bool g_connected = false;
volatile bool g_stopping = false;     // set while deinit runs: no re-advertising
volatile bool g_readvertise = false;  // restart advertising from loop, not the NimBLE host task
uint32_t g_pin = 0;
NimBLECharacteristic* g_tx = nullptr;
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
String g_partial;
String g_queue[kMaxQueued];
size_t g_head = 0, g_count = 0;
uint16_t g_mtu = 23;
// Task 27: whether the controller memory survived initArduino (see BleMemoryPolicy.h).
RTC_NOINIT_ATTR uint32_t g_restartWord;  // survives esp_restart, garbage after power-on
bool g_memDecided = false, g_memKept = false, g_restartRequested = false;
constexpr const char* kNvsNs = "stackchan_ble";
bool nvsAtBoot() {
  nvs_handle_t h; uint8_t v = 0;
  if (nvs_open(kNvsNs, NVS_READONLY, &h) != ESP_OK) return false;
  nvs_get_u8(h, "at_boot", &v); nvs_close(h);
  return v == 1;
}
bool decideMemory() {
  if (!g_memDecided) {
    g_memDecided = true;
    g_restartRequested = g_restartWord == BleMemoryPolicy::kRestartMagic;
    g_restartWord = 0;  // one-shot
    g_memKept = BleMemoryPolicy::keepMemory(nvsAtBoot(), g_restartRequested ? BleMemoryPolicy::kRestartMagic : 0);
  }
  return g_memKept;
}

class ServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer*, ble_gap_conn_desc* d) override {
    g_connected = true; Serial.println("BLE: connected");
    NimBLEDevice::startSecurity(d->conn_handle);
  }
  void onDisconnect(NimBLEServer*) override {
    g_connected = false; g_mtu = 23; Serial.println("BLE: disconnected");
    // Restarting advertising inside the callback raced deinit and crashed (heap_caps_free assert).
    if (!g_stopping) g_readvertise = true;
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc*) override { g_mtu = mtu; }
  uint32_t onPassKeyRequest() override { return g_pin; }
  void onAuthenticationComplete(ble_gap_conn_desc* d) override {
    Serial.printf("BLE: pairing %s\n", d->sec_state.encrypted ? "ok" : "failed");
  }
};
class RxCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* c) override {
    if (g_stopping) return;  // switched off: the stack still runs until the next restart
    std::string v = c->getValue();
    portENTER_CRITICAL(&g_mux);
    for (char ch : v) {
      if (ch == '\n' || ch == '\r') {
        if (g_partial.length() && g_count < kMaxQueued) {
          g_queue[(g_head + g_count) % kMaxQueued] = g_partial; ++g_count;
        }
        g_partial = "";
      } else if (g_partial.length() < kMaxLine) g_partial += ch;
    }
    portEXIT_CRITICAL(&g_mux);
  }
};
ServerCb g_serverCb; RxCb g_rxCb;
}  // namespace

// Strong override of the Arduino core's weak bleInUse(), asked once in initArduino.
extern "C" bool bleInUse(void) { return decideMemory(); }

namespace BleBridge {
bool memoryKept() { return decideMemory(); }
bool restartRequested() { decideMemory(); return g_restartRequested; }
void setKeepAtBoot(bool on) {
  nvs_handle_t h;
  if (nvs_open(kNvsNs, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_u8(h, "at_boot", on ? 1 : 0); nvs_commit(h); nvs_close(h);
}
void restartWithBluetooth() {
  g_restartWord = BleMemoryPolicy::kRestartMagic;
  Serial.println("BLE: restarting so the Bluetooth memory is kept");
  delay(50);  // no Serial.flush(): it can block when no USB host reads
  esp_restart();
}
bool begin(const String& name) {
  if (g_enabled) return true;
  if (!memoryKept()) {  // the controller would panic in btdm_controller_init
    Serial.println("BLE: start refused, controller memory was released at boot");
    return false;
  }
  g_stopping = false; g_readvertise = false;
  g_pin = 100000 + (esp_random() % 900000);
  NimBLEDevice::init(name.c_str());
  NimBLEDevice::setMTU(247);
  NimBLEDevice::setPower(ESP_PWR_LVL_P6);
  NimBLEDevice::setSecurityAuth(true, true, true);           // bond + MITM + secure connections
  NimBLEDevice::setSecurityPasskey(g_pin);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);    // PIN is shown on the LCD
  NimBLEServer* s = NimBLEDevice::createServer();
  s->setCallbacks(&g_serverCb, false);  // static object: NimBLE must not delete it in deinit (task 27 crash)
  NimBLEService* svc = s->createService(kSvc);
  g_tx = svc->createCharacteristic(kTx, NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::READ_AUTHEN);
  NimBLECharacteristic* rx = svc->createCharacteristic(kRx, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
  rx->setCallbacks(&g_rxCb);
  svc->start();
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(kSvc);
  adv->setScanResponse(true);
  bool ok = adv->start();
  g_enabled = ok;
  Serial.printf("BLE: %s name=%s pin=%06u\n", ok ? "advertising" : "start failed", name.c_str(), (unsigned)g_pin);
  return ok;
}
void end() {
  if (!g_enabled) return;
  g_stopping = true; g_readvertise = false;
  g_enabled = false; g_tx = nullptr;
  // Task 27: no NimBLEDevice::deinit here. Deinit raced the NimBLE host task (core 0 panic, PC 0, in
  // host_task) and the controller cannot be initialised again in the same boot anyway
  // (esp_bt_controller_init "Malloc failed"). Off = no advertising, no peer, no commands; the memory
  // is given back at the next restart unless "start at boot" keeps it. Switching on again restarts.
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  if (adv && adv->isAdvertising()) adv->stop();
  if (NimBLEServer* srv = NimBLEDevice::getServer())
    for (uint16_t id : srv->getPeerDevices()) srv->disconnect(id);
  decideMemory(); g_memKept = false;
  g_connected = false;
  portENTER_CRITICAL(&g_mux); g_count = 0; g_partial = ""; portEXIT_CRITICAL(&g_mux);
  Serial.println("BLE: off (stack stays idle until restart)");
}
bool enabled() { return g_enabled; }
bool connected() { return g_enabled && g_connected; }
uint32_t pin() { return g_pin; }
bool takeLine(String& out) {
  if (g_readvertise && g_enabled && !g_stopping && !g_connected) {
    g_readvertise = false;
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    if (adv && !adv->isAdvertising()) adv->start();
  }
  bool got = false;
  portENTER_CRITICAL(&g_mux);
  if (g_count) { out = g_queue[g_head]; g_queue[g_head] = ""; g_head = (g_head + 1) % kMaxQueued; --g_count; got = true; }
  portEXIT_CRITICAL(&g_mux);
  return got;
}
void sendLine(const String& line) {
  if (!connected() || !g_tx) return;
  String all = line + "\n";
  size_t chunk = g_mtu > 23 ? g_mtu - 3 : 20;
  if (chunk > 244) chunk = 244;
  for (size_t i = 0; i < all.length(); i += chunk) {
    String part = all.substring(i, i + chunk);
    g_tx->setValue(reinterpret_cast<const uint8_t*>(part.c_str()), part.length());
    g_tx->notify();
    delay(4);
  }
}
}  // namespace BleBridge
