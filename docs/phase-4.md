# Phase 4 - Polish, performance, packaging and release (v1.0.0)

Goal: finish the v1.0.0 Windows VST3 release without changing the loop engine
contract, session state format, preview protocol or Onyx layout.

## Scope

| In | Out |
|---|---|
| Audio-thread preview hot-path optimisation | New engine features or additional formats |
| Lower transient memory / CPU in variation generation | Live re-render without SLICE |
| Audition fallback polish across view states | MIDI-triggered sampling |
| Versioned VST3 package with docs and SHA-256 | Code signing / installers |
| Tag-driven GitHub release pipeline | macOS/Linux builds |

## Shipped behaviour

### 1. Release version and footer

`CMakeLists.txt` now declares `project(Vortex VERSION 1.0.0)`. The existing
`VORTEX_VERSION` compile definition feeds the plugin metadata and the Onyx
footer (`V1.0.0 · ONYX`), so the displayed version can no longer drift from the
built product version.

### 2. Preview playback hot path (`Core/PreviewPlayback.*`)

* The wrapped Hermite tap indices (`i-1, i, i+1, i+2`) and fractional `t` are
  resolved once per output sample and shared by the channels; previously each
  output channel repeated the floor/modulo and interpolation work.
* Mono clips are interpolated once and the left sample is copied to the right
  output instead of running a second identical Hermite pass. Stereo clips keep
  independent channel reads.
* The left-absent / right-present output layout still writes the right channel.
* The render path remains allocation-free, lock-free and `noexcept`; outputs,
  fades, master gain, sync and loop wrap are unchanged.

### 3. Variation generation memory and passes (`Core/Arrangement.*`)

* `generateVariations()` builds one DC-free copy of the rendered loop and shares
  it as the read-only base for every non-straight style. Previously each of the
  five rearranging styles copied the full loop and re-ran DC removal.
* `Straight` still returns an untouched copy of the rendered loop, so existing
  byte-identical semantics and determinism tests are preserved.
* Peak memory and work per generation request drop by the removed temporary
  copies; the audio results are unchanged.

### 4. Audition polish (`Plugin/PluginEditor.*`)

* `hasAnyPreviewClip()` includes the cached analysed source clip, so the round
  header preview button is enabled as soon as the sample is analysed; the
  existing toggle logic then falls back to the input clip until a rendered loop
  or variation exists.
* The `INPUT` pill, waveform click, tile clicks, main row and play/pause button
  keep sharing the same fade-switch preview handshake.

### 5. Packaging (`/.github/workflows/ci.yml`)

The CI `Package VST3` step now stages and compresses:

```
Vortex-1.0.0-Windows-VST3.zip
  Vortex.vst3/          (Windows x64 VST3 bundle)
  README.md
  CHANGELOG.md
  LICENSE
Vortex-1.0.0-Windows-VST3.zip.sha256
```

The version is read from `CMakeLists.txt` so the zip name follows the project
version. The workflow artifact name remains `Vortex-VST3-Windows` and contains
both files.

### 6. Tag-driven release

Pushes of tags matching `v*` (for example `v1.0.0`) run the same Windows build
and tests, then a `release` job with `contents: write` downloads the artifact
and runs `gh release create` with generated notes, attaching the zip and its
checksum. Branch and pull-request runs skip the release job.

## Install (FL Studio, Windows)

1. Download and unzip `Vortex-1.0.0-Windows-VST3.zip`.
2. Copy the `Vortex.vst3` folder to `C:\Program Files\Common Files\VST3` (or
   another VST3 search path configured in FL Studio).
3. Rescan plugins in FL Studio and load **Vortex** as an instrument.

Renders and drag-ready WAVs remain in `Documents/Vortex/Renders/`.

## Tests added

`Tests/CoreTests.cpp` extends `testPreviewPlayback()`:

* 96 kHz stereo clip on a 48 kHz host: host-synced phase advances at half the
  host rate, and left/right channels keep separate constant levels after
  resampling.
* Right-channel-only output layout: preview remains audible and writes the
  right channel when the left buffer is null.

Existing arrangement determinism, style semantics, length, splice quality and
preview sync tests guard the optimised paths.

## CI verification

`VortexCoreTests` and `VortexTests` must stay green on `windows-latest`; the
VST3 target builds in Release; the `Vortex-VST3-Windows` artifact contains the
versioned package and checksum.

## Known limitations after v1.0.0

* Windows x64 VST3 only; no VST2, AU, AAX, standalone or code-signed installer.
* 4/4 is assumed for bar length and accenting.
* Changing transpose, seed, grid, bars or host tempo after a render still
  requires pressing SLICE again; there is no live re-render.
* Old files in `Documents/Vortex/Renders/` are not garbage-collected because
  FL Studio projects may reference them.
* The preview remains a dry 0.85-gain audition bus, not a mastered monitor path.

See `CHANGELOG.md` for the v1.0.0 release summary.
