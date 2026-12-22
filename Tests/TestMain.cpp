#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "Adapters/JuceFileDecoder.h"
#include "Adapters/RubberBandStretcher.h"
#include "Core/LoopExporter.h"
#include "Core/LoopRenderer.h"
#include "Core/OfflineEngine.h"
#include "Core/OfflineStretch.h"
#include "Core/TempoMath.h"
#include "Core/TestTone.h"
#include "Core/WavExport.h"

#include <atomic>
#include <cmath>
#include <iostream>
#include <memory>

namespace
{
int failures = 0;
int checks = 0;

void check (bool condition, const juce::String& what)
{
    ++checks;

    if (! condition)
    {
        ++failures;
        std::cout << "  [FAIL] " << what << std::endl;
    }
    else
    {
        std::cout << "  [ ok ] " << what << std::endl;
    }
}

/** Same check, with an engine/decoder error string appended when it fails. */
void check (bool condition, const juce::String& what, const std::string& detail)
{
    check (condition, detail.empty() ? what : what + "  [" + juce::String (detail) + "]");
}

juce::AudioBuffer<float> makeSine (double sampleRate, double seconds, double freq, float amp, int channels)
{
    const int n = static_cast<int> (std::llround (sampleRate * seconds));
    juce::AudioBuffer<float> b (channels, n);

    for (int ch = 0; ch < channels; ++ch)
    {
        auto* d = b.getWritePointer (ch);

        for (int i = 0; i < n; ++i)
            d[i] = amp * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * freq * i / sampleRate));
    }

    return b;
}

double rms (const juce::AudioBuffer<float>& b, int start, int count)
{
    start = juce::jlimit (0, b.getNumSamples() - 1, start);
    count = juce::jmin (count, b.getNumSamples() - start);

    if (count <= 0)
        return 0.0;

    double sum = 0.0;

    for (int i = 0; i < count; ++i)
        sum += static_cast<double> (b.getSample (0, start + i)) * b.getSample (0, start + i);

    return std::sqrt (sum / static_cast<double> (count));
}

double estimateFrequencyByZeroCrossings (const juce::AudioBuffer<float>& b, double sampleRate, int start, int count)
{
    start = juce::jlimit (0, b.getNumSamples() - 2, start);
    count = juce::jmin (count, b.getNumSamples() - start);

    int crossings = 0;
    const float* d = b.getReadPointer (0);

    for (int i = start + 1; i < start + count; ++i)
        if ((d[i - 1] <= 0.0f && d[i] > 0.0f) || (d[i - 1] >= 0.0f && d[i] < 0.0f))
            ++crossings;

    const double seconds = static_cast<double> (count) / sampleRate;
    return (crossings / 2.0) / seconds;
}

void testTempoMath()
{
    std::cout << "TempoMath" << std::endl;

    using namespace vortex::tempo;

    check (std::abs (samplesPerBeat (120.0, 48000.0) - 24000.0) < 1e-9,
           "120 BPM @ 48k = 24000 samples per beat");
    check (std::abs (samplesPerBar (120.0, 48000.0) - 96000.0) < 1e-9,
           "120 BPM @ 48k = 96000 samples per 4/4 bar");
    check (totalSamplesForBars (4, 120.0, 48000.0) == 384000,
           "4 bars @ 120 BPM @ 48k = 384000 samples");
    check (totalSamplesForBars (8, 140.0, 44100.0) == 604800,
           "8 bars @ 140 BPM @ 44.1k = 604800 samples");
    check (std::abs (stretchRatioForTempos (100.0, 120.0) - (100.0 / 120.0)) < 1e-12,
           "stretch ratio: 100 BPM source -> 120 BPM project = 100/120");
    check (std::abs (stretchRatioForTempos (120.0, 120.0) - 1.0) < 1e-12,
           "stretch ratio: same tempo = 1.0");
    check (std::abs (pitchScaleForSemitones (12.0) - 2.0) < 1e-12,
           "pitch scale: +12 semitones = 2.0");
    check (std::abs (pitchScaleForSemitones (-12.0) - 0.5) < 1e-12,
           "pitch scale: -12 semitones = 0.5");
}

void testClickLoop()
{
    std::cout << "TestTone" << std::endl;

    const auto click = vortex::audio::renderClickLoop (2, 120.0, 48000.0, 4);

    check (click.getNumChannels() == 2, "click loop is stereo");
    check (click.getNumSamples() == 192000, "2 bars @ 120 BPM @ 48k = 192000 samples");

    float peakFirstBeat = 0.0f;

    for (int i = 0; i < 3000; ++i)
        peakFirstBeat = juce::jmax (peakFirstBeat, std::abs (click.getSample (0, i)));

    float peakSecondBeat = 0.0f;

    for (int i = 24000; i < 27000; ++i)
        peakSecondBeat = juce::jmax (peakSecondBeat, std::abs (click.getSample (0, i)));

    check (peakFirstBeat > 0.2f, "beat 1 click is audible");
    check (peakSecondBeat > 0.2f, "beat 2 click lands at sample 24000");
    check (rms (click, 30000, 6000) < 0.01, "silence between clicks");
}

