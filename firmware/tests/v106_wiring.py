"""v106 source-boundary checks (no hardware): USB logging never blocks; the wake word is never silently deaf."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / 'src/main.cpp').read_text(encoding='utf-8')
wake = (root / 'src/WakeWord.cpp').read_text(encoding='utf-8')
version = (root / 'src/FirmwareVersion.h').read_text(encoding='utf-8')

# After a host opened and closed COM5, prints waited on the USB tx timeout and the wake word missed most attempts.
setup = main.split('void setup() {', 1)[1]
assert setup.index('Serial.begin(115200);') < setup.index('Serial.setTxTimeoutMs(0);') < setup.index('TlsAllocator::install();')
# The near-miss shadow is dropped when it leaves too little contiguous RAM for the mic's I2S DMA.
assert 'WakeWordPolicy::micHeadroomFits(largest)' in wake and 'noteProblem("near_miss_dropped_low_largest")' in wake
# A running mic without captures is detected, logged and restarted (without the shadow when it was loaded).
assert 'WakeWordPolicy::micStalled(now, lastCaptureMs)' in wake
assert 'if (hadShadow) shadowBlocked = true;' in wake and 'noteProblem("mic_start_failed")' in wake
loop = wake.split('bool loop(bool mayListen) {', 1)[1]
assert loop.index('--pending;') < loop.index('lastCaptureMs = millis();') < loop.index('micStalled')
# Problems reach the SD ring log from the main loop (WakeWord.cpp stays Serial-only for its host tests).
assert 'RingLog' not in wake
assert 'RingLog::note("[WAKE] problem=%s count=%lu' in main and 'WakeWord::problemCount() != wakeProblemsSeen' in main
assert 'custom-v106' in version
print('v106 wiring ok')
