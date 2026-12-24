# Effect rack

The `FX` tab of the mode switch opens six effect slots. The rack runs on the
finished chop render, so the loop you export is the pad you built plus the
rack you set.

## Use

1. Press `SLICE` to render the loop.
2. Open `FX`. The six tiles show slot number and effect short name.
3. Right-click a tile:
   * `Turn On` / `Turn Off` — bypass the slot.
   * `Effect` — Low Pass, High Pass, Drive, Chorus, Delay, Reverb, Gate,
     Stutter.
   * `Amount` — 10..100.
   * `Presets` — Off, Lo-Fi Tape, Dub Echo, Stutter Gate, Wide Chorus,
     Telephone. A preset replaces the whole rack.
   * `Reset` — effect amount back to 50 and slot off.
   * `Clear Rack` — all six slots off and back to their default effects.
4. Press `PROCESS`. The rack runs in slot order, front to back, then the final
   WAV is written and can be auditioned or dragged to the DAW.

Choosing an effect or an amount turns the slot on. A slot that is off passes
its input through unchanged.

## Effects

| Effect | Amount controls |
|---|---|
| Low Pass | Cutoff from 12 kHz (0) down to 500 Hz (100) |
| High Pass | Cutoff from 60 Hz (0) up to 6 kHz (100) |
| Drive | Pre-gain and tanh saturation, level-compensated |
| Chorus | Depth and wet mix of a 12 ms modulated delay |
| Delay | Wet and feedback of an eighth-note echo at the host BPM |
| Reverb | Wet and tail level of a four-comb Schroeder reverb |
| Gate | Closed-step gain: 1.0 at 0, silence at 100, sixteenth-note steps |
| Stutter | Mix of a beat whose first sixteenth repeats four times |

## Contract

* `vortex::fx::processChain` keeps length, channel count and sample rate.
* It never changes its input clip.
* It fails on an empty loop, more than six slots, an amount outside 0..100,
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
- User presets and favourites are stored in session XML version 9.
## State

`PluginProcessor` stores the rack in session XML version 9:

```xml
<Favourites>...</Favourites>
<UserFxPresets>...</UserFxPresets>
<UserChopPresets>...</UserChopPresets>
<Fx mode="1">
  <Slot kind="lowpass" amount="45" enabled="1"/>
</Fx>
```

`kind` is one of `lowpass`, `highpass`, `drive`, `chorus`, `delay`, `reverb`,
`gate`, `stutter`. Older sessions load with the rack off and six default slots.
