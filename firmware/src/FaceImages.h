#pragma once
// v103 (task 17 part 2): the owner's own face image per emotion (LittleFS /faces/<emotion>.jpg, rules in
// FaceImagePolicy.h). /api/faces: GET = status; POST {"action":"upload","emotion","offset","total","data"}
// (base64 chunks, installed when complete and valid) or {"action":"delete","emotion":"<name>|all"}.
// Only the main loop calls these (HTTP, USB and BLE requests are all served there).
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <M5GFX.h>

namespace FaceImages {
void begin(fs::FS& fs);
uint16_t present();     // bit i = FaceImagePolicy::kFaces[i] has an image
uint32_t revision();    // changes whenever an image is installed or removed
void status(JsonDocument& out);
int handle(JsonVariantConst in, JsonDocument& out);
/** Decodes face i into a full-screen sprite (black borders); false if missing, invalid or out of memory. */
bool draw(int i, M5Canvas& sprite);
}
