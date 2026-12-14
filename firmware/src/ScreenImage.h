#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <M5GFX.h>
namespace ScreenImage {
bool showJpeg(const uint8_t* bytes, size_t size);
bool showInformation(JsonVariantConst content);
bool active();
bool hasPanel();
uint32_t panelKey();  // v120: changes whenever the panel content/page changes (0 = no panel)
void drawPanel(M5Canvas& canvas);
void clear();
bool drawApp(M5Canvas& canvas);
}
