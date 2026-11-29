#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <FS.h>
#include "ReactionPolicy.h"
// v92: owner-defined conversation reactions, persisted in /reactions.json and applied live (no reboot).
namespace Reactions {
const ReactionPolicy::Table& get();
void begin(fs::FS& fs);
// Replaces the whole table after validating every entry; saves, then applies. Returns "" or an error key.
String update(JsonVariantConst in);
void toJson(JsonObject out);
}
