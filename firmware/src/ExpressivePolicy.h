#pragma once
// v91: pure, tested rules for body language during ordinary conversations (Personality "expressive").
// Gestures/emotions Gemini marks with_speech are answered at once (audio never pauses) and only
// started when the speaker is really playing; never before the voice, never in apps/diagnostics.
#include <cstdint>
#include <cstddef>
#include <cstring>
#include "PersonalityPolicy.h"

namespace ExpressivePolicy {
using PersonalityPolicy::Expressive;
inline constexpr size_t maxDeferred = 3;        // motions waiting for the voice per turn
inline constexpr size_t argsBytes = 768;        // serialized args per waiting motion (PSRAM slot)
inline constexpr size_t emotionBytes = 12;
inline constexpr uint32_t emotionHoldMs = 2500; // shown emotion, then back to the talking face
inline constexpr uint32_t maxWaitMs = 20000;    // voice never came: drop waiting motions

inline bool active(Expressive level, bool appRunning, bool diagnostic) {
  return level != Expressive::Off && !appRunning && !diagnostic;
}
// Minimum time between two body-language motions.
inline uint32_t gapMs(Expressive level) { return level == Expressive::Lots ? 1200 : 4000; }
// Expressive tools are answered immediately; explicit motion requests keep the settled-motion path.
inline bool deferMotion(bool active, bool isMotionTool, bool withSpeech) {
  return active && isMotionTool && withSpeech;
}
inline bool fits(size_t queued, size_t argBytes) { return queued < maxDeferred && argBytes < argsBytes; }
inline bool deferEmotion(bool active, const char* emotion) {
  return active && emotion && emotion[0] && std::strlen(emotion) < emotionBytes &&
         std::strcmp(emotion, "sleep") && std::strcmp(emotion, "sleeping");
}
// The voice is audible: speech started, prefill done and the speaker has a queued chunk.
inline bool voicePlaying(bool speaking, bool prefilling, size_t speakerSlots) {
  return speaking && !prefilling && speakerSlots > 0;
}
inline bool startMotion(bool voice, bool motorActive, uint32_t sinceLastMs, bool firstMotion, Expressive level) {
  return voice && !motorActive && (firstMotion || sinceLastMs >= gapMs(level));
}
inline bool emotionHoldOver(uint32_t shownForMs) { return shownForMs >= emotionHoldMs; }
// Emotions that only mean "back to the talking face" are acknowledged and ignored.
inline bool emptyEmotion(const char* e) {
  return e && (!std::strcmp(e, "neutral") || !std::strcmp(e, "speaking") || !std::strcmp(e, "speak") || !std::strcmp(e, "talking"));
}
// Only small gestures count as body language; dances, scans and big turns are skipped (explicit requests use the old path).
inline bool bodyGesture(const char* g) {
  static constexpr const char* kAllowed[] = {"nod_yes", "nod_once", "shake_no", "curious_tilt", "look_left_small", "look_right_small",
                                             "look_up", "look_down", "look_at_user", "speaking_micro_motion"};
  if (!g) return false;
  for (const char* a : kAllowed) if (!std::strcmp(a, g)) return true;
  return false;
}
inline constexpr float maxBodyYawDeg = 20.0f, maxBodyPitchDeg = 15.0f;
inline constexpr size_t maxBodySteps = 3;
inline bool smallHeadMotion(size_t steps, float maxAbsYaw, float maxAbsPitch) {
  return steps >= 1 && steps <= maxBodySteps && maxAbsYaw <= maxBodyYawDeg && maxAbsPitch <= maxBodyPitchDeg;
}
// v91b: a call is due when playback reaches the audio received when the call arrived (its place in the speech).
inline bool reached(uint32_t playedSamples, uint32_t atSamples) { return playedSamples >= atSamples; }
// Too little speech left: a new motion would still be moving when the mic should open.
inline constexpr uint32_t minRemainingSamples = 14400;  // 0.6 s of 24 kHz PCM
inline bool tooLate(bool turnComplete, uint32_t remainingSamples) { return turnComplete && remainingSamples < minRemainingSamples; }
// v91c: a reply can end while a body-language motion still moves. Listening must then start as soon as the
// motor settles; the mic start is otherwise refused once and the conversation never listens again.
inline bool deferListen(bool continuous, bool ready, bool motorActive) { return continuous && ready && motorActive; }
inline bool resumeListen(bool waiting, bool continuous, bool ready, bool motorActive) { return waiting && continuous && ready && !motorActive; }
inline bool waitExpired(uint32_t waitingMs) { return waitingMs >= maxWaitMs; }

// Shared rules appended after the level text (only when that text is non-empty).
inline constexpr const char* kTail = " Body language timing: call each gesture or emotion right before the words it belongs to (for example just before saying yes), never before other tools such as search, memory or lookups: run those first, then add body language with the spoken answer. Only small gestures count; little_dance, search_*, center_head, look_left, look_right and stop_motion are never body language. Do not set neutral or speaking; the talking face returns by itself.";
// Appended to the Live system instruction only when active; nothing is added when off.
inline const char* instruction(Expressive level, bool gestures, bool emotions) {
  if (level == Expressive::Off || (!gestures && !emotions)) return "";
  if (level == Expressive::Lots) {
    if (gestures && emotions) return " EXPRESSIVE BODY LANGUAGE (owner setting; overrides the earlier rule against automatic head motions in ordinary replies): be lively while you talk. Use set_emotion to match the mood (happy for something fun or nice, thinking when you ponder, found when something works out) and up to three small gestures per reply with servo_gesture or head_motion and with_speech=true: nod_yes when agreeing or saying yes, shake_no for no, curious_tilt or look_up when wondering, look_left_small or look_right_small while thinking, look_at_user to come back. Call them at the start of or together with your spoken answer, never after you have finished speaking and never instead of speaking. They start when your voice plays, so keep talking normally; never wait for them, mention or describe them. Never use search_*, center_head, little_dance or stop_motion as body language; explicit requests to nod, look or dance still use the tools without with_speech.";
    if (gestures) return " EXPRESSIVE BODY LANGUAGE (owner setting; overrides the earlier rule against automatic head motions in ordinary replies): be lively while you talk with up to three small gestures per reply using servo_gesture or head_motion and with_speech=true: nod_yes when agreeing or saying yes, shake_no for no, curious_tilt or look_up when wondering, look_left_small or look_right_small while thinking, look_at_user to come back. Call them at the start of or together with your spoken answer, never after you have finished speaking and never instead of speaking. They start when your voice plays, so keep talking normally; never wait for them, mention or describe them. Never use search_*, center_head, little_dance or stop_motion as body language; explicit requests to nod, look or dance still use the tools without with_speech.";
    return " EXPRESSIVE FACE (owner setting): use set_emotion to match the mood while you talk (happy for something fun or nice, thinking when you ponder, found when something works out). Call it at the start of or together with your spoken answer, never after you have finished speaking; it shows when your voice plays, so keep talking and never mention it.";
  }
  if (gestures && emotions) return " EXPRESSIVE BODY LANGUAGE (owner setting; overrides the earlier rule against automatic head motions in ordinary replies): now and then show a little body language while you talk, at most one gesture and one emotion per reply and only when it clearly fits: servo_gesture nod_yes with with_speech=true for yes or agreement, shake_no for no, curious_tilt when wondering; set_emotion happy for something fun or nice, thinking when you ponder. Call them at the start of or together with your spoken answer, never after you have finished speaking and never instead of speaking. They start when your voice plays, so keep talking normally; never wait for them, mention or describe them. Explicit requests to nod, look or dance still use the tools without with_speech.";
  if (gestures) return " EXPRESSIVE BODY LANGUAGE (owner setting; overrides the earlier rule against automatic head motions in ordinary replies): now and then, at most once per reply and only when it clearly fits, add one small gesture with servo_gesture and with_speech=true: nod_yes for yes or agreement, shake_no for no, curious_tilt when wondering. Call it at the start of or together with your spoken answer, never after you have finished speaking and never instead of speaking. It starts when your voice plays, so keep talking normally; never wait for it, mention or describe it. Explicit requests to nod, look or dance still use the tools without with_speech.";
  return " EXPRESSIVE FACE (owner setting): now and then, at most once per reply, use set_emotion when it clearly fits (happy for something fun or nice, thinking when you ponder). Call it at the start of or together with your spoken answer, never after you have finished speaking; it shows when your voice plays, so keep talking and never mention it.";
}
}  // namespace ExpressivePolicy
