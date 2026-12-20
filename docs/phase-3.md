# Phase 3 - Obsidian UI + synced preview (shipped)

Goal: replace the Phase 1/2 panel UI with the chosen **Concept A - Obsidian**
design and give the rendered loop / variations a real-time, host-synced
audition path without another render pass or any audio-thread allocation.

## Scope

| In | Out (later phase) |
|---|---|
| Obsidian visual system: matte graphite, raised cards, amber accent, soft motion | Resizable / multi-theme UI |
| Fixed 720 x 768 editor matching the selected mockup | MIDI-triggered sampler playback, drag-out of MIDI |
| Real-time clip auditioner in `Core/PreviewPlayback.*` (JUCE-free, unit-tested) | Mastered monitor path, metering |
| Host-synced loop phase from PPQ / sample position, free-run when stopped | Tempo-following re-render without SLICE |
| Click-to-audition on waveform, main tile and variation tiles | Waveform recording / editing |
| Lock-free editor -> audio thread clip handshake with generation acks | Multiple simultaneous preview voices |

## Shipped behaviour

### 1. Obsidian layout (720 x 768)

| Region | Contents |
|---|---|
| Header (y 22..66) | Raised mark (orbital rings), `VORTEX` wordmark, `MELODIC SAMPLER - LOOP INSTRUMENT`, round preview play/pause, live pill (`VST3 - READY / WORKING / PLAYING`) |
| Sample card (y 78..236) | Music-note badge, file name + format/duration/rate/channels/key line, `LOAD SAMPLE` ghost button, recessed waveform well (source peaks before slicing, rendered loop peaks with bar/slice regions after) |
| Readout cards (y 248..310) | `TEMPO` (amber, live host BPM), `KEY` (analysed or transposed key), `BARS` and `GRID` (click for dark popup menus) |
| Action row (y 322..380) | Large amber 3D `SLICE` button, transpose dial card (arc gauge, click for -12..+12 menu, mouse wheel nudge, double-click reset), `SHUFFLE`, `GENERATE` |
| Style chips (y 392..422) | `All styles`, `Straight`, `Drop`, `Stutter`, `Roll`, `Reverse`, `Half Time`; selected chip is inset with amber text |
| Status strip (y 432..462) | 3 px progress track (amber gradient) + single-line status/error text |
| Lower grid (y 472..728) | Main `DRAG TO FL STUDIO` tile (amber gradient arrow, tag `MAIN LOOP - WAV 24-BIT`) + 2 x 3 variation tiles with real mini-waveform peaks, style title, grip dots and style-specific subtitle |
| Footer (y 732..754) | `RENDERED LOCALLY - 48 KHZ / 24-BIT WAV + ACID` and `SEED XXXX - STATE` |

Palette: background `#0b0c0f` with a faint warm top glow, panels `#14161a`
to `#1b1e24`, text `#eef0f3`, muted `#8b93a1`, amber accent `#e2b680` (deep
`#b8874c`, bright `#f0c892`). Cards use soft dark drop shadows, a faint top
highlight and rounded corners. Buttons, chips, stat cards and tiles animate
hover/press/selection on a 30 Hz timer that stops once values settle.

Implementation lives in `Source/Plugin/PluginEditor.h/.cpp`:
`VortexLookAndFeel` (dark popup menus), `VortexButton` (Primary / Ghost / Mini /
Round), `VortexStatCard`, `VortexTransposeDial`, `VortexWaveform`,
`VortexStyleChip`, `VortexDragTile`, `VortexVariationTile`, all owned by
`VortexAudioProcessorEditor`. `juce::Label`, `ComboBox`, `TextButton` and
`ProgressBar` controls from the old editor are gone; the status strip, header
and footer are painted directly by the editor.

### 2. Preview playback core (`Core/PreviewPlayback.*`)

`vortex::preview::PreviewPlayer` is JUCE-free so `VortexCoreTests` can exercise
it directly.

```
RenderInfo render (const AudioClip* clip, const HostTransport& host,
                   bool enabled, float* const* output,
                   int numOutputChannels, int numFrames) noexcept;
```

* **No allocation, locks or file access** on the audio path. Outputs are
  cleared first; reads come straight from the planar `AudioClip`.
* **Rate handling** - the read head advances by `clipRate / hostSampleRate`
  clip frames per host frame. Samples are read with 4-point, 3rd-order cubic
  Hermite interpolation using wrap-around neighbours, so 44.1 kHz clips play
  correctly on a 48 kHz host and loop seams are smoothed.
* **Channel handling** - mono clips are mirrored to stereo; stereo clips keep
  their channels.
* **Loop wrap** - positions and jump targets are reduced modulo the loop length
  (negative values wrap forward).
* **Envelope** - 8 ms linear fade-in / fade-out and 0.85 master gain
  (`-1.4 dB`). The engine fades in on start, and fades out on stop before the
  clip is dropped.
