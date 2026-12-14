#pragma once
// Room for the radio to send.
//
// The radio is a second chip, reached over SDIO. Its driver copies every packet the panel sends into a
// block of internal DMA memory (about 1.7 KB, whatever the packet's size) and holds it until the bus
// has carried it. When it cannot have that block it does not refuse the packet: it stops the panel
// (`assert failed: transport_drv_ap_tx ... (copy_buff)`), which then restarts. The blocks pile up
// while the bus is busy, and the card is on the same bus: a long read of terrain with a phone taking
// fifty messages a second used all of it on the bench, 2026-12-10, and the panel restarted every nine
// seconds.
//
// So nothing is handed to the radio unless that memory has room to spare. A message not sent is lost:
// the phone's stream sends the next one 20 ms later, and the pod is asked again at once. The pod is
// let through with less room than the phone, because the airspeed comes over it.
#include <esp_heap_caps.h>

namespace radioroom {
constexpr size_t block = 2048;                               // One packet's copy, with its header.
constexpr size_t forPod = 12 * 1024, forPhone = 32 * 1024;   // Left free after the send.
inline bool has(size_t spare) {
  constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;
  return heap_caps_get_free_size(caps) >= spare && heap_caps_get_largest_free_block(caps) >= block;
}
}  // namespace radioroom
