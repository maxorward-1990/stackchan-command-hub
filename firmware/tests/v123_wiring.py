"""v123 source-boundary checks: offline commands never share the mic, never write a running app; hardware unverified."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = lambda n: (root / 'src' / n).read_text(encoding='utf-8')
off, main = src('OfflineVoice.cpp'), src('main.cpp')
# Flash writes go only to app1, after the running/boot check, and the header is written last.
assert 'ESP_PARTITION_SUBTYPE_APP_OTA_1, "app1"' in off and 'mayWrite(p != nullptr' in off
assert off.index('models.bin har fel CRC') < off.index('esp_partition_write(part, 0, &incoming')
assert 'esp_partition_erase_range(part, 0, kHeaderPage)' in off
# A pack without MultiNet7's command file is refused before create() (null path crash 2026-12-16).
assert off.index('packHasFile(list, "fst"') < off.index('mn->create(')
# Recognition runs beside the main loop (it lost a third of the speech inside it) and is joined before the model is touched.
assert off.count('mn->detect(model, s)') == 1 and 'xTaskCreatePinnedToCore(worker, "offline_mn", kWorkerStack, nullptr, workerCore ? 1 : 2, nullptr, workerCore)' in off
assert off.index('if (!joinWorker())') < off.index('mn->destroy(model)')
# Voice clips are written only in the explicit "record" round.
assert off.count('saveClip()') == 2 and off.index('if (recordOnly && captured >= kClipCaptures)') < off.index('const bool ok = saveClip();')
assert off.count('recordOnly = true') == 1 and off.index('!std::strcmp(arg, "record")') < off.index('recordOnly = true')
# The fixed safety limits are the last, unconditional text in every Live setup; overflow fails closed.
live = src('GeminiLiveProbe.cpp')
rule = live.index('\n  instruction += SafetyPolicy::kHardLimits;')
assert live.count('SafetyPolicy::kHardLimits') == 1 and live.rindex('instruction +=') == rule + 3
assert live.index('instruction += SafetyPolicy::kFreeMode;') < rule
pers, prof = src('Personality.cpp'), src('Profiles.cpp')
assert 'SafetyPolicy::parseContentMode(in["content_mode"]' in pers and 'o["content_mode"]' in pers
assert prof.index('look["content_mode"] = "standard"') < prof.index('Personality::update(look.as<JsonVariantConst>())')
# v123: the profile's voice reaches the Live setup, and a profile without one resets it.
assert 'VoicePolicy::effective(Personality::get().voice, voice_name_.c_str())' in live and '["voiceName"] = voice;' in live
assert 'VoicePolicy::valid(v)' in pers and 'o["voice"]' in pers
assert prof.index('look["voice"] = ""') < prof.index('Personality::update(look.as<JsonVariantConst>())')
assert rule < live.index('if (!instruction.ok())') < live.index('sys["parts"][0]["text"] = instruction.c_str();')
# Phoneme variants need unique strings, or the library drops them.
assert 'phrases[i].phonemes, phrases[i].phonemes) == ESP_OK' in off
# One owner of the mic: wake word, alarm, apps and the idle guard wait; a Gemini start ends the command window.
assert 'w.recording = gemini.isRecording() || OfflineVoice::busy();' in main
assert 'AlarmPolicy::canPlay(gemini.isRecording() || OfflineVoice::busy(),' in main
assert 'RobotApps::loop(robotBusy() || OfflineVoice::busy());' in main
assert '!SmartHome::busy() && !OfflineVoice::busy();' in main
assert main.index('if (touched && OfflineVoice::enabled())') < main.index('requestConversationStart();\n      if (queued')
# Off at boot: only the USB command switches it on.
assert 'OfflineVoice::begin(sd_ok)' in main and main.count('OfflineVoice::command(') == 1
# Heard phonemes stay on USB; the SD log gets only the action name.
assert 'Serial.printf("[OFFLINE] phonemes' in off and 'RingLog::note("[OFFLINE] phonemes' not in off
print('v123 wiring passed (hardware unverified)')
