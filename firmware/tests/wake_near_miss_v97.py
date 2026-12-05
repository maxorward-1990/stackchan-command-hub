"""v97: shadow WakeNet near-miss log. Compiles the real WakeWord.cpp with the lifecycle fakes, extended to
two model instances; checks off-by-default, logging-only near-misses and release of both instances."""
import ast
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
tree = ast.parse((ROOT / "tests/wake_word_lifecycle.py").read_text())
stub = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == "STUB" for t in n.targets))
def swap(old, new):
    global stub
    assert stub.count(old) == 1, old
    stub = stub.replace(old, new)
swap("inline size_t heap_caps_get_free_size(int caps) { return (caps & MALLOC_CAP_SPIRAM) ? psramFree : 100000; }",
     "inline size_t internalFree = 100000;\ninline size_t heap_caps_get_free_size(int caps) { return (caps & MALLOC_CAP_SPIRAM) ? psramFree : internalFree; }")
swap("inline model_iface_data_t data;", "inline model_iface_data_t data, shadowData; inline int live = 0; inline bool shadowTrigger = false, shadowFails = false; inline float shadowThreshold = 0;")
swap("if (resident) abort(); resident = true; return &data; }",
     "if (live == 2) abort(); if (resident) { if (shadowFails) return nullptr; ++live; return &shadowData; } resident = true; ++live; return &data; }")
swap("if (!resident || M5.Mic.active) abort(); ++destroys; resident = false; }",
     "if (!live || M5.Mic.active) abort(); ++destroys; --live; if (m == &data) { if (live) abort(); resident = false; } }")
swap("inline void destroy(model_iface_data_t*) {", "inline void destroy(model_iface_data_t* m) {")
swap("inline float threshold(model_iface_data_t*, int) { return configuredThreshold; }",
     "inline float threshold(model_iface_data_t* m, int) { return m == &shadowData ? shadowThreshold : configuredThreshold; }")
swap("inline int setThreshold(model_iface_data_t*, float value, int) {",
     "inline int setThreshold(model_iface_data_t* m, float value, int) { if (m == &shadowData) { shadowThreshold = value; return 1; }")
swap("inline wakenet_state_t detect(model_iface_data_t*, int16_t* pcm) {",
     "inline int shadowDetections = 0;\ninline wakenet_state_t detect(model_iface_data_t* m, int16_t* pcm) {\n  if (m == &shadowData) { ++shadowDetections; return shadowTrigger ? WAKENET_DETECTED : WAKENET_NO_DETECT; }")
swap("struct SerialFake {\n  void println(const char*) {}\n  template<class... T> void printf(const char*, T...) {}\n};",
     "inline int nearMissLogs = 0;\n#include <cstring>\nstruct SerialFake {\n  void println(const char*) {}\n  template<class... T> void printf(const char* f, T...) { if (std::strstr(f, \"near-miss shadow=\")) ++nearMissLogs; }\n};")

TEST = r"""
#include "Arduino.h"
#include "WakeWord.h"
#include "Personality.h"
#include <cassert>
namespace Personality {
PersonalityPolicy::Settings settings;
const PersonalityPolicy::Settings& get() { return settings; }
}
int main() {
  WakeWord::begin();
  // Off by default: one instance, shadow never runs.
  assert(!Personality::settings.wakeNearMissLog);
  assert(!WakeWord::loop(true) && live == 1);
  shadowTrigger = true;
  assert(!WakeWord::loop(true) && shadowDetections == 0 && nearMissLogs == 0);
  // Switching it on reloads with a second instance at 0.400.
  Personality::settings.wakeNearMissLog = true;
  assert(!WakeWord::loop(true));
  assert(!WakeWord::loop(true) && live == 2 && shadowThreshold == 0.4f);
  // A near-miss only logs (once per 2 s), it never starts a conversation.
  for (int i = 0; i < 5; ++i) assert(!WakeWord::loop(true));
  assert(shadowDetections > 0 && nearMissLogs == 1 && WakeWord::listening());
  clockMs += 2100;
  assert(!WakeWord::loop(true) && nearMissLogs == 2);
  // A real detection wins and releases both instances.
  trigger = true;
  assert(WakeWord::loop(true));
  assert(live == 0 && !resident && allocations == 0 && !M5.Mic.active);
  trigger = false;
  // Shadow creation failure: the wake word still runs alone.
  shadowFails = true;
  assert(!WakeWord::loop(true) && live == 1 && WakeWord::listening());
  WakeWord::stop();
  assert(live == 0 && allocations == 0);
  shadowFails = false;
  // Too little internal RAM (warm Gemini session): shadow skipped, wake word still runs.
  WakeWord::stop();
  internalFree = 28000;
  assert(!WakeWord::loop(true) && live == 1 && WakeWord::listening());
  WakeWord::stop();
  internalFree = 100000;
  // Switching it off reloads without the shadow.
  assert(!WakeWord::loop(true) && live == 2);
  Personality::settings.wakeNearMissLog = false;
  assert(!WakeWord::loop(true));
  assert(!WakeWord::loop(true) && live == 1);
  WakeWord::stop();
  assert(live == 0 && resets == 0 && allocations == 0);
}
"""
with tempfile.TemporaryDirectory(prefix="stackchan-nearmiss-test-") as directory:
    d = Path(directory)
    (d / "Arduino.h").write_text(stub)
    for name in ("M5Unified.h", "esp_heap_caps.h", "model_path.h", "esp_wn_iface.h", "esp_wn_models.h", "ArduinoJson.h", "FS.h"):
        (d / name).write_text('#pragma once\n#include "Arduino.h"\n')
    (d / "test.cpp").write_text(TEST)
    subprocess.run(["g++", "-std=c++17", "-I", str(d), "-I", str(ROOT / "src"),
                    str(d / "test.cpp"), str(ROOT / "src/WakeWord.cpp"), str(ROOT / "tests/stubs/MicroWakeStub.cpp"), "-o", str(d / "test")], check=True)
    subprocess.run([str(d / "test")], check=True)
print("WakeWord near-miss shadow: off by default, log-only near-misses, rate limit, failure and release passed")
