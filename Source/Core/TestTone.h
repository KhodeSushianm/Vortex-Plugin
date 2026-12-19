#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace vortex::audio
{

/**
    Renders a click/metronome test loop of `bars` bars at the given tempo.
    Used by the Phase 0 spike to verify tempo sync and export/DnD.
*/
juce::AudioBuffer<float> renderClickLoop (int bars, double bpm, double sampleRate, int beatsPerBar = 4);

} // namespace vortex::audio
