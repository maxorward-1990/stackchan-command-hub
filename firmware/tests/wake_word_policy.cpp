#include <string>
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
  a = idle; a.sinceConversationEndMs = 499; assert(!mayListen(a));
  a.sinceConversationEndMs = 500; assert(mayListen(a));
  a = idle; a.sinceFailureMs = 29999; assert(!mayListen(a));
  a.sinceFailureMs = 30000; assert(mayListen(a));
  // v97 near-miss log: once per 2 s, wrap-safe; the shadow threshold is the lowest WakeNet accepts.
  assert(nearMissLogDue(5000, 0) && !nearMissLogDue(6999, 5000) && nearMissLogDue(7000, 5000));
  assert(nearMissLogDue(1000, UINT32_MAX - 1000));
  assert(shadowFits(35000) && shadowFits(30000) && !shadowFits(29999) && !shadowFits(28000));
  // v106: the shadow is dropped when it leaves too little contiguous RAM for mic DMA; mic stall after 2 s, wrap-safe.
  assert(micHeadroomFits(17396) && micHeadroomFits(12288) && !micHeadroomFits(12287) && !micHeadroomFits(7412));
  assert(!micStalled(1999, 0) && micStalled(2000, 0) && !micStalled(500, UINT32_MAX - 1000) && micStalled(1000, UINT32_MAX - 1000));
  // v106 health: >= 200 ms gaps, reported at most every 30 s (wrap-safe), expected 32 ms chunks, summary filter.
  assert(!bigLoopGap(199) && bigLoopGap(200));
  assert(gapReportDue(5, 0) && !gapReportDue(29999, 1) && gapReportDue(30001, 1) && gapReportDue(100, UINT32_MAX - 29900));
  assert(expectedCaptures(3200) == 100 && expectedCaptures(31) == 0);
  assert(summaryWorthLogging(100, true) && !summaryWorthLogging(2999, false) && summaryWorthLogging(3000, false));
  static_assert(2 * kCaptureChunks * kChunkMs >= 150, "two queued captures must outlast the measured ~120 ms loop passes");
  static_assert(kNearMissThresholdMilli < kDefaultThresholdMilli && kNearMissThresholdMilli >= 400);
  {  // v121: blocked reason + watch
    Inputs in; in.enabled = true; in.modelReady = true;
    assert(mayListen(in) && std::string(blockedReason(in)).empty());
    in.dmaGuard = true; assert(!mayListen(in) && std::string(blockedReason(in)) == "dma_guard" && !expectedBlock("dma_guard"));
    in.search = true; assert(std::string(blockedReason(in)) == "search");
    in = Inputs{}; assert(std::string(blockedReason(in)) == "disabled" && expectedBlock("disabled"));
    in.enabled = true; in.modelReady = true; in.menu = true; assert(expectedBlock(blockedReason(in)));
    in.menu = false; in.touched = true; assert(!mayListen(in) && std::string(blockedReason(in)) == "touched");
    in.touched = false; in.sinceFailureMs = 100; assert(std::string(blockedReason(in)) == "failure_backoff");
    assert(!expectedBlock("diagnostics_or_motion") && !expectedBlock("") && !expectedBlock("menux"));
    BlockedWatch w;
    assert(!w.poll(1000, true) && !w.poll(60999, true) && w.poll(61000, true));
    assert(!w.poll(62000, true) && !w.poll(660999, true) && w.poll(661000, true));
    assert(w.blockedMs(661000) == 660000);
    assert(!w.poll(661100, false) && w.blockedMs(661100) == 0);
    assert(!w.poll(700000, true) && !w.poll(759999, true) && w.poll(760000, true));  // a new period reports again
  }
}