void testOfflineStretch()
{
    std::cout << "OfflineStretch" << std::endl;

    using namespace vortex::audio;

    // Time stretch: 1.0 s -> 1.5 s (ratio 1.5) at 48k
    {
        const auto src = makeSine (48000.0, 1.0, 440.0, 0.5f, 2);
        const auto out = stretchOffline (src, 48000.0, 1.5, 1.0, StretchQuality::Finer, false);

        check (out.getNumChannels() == 2, "stretch keeps channel count");
        check (out.getNumSamples() == 72000, "stretch 1.5x of 48000 = exactly 72000 frames");
        check (rms (out, 12000, 48000) > 0.15, "stretched output keeps energy");

        // Stretched 440 Hz tone should still be ~440 Hz, not shifted.
        const double f = estimateFrequencyByZeroCrossings (out, 48000.0, 12000, 48000);
        check (std::abs (f - 440.0) < 20.0, "time stretch does not shift pitch (~440 Hz)");
    }

    // Time compression: 2.0 s -> 1.0 s (ratio 0.5)
    {
        const auto src = makeSine (48000.0, 2.0, 330.0, 0.4f, 1);
        const auto out = stretchOffline (src, 48000.0, 0.5, 1.0, StretchQuality::Finer, false);

        check (out.getNumSamples() == 48000, "compress 0.5x of 96000 = exactly 48000 frames");
        check (rms (out, 8000, 32000) > 0.1, "compressed output keeps energy");
    }

    // Pitch shift +12 semitones without changing length.
    {
        const auto src = makeSine (48000.0, 2.0, 440.0, 0.5f, 2);
        const auto out = stretchOffline (src, 48000.0, 1.0, vortex::tempo::pitchScaleForSemitones (12.0),
                                         StretchQuality::Finer, false);

        check (out.getNumSamples() == 96000, "pitch shift keeps exact length");
        const double f = estimateFrequencyByZeroCrossings (out, 48000.0, 24000, 48000);
        check (std::abs (f - 880.0) < 25.0, "pitch +12 semitones moves 440 Hz to ~880 Hz");
        check (rms (out, 24000, 48000) > 0.15, "pitch-shifted output keeps energy");
    }

    // Faster engine smoke test.
    {
        const auto src = makeSine (44100.0, 1.0, 440.0, 0.5f, 2);
        const auto out = stretchOffline (src, 44100.0, 1.25, 1.0, StretchQuality::Faster, true);

        check (out.getNumSamples() == 55125, "faster engine output length is exact");
        check (rms (out, 8000, 8000) > 0.1, "faster engine produces audio");
    }

    // Degenerate input.
    {
        juce::AudioBuffer<float> empty (2, 0);
        const auto out = stretchOffline (empty, 48000.0, 1.0);
        check (out.getNumSamples() == 0, "empty input returns empty output");
    }
}

void testWavExport()
{
    std::cout << "WavExport" << std::endl;

    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("vortex_test_roundtrip.wav");
    const auto src = makeSine (48000.0, 0.5, 440.0, 0.5f, 2);

    const bool ok = vortex::io::writeWav24 (file, src, 48000.0);
    check (ok, "writeWav24 succeeds");
    check (file.existsAsFile() && file.getSize() > 44, "wav file exists with content");

    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader (
        format.createReaderFor (file.createInputStream().release(), true));

    check (reader != nullptr, "wav can be read back");

    if (reader != nullptr)
    {
        check (reader->sampleRate == 48000.0, "roundtrip sample rate");
        check (reader->numChannels == 2, "roundtrip channel count");
        check (reader->bitsPerSample == 24, "roundtrip bit depth is 24");
        check (reader->lengthInSamples == src.getNumSamples(), "roundtrip length");

        juce::AudioBuffer<float> back (2, src.getNumSamples());
        reader->read (&back, 0, src.getNumSamples(), 0, true, true);

        double maxDiff = 0.0;

        for (int i = 0; i < src.getNumSamples(); i += 17)
            maxDiff = juce::jmax (maxDiff, static_cast<double> (std::abs (back.getSample (0, i) - src.getSample (0, i))));

        check (maxDiff < 0.001, "roundtrip audio matches source (24-bit precision)");
    }

    file.deleteFile();
}


