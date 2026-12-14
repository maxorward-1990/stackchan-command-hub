#include "TouchMenu.h"
#include "EmotionController.h"
#include "FaceOverlay.h"

#include <M5StackChan.h>
#include <M5Unified.h>
#include "ScreenImage.h"
#include "PerfMonitor.h"
#include "Personality.h"
#include "FaceImages.h"
#include "FaceImagePolicy.h"
#include "FaceDiffPolicy.h"
#include <esp_heap_caps.h>
#include <cstring>

namespace {
constexpr uint8_t kLedCount = 12;
constexpr uint32_t kFrameIntervalMs = 35;  // ~28 FPS for LEDs; smooth, but light on CPU/audio.
constexpr uint32_t kFaceIntervalMs = 90;   // ~11 FPS for idle LCD; avoid stealing time from audio.
constexpr uint32_t kSpeakingFaceIntervalMs = PerfPolicy::speakingFrameMs; // ~11 FPS leaves more time for streaming.

String lowerTrimmed(String s) {
  s.trim();
  s.toLowerCase();
  return s;
}

// v106: the procedural face is pushed only where it changed since the last push. A full 320x240 push took
// ~45 ms of every ~70-100 ms main-loop pass (2026-12-02 [WAKE] health steps_ms), while most frames change a few
// small areas (pupils, Zz, mouth). The copy is invalid after anything else drew on the LCD.
uint8_t* g_face_copy = nullptr;
bool g_face_copy_valid = false;
bool g_face_copy_failed = false;

template <typename Display>
void pushChangedFace(M5Canvas& canvas, Display& display) {
  const int w = canvas.width(), h = canvas.height();
  const auto* cur = static_cast<const uint8_t*>(canvas.getBuffer());
  const size_t bytes = static_cast<size_t>(w) * h;
  if (!g_face_copy && !g_face_copy_failed && cur && canvas.getColorDepth() == 8) {
    g_face_copy = static_cast<uint8_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!g_face_copy) { g_face_copy_failed = true; Serial.println("Emotion: face diff copy unavailable; full pushes"); }
  }
  if (!g_face_copy || !cur || !g_face_copy_valid) {
    canvas.pushSprite(&display, 0, 0);
    if (g_face_copy && cur) { memcpy(g_face_copy, cur, bytes); g_face_copy_valid = true; }
    return;
  }
  FaceDiffPolicy::Rect r;
  if (!FaceDiffPolicy::dirtyRect(cur, g_face_copy, w, h, r)) return;  // identical frame: nothing to send
  display.setClipRect(r.x0, r.y0, r.x1 - r.x0 + 1, r.y1 - r.y0 + 1);
  canvas.pushSprite(&display, 0, 0);
  display.clearClipRect();
  for (int y = r.y0; y <= r.y1; ++y) memcpy(g_face_copy + static_cast<size_t>(y) * w, cur + static_cast<size_t>(y) * w, w);
}

int triWave(uint16_t phase, int amplitude) {
  uint8_t p = phase & 0xFF;
  int v = p < 128 ? p : 255 - p;
  return ((v * 2 * amplitude) / 255) - amplitude;
}
}  // namespace

void EmotionController::invalidateFaceCopy() { g_face_copy_valid = false; }

void EmotionController::begin() {
  setEmotion("neutral");
}

bool EmotionController::setEmotion(const String& emotion) {
  mouthPaused_ = false;  // v116: every face change starts with a moving mouth again
  String normalized;
  Mode next = parseMode(emotion, normalized);
  Mode previous = mode_;
  mode_ = next;
  current_ = normalized;
  frame_ = 0;
  lastFrameMs_ = 0;
  lastFaceMs_ = 0;
  imageDirty_ = true;
  sleepStartedMs_ = (mode_ == Mode::Sleep) ? millis() : 0;
  if (previous == Mode::Sleep && mode_ != Mode::Sleep) {
    restoreSleepDisplay();
  }
  applyBrightness();
  drawLabel();
  loop();  // Render first LED frame immediately.
  Serial.printf("Emotion: %s\n", current_.c_str());
  return true;
}

