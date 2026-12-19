#pragma once

#include "Core/AudioClip.h"

#include <array>
#include <string>

namespace vortex::analysis
{

struct KeySettings
{
    double minHz = 55.0;       // A1
    double maxHz = 2000.0;     // B6 - above this, harmonics dominate the chroma
    int fftSize = 4096;
    int hopSize = 2048;
    double tuningHz = 440.0;
};

struct KeyResult
{
    bool valid = false;
    int root = -1;             // 0 = C, 1 = C#, ... 11 = B
    bool minor = false;
    double confidence = 0.0;   // 0..1
    std::array<float, 12> chroma {};

    std::string name() const;
};

/**
    Krumhansl-Schmuckler key finding over a chromagram built from FFT magnitudes.

    Only used as a hint for in-key transposition (Phase 2) and for the filename /
    ACID root note, so a plain major/minor profile match is enough.
*/
KeyResult detectKey (const AudioClip& clip, const KeySettings& settings = {});

/** "C major", "F# minor", or "unknown". */
std::string keyName (int root, bool minor);

/** MIDI note number of the key root (60 = C4), or -1 when unknown. */
int rootNoteToMidi (int root);

} // namespace vortex::analysis