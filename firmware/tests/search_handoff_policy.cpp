#include "../src/SearchHandoffPolicy.h"
#include <cassert>
#include <initializer_list>
using namespace SearchHandoffPolicy;
int main() {
  Gate g;
  assert(!g.queue(0, true, false));
  assert(!g.queue(601, true, false));
  assert(!g.queue(7, false, false));
  assert(!g.queue(7, true, true));
  for (int i = 0; i < 5; ++i) {
    assert(g.queue(600, true, false));
    assert(g.active() && !g.ready());
    g.searching();
    assert(!g.result(12289) && !g.result(0));
    assert(g.result(12288));
    assert(g.ready());
    assert(!g.queue(7, true, false)); // No repeated paid/credit-consuming search in resumed answer.
    assert(!g.ready()); // Send exactly once after setupComplete.
    g.cancel();
  }
  // v97 parallel Live connect: owner switch plus internal-RAM headroom.
  assert(parallelConnect(true, 40000, 12000, 16384));
  assert(!parallelConnect(false, 200000, 100000, 100000));
  assert(!parallelConnect(true, 39999, 30000, 30000) && !parallelConnect(true, 90000, 11999, 30000));
  assert(!parallelConnect(true, 90000, 30000, 16383));  // v99: esp-aes DMA headroom
  assert(parallelAllowed(Kind::Search, 0) && !parallelAllowed(Kind::Visual, 20479) && parallelAllowed(Kind::Visual, 20480) && parallelAllowed(Kind::Visual, 23540));
  assert(!parallelAllowed(Kind::Visual, 100000, true) && parallelAllowed(Kind::Search, 0, true));
  // v99 visual handoff: chains up to maxHops, search never repeats, cancel resets.
  g.cancel();
  assert(g.queue(50, true, false, Kind::Visual) && g.kind == Kind::Visual);
  assert(!g.queue(50, true, false, Kind::Visual));  // not while waiting
  g.searching(); assert(g.result(10) && g.ready());
  assert(!g.queue(50, true, false, Kind::Search));  // no search from a resumed answer
  assert(g.queue(50, true, false, Kind::Visual)); g.searching(); assert(g.result(10) && g.ready());
  assert(g.queue(50, true, false, Kind::Visual)); g.searching(); assert(g.result(10) && g.ready());
  assert(g.hops == maxHops && !g.queue(50, true, false, Kind::Visual));
  assert(!g.queue(50, true, true, Kind::Visual));
  g.cancel(); assert(g.hops == 0 && g.kind == Kind::Search);
  assert(g.queue(7, true, false)); g.searching(); assert(g.result(10) && g.ready());
  assert(g.queue(7, true, false, Kind::Visual));  // a picture after a search answer is allowed
  g.cancel();
  for (Stage s : {Stage::Queued, Stage::Searching, Stage::Reconnecting, Stage::Answering}) {
    g.stage = s; g.cancel();
    assert(!g.active() && !g.result(100) && !g.ready()); // Late results after Stop cannot restart Live.
  }
  // v116: no repeated image search in the same chain after zero results.
  assert(blockRepeatImageSearch(true, true, true));
  assert(!blockRepeatImageSearch(false, true, true));
  assert(!blockRepeatImageSearch(true, false, true));
  assert(!blockRepeatImageSearch(true, true, false));
}