#pragma once

#include <cstdint>

namespace vortex
{
struct AudioClip;
}

namespace vortex::preview
{

/** Host transport facts gathered once per audio block. */
struct HostTransport
{
    bool playing = false;
    bool hasBpm = false;
    double bpm = 120.0;
    bool hasPpq = false;
    double ppq = 0.0;              // quarter notes from the timeline start
    bool hasTimeSamples = false;
    double timeSamples = 0.0;      // host sample position from the timeline start
};

struct RenderInfo
{
    bool audible = false;          // true while sound is still being rendered (incl. fade-out)
    float phase = -1.0f;           // 0..1 loop position at the end of the block, -1 when stopped
    bool hostSynced = false;       // true when this block was positioned from the host transport
};

/**
    Real-time safe auditioner for a rendered loop or variation.

    - No allocation, locking or file access: the audio callback only reads the
      already-rendered clip published by the editor.
    - When the host transport is rolling and provides PPQ (or a sample position),
      the loop phase is derived from the host timeline at the host BPM, so the
      preview restarts on bar lines in sync with FL Studio.
    - When the transport is stopped (or the host has no timing data) the loop
      free-runs at the host BPM, so the Preview button auditions immediately.
    - Loops at a different sample rate than the host are read with cubic Hermite
      interpolation (also used for fractional host-synced positions) and wrapped
      seamlessly at the loop boundary.
    - Starting, stopping and swapping clips go through a short (~8 ms) linear
      fade to keep clicks out of the output.
*/
class PreviewPlayer
{
public:
    void prepare (double newHostSampleRate) noexcept;
    void reset() noexcept;

    RenderInfo render (const AudioClip* clip,
                       const HostTransport& host,
                       bool enabled,
                       float* const* output,
                       int numOutputChannels,
                       int numFrames) noexcept;

    double getHostSampleRate() const noexcept { return hostSampleRate; }
    float getLastPhase() const noexcept { return lastPhase; }

private:
    double hostSampleRate = 48000.0;

    // audio-thread state only
    const AudioClip* activeClip = nullptr;
    double freePhaseHostFrames = 0.0;   // loop phase in host-rate frames (free-running / continuity)
    double fadeGain = 0.0;              // 0..1 linear start/stop envelope
    float lastPhase = -1.0f;
};

} // namespace vortex::preview
