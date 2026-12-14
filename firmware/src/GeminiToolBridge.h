#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include "ToolGatewayClient.h"
#include "EmotionController.h"
#include "ServoGestureController.h"
#include "CameraCapture.h"

class GeminiLiveProbe;
class MemoryStore;

// Bridges Gemini function calls to local robot handlers or the LAN Tool/MCP Gateway.
// This is intentionally small: the gateway does MCP discovery/auth/schema filtering.
class GeminiToolBridge {
 public:
  enum class LocalStatus {
    NotHandled,
    Handled,
    Error,
  };

  GeminiToolBridge(ToolGatewayClient& gateway, EmotionController& emotion,
                   ServoGestureController& servoGestures, CameraCapture& camera)
      : gateway_(gateway), emotion_(emotion), servoGestures_(servoGestures), camera_(camera) {}

  void setGemini(GeminiLiveProbe* gemini) { gemini_ = gemini; }
  void setMemoryStore(MemoryStore* memory) { memory_ = memory; }
  bool motionActive() const;
  // v120 (F6): motionActive() for reaction timing; first ends a still final hold early (tailHoldDone).
  bool reactionMotionBusy();
  void stopMotion() { servoGestures_.stop(); }
  void returnHeadToNeutral() { lifted_ = false; servoGestures_.returnToNeutral(); }
  // v92 reactions: start one ReactionPolicy gesture now (caller checks mic/motor); Lift raises the head
  // from the current anchor and settleLift() returns it there exactly.
  bool reactionMotion(uint8_t gesture);
  bool settleLift();  // true when it started a motion

  String functionDeclarationsJson();
  String handleFunctionCall(const String& name, const JsonVariantConst& args,
                            const String& sessionId = "");

 private:
  ToolGatewayClient& gateway_;
  EmotionController& emotion_;
  ServoGestureController& servoGestures_;
  bool lifted_ = false;
  int liftFromX_ = 0, liftFromY_ = 0;
  CameraCapture& camera_;
  GeminiLiveProbe* gemini_ = nullptr;
  MemoryStore* memory_ = nullptr;

  LocalStatus handleLocal(const String& name, const JsonVariantConst& args, JsonDocument& response);
  String errorJson(const String& code, const String& message);
};
