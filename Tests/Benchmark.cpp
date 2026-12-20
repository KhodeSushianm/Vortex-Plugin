// Lightweight, deterministic baseline benchmark for the JUCE-free core.
//
// Runs the same analyse -> plan -> Rubber Band render -> six-variation path as
// the plugin on a synthetic 2-bar stereo sample and prints wall-clock timings
// plus estimated audio-buffer memory. Output is stable key=value text so CI
// logs and the job summary can be compared between optimisation items.

#include "Adapters/RubberBandStretcher.h"
#include "Core/Analysis/AudioAnalyzer.h"
#include "Core/Arrangement.h"
#include "Core/AudioClip.h"
#include "Core/LoopRenderer.h"
#include "Core/PreviewPlayback.h"
#include "Core/TimeMap.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace
{

using Clock = std::chrono::steady_clock;

double elapsedMs (Clock::time_point start)
{
    return std::chrono::duration<double, std::milli> (Clock::now() - start).count();
}

double clipMegabytes (const vortex::AudioClip& clip)
{
    return static_cast<double> (clip.numFrames()) * static_cast<double> (clip.numChannels())
           * static_cast<double> (sizeof (float)) / (1024.0 * 1024.0);
}

// 2 bars at 120 BPM (4 s), 48 kHz stereo: kicked/eighth-note melodic phrase
// with an audible transient on every beat so onset/tempo analysis has a
// realistic job to do.
vortex::AudioClip makeMelodicFixture()
{
    constexpr double sampleRate = 48000.0;
    constexpr double bpm = 120.0;
    constexpr int bars = 2;
    constexpr double seconds = static_cast<double> (bars * 4) * 60.0 / bpm;
    const auto frames = static_cast<int64_t> (std::llround (seconds * sampleRate));

    auto clip = vortex::AudioClip::silent (2, frames, sampleRate);

    const int notes[] { 57, 60, 64, 69, 67, 64, 65, 60 };
    const auto eighth = static_cast<int64_t> (std::llround (sampleRate * 60.0 / bpm * 0.5));
    const auto beat = static_cast<int64_t> (std::llround (sampleRate * 60.0 / bpm));
    const auto noteFrames = eighth;
    const auto fadeFrames = std::max<int64_t> (1, static_cast<int64_t> (sampleRate * 0.006));

    auto* left = clip.getWrite (0);
    auto* right = clip.getWrite (1);

    int noteIndex = 0;

    for (int64_t start = 0; start < frames; start += noteFrames, ++noteIndex)
    {
        const auto midi = notes[noteIndex % 8];
        const auto frequency = 440.0 * std::pow (2.0, (static_cast<double> (midi) - 69.0) / 12.0);

        for (int64_t i = 0; i < noteFrames && start + i < frames; ++i)
        {
            const auto t = static_cast<double> (i) / sampleRate;
            auto envelope = std::exp (-t * 5.5);

            if (i < fadeFrames)
                envelope *= static_cast<double> (i) / static_cast<double> (fadeFrames);
            else if (i > noteFrames - fadeFrames)
                envelope *= static_cast<double> (noteFrames - i) / static_cast<double> (fadeFrames);

            const auto phase = 2.0 * 3.14159265358979323846 * frequency * t;
            const auto fundamental = std::sin (phase);
            const auto second = 0.28 * std::sin (phase * 2.0);
            const auto index = static_cast<size_t> (start + i);

            left[index] = static_cast<float> (0.24 * envelope * (fundamental + second));
            right[index] = static_cast<float> (0.21 * envelope * (0.92 * fundamental + 0.36 * second));
        }
    }

    // Beat transients for a clear onset envelope.
    const auto clickFrames = static_cast<int64_t> (sampleRate * 0.018);

    for (int64_t start = 0; start < frames; start += beat)
    {
        for (int64_t i = 0; i < clickFrames && start + i < frames; ++i)
        {
            const auto t = static_cast<double> (i) / sampleRate;
            const auto envelope = std::exp (-t * 90.0);
            const auto value = static_cast<float> (0.38 * envelope * std::sin (2.0 * 3.14159265358979323846 * 1200.0 * t));
            const auto index = static_cast<size_t> (start + i);
            left[index] += value;
            right[index] += value * 0.85f;
        }
    }

    return clip;
}

void printMetric (const char* name, double value, const char* unit)
{
    std::cout << std::fixed << std::setprecision (3) << name << "=" << value << unit << "\n";
}

} // namespace

