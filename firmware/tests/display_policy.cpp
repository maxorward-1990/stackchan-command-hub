#include "../src/DisplayPolicy.h"
#include <cassert>
#include <limits>
int main() {
  assert(DisplayPolicy::textFits(20, 100));
  assert(!DisplayPolicy::textFits(20, 0));
  assert(!DisplayPolicy::textFits(81, 100));
  assert(!DisplayPolicy::textFits(20, 2401));
  assert(DisplayPolicy::barValue(0));
  assert(DisplayPolicy::barValue(100));
  assert(!DisplayPolicy::barValue(-1));
  assert(DisplayPolicy::barValue(101));
  assert(DisplayPolicy::barValue(980));
  assert(!DisplayPolicy::barValue(2e9));
  assert(!DisplayPolicy::barValue(std::numeric_limits<double>::infinity()));
  assert(DisplayPolicy::barScale(40) == 100 && DisplayPolicy::barPercent(100));
  assert(DisplayPolicy::barScale(980) == 980 && !DisplayPolicy::barPercent(980));
  assert(!DisplayPolicy::barValue(std::numeric_limits<double>::quiet_NaN()));
  assert(DisplayPolicy::panelHeight == 70);
  assert(DisplayPolicy::pageIndex(0, 7) == 0);
  assert(DisplayPolicy::pageIndex(4000, 7) == 1);
  assert(DisplayPolicy::pageIndex(8000, 7) == 2);
  assert(DisplayPolicy::pageIndex(12000, 7) == 0);
  // v120 (F3): the key is stable while nothing visible changes, and changes on new text, page or widget second.
  using DisplayPolicy::panelKey;
  assert(panelKey(false, 5, 0, false, 1234) == 0);
  assert(panelKey(true, 5, 0, false, 1000) == panelKey(true, 5, 0, false, 59000));
  assert(panelKey(true, 5, 0, false, 0) != panelKey(true, 6, 0, false, 0));
  assert(panelKey(true, 5, 0, false, 0) != panelKey(true, 5, 1, false, 0));
  assert(panelKey(false, 0, 0, true, 1000) == panelKey(false, 0, 0, true, 1999));
  assert(panelKey(false, 0, 0, true, 1999) != panelKey(false, 0, 0, true, 2000));
  assert(panelKey(true, 0, 0, false, 0) != 0 && panelKey(false, 0, 0, true, 0) != 0);
  assert(panelKey(true, 0, 0, true, 0) == panelKey(true, 0, 0, false, 5000));  // text hides the widget
}
