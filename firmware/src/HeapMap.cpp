#include "HeapMap.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <cstdio>
#include <cstring>

namespace {
struct Entry { uintptr_t addr; uint32_t size; bool used; uint8_t head[16]; };
constexpr size_t kMax = 600;
struct Ctx { Entry* e; size_t n, usedCount, freeCount, skipped; size_t usedBytes, freeBytes; unsigned minUsed; };
bool walker(walker_heap_into_t, walker_block_info_t b, void* user) {
  Ctx& c = *static_cast<Ctx*>(user);
  if (b.used) { ++c.usedCount; c.usedBytes += b.size; } else { ++c.freeCount; c.freeBytes += b.size; }
  const bool keep = b.used ? b.size >= c.minUsed : b.size >= 1024;
  if (!keep) return true;
  if (c.n >= kMax) { ++c.skipped; return true; }
  Entry& x = c.e[c.n++];
  x.addr = reinterpret_cast<uintptr_t>(b.ptr); x.size = b.size; x.used = b.used;
  if (b.used && b.ptr) std::memcpy(x.head, b.ptr, sizeof x.head); else std::memset(x.head, 0, sizeof x.head);
  return true;
}
}  // namespace

namespace HeapMap {
void dump(unsigned minUsedBytes) {
  Entry* e = static_cast<Entry*>(heap_caps_malloc(sizeof(Entry) * kMax, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!e) { Serial.println("HEAPMAP error=no_psram"); return; }
  Ctx c{e, 0, 0, 0, 0, 0, 0, minUsedBytes ? minUsedBytes : 256};
  heap_caps_walk(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, walker, &c);
  Serial.printf("HEAPMAP begin min_used=%u internal_free=%u internal_largest=%u dma_largest=%u\n", c.minUsed,
                unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)));
  for (size_t i = 0; i < c.n; ++i) {
    char asc[17], hex[33];
    for (int k = 0; k < 16; ++k) {
      const uint8_t v = e[i].head[k];
      asc[k] = v >= 32 && v < 127 ? static_cast<char>(v) : '.';
      std::snprintf(hex + 2 * k, 3, "%02x", v);
    }
    asc[16] = 0;
    Serial.printf("HEAPMAP %c 0x%08x %u %s %s\n", e[i].used ? 'u' : 'f', unsigned(e[i].addr), unsigned(e[i].size), hex, asc);
    if ((i & 15) == 15) delay(5);  // let USB drain
  }
  Serial.printf("HEAPMAP end used_blocks=%u used_bytes=%u free_blocks=%u free_bytes=%u listed=%u skipped=%u\n",
                unsigned(c.usedCount), unsigned(c.usedBytes), unsigned(c.freeCount), unsigned(c.freeBytes), unsigned(c.n),
                unsigned(c.skipped));
  heap_caps_free(e);
}
}  // namespace HeapMap
