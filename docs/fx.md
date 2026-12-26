# Effect rack

The `FX` tab of the mode switch opens eight effect slots. The rack runs on the
finished chop render, so the loop you export is the pad you built plus the
rack you set.

## Use

1. Press `SLICE` to render the loop.
2. Open `FX`. The rack shows eight tall cards in a single row. Each card shows a
   power icon (filled when on, outline when off), the effect name, drag dots,
   a display well with a stylised effect curve, amount and mode pills, and
   Amount / Tone parameter controls at the bottom (the amount readout shows
   `OFF` when the slot is disabled).
3. Click a card to turn that slot on or off, drag horizontally on a card
   (about 2 px per percent, clamped 0..100) or roll the mouse wheel over it to
   nudge the amount in 5% steps. Dragging or wheeling a disabled slot enables
   it when the amount changes. Right-click for the full menu:
   * `Turn On` / `Turn Off` – bypass the slot.
   * `Effect` – Low Pass, High Pass, Drive, Chorus, Delay, Reverb, Gate,
     Stutter, Halftime, Resample, Movement, Filter, Tape Stop or Freeze.
   * `Mode` – effect-specific variants (e.g. Hall / Room / Plate / Shimmer for
     Reverb).
   * `Amount` – 0..100 in ten-point steps (the slot's depth/mix).
   * `Tone` – 0..100 post-effect low-pass; 100 is fully open, while lower
     values darken the effect output from 18 kHz down to 400 Hz.
   * `FX Presets` – the full built-in rack library (and user presets from the
     PRESET browser).
   * `Reset` – effect amount back to 50, mode to Std and slot off.
   * `Clear Rack` – all eight slots off and back to their default effects.
4. Use the global FX page controls: `COLLAPSE UNUSED` and `BYPASS ALL FX` on
   the header row beside `FX MIX` (scales every enabled slot), `FX ONLY` (wet
   signal without the dry loop) on the header row, `INCLUDE FX TAIL` (append two
   seconds of silence so delays and reverbs ring out) under the cards, and the
   master HP/LP filter knobs in the footer where Chops keeps the central MIX
   dial. The top-bar BYPASS pill also mirrors the global rack bypass.
5. Press `PROCESS`. The rack runs in slot order, front to back, then the final
   WAV is written and can be auditioned or dragged to the DAW.

Choosing an effect or an amount turns the slot on. A slot that is off passes
its input through unchanged.

## Effects

| Effect | Amount controls |
|---|---|
| Low Pass | Cutoff from 12 kHz (0) down to 500 Hz (100) |
| High Pass | Cutoff from 60 Hz (0) up to 6 kHz (100) |
| Drive | Soft, Hard, Fold, Crush and Tube saturation modes |
| Chorus | Ensemble, Doubler, Flanger and Phaser modulated-delay modes |
| Delay | Stereo, Ping Pong, Dotted and Reverse echo modes |
| Reverb | Hall, Room, Plate and Shimmer reverb modes |
| Gate | Closed-step gain with 1/16, 1/8 and 1/32 modes |
| Stutter | Rhythmic slice repeat with 1/16, 1/8, 1/32 and 1/64 modes |
| Halftime | 2x and 4x speed-down modes |
| Resample | Pre and Post downsampling modes |
| Movement | Tape and Vinyl wow/flutter modes |
| Filter | LP, BP and HP resonant filter modes |
| Tape Stop | Pitch/level brake over the loop |
| Freeze | Beat-length grain freeze mix |

All effects are processed offline on the finished loop; every mode respects the
slot's amount and global FX mix. The per-slot Tone control runs after the effect
and is a no-op at its default 100, so existing sessions and presets keep their
exact output.

## Contract

* `vortex::fx::processChain` keeps length, channel count and sample rate.
* It never changes its input clip.
* It fails on an empty loop, more than eight slots, an amount outside 0..100,
  a cancel request, or a non-finite sample.
* Disabled slots are skipped, and an empty chain returns the input unchanged.
* The rack runs only on the chop render (`VortexChopsJob`). Variations and
  arrangements ignore it.


## Preset browser

The top-bar PRESET button opens the centered preset browser over the pad.

- Scope tabs switch between CHOP PRESETS and FX PRESETS.
- Filter tabs switch between MORE (all built-in and user presets),
  FAVOURITES (presets whose heart is filled) and OVERWRITE (saved user
  presets only).
- Select a row and press LOAD (or double-click the row) to apply it.
- The heart at the right of each row toggles the favourite, which is
  persisted with the session.
- Type a name and press ADD to save the current chop pad or effect rack as a
  user preset. In the OVERWRITE tab, OVERWRITE replaces the selected saved
  preset with the current state and DELETE removes it.
- User presets and favourites are stored in session XML version 10.
## State

`PluginProcessor` stores the rack in session XML version 10:

```xml
<Favourites>...</Favourites>
<UserFxPresets>...</UserFxPresets>
<UserChopPresets>...</UserChopPresets>
<Fx mode="1">
  <Slot kind="lowpass" amount="45" variant="0" tone="80" enabled="1"/>
</Fx>
```

`tone` is 0..100 (100 is open) and defaults to 100 when loading older sessions.

`kind` is one of `lowpass`, `highpass`, `drive`, `chorus`, `delay`, `reverb`,
`gate`, `stutter`, `halftime`, `resample`, `movement`, `filter`, `tapestop` or
`freeze`. Older sessions load with the rack off and eight default slots.