* **Host sync** - `HostTransport` is filled once per `processBlock`:
  * transport rolling + PPQ available:
    `phaseHost = wrap(ppq * (60 / bpm * hostSampleRate), loopHostFrames)`;
  * transport rolling without PPQ but with `timeInSamples`:
    `phaseHost = wrap(timeSamples, loopHostFrames)`;
  * transport stopped (or no timing data): free-run from the player's own
    `freePhaseHostFrames` at the loop rate, so the Preview button works without
    rolling the DAW. Fallback BPM when the host has none is 120.
* `RenderInfo` reports `audible`, `phase` (0..1 at the end of the block, or -1
  when stopped) and `hostSynced`.

### 3. Processor hosting and ownership handshake

`VortexAudioProcessor` owns the preview engine and the audio-thread-only
`previewActiveClip` / `previewActiveGeneration` pair.

```
installPreviewClip (const AudioClip* clip, uint64 generation)   // message thread
getAcknowledgedPreviewGeneration()                               // message thread
setPreviewEnabled (bool) / isPreviewEnabled() / isPreviewAudible() / getPreviewPhase()
```

* `installPreviewClip` stores the raw pointer first (relaxed) and then the
  generation (release). `processBlock` loads the generation with acquire; if it
  changed it picks up the pointer and renders with that clip. At the end of the
  block it stores the rendered generation into `previewAckedGeneration`
  (release).
* The editor owns `std::shared_ptr<const AudioClip>` for the main loop and
  each variation and retires replaced clips. A retired clip is freed only when
  `retiredGeneration < acknowledgedGeneration`: an acknowledgement equal to the
  retired generation would still allow a block that is currently using it to be
  in flight.
* Switching previews while one is active fades out first: the editor calls
  `setPreviewEnabled(false)`, waits ~45 ms (`Timer::callAfterDelay` + a token
  and `SafePointer` guard), then publishes the new clip and enables preview
  again, which fades in. Stopping and clearing also drops the installed clip
  only after the same delay.
* Editor teardown disables preview, waits briefly, publishes null and waits up
  to 300 ms for the ack. Any retired clips not acknowledged by then (e.g. the
  host stopped calling `processBlock`) are parked in a process-lifetime zombie
  list instead of being freed under a potentially running audio callback.
* `prepareToPlay` / `releaseResources` reset the player and phase/audible
  atomics; host BPM, sample rate, playing and has-tempo flags are exposed as
  UI accessors. `SessionState` and the v3 XML format are unchanged.

### 4. Editor preview interaction

* Header round button toggles play/pause for the last previewed selection.
* A single click (no drag) on the main tile or a variation tile starts/stops
  its preview. Dragging still exports the WAV and starts the external drag.
* Selected tile(s): amber outline/glow on the tile, pause icon and armed state
  on the round preview button, and the header pill reads `VST3 - PLAYING`.
* The waveform and the selected variation tile show a moving amber playhead
  driven by `processor.getPreviewPhase()` sampled in the 30 Hz editor timer
  (only animated components repaint; unchanged phases are skipped).
* Preview clips are copies of `EngineResult::loopAudio` / `variation.audio`
  made once when the render completes; no clip is touched from the audio
  thread while the editor rebuilds results.
* Changing bars, grid, transpose, style or seed invalidates the render, stops
  and clears preview, and asks for a rebuild as in Phase 2. Changing host tempo
  after a render does the same from the editor timer.

## Tests added

`Tests/CoreTests.cpp` -> `testPreviewPlayback()` (JUCE-free, run by
`VortexCoreTests` in CI):

* disabled preview and null clip render silence and report phase -1;
* free-run mono clip: audible while host is stopped, fade-in starts at zero,
  master-gain level 0.425 for a 0.5 clip, mono is mirrored to both channels,
  phase advances at the loop rate and wraps cleanly after ten blocks of a
  4800-frame loop;
* PPQ sync at 120 BPM (ppq 1.0 -> +0.25 bar + block), bar-line wrap at ppq 4.0,
  negative PPQ wrap, and half-tempo doubling of the PPQ offset;
* `timeInSamples` fallback when PPQ is absent;
* 44.1 kHz clip on a 48 kHz host: loop-rate phase and resampled level;
* fade-out block: starts from current gain, reaches silence inside the block,
  reports phase -1 and `audible` true for the fade block, then stays silent.

`CTest` runs both `VortexCoreTests` and `VortexTests`; the VST3 build
(`Vortex_VST3`) is compiled by the same workflow and uploaded as
`Vortex-VST3-Windows`.

## Known limitations / follow-ups

* Preview is dry and fixed at 0.85 gain; no per-channel balance, metering or
  host-automatable preview level yet.
* The preview always plays the loop at the tempo it was rendered at. If the
  host tempo changes after rendering, the editor invalidates the render and
  asks for SLICE again instead of time-stretching live.
* External drag-and-drop still leaves the WAV in `Documents/Vortex/Renders/`;
  there is no cleanup/GC of old renders.
* The window is fixed at 720 x 768 (not resizable).
* Master-bus rendering and other plugin formats remain Phase 4 work.