void testRubberBandPitchShift()
{
    std::cout << "RubberBandClipStretcher (pitch)" << std::endl;

    const double sampleRate = 48000.0;
    const auto buffer = makeSine (sampleRate, 2.0, 220.0, 0.5f, 1);

    vortex::AudioClip source;
    source.sampleRate = sampleRate;
    source.chans.resize (1);
    source.chans[0].resize (static_cast<size_t> (buffer.getNumSamples()));

    for (int i = 0; i < buffer.getNumSamples(); ++i)
        source.getWrite (0)[i] = buffer.getSample (0, i);

    auto zeroCrossingFrequency = [&] (const vortex::AudioClip& clip)
    {
        const auto start = clip.numFrames() / 4;
        const auto count = clip.numFrames() / 2;
        const auto* d = clip.getRead (0);
        int crossings = 0;

        for (int64_t i = start + 1; i < start + count; ++i)
            if ((d[i - 1] <= 0.0f && d[i] > 0.0f) || (d[i - 1] >= 0.0f && d[i] < 0.0f))
                ++crossings;

        return (static_cast<double> (crossings) / 2.0) / (static_cast<double> (count) / sampleRate);
    };

    vortex::adapters::RubberBandClipStretcher stretcher;

    struct PitchCase { double semitones; double expectedHz; };
    const PitchCase cases[] { { 3.0, 261.626 }, { -2.0, 195.998 }, { 7.0, 329.628 } };

    for (const auto& c : cases)
    {
        vortex::StretchSettings settings;
        settings.timeRatio = 1.0;
        settings.pitchScale = vortex::tempo::pitchScaleForSemitones (c.semitones);

        vortex::AudioClip out;
        std::string error;
        const auto label = juce::String (c.semitones, 0).toStdString();

        check (stretcher.stretch (source, settings, out, &error),
               "pitch " + label + " semitones succeeds", error);
        check (out.numFrames() == source.numFrames(),
               "pitch " + label + " keeps the exact length");

        if (! out.isEmpty())
        {
            const auto hz = zeroCrossingFrequency (out);
            check (std::abs (hz - c.expectedHz) < 6.0,
                   "pitch " + label + " lands near " + std::to_string (c.expectedHz) + " Hz",
                   "measured " + std::to_string (hz) + " Hz");
        }
    }
}

void testRubberBandTransposeRender()
{
    std::cout << "LoopRenderer (Rubber Band transposition)" << std::endl;

    const double sampleRate = 48000.0;
    const auto buffer = makeSine (sampleRate, 2.0, 220.0, 0.5f, 1);

    vortex::AudioClip source;
    source.sampleRate = sampleRate;
    source.chans.resize (1);
    source.chans[0].resize (static_cast<size_t> (buffer.getNumSamples()));

    for (int i = 0; i < buffer.getNumSamples(); ++i)
        source.getWrite (0)[i] = buffer.getSample (0, i);

    auto zeroCrossingFrequency = [&] (const vortex::AudioClip& clip)
    {
        const auto start = clip.numFrames() / 4;
        const auto count = clip.numFrames() / 2;
        const auto* d = clip.getRead (0);
        int crossings = 0;

        for (int64_t i = start + 1; i < start + count; ++i)
            if ((d[i - 1] <= 0.0f && d[i] > 0.0f) || (d[i - 1] >= 0.0f && d[i] < 0.0f))
                ++crossings;

        return (static_cast<double> (crossings) / 2.0) / (static_cast<double> (count) / sampleRate);
    };

    vortex::adapters::RubberBandClipStretcher stretcher;
    vortex::loop::LoopSettings settings;
    settings.bars = 1;
    settings.slicesPerBar = 8;
    settings.targetBpm = 120.0;
    settings.quantizeSlices = false;
    settings.transposeSemitones = 12;

    const auto plan = vortex::loop::makeLoopPlan (source, 120.0, settings);
    check (plan.valid && plan.pitchSemitones == 12, "transposed plan is valid", plan.error);

    vortex::loop::RenderedLoop rendered;
    std::string error;
    const bool ok = vortex::loop::renderLoop (source, plan, stretcher, {}, rendered, &error);
    check (ok, "renderLoop with +12 semitones succeeds", error);

    if (ok)
    {
        check (rendered.audio.numFrames() == plan.loopFrames, "transposed loop keeps the exact planned length");
        check (rendered.audio.numFrames() == source.numFrames(), "transposition does not change the loop length");

        const auto hz = zeroCrossingFrequency (rendered.audio);
        check (std::abs (hz - 440.0) < 12.0, "renderLoop +12 semitones doubles the pitch",
               "measured " + std::to_string (hz) + " Hz");
        // Outputs are levelled by RMS now, so the peak is no longer near 0.9.
        check (vortex::clipRms (rendered.audio) > 0.05, "transposed loop contains audio");
    }

    settings.transposeSemitones = -5;
    const auto downPlan = vortex::loop::makeLoopPlan (source, 120.0, settings);
    vortex::loop::RenderedLoop down;

    if (vortex::loop::renderLoop (source, downPlan, stretcher, {}, down, &error))
    {
        check (down.audio.numFrames() == downPlan.loopFrames, "-5 semitone loop keeps the exact planned length");

        const auto hz = zeroCrossingFrequency (down.audio);
        const auto expected = 220.0 * std::pow (2.0, -5.0 / 12.0);
        check (std::abs (hz - expected) < 10.0, "renderLoop -5 semitones shifts the pitch down",
               "measured " + std::to_string (hz) + " Hz, expected " + std::to_string (expected) + " Hz");
    }
    else
    {
        check (false, "renderLoop with -5 semitones succeeds", error);
    }
}

