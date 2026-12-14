#pragma once
#include <cstddef>
#include <cmath>
#include <cstdint>
namespace DisplayPolicy {
constexpr size_t maxTitle = 80;
constexpr size_t maxText = 2400;
constexpr size_t maxItems = 6;
constexpr int panelHeight = 70;
constexpr size_t panelLines = 3;
constexpr size_t maxPanelLines = 90;
constexpr unsigned pageMs = 4000;
inline size_t pageIndex(unsigned elapsedMs, size_t lineCount) {
  size_t pages = (lineCount + panelLines - 1) / panelLines;
  return pages ? (elapsedMs / pageMs) % pages : 0;
}
// v120 (F3): what the bottom panel currently shows, so a composed image face is pushed to the LCD only when
// it changes (a full 320x240 push costs ~55 ms; subtitles stay up to a minute after an answer).
// Text: content generation + page; widgets (clock/timer) may change every second; 0 = no panel.
inline uint32_t panelKey(bool text, uint32_t generation, size_t page, bool widget, uint32_t nowMs) {
  if (text) return 0x80000000u | ((generation & 0x7FFFFu) << 12) | static_cast<uint32_t>(page & 0xFFFu);
  if (widget) return 0x40000000u | ((nowMs / 1000u) & 0x3FFFFFFFu);
  return 0;
}
inline bool textFits(size_t title, size_t text) {
  return title <= maxTitle && text > 0 && text <= maxText;
}
// v104: any non-negative number up to 1e9; values above 100 are drawn relative to the largest bar
// (Gemini sent populations like 980, which used to fail and flash the error face).
constexpr double maxBarValue = 1e9;
inline bool barValue(double value) { return std::isfinite(value) && value >= 0 && value <= maxBarValue; }
/** Bars are percentages (scale 100, "%" shown) unless some value exceeds 100; then scale = largest value. */
inline double barScale(double largest) { return largest > 100 ? largest : 100; }
inline bool barPercent(double scale) { return scale <= 100; }
}