#pragma once
// v109: personality profiles stored on the robot (rules in ProfilePolicy.h): SD card /profiles when a card was
// present at boot, else LittleFS. /api/profiles: GET = list; POST {"action": "list" | "get" {id} | "put" {id,offset,
// total,data} | "delete" {id} | "apply" {id} | "face" {id,emotion,offset,total,data} | "face_delete" {id,emotion|all}
// | "face_get" {id,emotion,offset}}. Applying sets prompts, reactions, look and face images at once.
// Only the main loop calls these (HTTP, USB, BLE, touch menu and Gemini tools are all served there).
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <functional>

namespace Profiles {
struct Hooks {
  std::function<bool(const String& system, const String& persona)> prompts;  // save + hand to Gemini
  std::function<void()> applied;                                              // redraw face, brightness
};
/** store = SD or LittleFS for the profiles; settings = LittleFS for the active id. */
void begin(fs::FS& store, bool onSd, fs::FS& settings);
void setHooks(const Hooks& hooks);
int count();
String name(int i);
int activeIndex();             // -1 when none
/** "" when applied; otherwise a short Swedish reason (menu/voice). */
String applyIndex(int i, const char* source);
/** Called before a legacy /api/faces write: faces go back to /faces and no profile is active. */
void detach();
int handle(JsonVariantConst in, JsonDocument& out);
void list(JsonDocument& out);
// Gemini tool switch_profile (declared when the robot holds at least two profiles).
bool toolDeclared();
String toolDescription();
int toolCall(JsonVariantConst args, JsonDocument& out);
}
