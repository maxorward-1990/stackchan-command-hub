#pragma once
// v121 diagnostics: USB "heapmap" lists internal-RAM blocks (address, size, first bytes) so two maps taken before
// and after a feature show which allocations stay behind. Read-only; entries are collected into PSRAM first and
// printed after the walk (printing inside the walk could allocate while the heap lock is held).
namespace HeapMap {
void dump(unsigned minUsedBytes);
}