bool EmotionController::setLedOverride(const String& mode, uint8_t r, uint8_t g, uint8_t b) {
  LedOverride m;
  if (mode == "auto") m = LedOverride::Auto;
  else if (mode == "solid") m = LedOverride::Solid;
  else if (mode == "off") m = LedOverride::Off;
  else if (mode == "rainbow") m = LedOverride::Rainbow;
  else if (mode == "pulse") m = LedOverride::Pulse;
  else return false;
  ledOverride_ = m; overR_ = r; overG_ = g; overB_ = b; lastOverrideMs_ = 0;
  return true;
}

const char* EmotionController::ledOverrideName() const {
  switch (ledOverride_) {
    case LedOverride::Solid: return "solid";
    case LedOverride::Off: return "off";
    case LedOverride::Rainbow: return "rainbow";
    case LedOverride::Pulse: return "pulse";
    default: return "auto";
  }
}

void EmotionController::renderLedOverride(uint32_t now) {
  if (now - lastOverrideMs_ < 40) return;
  lastOverrideMs_ = now;
  applyingOverride_ = true;
  uint16_t t = static_cast<uint16_t>(now / 8);
  for (uint8_t i = 0; i < kLedCount; ++i) {
    uint8_t r = 0, g = 0, b = 0;
    if (ledOverride_ == LedOverride::Solid) { r = overR_; g = overG_; b = overB_; }
    else if (ledOverride_ == LedOverride::Rainbow) hsvToRgb(static_cast<uint8_t>(t + i * 21), 230, 120, r, g, b);
    else if (ledOverride_ == LedOverride::Pulse) {
      uint8_t k = wave8(t * 2, 20, 255);
      r = scale8(overR_, k); g = scale8(overG_, k); b = scale8(overB_, k);
    }
    setLed(i, r, g, b);
  }
  refresh();
  applyingOverride_ = false;
}

void EmotionController::loop() {
  uint32_t now = millis();
  if (ledOverride_ != LedOverride::Auto) renderLedOverride(now);
  if (mode_ == Mode::Sleep && sleepStartedMs_ == 0) sleepStartedMs_ = now;
  if (mode_ != Mode::Sleep && sleepDisplayOff_) restoreSleepDisplay();

  bool externalPower = externalPowerPresent();
  if (mode_ == Mode::Sleep && !sleepDisplayOff_ && sleepVisualOffDue()) {
    enterSleepDisplayOff(externalPower);
  }

  uint32_t faceInterval = (mode_ == Mode::Speaking || talkOverlay_) ? kSpeakingFaceIntervalMs : kFaceIntervalMs;
  if (!sleepDisplayOff_ && (lastFaceMs_ == 0 || now - lastFaceMs_ >= faceInterval)) {
    lastFaceMs_ = now;
    PerfMonitor::Scope timing(PerfMonitor::Lcd);
    renderFace();
  }
  if (lastFrameMs_ != 0 && now - lastFrameMs_ < kFrameIntervalMs) return;
  lastFrameMs_ = now;
  ++frame_;

  {
    const auto& led = Personality::get().led[personalityState()];
    if (led.kind != PersonalityPolicy::LedKind::Default && ledOverride_ == LedOverride::Auto &&
        !(mode_ == Mode::Sleep && sleepDisplayOff_ && !externalPower)) {
      uint8_t r = (led.rgb >> 16) & 0xFF, g = (led.rgb >> 8) & 0xFF, b = led.rgb & 0xFF;
      if (led.kind == PersonalityPolicy::LedKind::Off) r = g = b = 0;
      else if (led.kind == PersonalityPolicy::LedKind::Pulse) {
        uint8_t k = wave8(frame_ * 6, 20, 255); r = scale8(r, k); g = scale8(g, k); b = scale8(b, k);
      }
      setAll(r, g, b);
      refresh();
      return;
    }
  }
  switch (mode_) {
    case Mode::Neutral:   renderNeutral(); break;
    case Mode::Listening: renderListening(); break;
    case Mode::Speaking:  renderSpeaking(); break;
    case Mode::Thinking:  renderThinking(); break;
    case Mode::Looking:   renderLooking(); break;
    case Mode::Happy:     renderHappy(); break;
    case Mode::Angry:     renderAngry(); break;
    case Mode::Found:     renderFound(); break;
    case Mode::Error:     renderError(); break;
    case Mode::Sleep:
      if (sleepDisplayOff_ && !externalPower) setAll(0, 0, 0);
      else renderSleep();
      break;
  }
  refresh();
}