void testOfflineEngineWithRubberBand()
{
    std::cout << "OfflineEngine (Rubber Band + JUCE decoder)" << std::endl;

    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("vortex_engine_test");
    dir.deleteRecursively();
    dir.createDirectory();

    const auto sourceFile = dir.getChildFile ("click_120.wav");
    const auto click = vortex::audio::renderClickLoop (2, 120.0, 48000.0, 4);

    check (vortex::io::writeWav24 (sourceFile, click, 48000.0), "engine fixture is written");

    vortex::adapters::JuceFileDecoder decoder;
    vortex::adapters::RubberBandClipStretcher stretcher;
    vortex::engine::OfflineEngine engine (decoder, stretcher);

    vortex::engine::EngineRequest request;
    request.inputPath = sourceFile.getFullPathName().toStdString();
    request.loopSettings.bars = 2;
    request.loopSettings.slicesPerBar = 4;
    request.loopSettings.targetBpm = 120.0;

    const auto result = engine.run (request);

    check (result.ok, "engine run succeeds", result.error);

    if (result.ok)
    {
        check (std::abs (result.analysis.bpm - 120.0) < 1.5, "engine detects 120 BPM");
        check (result.analysis.valid, "analysis is valid");
        check (result.loopAudio.numFrames() == 192000, "2-bar loop is exactly 192000 frames at 48 kHz");
        check (result.plan.sliceCount == 8, "2 bars x 4 slices = 8 slices");
        check (std::abs (result.plan.timeRatio - 1.0) < 0.02, "same tempo => ratio 1.0");
        check (result.loopAudio.numChannels() == 2, "stereo is preserved through Rubber Band");
        check (vortex::clipPeak (result.loopAudio) > 0.05f, "rendered loop contains audio");

        check (result.variations.size() == 6, "engine produces all six variations with Rubber Band");

        bool variationShapes = result.variations.size() == 6;

        for (const auto& variation : result.variations)
            variationShapes = variationShapes && variation.audio.numFrames() == 192000
                              && variation.audio.numChannels() == 2;

        check (variationShapes, "every variation keeps the loop length and stereo layout");

        // Export and read it back with JUCE, the same path the editor uses.
        vortex::io::ExportSettings exportSettings;
        exportSettings.directory = dir.getFullPathName().toStdString();
        exportSettings.baseName = "Click Test";

        vortex::io::ExportResult exportResult;
        std::string error;

        check (vortex::io::exportLoop (result.loopAudio, result.plan, result.analysis.key, exportSettings, exportResult, &error),
               "engine output exports to WAV", error);

        const juce::File exported (juce::String (exportResult.loopPath));
        check (exported.existsAsFile() && exported.getSize() > 1024, "exported file exists with content");

        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatReader> reader (
            format.createReaderFor (exported.createInputStream().release(), true));

        if (reader != nullptr)
        {
            check (reader->sampleRate == 48000.0, "exported sample rate is 48 kHz");
            check (reader->numChannels == 2, "exported channel count is 2");
            check (reader->bitsPerSample == 24, "exported bit depth is 24");
            check (reader->lengthInSamples == 192000, "exported length matches the loop");
        }
        else
        {
            check (false, "exported file can be read back");
        }

        // A 2-bar source asked for 4 bars must be tiled, not rejected.
        request.loopSettings.bars = 4;
        const auto tiled = engine.run (request);

        check (tiled.ok && tiled.plan.tiled, "short source is tiled into a longer loop", tiled.error);
        check (tiled.ok && tiled.loopAudio.numFrames() == 384000, "4-bar loop is 384000 frames");
    }

    // Cancellation must not leave a partial result behind.
    std::atomic<bool> cancel { true };
    const auto cancelled = engine.run (request, {}, &cancel);
    check (! cancelled.ok && cancelled.error == "cancelled", "engine honours cancellation");

    dir.deleteRecursively();
}

} // namespace

int main()
{
    std::cout << "VortexTests" << std::endl;

    testTempoMath();
    testClickLoop();
    testWavExport();
    testOfflineStretch();
    testRubberBandPitchShift();
    testRubberBandTransposeRender();
    testOfflineEngineWithRubberBand();

    std::cout << checks << " checks, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
