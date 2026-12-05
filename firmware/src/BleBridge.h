#pragma once
// Bluetooth LE command channel (Nordic UART Service layout) for Command Hub via
// Web Bluetooth. Carries the same "api #id METHOD /api/... json" lines as USB.
// Off by default; writes require pairing with the 6-digit PIN shown on the LCD.
#include <Arduino.h>

namespace BleBridge {
bool begin(const String& deviceName);  // starts advertising, picks a new PIN
void end();                            // stops advertising and drops the peer; the stack idles until restart
bool enabled();
// Task 27: the controller's RAM is kept at boot only when wanted (NVS flag or restart request);
// without it begin() refuses, and the caller restarts with restartWithBluetooth().
bool memoryKept();                     // false again after end(): a restart is needed
bool restartRequested();               // this boot came from restartWithBluetooth()
void setKeepAtBoot(bool on);           // NVS mirror of "start at boot", read before LittleFS exists
void restartWithBluetooth();           // does not return
bool connected();
uint32_t pin();
bool takeLine(String& out);            // next complete command line from the phone
void sendLine(const String& line);     // notifies the line + '\n' in MTU-sized chunks
// Persisted "start Bluetooth at boot" flag (LittleFS/SD via caller's fs).
}
