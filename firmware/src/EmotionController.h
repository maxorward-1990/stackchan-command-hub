#pragma once

#include <Arduino.h>
#include <M5GFX.h>

// Non-blocking robot-side emotion/effect preset controller.
// Gemini should call high-level emotion names; this controller owns smooth LED effects.
class EmotionController {
 public:
  void begin();
  bool setEmotion(const String& emotion);
  const String& currentEmotion() const { return current_; }
  void loop();
  // Manual LED override from Command Hub; "auto" hands LEDs back to emotions.
  bool setLedOverride(const String& mode, uint8_t r, uint8_t g, uint8_t b);
  const char* ledOverrideName() const;
  /** v123 offline listening sign, LEDs only (no face draw): lit > 0 = that many LEDs, lit < 0 = only LED -1-lit; 0 = off. */
  void listeningRing(int lit);
  void forceRedraw() { lastFaceMs_ = 0; imageDirty_ = true; invalidateFaceCopy(); renderFace(); }
  // v106: call after drawing on the LCD outside the face renderer, so the next face frame is pushed whole.
  static void invalidateFaceCopy();
  // v91: keep the talking mouth (and its frame rate) under an emotion shown while the robot speaks.
  void setTalkOverlay(bool on) { if (talkOverlay_ != on) { talkOverlay_ = on; lastFaceMs_ = 0; } }
  // v116: the mouth rests while speech audio has run out (playback underrun), so it never moves silently.
  void setMouthPaused(bool on) { if (mouthPaused_ != on) { mouthPaused_ = on; lastFaceMs_ = 0; } }
  // v46: re-apply saved personality (brightness/LED/eyes) right after it changes.
  void applyPersonality() { applyBrightness(); forceRedraw(); }

 private:
  enum class LedOverride { Auto, Solid, Off, Rainbow, Pulse };
  LedOverride ledOverride_ = LedOverride::Auto;
  uint8_t overR_ = 0, overG_ = 0, overB_ = 0;
  bool applyingOverride_ = false;
  uint32_t lastOverrideMs_ = 0;
  void renderLedOverride(uint32_t now);
  uint8_t personalityState() const;
  void applyBrightness();
  enum class Mode {
    Neutral,
    Listening,
    Speaking,
    Thinking,
    Looking,
    Happy,
    Angry,
    Found,
    Error,
    Sleep,
  };

  Mode mode_ = Mode::Neutral;
  String current_ = "neutral";
  uint32_t lastFrameMs_ = 0;
  uint32_t lastFaceMs_ = 0;
  uint32_t sleepStartedMs_ = 0;
  uint16_t frame_ = 0;
  bool sleepDisplayOff_ = false;
  bool talkOverlay_ = false;
  bool mouthPaused_ = false;
  // v103: owner face image per emotion (FaceImages); pushed to the LCD only when it changes.
  bool imageDirty_ = true;
  int imageShown_ = -1;
  bool renderImageFace(M5Canvas& canvas, int image);
  uint8_t savedDisplayBrightness_ = 127;

  static Mode parseMode(const String& emotion, String& normalized);
  static void hsvToRgb(uint8_t h, uint8_t s, uint8_t v, uint8_t& r, uint8_t& g, uint8_t& b);
  static uint8_t wave8(uint16_t x, uint8_t minValue, uint8_t maxValue);
  static uint8_t scale8(uint8_t value, uint8_t scale);
  static bool externalPowerPresent();
  bool sleepVisualOffDue() const;
  void enterSleepDisplayOff(bool externalPower);
  void restoreSleepDisplay();
  void setLed(uint8_t index, uint8_t r, uint8_t g, uint8_t b);
  void setAll(uint8_t r, uint8_t g, uint8_t b);
  void refresh();
  void drawLabel();
  void renderFace();
  void renderNeutral();
  void renderListening();
  void renderSpeaking();
  void renderThinking();
  void renderLooking();
  void renderHappy();
  void renderAngry();
  void renderFound();
  void renderError();
  void renderSleep();
};
