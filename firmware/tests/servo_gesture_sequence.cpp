#include "../src/ServoGestureController.h"
#include <M5StackChan.h>
#include <cassert>
int main() {
  ServoGestureController controller;
  controller.begin();
  assert(controller.queueGesture("little_dance"));
  assert(controller.active());
  const uint32_t times[] = {0, 400, 800, 1200, 1600, 1950};
  for (uint32_t t : times) { testMillis = t; controller.loop(); }
  assert(M5StackChan.Motion.moves.size() == 6);
  assert(M5StackChan.Motion.moves[0].x == -160);
  assert(M5StackChan.Motion.moves[1].x == 160);
  assert(M5StackChan.Motion.moves[5].x == 0);
  assert(M5StackChan.Motion.moves[5].y == 120);
  testMillis = 2399; controller.loop(); assert(controller.active());
  testMillis = 2400; controller.loop(); assert(!controller.active());
  assert(controller.anchorX() == 0 && controller.anchorY() == 120);
  assert(controller.queueGesture("nod_once"));
  assert(controller.currentGesture() == "nod_yes");
  for (int i = 0; i < 6; ++i) { controller.loop(); testMillis += 300; }
  assert(!controller.active());
  assert(controller.queueGesture("look_up"));
  controller.loop(); testMillis += 740; controller.loop();
  assert(!controller.active());
  assert(controller.anchorY() == 520);
  assert(!controller.queueGesture("imaginary_gesture"));
  // Explicit session stop must leave neither the ceiling pose nor queued dance.
  controller.returnToNeutral();
  controller.loop();
  assert(M5StackChan.Motion.moves.back().x == 0);
  assert(M5StackChan.Motion.moves.back().y == 120);
  testMillis += 700; controller.loop();
  assert(controller.anchorX() == 0 && controller.anchorY() == 120);
  assert(controller.queueGesture("little_dance"));
  controller.loop();
  controller.returnToNeutral(); controller.loop();
  assert(M5StackChan.Motion.moves.back().x == 0);
  assert(M5StackChan.Motion.moves.back().y == 120);
  testMillis += 700; controller.loop(); assert(!controller.active());

  // v96: Gemini's motion is protected. An end/reaction motion waits in the follow-up slot
  // and runs only after the dance has finished; it never cuts the dance short.
  assert(controller.queueGesture("little_dance"));
  controller.protectCurrent();
  controller.loop();
  const size_t before = M5StackChan.Motion.moves.size();
  assert(controller.queueGestureAfterTool("center_head"));
  assert(controller.currentGesture() == "little_dance" && controller.hasFollowUp());
  for (int i = 0; i < 6; ++i) { testMillis += 400; controller.loop(); }
  testMillis += 500; controller.loop();  // steps have different holds: let the last one finish
  assert(M5StackChan.Motion.moves.size() == before + 5);  // the remaining dance steps all ran
  assert(controller.currentGesture() == "center_head" && !controller.hasFollowUp());
  controller.loop(); testMillis += 2000; controller.loop();
  assert(!controller.active());
  assert(controller.anchorX() == 0 && controller.anchorY() == 120);

  // Without a protected motion the same call starts at once (nothing to wait for).
  assert(controller.queueGesture("nod_yes"));
  assert(controller.queueGestureAfterTool("center_head"));
  assert(controller.currentGesture() == "center_head" && !controller.hasFollowUp());
  controller.loop(); testMillis += 2000; controller.loop();

  // An explicit stop drops a waiting follow-up as well.
  assert(controller.queueGesture("little_dance"));
  controller.protectCurrent();
  assert(controller.queueGestureAfterTool("center_head") && controller.hasFollowUp());
  controller.stop();
  assert(!controller.active() && !controller.hasFollowUp());

  // A new Gemini motion may replace the previous one (logged), and is protected in turn.
  assert(controller.queueGesture("nod_yes"));
  controller.protectCurrent();
  assert(controller.queueGesture("shake_no"));
  assert(controller.currentGesture() == "shake_no" && !controller.hasFollowUp());
}