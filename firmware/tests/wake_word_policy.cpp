#include "../src/WakeWordPolicy.h"
#include <cassert>
using namespace WakeWordPolicy;
int main() {
  assert(!hasExternalMemory(0));
  assert(hasExternalMemory(8 * 1024 * 1024));
  Inputs idle; idle.enabled = true; idle.modelReady = true;
  assert(mayListen(idle));
  Inputs off = idle; off.enabled = false; assert(!mayListen(off));       // default off
  Inputs nomodel = idle; nomodel.modelReady = false; assert(!mayListen(nomodel));
  Inputs a = idle; a.recording = true; assert(!mayListen(a));
  a = idle; a.speaking = true; assert(!mayListen(a));
  a = idle; a.conversation = true; assert(!mayListen(a));
  a = idle; a.camera = true; assert(!mayListen(a));
  a = idle; a.menu = true; assert(!mayListen(a));
  a = idle; a.diagnostics = true; assert(!mayListen(a));
  a = idle; a.search = true; assert(!mayListen(a));
  a = idle; a.sinceConversationEndMs = 1499; assert(!mayListen(a));
  a.sinceConversationEndMs = 1500; assert(mayListen(a));
  a = idle; a.sinceFailureMs = 29999; assert(!mayListen(a));
  a.sinceFailureMs = 30000; assert(mayListen(a));
  // v97 near-miss log: once per 2 s, wrap-safe; the shadow threshold is the lowest WakeNet accepts.
  assert(nearMissLogDue(5000, 0) && !nearMissLogDue(6999, 5000) && nearMissLogDue(7000, 5000));
  assert(nearMissLogDue(1000, UINT32_MAX - 1000));
  assert(shadowFits(35000) && shadowFits(30000) && !shadowFits(29999) && !shadowFits(28000));
  // v106: the shadow is dropped when it leaves too little contiguous RAM for mic DMA; mic stall after 2 s, wrap-safe.
  assert(micHeadroomFits(17396) && micHeadroomFits(12288) && !micHeadroomFits(12287) && !micHeadroomFits(7412));
  assert(!micStalled(1999, 0) && micStalled(2000, 0) && !micStalled(500, UINT32_MAX - 1000) && micStalled(1000, UINT32_MAX - 1000));
  static_assert(kNearMissThresholdMilli < kDefaultThresholdMilli && kNearMissThresholdMilli >= 400);
}
