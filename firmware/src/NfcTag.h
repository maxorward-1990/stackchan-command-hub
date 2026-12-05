#pragma once
// v110: the StackChan body's ST25R3916 emulates a read-only NTAG213 holding one NDEF URL
// (Command Hub), so a phone laid on the robot's head opens it. Rules: NfcTagPolicy.h.
// A dedicated worker task (core 0, PSRAM stack) is the only user of the tag; the main loop pauses it and
// drains its events (sessions, timing) into RingLog.
#include <Arduino.h>

namespace NfcTag {
bool begin(const char* url);   // false if the chip is missing, the URL does not fit or the worker cannot start
bool present();                // chip answered and the worker serves the tag
void setPaused(bool paused);   // main loop: voice session, menu, diagnostics (the tag rests)
// Camera: the camera driver takes the internal I2C bus; parks the worker and waits until it is off the bus.
void holdBus();
void releaseBus();
uint32_t lastFieldMs();        // millis() of the last reader field seen (0 = never)
// Main loop: logs the worker's events. Returns true if a phone read the tag since the last call.
bool drainEvents();
const char* stateName();
void console(const String& line);  // experiment: USB "nfc ..." register commands
}
