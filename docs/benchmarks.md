# Baseline benchmark

`VortexBenchmark` (built with `VortexTests`) runs the same analyse → plan →
Rubber Band render → six-variation path as the plugin on a deterministic
synthetic fixture (2 bars, 48 kHz, stereo, 120 BPM, 16 eighth-note slices)
and prints wall-clock timings, estimated audio-buffer memory, and the
audio-thread per-block cost of the preview player.

Run it locally after CI builds it:

    cmake --build build --config Release --target VortexBenchmark
    build/Release/VortexBenchmark.exe

## Item 1 baseline — 2026-12-20

Measured by the Item 1 PR CI run (`windows-latest`, `-A x64`, Release);
GitHub Actions run `50640677526`. Informational reference numbers for the RAM
(Item 2) and CPU/timer (Item 3) optimisation items, not asserted tests.

| Metric | Value |
|---|---|
| fixture | 48 kHz, 2 ch, 192,000 frames (4 s, 2 bars @ 120 BPM) |
| detected BPM | 119.900 |
| slices | 16 |
| variations | 6 |
| analysis | 22.5 ms |
| plan | 0.013 ms |
| render (Rubber Band R3) | 483.4 ms |
| variations | 5.5 ms |
| **total pipeline** | **511.5 ms** |
| source buffers | 1.465 MB |
| rendered loop | 1.465 MB |
| six variations | 8.789 MB |
| live buffers (source + loop + variations) | 11.719 MB |
| estimated peak buffers | 11.719 MB |

The dominant costs are the single Rubber Band stretch pass (~95 % of pipeline
time) and the six variation WAVs held in memory (~75 % of live buffer bytes),
followed by the source and rendered-loop buffers.

## CPU/timer snapshot — Item 3 PR run `50657764824`

`preview_us_per_block` is the wall-clock cost of filling one 512-frame host
block (48 kHz stereo) through `PreviewPlayer` — the per-block budget the
audio thread has to stay under.

| Metric | Value |
|---|---|
| preview per block | 4.648 µs |
| 2000 preview blocks | 9.295 ms |

Pipeline timings vary run to run (e.g. analysis 15.7 ms, render 380 ms on the
Item 3 run); the Item 1 baseline above is the reference for comparisons.