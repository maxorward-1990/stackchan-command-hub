#pragma once
// v112 (task 28): /api/wake. GET lists the models in LittleFS /wake; POST
//   {"action":"put","name":"hey_michael","file":"model"|"manifest","total":N,"offset":O,"data":"<base64 <=4096>"}
//   {"action":"delete","name":"hey_michael"}
// Chunks continue exactly where the stored part ends (409 + expected_offset otherwise); a complete part is
// validated (TFL3 flatbuffer / ESPHome manifest bounds) before it replaces the live file.
#include <ArduinoJson.h>

namespace MicroWake {
void list(JsonDocument& out);
int handle(JsonVariantConst in, JsonDocument& out);
}