int main()
{
    std::cout << "Vortex baseline benchmark\n";
    std::cout << std::fixed << std::setprecision (3);

    const auto source = makeMelodicFixture();
    std::cout << "fixture_rate=" << static_cast<int> (source.sampleRate) << "Hz\n";
    std::cout << "fixture_channels=" << source.numChannels() << "\n";
    std::cout << "fixture_frames=" << source.numFrames() << "\n";
    std::cout << "fixture_seconds=" << source.durationSeconds() << "s\n";

    vortex::analysis::AnalysisSettings analysisSettings;
    vortex::analysis::AnalysisResult analysis;
    const auto analysisStart = Clock::now();
    analysis = vortex::analysis::analyzeClip (source, analysisSettings);
    const auto analysisMs = elapsedMs (analysisStart);

    if (! analysis.valid)
    {
        std::cerr << "analysis failed: " << analysis.error << "\n";
        return 1;
    }

    vortex::loop::LoopSettings loopSettings;
    loopSettings.bars = 2;
    loopSettings.slicesPerBar = 8;
    loopSettings.targetBpm = 120.0;

    vortex::loop::LoopPlan plan;
    const auto planStart = Clock::now();
    plan = vortex::loop::makeLoopPlan (source, analysis.bpm, loopSettings, &analysis.onsets);
    const auto planMs = elapsedMs (planStart);

    if (! plan.valid)
    {
        std::cerr << "plan failed: " << plan.error << "\n";
        return 1;
    }

    vortex::adapters::RubberBandClipStretcher stretcher;
    vortex::loop::RenderSettings renderSettings;
    vortex::loop::RenderedLoop rendered;
    std::string error;
    const auto renderStart = Clock::now();
    const bool renderedOk = vortex::loop::renderLoop (source, plan, stretcher, renderSettings,
                                                      rendered, &error);
    const auto renderMs = elapsedMs (renderStart);

    if (! renderedOk)
    {
        std::cerr << "render failed: " << error << "\n";
        return 1;
    }

    vortex::arrangement::VariationRequest variationRequest;
    variationRequest.baseSeed = 1;
    std::vector<vortex::arrangement::LoopVariation> variations;
    const auto variationsStart = Clock::now();
    const bool variationsOk = vortex::arrangement::generateVariations (
        rendered.audio, plan, analysis.key, variationRequest, variations, &error);
    const auto variationsMs = elapsedMs (variationsStart);

    if (! variationsOk)
    {
        std::cerr << "variations failed: " << error << "\n";
        return 1;
    }

    double variationsMb = 0.0;

    for (const auto& variation : variations)
        variationsMb += clipMegabytes (variation.audio);

    // Audio-thread hot path: how long the preview player takes to fill a full
    // host block from the rendered loop (the per-block CPU budget).
    vortex::preview::PreviewPlayer preview;
    preview.prepare (48000.0);

    vortex::preview::HostTransport transport;
    transport.playing = true;
    transport.hasBpm = true;
    transport.bpm = 120.0;
    transport.hasPpq = true;
    transport.ppq = 0.0;

    constexpr int previewBlocks = 2000;
    constexpr int previewBlockFrames = 512;
    std::vector<float> blockLeft (static_cast<size_t> (previewBlockFrames), 0.0f);
    std::vector<float> blockRight (static_cast<size_t> (previewBlockFrames), 0.0f);
    float* blockOuts[2] { blockLeft.data(), blockRight.data() };

    const auto previewStart = Clock::now();

    for (int block = 0; block < previewBlocks; ++block)
        preview.render (&rendered.audio, transport, true, blockOuts, 2, previewBlockFrames);

    const auto previewMs = elapsedMs (previewStart);

    const auto sourceMb = clipMegabytes (source);
    const auto materialMb = static_cast<double> (plan.sourceFramesNeeded)
                            * static_cast<double> (source.numChannels())
                            * static_cast<double> (sizeof (float)) / (1024.0 * 1024.0);
    const auto loopMb = clipMegabytes (rendered.audio);
    const auto liveBuffersMb = sourceMb + loopMb + variationsMb;
    const auto renderPeakMb = sourceMb + materialMb + loopMb * 2.0;
    const auto estimatedPeakMb = std::max (renderPeakMb, liveBuffersMb);

    std::cout << "detected_bpm=" << analysis.bpm << "\n";
    std::cout << "slices=" << plan.sliceCount << "\n";
    std::cout << "variations=" << variations.size() << "\n";
    std::cout << "loop_frames=" << rendered.audio.numFrames() << "\n";

    printMetric ("analysis_ms", analysisMs, "ms");
    printMetric ("plan_ms", planMs, "ms");
    printMetric ("render_ms", renderMs, "ms");
    printMetric ("variations_ms", variationsMs, "ms");
    printMetric ("total_ms", analysisMs + planMs + renderMs + variationsMs, "ms");

    printMetric ("preview_us_per_block", previewMs * 1000.0 / static_cast<double> (previewBlocks), "us");
    printMetric ("preview_blocks_total_ms", previewMs, "ms");

    printMetric ("source_mb", sourceMb, "MB");
    printMetric ("loop_mb", loopMb, "MB");
    printMetric ("variations_mb", variationsMb, "MB");
    printMetric ("live_buffers_mb", liveBuffersMb, "MB");
    printMetric ("estimated_peak_mb", estimatedPeakMb, "MB");

    return 0;
}