EmotionController::Mode EmotionController::parseMode(const String& emotion, String& normalized) {
  String e = lowerTrimmed(emotion);
  if (e == "listen" || e == "listening") { normalized = "listening"; return Mode::Listening; }
  if (e == "speak" || e == "speaking" || e == "talking") { normalized = "speaking"; return Mode::Speaking; }
  if (e == "think" || e == "thinking") { normalized = "thinking"; return Mode::Thinking; }
  if (e == "look" || e == "looking" || e == "seeing" || e == "camera") { normalized = "looking"; return Mode::Looking; }
  if (e == "happy" || e == "joy" || e == "smile") { normalized = "happy"; return Mode::Happy; }
  if (e == "angry" || e == "mad") { normalized = "angry"; return Mode::Angry; }
  if (e == "found" || e == "success") { normalized = "found"; return Mode::Found; }
  if (e == "error" || e == "confused") { normalized = "error"; return Mode::Error; }
  if (e == "sleep" || e == "sleeping") { normalized = "sleep"; return Mode::Sleep; }
  normalized = "neutral";
  return Mode::Neutral;
}

uint8_t EmotionController::personalityState() const {
  using namespace PersonalityPolicy;
  switch (mode_) {
    case Mode::Listening: return Listening;
    case Mode::Thinking: case Mode::Looking: return Thinking;
    case Mode::Speaking: return Speaking;
    case Mode::Happy: case Mode::Found: return Happy;
    case Mode::Angry: case Mode::Error: return Angry;
    case Mode::Sleep: return Sleep;
    default: return PersonalityPolicy::Neutral;
  }
}

void EmotionController::applyBrightness() {
  if (sleepDisplayOff_) return;
  const auto& p = Personality::get();
  M5StackChan.Display().setBrightness(mode_ == Mode::Sleep ? p.sleepBrightness : p.awakeBrightness);
}

void EmotionController::hsvToRgb(uint8_t h, uint8_t s, uint8_t v, uint8_t& r, uint8_t& g, uint8_t& b) {
  uint8_t region = h / 43;
  uint8_t remainder = (h - (region * 43)) * 6;
  uint8_t p = (v * (255 - s)) >> 8;
  uint8_t q = (v * (255 - ((s * remainder) >> 8))) >> 8;
  uint8_t t = (v * (255 - ((s * (255 - remainder)) >> 8))) >> 8;

  switch (region) {
    default:
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    case 5: r = v; g = p; b = q; break;
  }
}

uint8_t EmotionController::wave8(uint16_t x, uint8_t minValue, uint8_t maxValue) {
  uint8_t phase = x & 0xFF;
  uint8_t tri = phase < 128 ? phase * 2 : (255 - phase) * 2;
  return minValue + ((uint16_t)(maxValue - minValue) * tri) / 255;
}

uint8_t EmotionController::scale8(uint8_t value, uint8_t scale) {
  return ((uint16_t)value * scale) / 255;
}

bool EmotionController::externalPowerPresent() {
  int16_t vbus = M5.Power.getVBUSVoltage();
  if (vbus > 4200) return true;
  return M5.Power.isCharging() == m5::Power_Class::is_charging;
}

bool EmotionController::sleepVisualOffDue() const {
  return mode_ == Mode::Sleep && sleepStartedMs_ != 0 && PersonalityPolicy::screenOffDue(Personality::get(), millis() - sleepStartedMs_);
}

void EmotionController::enterSleepDisplayOff(bool externalPower) {
  if (sleepDisplayOff_) return;
  auto& display = M5StackChan.Display();
  savedDisplayBrightness_ = display.getBrightness();
  display.fillScreen(TFT_BLACK);
  display.sleep();
  invalidateFaceCopy();
  sleepDisplayOff_ = true;
  // On USB/external power keep a tiny heartbeat in the external LEDs. On battery,
  // go visually dark after the same timeout to avoid wasting power.
  if (!externalPower) setAll(0, 0, 0);
  refresh();
  Serial.printf("Emotion: sleep display off, external_power=%s\n", externalPower ? "yes" : "no");
}

