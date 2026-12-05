#pragma once
// v112 (task 28): owner-trained microWakeWord engine (TFLite Micro + micro speech frontend), the alternative to
// WakeNet that WakeWord.cpp uses when personality "wake_model" names a model in LittleFS /wake. Rules in the pure,
// tested MicroWakePolicy.h. Only WakeWord.cpp drives the engine (main loop); the API part is in MicroWakeApi.h.
// This header stays free of TFLite/Arduino types so WakeWord.cpp's host tests can link a stub.
#include <cstddef>
#include <cstdint>

namespace fs { class FS; }

namespace MicroWake {
void begin(fs::FS& storage);
// Model files present and valid (model bytes cached in PSRAM). Cheap after the first call per name/revision.
bool ready(const char* name);
// Builds frontend + interpreter for an idle listening period; false on any allocation/model error (logged).
bool create(const char* name, uint16_t cutoffOverrideMilli);
void destroy();  // idempotent; frees frontend (internal RAM) and arenas (PSRAM)
bool created();
struct Result { bool detected = false, nearMiss = false; uint8_t avg = 0, max = 0; };
Result feed(const int16_t* pcm, size_t samples);
const char* word();         // manifest "wake_word" of the ready model ("" when none)
uint8_t cutoff();           // applied cutoff (0-255) of the created model
uint32_t revision();        // bumped when model files change (WakeWord reloads)
}
