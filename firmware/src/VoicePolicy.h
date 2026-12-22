#pragma once
#include <cstddef>
#include <cstring>
// v123 (owner 2026-12-22): a profile may carry its own Gemini Live voice (look key "voice"), so a male character does not
// keep the female voice of the previous profile. "" = the robot-wide runtime.json gemini_voice. Only Gemini's prebuilt
// voice names are accepted, so a typo cannot reach the Live setup (an unknown name closes the session).
namespace VoicePolicy {
constexpr size_t kNameMax = 15;
inline constexpr const char* kVoices[] = {
    "Zephyr", "Puck", "Charon", "Kore", "Fenrir", "Leda", "Orus", "Aoede", "Callirrhoe", "Autonoe",
    "Enceladus", "Iapetus", "Umbriel", "Algieba", "Despina", "Erinome", "Algenib", "Rasalgethi", "Laomedeia", "Achernar",
    "Alnilam", "Schedar", "Gacrux", "Pulcherrima", "Achird", "Zubenelgenubi", "Vindemiatrix", "Sadachbia", "Sadaltager", "Sulafat"};
/** "" (robot default) or one of kVoices, exact spelling. */
inline bool valid(const char* s) {
  if (!s) return false;
  if (!s[0]) return true;
  for (const char* v : kVoices) if (!std::strcmp(s, v)) return true;
  return false;
}
/** The voice the Live setup sends: the profile's own, else the robot-wide one. */
inline const char* effective(const char* profileVoice, const char* robotVoice) {
  return profileVoice && profileVoice[0] && valid(profileVoice) ? profileVoice : robotVoice;
}
}  // namespace VoicePolicy