void EmotionController::restoreSleepDisplay() {
  if (!sleepDisplayOff_) return;
  auto& display = M5StackChan.Display();
  display.wakeup();
  display.setBrightness(Personality::get().awakeBrightness);
  invalidateFaceCopy();
  sleepDisplayOff_ = false;
  lastFaceMs_ = 0;
  imageDirty_ = true;
  Serial.println("Emotion: sleep display restored");
}

void EmotionController::setLed(uint8_t index, uint8_t r, uint8_t g, uint8_t b) {
  if (index >= kLedCount) return;
  if (ledOverride_ != LedOverride::Auto && !applyingOverride_) return;
  M5StackChan.setRgbColor(index, r, g, b);
}

void EmotionController::setAll(uint8_t r, uint8_t g, uint8_t b) {
  for (uint8_t i = 0; i < kLedCount; ++i) setLed(i, r, g, b);
}

void EmotionController::refresh() {
  M5StackChan.refreshRgb();
}

void EmotionController::drawLabel() {
  renderFace();
}

// v103: the owner's image for this emotion instead of the drawn face. The decoded image stays in a 16-bit
// PSRAM sprite; it is pushed straight to the LCD once, or composed with panel/overlay in the face canvas.
bool EmotionController::renderImageFace(M5Canvas& canvas, int image) {
  auto& display = M5StackChan.Display();
  invalidateFaceCopy();  // v106: image faces push without the diff copy
  static M5Canvas* pic = nullptr;
  static int picIndex = -1, failedIndex = -1;
  static uint32_t picRev = 0, failedRev = 0;
  const uint32_t rev = FaceImages::revision();
  if (failedIndex == image && failedRev == rev) return false;
  if (!pic) {
    pic = new M5Canvas(&display);
    pic->setPsram(true);
    pic->setColorDepth(16);
    if (!pic->createSprite(display.width(), display.height())) {
      delete pic; pic = nullptr; failedIndex = image; failedRev = rev;
      Serial.println("[FACE] image sprite allocation failed");
      return false;
    }
  }
  if (picIndex != image || picRev != rev) {
    if (!FaceImages::draw(image, *pic)) { picIndex = -1; failedIndex = image; failedRev = rev; return false; }
    picIndex = image; picRev = rev; imageDirty_ = true;
  }
  if (ScreenImage::hasPanel() || FaceOverlay::active()) {
    // v120 (F3): compose and push only when image, panel or overlay changed (was every face tick: lcd 55 ms).
    static int composedImage = -1;
    static uint32_t composedRev = 0, composedPanel = 0, composedOverlay = 0;
    const uint32_t panelKey = ScreenImage::panelKey(), overlayKey = FaceOverlay::key();
    if (!imageDirty_ && imageShown_ == -2 && composedImage == image && composedRev == rev && composedPanel == panelKey &&
        composedOverlay == overlayKey) return true;
    composedImage = image; composedRev = rev; composedPanel = panelKey; composedOverlay = overlayKey;
    pic->pushSprite(&canvas, 0, 0);
    ScreenImage::drawPanel(canvas);
    FaceOverlay::draw(canvas);
    canvas.pushSprite(&display, 0, 0);
    imageShown_ = -2;  // composed frame on the LCD (the plain path below pushes again when the panel goes)
    imageDirty_ = false;
    return true;
  }
  if (imageShown_ != image || imageDirty_) { pic->pushSprite(&display, 0, 0); imageShown_ = image; imageDirty_ = false; }
  return true;
}

