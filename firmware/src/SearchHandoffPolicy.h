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
inline bool parallelConnect(bool enabled, size_t internalFree, size_t internalLargest) {
  return enabled && internalFree >= parallelInternalFree && internalLargest >= parallelInternalLargest;
}
enum class Stage { Idle, Queued, Searching, Reconnecting, Answering };
class Gate {
 public:
  Stage stage = Stage::Idle;
  bool active() const { return stage != Stage::Idle; }
  bool waiting() const { return active() && stage != Stage::Answering; }
  bool queue(size_t bytes, bool available, bool busy) {
    if (active() || !available || busy || !bytes || bytes > queryBytes) return false;
    stage = Stage::Queued; return true;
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
  void cancel() { stage = Stage::Idle; }
};
}