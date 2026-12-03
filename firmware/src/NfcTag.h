#pragma once
// v110: the StackChan body's ST25R3916 emulates a read-only NTAG213 holding one NDEF URL
// (Command Hub), so a phone held against the robot opens it. Rules: NfcTagPolicy.h.
// Main loop only (shares M5.In_I2C with LEDs, codec, touch); paused while the camera owns the bus.
#include <Arduino.h>

namespace NfcTag {
bool begin(const char* url);   // false if the chip is missing or the URL does not fit
bool present();                // chip answered and emulation runs
// Call every loop pass. paused=true skips the bus (camera). Returns true once per phone contact.
bool update(bool paused);
bool fieldPresent();          // a reader's field is on us now (phone near)
const char* stateName();
}
