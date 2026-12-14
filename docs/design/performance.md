# Speed and memory on the ESP32-P4

What the panel's hardware rewards and punishes, for whoever speeds it up next. The figures are measured examples from one panel flying the simulator over Toronto, read from the `PANEL DRAW`, `PANEL PARTS` and `PANEL HEAP` lines ([Diagnostics](../guides/diagnostics.md#report-lines)). They are not specifications.

## Frame times

| Page | Frame | Frames a second |
| --- | --- | --- |
| Flight display over terrain | 58 ms | 16 |
| The same with the menu open | 67 ms | 15 |
| Moving map, 20 NM | 56 ms, worst 62 | 17 |
| Direct-to | 26 ms | 34 |

A touch is answered in the frame after it. The glass is read between the bands of every frame, about every 10 ms, and a touch that lands while a frame is being drawn abandons that frame at the next band.

## Drawing

- **Bands.** A frame is drawn as eight bands of 60 rows in internal memory and copied to the frame buffer by DMA. Six bands of 80 rows measured the same frame (58.6 ms over terrain) and took 64 KB more of internal memory, which the radio needs ([Internal memory](#internal-memory)). Ten bands of 48 rows were once estimated at 9 ms a frame more; by this measurement that estimate was too high, and they are untried.
- **Single precision.** Doubles and 64-bit integers are done in software. A table gone through in doubles costs ten times the same in single precision. The map's place gathering and its obstacle scan took 32 ms and 6 ms a frame in doubles; in single precision, and with a share done each frame, they take under 2 ms and 1 ms.
- **The cache.** The navigation tables are megabytes of flash, and the map's drawing empties the cache between two looks at them. Go through a table once, not once per rank, and a share each frame.
- **Blending.** Blending costs three times an opaque fill. The menu dims the picture with one shift and add per pixel and draws its keys opaque.

## Not tried yet

On the flight display, filling the terrain's pixels is about 24 ms of the 58 ms frame ([Flight display](../systems/flight-display.md#how-it-is-drawn)). No add-on chip can take that work: graphics chips that hang off a microcontroller draw 2D, and each must own the screen ([Graphics hardware](graphics-hardware.md)). These use the hardware the panel already has. None is measured.

- **The pixel accelerator.** The ESP32-P4 has a PPA that fills, alpha-blends, and scales, rotates and mirrors blocks of pixels. The firmware does not use it. It could take the flat fills and the menu's dimming. Espressif notes that its speed falls when other peripherals use PSRAM at the same time, so keep its work in internal memory where the bands already are. [ESP-IDF: PPA](https://docs.espressif.com/projects/esp-idf/en/stable/esp32p4/api-reference/peripherals/ppa.html)
- **Terrain at half resolution.** Fill the terrain at 400 × 240 and let the PPA's bilinear scaling double it into the band, then draw the instruments over it at full resolution. A quarter of the pixels to fill. Terrain is soft-edged, so the loss should barely show; red ground ahead and the horizon line must still be checked at full size. Each band needs its rows of the half-size picture, with one row of overlap at the band's edges.
- **Both cores on the terrain.** Core 1 draws everything. If core 0 has time between the attitude, GPS and radio tasks, it could fill half of each band's terrain while core 1 does the rest. Measure with [tools/Bench-Boots.ps1](../../tools/Bench-Boots.ps1) across several starts: core placement has misled a measurement here before ([Cores and tasks](#cores-and-tasks)).

## Cores and tasks

Core 1 runs the drawing loop and nothing else belongs on it. A task made with `xTaskCreate` starts on either core, and a driver it opens keeps its interrupt on that core for good.

The attitude sensor's task opens a 3 Mbaud UART. Before it was pinned, it landed on core 1 about one start in four, and every frame was then 5 ms slower until the next power-up (64 ms against 58.6, with the terrain fill, the tapes, the frame's preparation and the touch read each a tenth slower). The same build was fast on the next start, so the slowdown looked like chance and was blamed on unrelated changes. That task and the pod radio's are now pinned to core 0, and ten starts in ten measured 57.7 ms.

The rules that follow: pin every new task, open a driver with a busy interrupt from core 0, and measure more than one start. [tools/Bench-Boots.ps1](../../tools/Bench-Boots.ps1) resets the panel a number of times and prints each start's frame time and `PANEL CACHE` counters. A slow start showed in those counters as core 0 doing a third less and core 1 a little more, and in `PANEL BOOT` as `setup_done` 130 ms later. A good start reads about `l1i_miss=2.7M,3.6M` a frame over Toronto.

## Internal memory

Internal memory is the scarce one: 440 KB of heap, of which the two band buffers take 192 KB and the display driver about 47 KB. With the pod and a phone connected, the card mounted and its stores loaded, 78 KB of DMA-capable memory is left, the largest piece 65 KB (measured 2026-12-10 with `Q`).

Two drivers fail badly when it runs short, and both did on the bench in the first firmware with the phone link, when the band buffers took 256 KB and 14 KB was left:

- **The radio stops the panel.** The radio is a second chip on SDIO. Its driver copies each packet to send into about 1.7 KB of internal DMA memory and holds it until the bus has carried it; when it cannot have that memory it asserts (`transport_drv_ap_tx ... (copy_buff)`) and the panel restarts. The card shares the bus, so the copies pile up during a long read. With a phone taking fifty messages a second the panel restarted every nine seconds. Before that point the driver prints `no mem for stash buffer` for packets it could not receive.
- **The card does not mount.** Once the radios are up the memory is in pieces: 9 KB free and the largest 548 bytes, as the card mounted. The stock SD driver asks for 512 bytes in one piece for every sector it moves to or from a buffer that is not itself internal DMA memory, printed `sdmmc_read_sectors: not enough mem`, and the panel ran with no terrain, approaches or recording.

What keeps clear of both:

- Eight bands of 60 rows instead of six of 80: 64 KB back, at no measured cost in frame time.
- Nothing is handed to the radio unless that memory has room to spare (`firmware/panel/RadioRoom.h`): 32 KB for a message to the phone, 12 KB for a request to the pod. A message not sent is lost and the next one follows; `unsent` on the `PANEL PHONE` line counts them.
- The card's buffers are taken first, at start-up, while internal memory is whole: the terrain reader's and the recorder's 4 KB each, and one sector for the file system, which moves its sectors through it one a command and asks the heap for nothing afterwards (`terraincard::sectors` in `firmware/panel/TerrainCard.h`). More sectors a command would read the card faster and hold the bus longer; that is untried with the memory there is now.

So:

- Plain allocations of 512 bytes and more go to PSRAM (`heap_caps_malloc_extmem_enable(512)` at the top of `setup()`).
- Long-lived state comes from `psram::take` (`firmware/panel/Psram.h`).
- Tasks that never write the flash have their stacks in PSRAM: the terrain tasks, the phone's radio, the attitude sensor's reader and the sound feeder. The pod's radio and the recorder touch the flash and keep theirs in internal memory.
- The panel's own USB port starts only when asked for (USB disk, or `u`), because TinyUSB takes 46 KB of internal memory while it runs. The USB stack also costs 34 KB of static buffers even while off, because the core links it whole.

Check `Q` after adding a library or a task.

**Not tried: the radio's driver itself.** The panel reaches its Wi-Fi chip through Espressif's ESP-Hosted, linked prebuilt from the Arduino core: version 2.6.4 in core 3.3.4. The [RF Scope](https://github.com/thefatmoop/rf-scope-p4-c5) firmware (GPL-3.0, an ESP32-P4 with a software radio streaming over USB) patches ESP-Hosted 2.12.13 in two places that look like this page's failures: a received packet whose buffer could not be had is kept and read again, not lost ([esp-hosted-mcu issue 243](https://github.com/espressif/esp-hosted-mcu/issues/243)); and the send and receive tasks take turns on the SDIO bus, where the receiving one could hold it for tens of milliseconds. [ADSBin](https://github.com/Kemerd/ADSBin) found that the Wi-Fi chip's access point had to start before a heavy USB stream, or its calls hung. Either patch means building ESP-Hosted from source, and a newer version first: compare `no mem for stash buffer` and restarts with the phone link busy before and after.
