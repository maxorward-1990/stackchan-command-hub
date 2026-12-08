#pragma once
#include <string>
#include <cstddef>
// Pure parser for the USB serial debug console (testable on the host).
namespace SerialCommandPolicy {
inline constexpr size_t maxLineBytes = 6144;  // api lines carry prompt/runtime JSON
enum class Verb { None, Help, Status, Mic, Search, Say, Listen, Stop, Api, Perf, Yaw, Ir, Unknown };
// IR test (TV/IR phase 0): "ir rc6 <address 0-255> <command 0-255>" sends one RC6 frame on GPIO 5.
// Yaw test (TV/IR phase 0): "yaw read", "yaw home", "yaw pos <0.1 deg>", "yaw rot <velocity> <ms>".
// Position mode reaches about -143..+168 degrees (servo raw 0..1000, zero 460, 0.3125 deg/step);
// "rot" is open-loop PWM rotation with no position feedback, so it is bounded in speed and time.
enum class YawOp { None, Read, Home, Pos, Rot };
// IR ops: "ir rc6 <addr> <cmd>", "ir learn" (record one remote frame on GPIO 10), "ir replay [khz 30-56]".
enum class IrOp { None, Rc6, Learn, Replay, Led };  // led <ms>: GPIO 5 steady high
inline constexpr int yawMinTenths = -1430, yawMaxTenths = 1680;
inline constexpr int yawMaxVelocity = 600, yawMaxRotMs = 5000;
struct Command { Verb verb = Verb::None; std::string arg; std::string method, path, body; std::string id;
  YawOp yaw = YawOp::None; IrOp ir = IrOp::None; int a = 0, b = 0; };
inline std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return "";
  size_t b = s.find_last_not_of(" \t\r\n"); return s.substr(a, b - a + 1);
}
inline bool parseInt(const std::string& s, int& out) {
  if (s.empty() || s.size() > 6) return false;
  size_t i = (s[0] == '-' || s[0] == '+') ? 1 : 0;
  if (i == s.size()) return false;
  int v = 0;
  for (; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return false; v = v * 10 + (s[i] - '0'); }
  out = s[0] == '-' ? -v : v; return true;
}
inline void parseYaw(Command& c) {
  std::string op, x, y; size_t a = c.arg.find(' ');
  op = c.arg.substr(0, a);
  std::string rest = a == std::string::npos ? "" : trim(c.arg.substr(a + 1));
  size_t b = rest.find(' ');
  x = rest.substr(0, b); y = b == std::string::npos ? "" : trim(rest.substr(b + 1));
  c.verb = Verb::Unknown;
  if (op == "read" && x.empty()) { c.yaw = YawOp::Read; c.verb = Verb::Yaw; }
  else if (op == "home" && x.empty()) { c.yaw = YawOp::Home; c.verb = Verb::Yaw; }
  else if (op == "pos" && y.empty() && parseInt(x, c.a) && c.a >= yawMinTenths && c.a <= yawMaxTenths) {
    c.yaw = YawOp::Pos; c.verb = Verb::Yaw;
  } else if (op == "rot" && parseInt(x, c.a) && parseInt(y, c.b) && c.a >= -yawMaxVelocity && c.a <= yawMaxVelocity &&
             c.b > 0 && c.b <= yawMaxRotMs) {
    c.yaw = YawOp::Rot; c.verb = Verb::Yaw;
  }
}
inline Command parse(const std::string& raw) {
  Command c; std::string line = trim(raw);
  if (line.empty()) return c;
  size_t sp = line.find(' ');
  std::string verb = line.substr(0, sp);
  for (auto& ch : verb) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  c.arg = sp == std::string::npos ? "" : trim(line.substr(sp + 1));
  if (verb == "help" || verb == "?") c.verb = Verb::Help;
  else if (verb == "status") c.verb = Verb::Status;
  else if (verb == "mic") c.verb = Verb::Mic;
  else if (verb == "search") c.verb = Verb::Search;
  else if (verb == "say") c.verb = Verb::Say;
  else if (verb == "listen") c.verb = Verb::Listen;
  else if (verb == "stop") c.verb = Verb::Stop;
  else if (verb == "perf") c.verb = (c.arg == "on" || c.arg == "off") ? Verb::Perf : Verb::Unknown;
  else if (verb == "yaw") parseYaw(c);
  else if (verb == "ir") {
    c.verb = Verb::Unknown;
    size_t a = c.arg.find(' ');
    std::string proto = c.arg.substr(0, a), rest = a == std::string::npos ? "" : trim(c.arg.substr(a + 1));
    size_t b = rest.find(' ');
    std::string x = rest.substr(0, b), y = b == std::string::npos ? "" : trim(rest.substr(b + 1));
    if (proto == "rc6" && parseInt(x, c.a) && parseInt(y, c.b) && c.a >= 0 && c.a <= 255 && c.b >= 0 && c.b <= 255) {
      c.verb = Verb::Ir; c.ir = IrOp::Rc6;
    } else if (proto == "led" && y.empty() && parseInt(x, c.a) && c.a > 0 && c.a <= 5000) {
      c.verb = Verb::Ir; c.ir = IrOp::Led;
    } else if (proto == "learn" && rest.empty()) {
      c.verb = Verb::Ir; c.ir = IrOp::Learn;
    } else if (proto == "replay" && (x.empty() || (y.empty() && parseInt(x, c.a) && c.a >= 30 && c.a <= 56))) {
      if (x.empty()) c.a = 36;
      c.verb = Verb::Ir; c.ir = IrOp::Replay;
    }
  }
  else if (verb == "api") {
    // api [#id] <GET|POST> </api/path> [json body]
    std::string rest = c.arg;
    if (!rest.empty() && rest[0] == '#') { size_t e = rest.find(' '); c.id = rest.substr(1, e == std::string::npos ? std::string::npos : e - 1); rest = e == std::string::npos ? "" : trim(rest.substr(e + 1)); }
    size_t a = rest.find(' ');
    c.method = rest.substr(0, a);
    for (auto& ch : c.method) if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    std::string after = a == std::string::npos ? "" : trim(rest.substr(a + 1));
    size_t b = after.find(' ');
    c.path = after.substr(0, b);
    c.body = b == std::string::npos ? "" : trim(after.substr(b + 1));
    bool okMethod = c.method == "GET" || c.method == "POST";
    bool okPath = c.path.size() > 5 && c.path.size() < 80 && c.path.compare(0, 5, "/api/") == 0 && c.path.find(' ') == std::string::npos;
    bool okId = c.id.size() <= 12;
    c.verb = okMethod && okPath && okId ? Verb::Api : Verb::Unknown;
  }
  else c.verb = Verb::Unknown;
  // Commands that need text are rejected when it is missing.
  if ((c.verb == Verb::Search || c.verb == Verb::Say) && c.arg.empty()) c.verb = Verb::Unknown;
  return c;
}
}
