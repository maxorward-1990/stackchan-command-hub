#pragma once
#include <cstddef>
// A fresh Live turn carries the result; old tool IDs never cross connections.
namespace SearchHandoffPolicy {
constexpr size_t queryBytes = 600;
constexpr size_t resultBytes = 12288;
constexpr size_t packetBytes = 16384;
// v97: the new Live session may connect while Tavily runs (parallel TLS), only when enabled and internal RAM
// has room for the small TLS/socket allocations (large TLS buffers go to PSRAM, see TlsAllocPolicy).
// If that parallel session fails, the search continues and Live reconnects after the result, as before v97.
constexpr size_t parallelInternalFree = 40000;
constexpr size_t parallelInternalLargest = 12000;
// v99 (task 14): two TLS sessions at once made the hardware AES fail ("esp-aes: Failed to allocate
// memory"): it needs internal DMA bounce buffers for PSRAM records. Parallel only with DMA headroom.
constexpr size_t parallelDmaLargest = 16384;
inline bool parallelConnect(bool enabled, size_t internalFree, size_t internalLargest, size_t dmaLargest) {
  return enabled && internalFree >= parallelInternalFree && internalLargest >= parallelInternalLargest &&
         dmaLargest >= parallelDmaLargest;
}
// v99: Wikipedia/Commons tools (Visual) use the same handoff: Live closes, the fetch runs alone and the
// result arrives as a new turn. Never parallel. A resumed visual answer may chain one more visual tool
// (search_internet_images -> show_internet_image) up to maxHops per user turn; a search never repeats.
enum class Kind { Search, Visual };
// v116: after an image search found nothing, Gemini repeated almost the same search 3-4 times (each one a
// Live close + reconnect, ~5 s of silence, and fragmented RAM). A further image search in the same chain is
// answered at once, without a handoff, so the model tells the user instead.
inline bool blockRepeatImageSearch(bool chained, bool lastSearchEmpty, bool isImageSearch) {
  return chained && lastSearchEmpty && isImageSearch;
}
constexpr unsigned maxHops = 3;
// v119: Wikipedia/Commons may also connect in parallel, but only with more internal DMA headroom than Tavily
// (v99 failed with esp-aes allocation errors when RAM was fragmented; v118 keeps ~31 KB largest block).
// 20 KB, not 24 KB: with a microWakeWord model loaded the largest block is ~23.5 KB, and Tavily already runs
// in parallel at 16-20 KB without esp-aes failures.
constexpr size_t visualParallelDmaLargest = 20480;
// Image downloads stay sequential: measured 2026-12-09, a parallel Live TLS slowed the JPEG fetch by ~1 s and
// ate the whole gain (9.3-10.0 s vs 8.8-9.4 s), while Wikipedia text answers went 7.0 -> 5.6-6.4 s.
inline bool parallelAllowed(Kind kind, size_t dmaLargest, bool imageDownload = false) {
  return kind == Kind::Search || (!imageDownload && dmaLargest >= visualParallelDmaLargest);
}
enum class Stage { Idle, Queued, Searching, Reconnecting, Answering };
class Gate {
 public:
  Stage stage = Stage::Idle;
  Kind kind = Kind::Search;
  unsigned hops = 0;
  bool active() const { return stage != Stage::Idle; }
  bool waiting() const { return active() && stage != Stage::Answering; }
  bool queue(size_t bytes, bool available, bool busy, Kind k = Kind::Search) {
    const bool chain = stage == Stage::Answering && k == Kind::Visual && hops < maxHops;
    if ((active() && !chain) || !available || busy || !bytes || bytes > queryBytes) return false;
    kind = k; ++hops; stage = Stage::Queued; return true;
  }
  void searching() { stage = Stage::Searching; }
  bool result(size_t bytes) {
    if (stage != Stage::Searching || !bytes || bytes > resultBytes) return false;
    stage = Stage::Reconnecting; return true;
  }
  bool ready() {
    if (stage != Stage::Reconnecting) return false;
    stage = Stage::Answering; return true;
  }
  void cancel() { stage = Stage::Idle; kind = Kind::Search; hops = 0; }
};
}