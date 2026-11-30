#pragma once
// v100 (task 13): optional SD ring log of key events (see RingLogPolicy.h).
// note() prints to Serial exactly like Serial.printf and, when an SD card is present and the
// personality flag "sd_log" is on, queues the line in PSRAM; loop() (main loop only, SD shares SPI
// with the LCD) appends queued lines to /log/ring0.txt, rotating to ring1.txt at 256 KiB.
#include <Arduino.h>
#include <ArduinoJson.h>

namespace RingLog {
void begin(bool sdOk);              // after SD.begin; reads/increments the boot counter
void note(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void loop();                        // main loop: flush every 5 s, at once for urgent lines
int handle(JsonDocument& in, JsonDocument& out);  // /api/log: {"lines":N} or {"clear":true}
}