void EmotionController::renderFace() {
  if (ScreenImage::active() || TouchMenu::active()) { imageDirty_ = true; invalidateFaceCopy(); return; }
  auto& display = M5StackChan.Display();
  static M5Canvas canvas(&display);
  static bool canvasReady = false;
  if (!canvasReady) {
    canvas.setColorDepth(8);
    canvasReady = canvas.createSprite(display.width(), display.height()) != nullptr;
    if (!canvasReady) {
      Serial.println("Emotion: face canvas allocation failed");
      return;
    }
  }

  if (ScreenImage::drawApp(canvas)) { canvas.pushSprite(&display, 0, 0); imageDirty_ = true; invalidateFaceCopy(); return; }
  {
    const int image = FaceImagePolicy::shown(FaceImages::present(), FaceImagePolicy::index(current_.c_str()));
    if (image >= 0 && renderImageFace(canvas, image)) return;
    imageShown_ = -1;
  }
  auto& d = canvas;
  const int w = display.width();
  const int h = display.height();
  const int cx = w / 2;
  const int cy = (ScreenImage::hasPanel() ? h - 70 : h) / 2;
  d.fillSprite(TFT_BLACK);

  uint16_t eyeColor = TFT_CYAN;
  uint16_t accent = TFT_DARKCYAN;
  bool closed = false;
  int pupilDx = triWave(frame_ * 3, 4);
  int pupilDy = 0;
  int mouthW = 76;
  int mouthH = 8;
  int mouthY = cy + 44;
  bool smile = false;
  bool frown = false;
  bool talking = false;
  uint8_t talkShape = 0;

  switch (mode_) {
    case Mode::Listening:
      eyeColor = TFT_SKYBLUE;
      accent = TFT_BLUE;
      pupilDx = triWave(frame_ * 6, 10);
      mouthW = 44;
      mouthH = 5;
      break;
    case Mode::Speaking:
      eyeColor = TFT_GREENYELLOW;
      accent = TFT_GREEN;
      talking = !mouthPaused_;
      // Advance viseme shapes faster than the LCD redraw cadence. This makes
      // the mouth feel closer to speech speed without increasing display load
      // (28ms redraw cadence previously caused audible voice stutter).
      talkShape = (frame_ * 2) % 8;
      mouthW = 56 + ((talkShape % 3) * 14);
      mouthH = 10 + (uint8_t)wave8(frame_ * 46, 4, 34);
      pupilDx = triWave(frame_ * 8, 7);
      pupilDy = triWave(frame_ * 5, 3);
      break;
    case Mode::Thinking:
      eyeColor = TFT_YELLOW;
      accent = TFT_ORANGE;
      pupilDx = triWave(frame_ * 4, 14);
      pupilDy = triWave(frame_ * 2, 4);
      mouthW = 34;
      mouthH = 5;
      mouthY = cy + 48;
      break;
    case Mode::Looking:
      // Vision/camera state: big attentive eyes, no head motion.
      eyeColor = TFT_CYAN;
      accent = TFT_BLUE;
      pupilDx = triWave(frame_ * 5, 16);
      pupilDy = triWave(frame_ * 3, 5);
      mouthW = 30;
      mouthH = 4;
      mouthY = cy + 50;
      break;
    case Mode::Happy:
    case Mode::Found:
      eyeColor = TFT_YELLOW;
      accent = TFT_ORANGE;
      smile = true;
      mouthW = 92;
      mouthH = 8;
      break;
    case Mode::Angry:
      eyeColor = TFT_RED;
      accent = TFT_ORANGE;
      frown = true;
      mouthW = 72;
      mouthH = 6;
      break;
    case Mode::Error:
      eyeColor = TFT_RED;
      accent = TFT_RED;
      frown = true;
      mouthW = 56;
      mouthH = 6;
      break;
    case Mode::Sleep:
      eyeColor = TFT_DARKGREY;
      accent = TFT_NAVY;
      closed = true;
      mouthW = 40;
      mouthH = 4;
      break;
    case Mode::Neutral:
    default:
      // Occasional soft blink in idle.
      closed = ((frame_ / 55) % 18) == 0;
      break;
  }

  {
    uint32_t custom = Personality::get().eye[personalityState()];
    if (custom != PersonalityPolicy::kNoColor) eyeColor = PersonalityPolicy::rgb565(custom);
  }
  // Subtle cheek/accent dots.
  if (Personality::get().cheeks) {
    d.fillCircle(cx - 92, cy + 22, 5, accent);
    d.fillCircle(cx + 92, cy + 22, 5, accent);
  }

  const int lx = cx - 58;
  const int rx = cx + 58;
  const int ey = cy - 26;
  if (closed) {
    d.fillRect(lx - 24, ey - 2, 48, 5, eyeColor);
    d.fillRect(rx - 24, ey - 2, 48, 5, eyeColor);
  } else {
    // Camera/looking mode should be visibly different: wider "aperture" eyes
    // make it obvious that StackChan is looking, while servo/head stays still.
    const int eyeR = (mode_ == Mode::Looking) ? 34 : 25;
    const int pupilR = (mode_ == Mode::Looking) ? 12 : 10;
    d.fillCircle(lx, ey, eyeR, eyeColor);
    d.fillCircle(rx, ey, eyeR, eyeColor);
    d.fillCircle(lx + pupilDx, ey + pupilDy, pupilR, TFT_BLACK);
    d.fillCircle(rx + pupilDx, ey + pupilDy, pupilR, TFT_BLACK);
  }

  if (Personality::get().eyebrows && (mode_ == Mode::Angry || mode_ == Mode::Error)) {
    d.drawLine(lx - 28, ey - 36, lx + 18, ey - 24, accent);
    d.drawLine(rx - 18, ey - 24, rx + 28, ey - 36, accent);
  } else if (Personality::get().eyebrows && (mode_ == Mode::Thinking || mode_ == Mode::Looking)) {
    d.drawLine(lx - 22, ey - 34, lx + 18, ey - 38, accent);
    d.drawLine(rx - 18, ey - 38, rx + 22, ey - 34, accent);
  }
  if (mode_ == Mode::Listening) {
    // v19: listening must look clearly different from neutral for the whole
    // time the mic is open: raised brows plus pulsing "sound rings" by the ears.
    if (Personality::get().eyebrows) {
      d.fillRect(lx - 20, ey - 44, 40, 5, accent);
      d.fillRect(rx - 20, ey - 44, 40, 5, accent);
    }
    int pulse = triWave(frame_ * 4, 6);
    for (int r = 0; Personality::get().listeningWaves && r < 3; ++r) {
      int rad = 10 + r * 9 + pulse;
      d.drawCircle(cx - 132, cy + 20, rad, eyeColor);
      d.drawCircle(cx + 132, cy + 20, rad, eyeColor);
    }
  }

  if (talkOverlay_ && !talking && !mouthPaused_ && mode_ != Mode::Sleep) {
    talking = true;
    talkShape = (frame_ * 2) % 8;
  }
  if (talking) {
    // Viseme-ish talking mouth: vary width/height and leave a dark inner mouth,
    // so speech is visually obvious rather than a single static open blob.
    const int openH[] = {8, 28, 14, 36, 10, 24, 18, 32};
    const int openW[] = {46, 70, 88, 58, 42, 82, 64, 74};
    int ow = openW[talkShape];
    int oh = openH[talkShape];
    int y = mouthY + triWave(frame_ * 22, 3);
    d.fillRoundRect(cx - ow / 2 - 6, y - oh / 2 - 5, ow + 12, oh + 10, 12, accent);
    d.fillRoundRect(cx - ow / 2, y - oh / 2, ow, oh, 9, TFT_BLACK);
    if (oh > 22) {
      d.fillRect(cx - ow / 2 + 10, y - oh / 2 + 3, ow - 20, 4, TFT_WHITE);
    }
    if ((talkShape % 4) == 1) {
      d.fillCircle(cx, y + oh / 2 - 5, min(14, oh / 3), TFT_RED);
    }
  } else if (smile) {
    d.fillRect(cx - mouthW / 2, mouthY, mouthW, mouthH, eyeColor);
    d.fillCircle(cx - mouthW / 2, mouthY, mouthH, TFT_BLACK);
    d.fillCircle(cx + mouthW / 2, mouthY, mouthH, TFT_BLACK);
    d.fillCircle(cx, mouthY - 10, 34, TFT_BLACK);
  } else if (frown) {
    d.fillRect(cx - mouthW / 2, mouthY, mouthW, mouthH, eyeColor);
    d.fillCircle(cx, mouthY + 15, 36, TFT_BLACK);
  } else {
    d.fillRect(cx - mouthW / 2, mouthY - mouthH / 2, mouthW, mouthH, eyeColor);
    d.fillCircle(cx - mouthW / 2, mouthY, mouthH / 2, eyeColor);
    d.fillCircle(cx + mouthW / 2, mouthY, mouthH / 2, eyeColor);
  }

  if (mode_ == Mode::Sleep) {
    d.setTextSize(2);
    d.setTextColor(TFT_DARKCYAN);
    d.setCursor(cx + 78, cy - 64);
    d.print("Zz");
  }

  if (Personality::get().statusText && (mode_ == Mode::Thinking || mode_ == Mode::Listening || mode_ == Mode::Speaking)) {
    d.setFont(&fonts::efontJA_16); d.setTextSize(1); d.setTextColor(eyeColor, TFT_BLACK);
    const char* status = mode_ == Mode::Listening ? "LYSSNAR" : mode_ == Mode::Speaking ? "SVARAR" : "VÄNTA...";
    d.setCursor((w-d.textWidth(status))/2, 2); d.print(status);
    if (mode_ == Mode::Thinking) {
      for (int i = 0; i < 3; ++i) d.fillCircle(cx-12+i*12, 26, (frame_/5)%3 == i ? 3 : 1, accent);
    }
  }
  ScreenImage::drawPanel(canvas);
  FaceOverlay::draw(canvas);  // v88 app overlay (heart, text …)
  pushChangedFace(canvas, display);
}

