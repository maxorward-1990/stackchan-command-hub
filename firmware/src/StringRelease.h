#pragma once
// v122: Arduino String keeps its whole buffer on `s = ""` (and on assignment of anything that fits), so a 3-4 KB tool
// result stayed allocated for the whole uptime. Results are built by worker tasks, and malloc puts blocks <= 4 KB in
// internal RAM: the leftovers split the largest internal block (29.7 -> 7.9 KB after 3 searches, measured with
// `heapmap` 2026-12-14) below the wake word's 8 KB DMA start guard. Moving the string into a temporary frees it.
#include <Arduino.h>
#include <utility>
inline void releaseString(String& s) { String dead(std::move(s)); }
