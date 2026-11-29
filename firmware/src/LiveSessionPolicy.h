#pragma once
#include <ArduinoJson.h>
#include <cstdint>
#include <cstddef>
#include <string>
namespace LiveSessionPolicy {
inline constexpr uint32_t toolDeadlineMs = 70000;
inline constexpr uint32_t replyDeadlineMs = 30000;
inline constexpr uint32_t playbackDeadlineMs = 5000;
// v31: a USB/text turn with no audio or tool call after this long is re-sent once.
inline constexpr uint32_t textRetryMs = 10000;
inline bool shouldRetryText(bool active, bool retried, uint32_t now, uint32_t sentMs) {
  return active && !retried && sentMs && static_cast<uint32_t>(now - sentMs) >= textRetryMs;
}
inline constexpr size_t maxMessageBytes = 192 * 1024;
// generationComplete ends generation, not the server turn or speaker playback.
inline bool turnComplete(JsonVariantConst content) {
  return content["turnComplete"].is<bool>() && content["turnComplete"].as<bool>();
}
inline bool audioPart(JsonVariantConst part) {
  const char* mime = part["inlineData"]["mimeType"] | "";
  const char* data = part["inlineData"]["data"] | "";
  return std::string(mime).compare(0, 9, "audio/pcm") == 0 && data[0] != '\0';
}
inline bool captureReady(bool queued, size_t pendingCaptures) {
  return queued && pendingCaptures == 0;
}
// v94: keep two mic captures queued (M5Unified has two slots) so a busy main loop (Live setup build,
// memory read) never leaves the microphone without a request; v93 lost about half of the speech
// recorded while connecting. Captures complete in order, so the oldest is done when fewer are pending.
inline constexpr size_t micSlots = 2;
inline bool queueMoreCaptures(size_t queued, bool ending) { return !ending && queued < micSlots; }
inline bool oldestCaptureDone(size_t queued, size_t pending) { return queued > 0 && pending < queued; }
// Speech lost while connecting: time the mic was ready minus audio actually buffered.
inline uint32_t lostMs(uint32_t readyForMs, uint32_t bufferedMs) { return readyForMs > bufferedMs ? readyForMs - bufferedMs : 0; }
inline bool canResume(bool recording, bool speaking, bool playing, bool toolPending) {
  return !recording && !speaking && !playing && !toolPending;
}
inline bool expired(uint32_t now, uint32_t start, uint32_t limit) {
  return start != 0 && static_cast<uint32_t>(now - start) >= limit;
}
}