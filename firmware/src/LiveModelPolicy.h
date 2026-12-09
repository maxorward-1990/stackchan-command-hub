#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
// v117: Live model generations and session resumption (pure, host-tested).
namespace LiveModelPolicy {
inline bool has(const char* s, const char* part) { return s && part && std::strstr(s, part) != nullptr; }
// gemini-4-live (2026-12-02) and gemini-3.8-live call tools asynchronously (NON_BLOCKING) unless a declaration
// says "behavior":"BLOCKING" (4-live: only in its default MINIMAL thinking level, which we never change);
// they also accept speechConfig.languageCode. gemini-3.1-flash-live-preview is synchronous and knows neither.
// Extended-thinking/translate/transcribe variants are not conversation models for this robot.
inline bool newGeneration(const char* model) {
  return (has(model, "gemini-4-live") || has(model, "gemini-3.8-live")) &&
         !has(model, "extended-thinking") && !has(model, "translate") && !has(model, "transcribe");
}
inline bool blockingTools(const char* model) { return newGeneration(model); }
// Voice accent for speechConfig.languageCode from runtime speech_languages (sv-en speaks Swedish by default).
inline const char* voiceLanguage(const char* model, const char* languages) {
  if (!newGeneration(model)) return nullptr;
  if (languages && !std::strcmp(languages, "auto")) return nullptr;
  if (languages && !std::strcmp(languages, "en")) return "en-US";
  return "sv-SE";
}
// 2026-12-09 test: on gemini-4-live a turnComplete without audio came 0.1 s after our tool response (the async
// tool turn ending), and the robot ended the turn silently. If such a turn still arrives on a new-generation
// model, wait a bounded time for the answer instead of finishing the turn.
constexpr uint32_t asyncTurnWindowMs = 3000;   // turnComplete this soon after a tool response
constexpr uint32_t asyncAnswerWaitMs = 8000;   // then the real answer must start within this time
inline bool holdSilentTurnComplete(bool newGen, bool toolResponded, bool audioSinceTool, uint32_t sinceToolMs) {
  return newGen && toolResponded && !audioSinceTool && sinceToolMs < asyncTurnWindowMs;
}
// Session resumption: the server's handle is valid for 2 h after the last connection ended; keep a margin.
constexpr size_t handleMax = 512;
constexpr uint32_t handleLifetimeMs = 110UL * 60UL * 1000UL;
inline bool handleUsable(bool enabled, size_t len, uint32_t now, uint32_t savedMs) {
  return enabled && len > 0 && len <= handleMax && savedMs != 0 &&
         static_cast<uint32_t>(now - savedMs) < handleLifetimeMs;
}
// An unexpected drop during an active conversation (network glitch, server goAway after ~10 min) reconnects
// once with the handle and keeps listening; at most once per minute so a failing network cannot loop.
constexpr uint32_t resumeGapMs = 60000;
inline bool autoResume(bool enabled, bool wasActive, bool intentional, bool handle, uint32_t now, uint32_t lastMs) {
  return enabled && wasActive && !intentional && handle &&
         (lastMs == 0 || static_cast<uint32_t>(now - lastMs) >= resumeGapMs);
}
}  // namespace LiveModelPolicy
