# Performance report – Waveshare ESP32-S3 1.85C

All numbers were measured on the real 1.85C board (COM3) on 2026-12-14 with the serial commands `fps`, `status` and
`bench` (`src/hardware/esp32/Esp32Bench.cpp`, `App::benchScreens`). Desktop numbers are listed separately and say
nothing about the ESP32.

Terms used below:

- **FPS / frame time**: how often the main loop produces a new frame (`fps` command).
- **render time**: CPU time to draw a frame into the PSRAM framebuffer.
- **present time**: time to send the changed rectangle to the panel over QSPI.
- **animation update**: the eyes and behaviour run every loop iteration with real elapsed time (frame-independent).

## 1. Starting point (firmware 0.3.1)

| Scene | FPS | frame | render | present |
|---|---|---|---|---|
| Eyes, idle | 19–23 | 46–55 ms | 36–45 ms (max 70) | 9–10.5 ms |
| To-do screen | 18.4 | 55 ms | 45 ms (max 84) | 10.5 ms |

## 2. Root causes found

1. **Build flags.** The Arduino core compiles with `-Os`. The renderer is floating-point heavy, and `-Os` left
   it about twice as slow as `-O2`.
2. **Display transfer.** `Arduino_GFX::draw16bitRGBBitmap` sent the pixels synchronously in small pieces. Measured
   rate: 6.7 MB/s, against the 20 MB/s that 40 MHz QSPI allows.
3. **Eye renderer.** It evaluated a signed distance field and a square root for every pixel of every edge tile, and
   blended colours in float.
4. **One core.** The second core of the ESP32-S3 was idle.
5. **Menu drawing.** The UI painter evaluated the distance field for every pixel of every shape, inside areas too,
   and checked the round clip per pixel. A full dashboard draw took **112 ms**, which caused the hiccups in screen
   transitions.
6. **Storage on the render loop.** Saving a full task list (22 KB) to LittleFS takes **371–386 ms**, and that froze
   the eyes during a sync.

## 3. Optimisations (all kept)

| Change | Where |
|---|---|
| `-O2` for the project code (`build_unflags = -Os`) | `platformio.ini` |
| Queued DMA QSPI transfers using 2 × 8192-pixel ping-pong buffers in internal RAM. Only the dirty rectangle is sent. | `WaveshareDisplay` |
| Eye renderer: colour LUT, packed `maxRGB565`, 4×4 sub-tiles that skip or fill solid areas without per-pixel work | `EyeRenderer` |
| Rendering split over both cores (eye rows on core 0 via `Esp32Worker`); the desktop test verifies a pixel-identical result | `IWorker`, `Esp32Worker` |
| UI painter: convex shapes evaluate only the edges per row and fill the inside as a span; integer blending; round clip per row; real triangles | `src/ui/Painter.cpp` |
| Task list saved on a background FreeRTOS task (core 0, priority 1). The ACK to the phone still waits for the finished write. | `AsyncFileStore`, `RobotLink::startSave` |
| Menu screens redraw only when their content changes | `MenuScreen` |
| Bench objects moved off the 8 KB loop stack (found a stack-canary crash in `bench`) | `Esp32Bench.cpp` |

## 4. Results

### Eyes (idle animation)

| Step | FPS | frame | render | present |
|---|---|---|---|---|
| 0.3.1 baseline | 19–23 | 46–55 ms | 36–45 ms | 9–10.5 ms |
| `-O2` + DMA present | 39–42 | 27.7 ms | 21–23 ms | 4.0 ms |
| + LUT, sub-tiles | 49–50 | 22.5 ms | 16–18 ms | 4.3 ms |
| + both cores | **58–60** | 17.2 ms | 12.8 ms (max 15.8) | 3.8 ms |
| Happy | 57.7 | 17.2 ms | 12.9 ms | 3.8 ms |
| Love (heart shape, heaviest) | 51.7 (min 46) | 18.9 ms | 14.1 ms | 4.2 ms |

Version 0.4.0 after a fresh boot reported `fps: 59.1 (avg 59.2)` in `status`.

### Full redraw of each screen (best of 5; transitions only)

| Screen | before | after |
|---|---|---|
| Eyes | 21.7 ms | 20.2 ms |
| Übersicht (dashboard) | 112.0 ms | 21.5 ms |
| Musik | 47.6 ms | 20.5 ms |
| Bluetooth | 31.8 ms | 20.4 ms |
| Gerät | 32.3 ms | 22.3 ms |
| Aufgaben | 57.0 ms | 14.4 ms |

The steady state of a menu screen is 60 FPS with 0 ms present time, because nothing is redrawn while nothing
changes. A transition frame costs one screen render plus `shiftAndDim` (14.1 ms), so it runs at roughly 28–30 FPS
for its ~260 ms.

### Micro benchmarks (240 MHz, `-O2`)