void EmotionController::renderNeutral() {
  uint8_t v = wave8(frame_ * 2, 4, 18);
  setAll(0, 0, v);
}

void EmotionController::renderListening() {
  uint8_t v = wave8(frame_ * 3, 10, 55);
  setAll(0, scale8(80, v), v);
}

void EmotionController::renderSpeaking() {
  uint8_t v = wave8(frame_ * 10, 25, 95);
  for (uint8_t i = 0; i < kLedCount; ++i) {
    uint8_t local = (i % 2 == 0) ? v : scale8(v, 120);
    setLed(i, scale8(60, local), local, scale8(120, local));
  }
}

void EmotionController::renderThinking() {
  uint8_t head = (frame_ / 2) % kLedCount;
  for (uint8_t i = 0; i < kLedCount; ++i) {
    uint8_t dist = (i + kLedCount - head) % kLedCount;
    uint8_t v = 2;
    if (dist == 0) v = 95;
    else if (dist == 1 || dist == kLedCount - 1) v = 42;
    else if (dist == 2 || dist == kLedCount - 2) v = 14;
    setLed(i, 0, scale8(120, v), v);
  }
}

void EmotionController::renderLooking() {
  // Camera assist light: bright neutral-white LEDs to signal capture/analyze and
  // add a little illumination. No servo/head motion is triggered from this state.
  uint8_t pulse = wave8(frame_ * 4, 120, 210);
  uint8_t sweep = (frame_ / 3) % kLedCount;
  for (uint8_t i = 0; i < kLedCount; ++i) {
    uint8_t v = pulse;
    if (i == sweep || i == (sweep + kLedCount / 2) % kLedCount) v = 245;
    setLed(i, v, v, v);
  }
}

