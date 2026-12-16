#include "../src/SerialCommandPolicy.h"
#include <cassert>
using namespace SerialCommandPolicy;
int main() {
  assert(parse("search Sveriges befolkning\r\n").verb == Verb::Search);
  assert(parse("search Sveriges befolkning").arg == "Sveriges befolkning");
  assert(parse("SAY  Googla Sveriges befolkning ").arg == "Googla Sveriges befolkning");
  assert(parse("say").verb == Verb::Unknown);
  assert(parse("search   ").verb == Verb::Unknown);
  assert(parse("mic").verb == Verb::Mic);
  assert(parse("status").verb == Verb::Status);
  assert(parse("   ").verb == Verb::None);
  assert(parse("reboot").verb == Verb::Unknown);
  assert(parse("perf on").verb == Verb::Perf && parse("PERF off").arg == "off");
  assert(parse("perf maybe").verb == Verb::Unknown);
  assert(parse("heapmap").verb == Verb::HeapMap && parse("HEAPMAP 128").arg == "128");
  for (const char* ok : {"offline on", "OFFLINE off", "offline status", "offline listen", "offline stop", "offline test", "offline test 24", "offline bench 2", "offline record", "offline replay", "offline erase", "offline core 1", "offline threshold 50", "offline add joke|tell me a joke|TfL Mm c qbK"})
    assert(parse(ok).verb == Verb::Offline);
  for (const char* bad : {"offline", "offline maybe", "offline test x", "offline test 2x", "offline test 100", "offline testing", "offline bench", "offline bench 3", "offline add", "offline core 2", "offline threshold", "offline threshold 1000", "offline threshold x"})
    assert(parse(bad).verb == Verb::Unknown);
  { auto c = parse("api #7 POST /api/servo/gesture {\"gesture\":\"nod_yes\"}");
    assert(c.verb == Verb::Api && c.id == "7" && c.method == "POST" && c.path == "/api/servo/gesture" && c.body == "{\"gesture\":\"nod_yes\"}"); }
  { auto c = parse("api get /api/runtime"); assert(c.verb == Verb::Api && c.method == "GET" && c.id.empty() && c.body.empty()); }
  assert(parse("api DELETE /api/runtime").verb == Verb::Unknown);
  assert(parse("api GET /etc/passwd").verb == Verb::Unknown);
  assert(parse("api GET").verb == Verb::Unknown);
  assert(parse("api #toolongidentifier GET /api/status").verb == Verb::Unknown);
  return 0;
}
