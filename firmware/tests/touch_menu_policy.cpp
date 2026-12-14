#include "../src/TouchMenuPolicy.h"
#include <cassert>
using namespace TouchMenuPolicy;
int main() {
  assert(classify(200, true) == Press::Tap);
  assert(classify(200, false) == Press::None);
  assert(classify(900, false) == Press::Long);
  assert(isSwipeUp(160, 200, 160, 100));         // clear upward swipe
  assert(isSwipeUp(160, 200, 170, 140));         // exactly 60 px
  assert(!isSwipeUp(160, 200, 160, 141));        // 59 px: too short
  assert(!isSwipeUp(160, 100, 160, 200));        // downward
  assert(!isSwipeUp(40, 200, 260, 100));         // mostly sideways
  assert(!isSwipeUp(160, 120, 160, 120));        // tap/hold without movement
  assert(gridHit(10, 10, 2, 3) == -1);          // title bar
  assert(gridHit(20, 50, 2, 3) == 0);
  assert(gridHit(300, 230, 2, 3) == 5);
  Layer l = Layer::Lower; std::string t;
  assert(keyAt(5, 64 + 34 + 2, l).ch == 'q');
  assert(keyAt(5, 10, l).action == Action::None);
  apply(t, l, {Action::Shift, 0}); assert(l == Layer::Upper);
  apply(t, l, keyAt(5, 64 + 34 + 2, l)); assert(t == "Q" && l == Layer::Lower);
  assert(!apply(t, l, keyAt(250, 64 + 4 * 34 + 2, l)));  // OK rejected: <8 chars
  t = "hemligt1"; assert(apply(t, l, keyAt(250, 64 + 4 * 34 + 2, l)));
  apply(t, l, keyAt(200, 64 + 4 * 34 + 2, l)); assert(t == "hemligt");
  std::string e; assert(apply(e, l, {Action::Ok, 0}));   // open network
  std::string big(70, 'a'); Layer l2 = Layer::Lower; std::string x = big.substr(0, 63); apply(x, l2, {Action::Char, 'b'}); assert(x.size() == 63);
  assert(jsonEscape("a\"b\\c") == "a\\\"b\\\\c");
  // v120: profile/app labels.
  using TouchMenuPolicy::Label;
  assert(TouchMenuPolicy::displayable("  Kalle \xF0\x9F\xA4\x96  Anka\xE2\x9D\xA4\xEF\xB8\x8F ") == "Kalle Anka\xE2\x9D\xA4");
  assert(TouchMenuPolicy::displayable("a\nb\x01") == "a b");
  assert(TouchMenuPolicy::displayable("\xF0\x9F\xA4") == "" && TouchMenuPolicy::displayable("\x80x") == "x");
  assert(TouchMenuPolicy::columns("\xC3\x85\xC3\x84\xC3\x96") == 3);
  assert((TouchMenuPolicy::fitLabel("Michael") == Label{"Michael", ""}));
  assert((TouchMenuPolicy::fitLabel("Lekfull kompis") == Label{"Lekfull kompis", ""}));
  assert((TouchMenuPolicy::fitLabel("Gr\xC3\xA4nstestaren \xC3\x85\xC3\x84\xC3\x96 \xF0\x9F\xA4\x96 extra") ==
          Label{"Gr\xC3\xA4nstestaren \xC3\x85\xC3\x84\xC3\x96", "extra"}));
  assert((TouchMenuPolicy::fitLabel("Abcdefghijklmnopqrstuvwxyz0123456789") == Label{"Abcdefghijklmnopq", "rstuvwxyz012345.."}));
  assert((TouchMenuPolicy::fitLabel("\xF0\x9F\xA4\x96") == Label{"?", ""}));
  for (const char* n : {"Gr\xC3\xA4nstestaren \xC3\x85\xC3\x84\xC3\x96 \xF0\x9F\xA4\x96 l\xC3\xA5ngt namn h\xC3\xA4r", "x y"}) {
    const Label l = TouchMenuPolicy::fitLabel(n);
    assert(TouchMenuPolicy::columns(l.line1) <= 17 && TouchMenuPolicy::columns(l.line2) <= 17);
  }
  {  // the stress-test pair is now distinct, long twins show their ends, identical names get a number
    const auto l = TouchMenuPolicy::labelsFor({"Gr\xC3\xA4nstestaren", "Gr\xC3\xA4nstestaren \xC3\x85\xC3\x84\xC3\x96 \xF0\x9F\xA4\x96"});
    assert(!(l[0] == l[1]) && l[1].line1 == "Gr\xC3\xA4nstestaren \xC3\x85\xC3\x84\xC3\x96");
    const auto t = TouchMenuPolicy::labelsFor({"Testprofil med ett mycket l\xC3\xA5ngt namn A", "Testprofil med ett mycket l\xC3\xA5ngt namn B", "Kalle", "Kalle"});
    assert(!(t[0] == t[1]) && t[0].line2 == "..et l\xC3\xA5ngt namn A" && t[1].line2 == "..et l\xC3\xA5ngt namn B");
    assert(t[2].line1 == "Kalle #3" && t[3].line1 == "Kalle #4");
    for (const auto& x : t) assert(TouchMenuPolicy::columns(x.line1) <= 17 && TouchMenuPolicy::columns(x.line2) <= 17);
  }
  return 0;
}
