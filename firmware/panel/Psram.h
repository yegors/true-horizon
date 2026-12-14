#pragma once
// Long-lived state of any size that only the CPUs touch, kept in PSRAM. Internal memory is for
// the card's DMA reads and the band copies: a few kilobytes of globals taken from it leave the
// SD driver no room for its bounce buffer ("sdmmc not enough mem").
//
// The Arduino core adds PSRAM to the heap in initArduino(), after the global constructors have
// run, so a global made with make() starts in internal memory; setup() calls rehome() on each
// before any other task can see it. On the desktop both are plain malloc.
#include <new>
#include <stdlib.h>
#include <utility>
#if __has_include(<esp_heap_caps.h>)
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#endif

namespace psram {
inline void* take(size_t bytes) {
#ifdef MALLOC_CAP_SPIRAM
  if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM)) return p;
#endif
  return malloc(bytes);
}
template <class T>
T* makeArray(size_t count) {
  T* p = static_cast<T*>(take(sizeof(T) * count));
  if (!p) return nullptr;  // No memory at all: the caller says what it does without.
  for (size_t i = 0; i < count; i++) new (p + i) T();
  return p;
}
template <class T>
T* make() {
  return makeArray<T>(1);
}
// Moves `count` objects at `p` into PSRAM, if they are not there already and it has room.
template <class T>
void rehome(T*& p, size_t count = 1) {
#ifdef MALLOC_CAP_SPIRAM
  if (esp_ptr_external_ram(p)) return;
  T* q = static_cast<T*>(heap_caps_malloc(sizeof(T) * count, MALLOC_CAP_SPIRAM));
  if (!q) return;
  for (size_t i = 0; i < count; i++) {
    new (q + i) T(std::move(p[i]));
    p[i].~T();
  }
  free(p);
  p = q;
#else
  (void)p;
  (void)count;
#endif
}
}  // namespace psram
