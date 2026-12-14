#pragma once

#include <Arduino.h>

// Non-blocking StackChan head gesture controller using the production BSP angle units.
// BSP units: 10 = 1 degree; yaw X -1280..1280, pitch Y 0..900.
// Public methods only queue gestures and return immediately; loop() executes steps.
class ServoGestureController {
 public:
  struct Step {
    int x;
    int y;
    int speed;
    uint16_t holdMs;
    bool relative = false;
  };

  void begin();
  void loop();

  bool queueGesture(const String& name);
  bool queueSteps(const String& name, const Step* steps, uint8_t count);
  void stop();
  void returnToNeutral(); // cancel any remaining pose/motion, then absolute home

  // v96: a motion Gemini asked for is "protected": reaction/end-of-session motions
  // queued with *AfterTool wait in one follow-up slot instead of silently replacing it.
  void protectCurrent() { protected_ = active_; }
  bool queueGestureAfterTool(const String& name);
  bool queueStepsAfterTool(const String& name, const Step* steps, uint8_t count);
  bool hasFollowUp() const { return followCount_ > 0; }
  // v120 (F6): ends the final step's hold early when ReactionPolicy::tailHoldDone allows (runs completion now).
  bool endTailHoldIfStill(bool motorMoving);

  const String& currentGesture() const { return current_; }
  bool active() const { return active_; }
  int anchorX() const { return anchorX_; }
  int anchorY() const { return anchorY_; }

 private:

  static constexpr int kNeutralX = 0;
  static constexpr int kNeutralY = 120;
  static constexpr int kMinX = -1280;
  static constexpr int kMaxX = 1280;
  static constexpr int kMinY = 0;
  static constexpr int kMaxY = 900;
  static constexpr int kMinSpeed = 0;
  static constexpr int kMaxSpeed = 1000;
  static constexpr uint8_t kMaxSteps = 16;

  Step steps_[kMaxSteps]{};
  uint8_t stepCount_ = 0;
  uint8_t stepIndex_ = 0;
  uint32_t nextStepAt_ = 0;
  bool active_ = false;
  String current_ = "idle";
  int anchorX_ = kNeutralX;
  int anchorY_ = kNeutralY;
  bool updateAnchorOnComplete_ = false;
  int pendingAnchorX_ = kNeutralX;
  int pendingAnchorY_ = kNeutralY;
  bool protected_ = false;
  bool deferNext_ = false;
  uint32_t startedAt_ = 0;
  uint32_t lastIssueAt_ = 0;
  Step follow_[kMaxSteps]{};
  uint8_t followCount_ = 0;
  String followName_;
  bool followUpdateAnchor_ = false;

  void start(const String& name, const Step* steps, uint8_t count, bool updateAnchorOnComplete = false);
  void issueStep(const Step& step);
  static int clampInt(int value, int lo, int hi);
};
