#pragma once
// v103 (task 17 part 2): the owner's own face image per emotion (LittleFS /faces/<emotion>.jpg, rules in
// FaceImagePolicy.h). /api/faces: GET = status; POST {"action":"upload","emotion","offset","total","data"}
// (base64 chunks, installed when complete and valid) or {"action":"delete","emotion":"<name>|all"}.
// Only the main loop calls these (HTTP, USB and BLE requests are all served there).
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <M5GFX.h>

#include "FaceImagePolicy.h"

namespace FaceImages {
void begin(fs::FS& fs);
/** v109: show the images of an active profile (its own folder, SD or LittleFS) instead of /faces. */
void useSource(fs::FS& fs, const char* dir);
void useDefault();          // back to LittleFS /faces (no profile active)
const char* sourceDir();
void rescan();              // after the active source's files changed
// Shared chunked-upload helpers (also used by Profiles).
using ChunkRule = FaceImagePolicy::Chunk (*)(long total, long offset, size_t base64Len, size_t have, size_t decoded);
/** Appends one base64 chunk {offset,total,data} to `part`; out["complete"] when all bytes arrived. */
int writeChunk(fs::FS& fs, const char* part, JsonVariantConst in, JsonDocument& out, ChunkRule rule);
/** Validates a complete JPEG part file and renames it to `jpg`. */
int installJpeg(fs::FS& fs, const char* part, const char* jpg, JsonDocument& out);
/** Whole file into a new NUL-terminated PSRAM buffer (caller heap_caps_free); nullptr if missing or too large. */
uint8_t* loadFile(fs::FS& fs, const char* path, size_t maxBytes, size_t& n);
uint16_t present();     // bit i = FaceImagePolicy::kFaces[i] has an image
uint32_t revision();    // changes whenever an image is installed or removed
void status(JsonDocument& out);
int handle(JsonVariantConst in, JsonDocument& out);
/** Decodes face i into a full-screen sprite (black borders); false if missing, invalid or out of memory. */
bool draw(int i, M5Canvas& sprite);
}
