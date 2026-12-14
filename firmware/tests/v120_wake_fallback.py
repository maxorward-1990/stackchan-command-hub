"""v120 (F1): a chosen but missing microWakeWord model falls back to WakeNet instead of a deaf robot."""
import ast
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
STAGED = Path(sys.argv[1])
tree = ast.parse((ROOT / "tests/wake_word_lifecycle.py").read_text())
stub = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == "STUB" for t in n.targets))
TEST = r'''
#include "Arduino.h"
#include "WakeWord.h"
#include "Personality.h"
#include <cassert>
#include <cstring>
namespace Personality {
PersonalityPolicy::Settings settings;
const PersonalityPolicy::Settings& get() { return settings; }
}
int main() {
  std::strcpy(Personality::settings.wakeModel, "hej_du");  // stub MicroWake: no model installed
  WakeWord::begin();
  assert(WakeWord::available());                          // v119: false forever (deaf)
  assert(!WakeWord::loop(true) && WakeWord::listening() && creates == 1);
  for (int i = 0; i < 20; ++i) assert(!WakeWord::loop(true) && WakeWord::listening());
  assert(WakeWord::problemCount() == 1 && std::strstr(WakeWord::lastProblem(), "micro_model_missing"));
  assert(creates == 1 && destroys == 0);                  // stays on WakeNet, no reload churn
  trigger = true; assert(WakeWord::loop(true)); trigger = false;
  // Clearing the model keeps WakeNet and does not report again.
  Personality::settings.wakeModel[0] = 0;
  assert(!WakeWord::loop(true) && WakeWord::listening() && WakeWord::problemCount() == 1);
}
'''
with tempfile.TemporaryDirectory(prefix="wake-v120-test-") as temp:
    d = Path(temp)
    (d / "Arduino.h").write_text(stub)
    for name in ("M5Unified.h", "esp_heap_caps.h", "model_path.h", "esp_wn_iface.h", "esp_wn_models.h", "ArduinoJson.h", "FS.h"):
        (d / name).write_text('#pragma once\n#include "Arduino.h"\n')
    (d / "test.cpp").write_text(TEST)
    subprocess.run(["g++", "-std=c++17", "-I", str(d), "-I", str(STAGED / "src"), str(d / "test.cpp"), str(STAGED / "src/WakeWord.cpp"), str(ROOT / "tests/stubs/MicroWakeStub.cpp"), "-o", str(d / "test")], check=True)
    subprocess.run([str(d / "test")], check=True)
print("v120: missing micro wake model -> WakeNet listens, reported once")
