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
  { auto c = parse("api #7 POST /api/servo/gesture {\"gesture\":\"nod_yes\"}");
    assert(c.verb == Verb::Api && c.id == "7" && c.method == "POST" && c.path == "/api/servo/gesture" && c.body == "{\"gesture\":\"nod_yes\"}"); }
  { auto c = parse("api get /api/runtime"); assert(c.verb == Verb::Api && c.method == "GET" && c.id.empty() && c.body.empty()); }
  assert(parse("api DELETE /api/runtime").verb == Verb::Unknown);
  assert(parse("api GET /etc/passwd").verb == Verb::Unknown);
  assert(parse("api GET").verb == Verb::Unknown);
  assert(parse("api #toolongidentifier GET /api/status").verb == Verb::Unknown);
  // Yaw test commands are bounded.
  assert(parse("yaw read").yaw == YawOp::Read && parse("yaw read").verb == Verb::Yaw);
  assert(parse("yaw home").verb == Verb::Yaw);
  { auto c = parse("yaw pos 1600"); assert(c.verb == Verb::Yaw && c.yaw == YawOp::Pos && c.a == 1600); }
  { auto c = parse("yaw pos -1430"); assert(c.verb == Verb::Yaw && c.a == -1430); }
  assert(parse("yaw pos 1681").verb == Verb::Unknown);
  assert(parse("yaw pos -1431").verb == Verb::Unknown);
  { auto c = parse("yaw rot -300 2000"); assert(c.verb == Verb::Yaw && c.yaw == YawOp::Rot && c.a == -300 && c.b == 2000); }
  assert(parse("yaw rot 601 1000").verb == Verb::Unknown);
  assert(parse("yaw rot 300 0").verb == Verb::Unknown);
  assert(parse("yaw rot 300 5001").verb == Verb::Unknown);
  assert(parse("yaw rot 300").verb == Verb::Unknown);
  assert(parse("yaw pos 12a").verb == Verb::Unknown);
  assert(parse("yaw spin").verb == Verb::Unknown);
  { auto c = parse("ir rc6 0 12"); assert(c.verb == Verb::Ir && c.ir == IrOp::Rc6 && c.a == 0 && c.b == 12); }
  assert(parse("ir learn").ir == IrOp::Learn);
  assert(parse("ir led 3000").ir == IrOp::Led && parse("ir led 3000").a == 3000);
  assert(parse("ir led 6000").verb == Verb::Unknown);
  assert(parse("ir learn now").verb == Verb::Unknown);
  { auto c = parse("ir replay"); assert(c.ir == IrOp::Replay && c.a == 36); }
  { auto c = parse("ir replay 38"); assert(c.ir == IrOp::Replay && c.a == 38); }
  assert(parse("ir replay 99").verb == Verb::Unknown);
  assert(parse("ir rc6 0 256").verb == Verb::Unknown);
  assert(parse("ir nec 0 12").verb == Verb::Unknown);
  assert(parse("ir rc6 0").verb == Verb::Unknown);
  return 0;
}