- 100 k `sqrtf`: 37 ms
- 100 k float divisions: 29 ms
- 100 k mul-adds: 2.7 ms
- 100 k rounded-box SDF: 54 → 41 ms
- Full-screen DMA present: 13.9 ms (18.7 MB/s)
- Eye-region DMA present: 3.8 ms

## 5. Touch response

Touch is read once per loop iteration. The frame time dropped from about 50 ms to about 17 ms, so the time from a
touch to the frame that shows the reaction is now at most about 2 frames, roughly 35 ms (before: about 100 ms). This
figure is **derived from the measured frame times**; latency was not measured end to end with a camera or
oscilloscope. Menu taps fire on release without waiting for a double-tap timeout.

## 6. Memory (0.4.0, after boot)

| | Value |
|---|---|
| PSRAM | 8 388 608 bytes, 7 971 504 free (framebuffer 259 200 bytes plus the to-do state) |
| Internal heap free | 132 416 bytes, minimum 132 400 (0.3.1: ~175 KB) |
| Extra internal RAM since 0.3.1 | 32 KB DMA buffers, 4 KB render worker stack, 6 KB save task stack, AMS client |
| Static RAM (linker) | 42 236 bytes (12.9 %) |
| Flash | 1 005 618 bytes (15.3 % of the app partition) |

The render loop makes no heap allocations; the desktop soak counts them. The minimum free heap stayed stable during
the board runs. A multi-hour run on the board is **still to be done**.

## 7. Desktop (SDL2 / Win32 emulator, not ESP32 evidence)

The 30-minute simulated soak test (`robot_eyes_tests`, regression) covered 97 477 frames, 512 actions and 157 swipes:

- Average frame CPU time, first 10 % vs last 10 % of the run: 66.9 vs 67.5 µs (idle PC); 110.8 vs 90.6 µs in a second
  run while six firmware builds ran in parallel. Neither run shows growth.
- Heap allocations in the loop: 0.
- The emulator stays on Direct3D 11.
- Sleep mode runs at 15 FPS on purpose and is not counted as a frame-rate failure.

## 7a. Firmware 0.5.0 – performance

**Measured on the board (1.85C, 2026-12-15, serial console):**

| Scenario | Result |
|---|---|
| Eyes, awake | 59.0–59.6 FPS; frame 16.9 ms = render 12.1 ms + present 4.1 ms |
| Dashboard screens (overview, music without a track, tasks, Bluetooth, device) | 58.7–60 FPS, redraw only on change; one screen switch costs up to 38.8 ms once |
| Sleep (`sleep`) | 15 FPS on purpose, backlight stays at 85 %, BLE stays connected |
| 4 min idle soak, iPhone connected | average 57.7 FPS, heap 131 216 bytes free at start and end, PSRAM unchanged, no automatic sleep |

Not measured yet: the music screen with a real cover, and the time of a cover transfer (needs music playing and
Bluefy with covers switched on).

What the code does:

- **Cover drawing:**
  - `Painter::image565` copies the 96 × 96 cover row by row.
  - Only the 12 px corner rows are blended.
  - The music screen redraws only when the cover version, the view or the text changes. While a cover is on its way,
    the loading dots redraw about every 60 ms, like the progress bar while music plays.
- **Cover transfer:** 18 448 bytes through the existing frame transport, about 102 frames at MTU 185.
  - The BLE work runs in the NimBLE host task and the event queue, as before.
  - The render loop never waits for it.
  - Expected time: 1.5–3 s per cover, depending on the connection interval iOS picks. This is an estimate, not
    measured yet.
  - The same album again is served from the cache, so there is no second transfer.
- **Memory:**
  - The cover cache takes ≈ 74 KB of PSRAM (4 covers).
  - The event buffer grew by 672 bytes.
  - Linker figures for 0.5.0 (`robot_eyes_185c`): static RAM 48 300 bytes (14.7 %), flash 1 023 614 bytes (15.6 %).
    That is +6 KB RAM and +18 KB flash vs 0.4.0.
- **Sleep:** renders at the reduced 15 FPS on purpose, and the display stays on.
- **Idle animations:** four new ones (eye roll, wiggle, daydream, shy smile). They use the same step list, with no
  allocations and no extra per-frame work.
- **Desktop soak (0.5.0)**, 30 simulated minutes:
  - 81 793 frames, 657 actions, 10 × sleep and wake by double tap.
  - 0 heap allocations in the loop.
  - Frame cost 126 vs 182 µs (first vs last tenth), measured while six firmware builds ran in parallel on the same
    PC. The test's no-slowdown check passed. The earlier idle-PC run showed no growth.

## 8. Still open

- Measure on the board: FPS on the music screen with a cover, cover transfer time, and double-tap
  recognition through the CST816 (needs a finger on the display).

- A long run (several hours) on the board, with BLE connected and syncs happening.
- The background save path on the board with a real iPhone. It is covered by desktop tests, and the board boots and
  renders with it.
- End-to-end touch latency measurement.
