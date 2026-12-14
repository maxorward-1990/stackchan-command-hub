#include <string>
#include "../src/InternetPolicy.h"
#include <cassert>
int main() {
  assert(InternetPolicy::allowedUrl("https://sv.wikipedia.org/w/api.php"));
  assert(InternetPolicy::allowedUrl("https://thumb.wikimedia.org/wikipedia/commons/a.jpg"));
  assert(!InternetPolicy::allowedUrl("http://sv.wikipedia.org/w/api.php"));
  assert(!InternetPolicy::allowedUrl("https://sv.wikipedia.org.attacker.org/a"));
  assert(!InternetPolicy::allowedUrl("https://upload.wikimedia.org@192.168.0.1/a"));
  assert(!InternetPolicy::allowedUrl("https://192.168.0.188/a"));
  assert(!InternetPolicy::allowedUrl("https://sv.wikipedia.org/a\r\nHost: bad"));
  assert(InternetPolicy::encode("sten & berg") == "sten%20%26%20berg");
  assert(InternetPolicy::encode("å") == "%C3%A5");
  assert(InternetPolicy::maxBytes == 65536);
  // v118: auto-shown image choice
  assert(InternetPolicy::bestImage({}, "x") == 0);
  assert(InternetPolicy::bestImage({"File:Paris skyline.jpg", "File:Eiffel Tower at night.jpg"}, "Eiffel Tower") == 1);
  assert(InternetPolicy::bestImage({"File:Eiffel tower map.jpg", "File:Eiffel Tower from Champ de Mars.jpg"}, "Eiffel tower") == 1);
  assert(InternetPolicy::bestImage({"File:A.jpg", "File:B.jpg"}, "cat") == 0);  // no match: Commons ranking
  assert(InternetPolicy::bestImage({"File:Cat on sofa.jpg", "File:CAT sleeping.jpg"}, "cat") == 0);
  {  // v122: no title match -> no automatic display; API errors are recognised
    int score = 0; size_t words = 0;
    InternetPolicy::bestImage({"File:A.jpg", "File:B.jpg"}, "cat", &score, &words);
    assert(score == 0 && words == 1 && !InternetPolicy::autoShow(score, words));
    InternetPolicy::bestImage({"File:Paris skyline.jpg", "File:Eiffel Tower at night.jpg"}, "Eiffel Tower", &score, &words);
    assert(score == 2 && words == 2 && InternetPolicy::autoShow(score, words));
    InternetPolicy::bestImage({"File:Eiffel map.jpg"}, "Eiffel", &score, &words);
    assert(score == 0 && !InternetPolicy::autoShow(score, words));  // only a map: not shown automatically
    assert(InternetPolicy::autoShow(0, 0));  // query without usable words keeps the old behaviour
    assert(std::string(InternetPolicy::apiError("cirrussearch-too-busy-error")) == "wikimedia_busy");
    assert(std::string(InternetPolicy::apiError("maxlag")) == "wikimedia_busy");
    assert(std::string(InternetPolicy::apiError("badvalue")) == "wikimedia_api_error");
  }
}
