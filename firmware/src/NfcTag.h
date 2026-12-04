#pragma once
// v110: the StackChan body's ST25R3916 emulates a read-only NTAG213 holding one NDEF URL
// (Command Hub), so a phone laid on the robot's head opens it. Rules: NfcTagPolicy.h.
// Main loop only: when fieldWaiting() reports a phone, serveWindow() blocks the loop and serves only the tag.
#include <Arduino.h>

namespace NfcTag {
bool begin(const char* url);   // false if the chip is missing or the URL does not fit
bool present();                // chip answered and emulation runs
// Blocks up to NfcTagPolicy::kWindowMs (less once a phone has read the tag). True if a phone read it.
bool serveWindow();
// Reads the chip's interrupt flags once (main loop, a few I2C reads): true if a reader's field appeared.
bool fieldWaiting();
const char* stateName();
void console(const String& line);  // experiment: USB "nfc ..." register/Wi-Fi commands
bool wifiOffInWindow();
}
