# Vortex

> A melodic sampler and loop generator plugin for FL Studio (VST3, Windows).

Vortex turns melodic / instrumental samples into ready-to-use 4- or 8-bar loops:
drop a sample in, set the chop grid, hit **Slice**, and drag the result straight
onto FL Studio's Playlist.

> **Scope:** melodic and instrumental material only (synths, keys, strings,
> pads, vocals, etc.). Drum/percussion samples are intentionally not supported.

## Status

| Phase | Description | State |
|---|---|---|
| 0 | Spike: toolchain, CI, host tempo, playback, WAV export, external drag-and-drop, Rubber Band | ✅ in progress |
| 1 | Offline engine: import → analyze → time-map → slice → export | ⏳ |
| 2 | Arrangement engine (in-key transposition, styles, variations) | ⏳ |
| 3 | UI (minimal 3D, neutral palette, soft animations) + synced preview | ⏳ |
| 4 | Polish, optimise, package, release | ⏳ |

## Tech stack

- **C++23**, MSVC (latest)
- **JUCE 9.0.7** (VST3 instrument)
- **Rubber Band 4.0.0** (high-quality time-stretch / pitch-shift, formant preservation)
- **CMake 3.24+**, Ninja/Visual Studio generators

Everything is built and tested on GitHub Actions (`windows-latest`); no local
toolchain is required.

## Build & test (CI)

CI runs on every push and pull request:

```
cmake -S . -B build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target Vortex_VST3 VortexTests --parallel
ctest --test-dir build -C Release --output-on-failure
```

The packaged plugin (`Vortex-Windows-VST3.zip`) is uploaded as a workflow
artifact.

## License

GPL-3.0-or-later (required by the Rubber Band Library's GPL license).
