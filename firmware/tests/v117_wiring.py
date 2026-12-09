"""v117 source-boundary checks (Gemini 4 Live, Google Search, session resumption); hardware unverified."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
live = (root / 'src/GeminiLiveProbe.cpp').read_text(encoding='utf-8')
bridge = (root / 'src/GeminiToolBridge.cpp').read_text(encoding='utf-8')
setup = live.split('void GeminiLiveProbe::sendSetup()', 1)[1].split('void GeminiLiveProbe::sendTextTurn', 1)[0]
# Tools stay synchronous on new-generation models; Google Search replaces Tavily, never both.
assert 'if (blockingTools) declaration["behavior"] = "BLOCKING";' in setup
assert 'if (googleSearch) tools.add<JsonObject>()["googleSearch"]' in setup
assert 'WebResearch::available() && !Personality::get().googleSearch' in bridge
assert 'if (voiceLang) generationConfig["speechConfig"]["languageCode"] = voiceLang;' in setup
assert setup.index('resumeHandleUsable()') < setup.index('setup["contextWindowCompression"]["slidingWindow"]')
# Handles never cross a handoff (unanswered tool call) and end with the conversation.
queued = live.split('Stage::Queued) {', 1)[1].split('Stage::Searching) {', 1)[0]
assert queued.index('resume_handle_[0] = 0') < queued.index('disconnect(true, "thinking")')
disconnect = live.split('void GeminiLiveProbe::disconnect(', 1)[1].split('search_handoff_.cancel();', 1)[0]
assert '!strcmp(finalEmotion, "thinking")' in disconnect and 'resume_handle_[0] = 0' in disconnect
closed = live.split('case WStype_DISCONNECTED: {', 1)[1].split('void GeminiLiveProbe::handleMessage', 1)[0]
assert closed.index('self_->resume_sent_ && !self_->setup_complete_') < closed.index('self_->mic_ready_for_speech_ = false;')
assert closed.index('LiveModelPolicy::autoResume(') < closed.index('self_->continuous_conversation_ = false;')
assert 'bool should_sleep = !self_->intentional_disconnect_ && was_active && !resume;' in closed
msg = live.split('void GeminiLiveProbe::handleMessage', 1)[1]
assert msg.index('sessionResumptionUpdate') < msg.index('if (discard_audio_ || warm_idle_) return;')
assert 'LiveModelPolicy::holdSilentTurnComplete(' in msg
print('v117 wiring passed (hardware unverified)')
