"""v121 source-boundary checks (wake blocked-reason ring log, quick reaction tilt); hardware unverified."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / 'src/main.cpp').read_text(encoding='utf-8')
bridge = (root / 'src/GeminiToolBridge.cpp').read_text(encoding='utf-8')
gate = main.split('WakeWordPolicy::Inputs w;', 1)[1].split('const bool wokeNow = WakeWord::loop(may);', 1)
assert 'w.dmaGuard = true;' in gate[0] and 'w.touched = touched;' in gate[0]
assert 'bool may = WakeWordPolicy::mayListen(w);' in gate[0]
watch = gate[1].split('static uint32_t wakeProblemsSeen', 1)[0]
assert 'WakeWordPolicy::blockedReason(w)' in watch and '!WakeWordPolicy::expectedBlock(reason)' in watch
assert '"allowed_but_not_listening"' in watch and 'RingLog::note("[WAKE] blocked reason=%s' in watch
tilt = bridge.split('bool GeminiToolBridge::reactionMotion', 1)[1].split('bool GeminiToolBridge::settleLift', 1)[0]
assert 'queueSteps("reaction_tilt", quick, 2)' in tilt
print('v121 wiring passed (hardware unverified)')
