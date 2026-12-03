"""v106 source-boundary checks (no hardware): USB logging never blocks; the wake word is never silently deaf."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
main = (root / 'src/main.cpp').read_text(encoding='utf-8')
wake = (root / 'src/WakeWord.cpp').read_text(encoding='utf-8')
version = (root / 'src/FirmwareVersion.h').read_text(encoding='utf-8')

# After a host opened and closed COM5, prints waited on the USB tx timeout and the wake word missed most attempts.
setup = main.split('void setup() {', 1)[1]
assert setup.index('beginSerialOnCore0();') < setup.index('Serial.setTxTimeoutMs(0);') < setup.index('TlsAllocator::install();')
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
# ...but USB API replies (status/log/camera, often > 2 KB) wait for the reading host, then logging is non-blocking again.
api = main.split('case Verb::Api: {', 1)[1].split('return;', 1)[0]
assert api.index('Serial.setTxTimeoutMs(kApiReplyTxTimeoutMs);') < api.index('Serial.printf("API #%s %s') < api.index('Serial.setTxTimeoutMs(0);')
assert 'static constexpr uint32_t kApiReplyTxTimeoutMs = 500;' in main
# A bare stop utterance ("Sluta lyssna") ends the session locally once the transcript settled, before Gemini's farewell.
probe = (root / 'src/GeminiLiveProbe.cpp').read_text(encoding='utf-8')
loop = probe.split('void GeminiLiveProbe::loop() {', 1)[1].split('\n}\n', 1)[0]
stop = loop.split('if (local_stop_check_ms_ && (local_stop_now_ || millis() - local_stop_check_ms_ >= StopPhrasePolicy::kSettleMs)) {', 1)[1]
assert stop.index('StopPhrasePolicy::isStopUtterance') < stop.index('disconnect(true, "sleep");') < stop.index('react(ReactionPolicy::Goodbye);')
assert 'isReady() && StopPhrasePolicy::isStopUtterance' in stop
assert '[STOP] local stop phrase: session ended settle_ms=%lu model_end_session=%d' in stop and 'local_stop_text_.c_str()));' in stop
transcription = probe.split('void GeminiLiveProbe::handleTranscription(', 1)[1].split('\n}\n', 1)[0]
assert 'local_stop_check_ms_ = millis() | 1;' in transcription and '!DiagnosticMode::active()' in transcription
disconnect = probe.split('void GeminiLiveProbe::disconnect(', 1)[1].split('\n}\n', 1)[0]
assert 'local_stop_text_ = ""; local_stop_check_ms_ = 0;' in disconnect
end = probe.split('void GeminiLiveProbe::requestSessionEnd(', 1)[1].split('\n}\n', 1)[0]
assert 'StopPhrasePolicy::isStopUtterance(std::string(local_stop_text_.c_str()))) local_stop_now_ = true;' in end
# Wake health: a summary per listening period and rate-limited loop-gap lines reach the ring log.
assert 'detectedNow = true;\n      release();' in wake and '++captures;' in wake
assert 'if (WakeWord::takeSummary(wakeHealth)) {' in main and 'LoopStallPolicy::wakeSteps().reset();' in main
# Per-step loop time while listening (where do ~104 ms per pass go?).
assert main.index('stallMark("pre_wake");') < main.index('WakeWord::loop(may);') < main.index('stallMark("wake");')
assert 'if (lastUs && WakeWord::listening()) LoopStallPolicy::wakeSteps().add(step, nowUs - lastUs);' in main
assert 'RingLog::note("[WAKE] health listened_ms=%lu captures=%lu expected=%lu max_gap_ms=%lu gaps_200ms=%lu detected=%d cpu0=%u cpu1=%u loop_core1=%u steps_ms=%s' in main
assert 'RingLog::note("[WAKE] loop gap while listening ms=%lu' in main
# Longer mic captures in PSRAM, split into WakeNet chunks, so a slow main-loop pass no longer drops audio.
alloc = wake.split('chunk * WakeWordPolicy::kCaptureChunks * sizeof(int16_t),', 1)[1]
assert alloc.lstrip().startswith('MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));')
assert 'M5.Mic.record(bufs[idx], chunk * WakeWordPolicy::kCaptureChunks, 16000)' in wake
assert 'int16_t* pcm = capture + part * chunk;' in wake
assert 'custom-v10' in version  # v106 or a later batch
assert 'xTaskCreatePinnedToCore(serialBeginTask, "serial_begin", 4096, nullptr, 5, nullptr, 0)' in main, "USB ISR must live on core 0"
assert 'beginSerialOnCore0();' in main and main.count('Serial.begin(115200);') == 2, 'only the helper task and its fallback begin Serial'
emo = (root / 'src/EmotionController.cpp').read_text(encoding='utf-8')
assert 'pushChangedFace(canvas, display);' in emo and 'FaceDiffPolicy::dirtyRect(cur, g_face_copy' in emo, 'face pushes only changes'
assert emo.count('invalidateFaceCopy();') >= 5, 'every non-procedural LCD path invalidates the copy'
for f in ('src/ScreenImage.cpp', 'src/TouchMenu.cpp'):
    assert (root / f).read_text(encoding='utf-8').count('EmotionController::invalidateFaceCopy();') == 2, f
gl = (root / 'src/GeminiLiveProbe.cpp').read_text(encoding='utf-8')
assert 'if (reacting && !waved) react(ReactionPolicy::Goodbye);  // nod with the sleep face' in gl, 'local stop never repeats the goodbye'
print('v106 wiring ok')

# v107: the mic's I2S DMA is allocated before WakeNet takes internal RAM; the goodbye nod is not delayed by idle centering.
wl = wake.split('bool loop(bool mayListen) {', 1)[1]
assert wl.index('M5.Mic.begin()') < wl.index('load()')
assert 'gemini.reactionMotionPending();' in main and '!gemini.reactionBusy() &&' in main
