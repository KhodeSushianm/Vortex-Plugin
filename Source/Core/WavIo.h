#pragma once

#include "Core/AudioClip.h"

#include <cstdint>
#include <string>
#include <vector>

namespace vortex::io
{

/** Loop metadata written into the WAV `acid` chunk (read by FL Studio, Live, etc.). */
struct WavMetadata
{
    bool hasLoopInfo = false;
    bool oneShot = false;
    double tempoBpm = 0.0;
    int rootNote = -1;       // MIDI note (60 = C4); -1 = unknown
    int numBeats = 0;        // total length of the file in beats
    int meterNumerator = 4;
    int meterDenominator = 4;
};

struct WavInfo
{
    int numChannels = 0;
    int bitsPerSample = 0;
    int sampleRate = 0;
    int64_t frames = 0;
    bool isFloat = false;
    bool hasAcidChunk = false;
    WavMetadata metadata;
};

/** Decodes a PCM (8/16/24/32-bit) or IEEE-float WAV file into a planar clip. */
bool readWavFile (const std::string& path,
                  AudioClip& destination,
                  WavInfo* info = nullptr,
                  std::string* error = nullptr);

/**
    Writes 24-bit PCM WAV.

    When `metadata.hasLoopInfo` is true an `acid` chunk is appended so the file
    arrives in the DAW already knowing its tempo, bar count and root note.
*/
bool writeWav24File (const std::string& path,
                     const AudioClip& clip,
                     const WavMetadata& metadata = {},
                     std::string* error = nullptr);

/** Writes 32-bit float WAV; used for lossless test fixtures and stems. */
bool writeWavFloatFile (const std::string& path,
                        const AudioClip& clip,
                        const WavMetadata& metadata = {},
                        std::string* error = nullptr);

/** Writes 16-bit PCM WAV; used for test fixtures. */
bool writeWav16File (const std::string& path,
                     const AudioClip& clip,
                     const WavMetadata& metadata = {},
                     std::string* error = nullptr);

} // namespace vortex::io