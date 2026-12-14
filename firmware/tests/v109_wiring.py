"""v109 source-boundary checks (no hardware): profiles live on the robot and switch from Hub, menu and voice."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = lambda n: (root / 'src' / n).read_text(encoding='utf-8')
main, web, bridge, menu, prof, faces = src('main.cpp'), src('WebConfigServer.cpp'), src('GeminiToolBridge.cpp'), src('TouchMenu.cpp'), src('Profiles.cpp'), src('FaceImages.cpp')
assert 'custom-v1' in src('FirmwareVersion.h')  # v109 or a later batch
# SD card when present at boot, else LittleFS; the active id always in LittleFS.
assert 'if (sd_ok) Profiles::begin(SD, true, storage); else Profiles::begin(storage, false, storage);' in main
# One prompt writer for /api/prompts and profiles; pictures sent directly detach the active profile.
assert web.count('writeTextFile(kSystemPromptPath') == 1 and 'return savePrompts(sys, per);' in web
assert web.index('Profiles::detach();') < web.index('FaceImages::handle(in.as<JsonVariantConst>(), out)')
assert 'body.length() > 6000' in web.split('"/api/profiles", HTTP_POST', 1)[1][:400]
# Applying reads pictures from the profile folder (no copying) and goes through the same Reactions/Personality updates.
assert 'FaceImages::useSource(*g_fs, dir)' in prof and 'Reactions::update(doc["reactions"])' in prof and 'Personality::update(look.as<JsonVariantConst>())' in prof
assert 'LiveSetupAllocator allocator;' in prof and 'RingLog::note("[PROFILE] applied' in prof
# Profile JSON and pictures are bounded and checked before they replace a stored file.
assert '&ProfilePolicy::chunk' in prof and '&FaceImagePolicy::chunk' in prof and 'check(doc)' in prof
assert 'validJpeg(whole, size)' in faces
# Voice: declared only with two or more profiles, handled locally.
assert 'Profiles::toolDeclared()' in bridge and 'name == "switch_profile"' in bridge
# Menu: profile pages come before the robot apps.
assert 'int appsFirstPage() { return kFixedPages + profPages(); }' in menu and 'H.profApply(first + i)' in menu
# v120 (F2): a profile look without wake keys resets them instead of inheriting the previous profile's word.
apply = prof.split('String applyIndex(int i, const char* source) {', 1)[1].split('facesTo(g_ids[i]);', 1)[0]
assert 'if (look["wake_model"].isNull()) look["wake_model"] = "";' in apply
assert 'if (look["wake_cutoff_milli"].isNull()) look["wake_cutoff_milli"] = 0;' in apply
assert apply.index('look["wake_cutoff_milli"] = 0') < apply.index('Personality::update(look.as<JsonVariantConst>())')