void EmotionController::renderHappy() {
  uint8_t baseHue = frame_ * 3;
  for (uint8_t i = 0; i < kLedCount; ++i) {
    uint8_t r, g, b;
    hsvToRgb(baseHue + i * 21, 230, 85, r, g, b);
    setLed(i, r, g, b);
  }
}

void EmotionController::renderAngry() {
  uint8_t v = wave8(frame_ * 9, 25, 110);
  for (uint8_t i = 0; i < kLedCount; ++i) {
    uint8_t local = (i == ((frame_ / 3) % kLedCount)) ? 130 : v;
    setLed(i, local, 0, 0);
  }
}

void EmotionController::renderFound() {
  uint8_t v = wave8(frame_ * 8, 25, 120);
  for (uint8_t i = 0; i < kLedCount; ++i) {
    if ((i + frame_ / 4) % 3 == 0) setLed(i, v, scale8(220, v), 0);
    else setLed(i, scale8(30, v), scale8(70, v), 0);
  }
}

void EmotionController::renderError() {
  bool on = ((frame_ / 8) % 2) == 0;
  setAll(on ? 110 : 0, on ? 12 : 0, 0);
}

void EmotionController::renderSleep() {
  uint8_t v = wave8(frame_, 0, 14);
  setAll(0, 0, v);
}
