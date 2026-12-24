// JUCE-free test suite for the Phase 1 offline engine.
// Builds and runs on any platform with just a C++23 compiler:
//   g++ -std=c++23 -O2 -I Source Tests/CoreTests.cpp Source/Core/AudioClip.cpp ... -o core_tests
// (see CMakeLists.txt target VortexCoreTests for the exact file list)

#include "Core/Analysis/AudioAnalyzer.h"
#include "Core/Arrangement.h"
#include "Core/ArrangementEngine.h"
#include "Core/AudioClip.h"
#include "Core/Chops.h"
#include "Core/Dsp/Fft.h"
#include "Core/Fx.h"
#include "Core/LoopExporter.h"
#include "Core/MusicalEvent.h"
#include "Core/LoopRenderer.h"
#include "Core/OfflineEngine.h"
#include "Core/PreviewPlayback.h"
#include "Core/Stretcher.h"
#include "Core/TempoMath.h"
#include "Core/TimeMap.h"
#include "Core/WavIo.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{

int gChecks = 0;
int gFailures = 0;
std::string gSection;

void section (const std::string& name)
{
    gSection = name;
    std::cout << "\n[" << name << "]\n";
}

void check (bool condition, const std::string& what, const std::string& detail = {})
{
    ++gChecks;

    if (condition)
    {
        std::cout << "  ok   " << what << "\n";
        return;
    }

    ++gFailures;
    std::cout << "  FAIL " << what;

    if (! detail.empty())
        std::cout << "  (" << detail << ")";

    std::cout << "\n";
}

void checkNear (double actual, double expected, double tolerance, const std::string& what)
{
    const auto diff = std::abs (actual - expected);

    std::ostringstream stream;
    stream << std::setprecision (6) << "actual " << actual << ", expected " << expected
           << " +/- " << tolerance;

    check (diff <= tolerance, what, stream.str());
}

//==============================================================================
// Synthetic material
//==============================================================================

vortex::AudioClip makeSilence (double sampleRate, double seconds, int channels)
{
    return vortex::AudioClip::silent (channels, static_cast<int64_t> (std::llround (sampleRate * seconds)), sampleRate);
}

vortex::AudioClip makeSine (double sampleRate, double seconds, double frequency, float amplitude, int channels)
{
    auto clip = makeSilence (sampleRate, seconds, channels);
    const auto frames = clip.numFrames();

    for (int ch = 0; ch < channels; ++ch)
    {
        auto* data = clip.getWrite (ch);

        for (int64_t i = 0; i < frames; ++i)
            data[i] = amplitude * static_cast<float> (std::sin (2.0 * 3.14159265358979323846 * frequency
                                                                * static_cast<double> (i) / sampleRate));
    }

    return clip;
}

vortex::AudioClip makeClickTrain (double sampleRate, double bpm, int beats, double clickHz = 1000.0, double clickMs = 25.0)
{
    const auto seconds = 60.0 / bpm * static_cast<double> (beats);
    auto clip = makeSilence (sampleRate, seconds, 2);

    const auto beatFrames = sampleRate * 60.0 / bpm;
    const auto clickFrames = static_cast<int64_t> (sampleRate * clickMs * 0.001);
    const auto frames = clip.numFrames();

    for (int beat = 0; beat < beats; ++beat)
    {
        const auto start = static_cast<int64_t> (std::llround (beat * beatFrames));

        for (int64_t i = 0; i < clickFrames; ++i)
        {
            const auto index = start + i;

            if (index >= frames)
                break;

            const auto t = static_cast<double> (i) / sampleRate;
            const auto envelope = std::exp (-t * 60.0); // fast percussive decay
            const auto value = static_cast<float> (0.6 * envelope * std::sin (2.0 * 3.14159265358979323846 * clickHz * t));

            for (int ch = 0; ch < clip.numChannels(); ++ch)
                clip.getWrite (ch)[index] += value;
        }
    }

    return clip;
}

double midiToHz (int midiNote)
{
    return 440.0 * std::pow (2.0, (static_cast<double> (midiNote) - 69.0) / 12.0);
}

vortex::AudioClip makeNoteSequence (double sampleRate, const std::vector<int>& midiNotes, double noteSeconds, int repeats)
{
    const auto totalSeconds = noteSeconds * static_cast<double> (midiNotes.size() * repeats);
    auto clip = makeSilence (sampleRate, totalSeconds, 1);
    auto* data = clip.getWrite (0);

    const auto noteFrames = static_cast<int64_t> (sampleRate * noteSeconds);
    const auto fadeFrames = std::max<int64_t> (1, static_cast<int64_t> (sampleRate * 0.01));

    int64_t position = 0;

    for (int rep = 0; rep < repeats; ++rep)
    {
        for (const auto note : midiNotes)
        {
            const auto frequency = midiToHz (note);

            for (int64_t i = 0; i < noteFrames; ++i)
            {
                if (position + i >= clip.numFrames())
                    break;

                double envelope = 1.0;

                if (i < fadeFrames)
                    envelope = static_cast<double> (i) / static_cast<double> (fadeFrames);
                else if (i > noteFrames - fadeFrames)
                    envelope = static_cast<double> (noteFrames - i) / static_cast<double> (fadeFrames);

                const auto t = static_cast<double> (i) / sampleRate;
                const auto value = 0.22 * std::sin (2.0 * 3.14159265358979323846 * frequency * t)
                                 + 0.07 * std::sin (2.0 * 3.14159265358979323846 * frequency * 2.0 * t);

                data[position + i] += static_cast<float> (envelope * value);
            }

            position += noteFrames;
        }
    }

    return clip;
}

class InMemoryDecoder final : public vortex::engine::IAudioDecoder
{
public:
    vortex::AudioClip clip;
    bool shouldFail = false;

    bool decode (const std::string& path,
                 vortex::AudioClip& output,
                 std::string* formatDescription,
                 std::string* error) override
    {
        if (shouldFail || clip.isEmpty())
        {
            if (error != nullptr)
                *error = "synthetic decoder failure";

            return false;
        }

        output = clip;

        if (formatDescription != nullptr)
            *formatDescription = "synthetic/" + path;

        return true;
    }
};

std::filesystem::path tempDir()
{
    const auto dir = std::filesystem::temp_directory_path() / "vortex_core_tests";
    std::filesystem::create_directories (dir);
    return dir;
}

//==============================================================================
// FFT
//==============================================================================

void naiveDft (const std::vector<double>& re, const std::vector<double>& im,
               std::vector<double>& outRe, std::vector<double>& outIm)
{
    const auto n = static_cast<int> (re.size());
    outRe.assign (static_cast<size_t> (n), 0.0);
    outIm.assign (static_cast<size_t> (n), 0.0);

    for (int k = 0; k < n; ++k)
    {
        for (int t = 0; t < n; ++t)
        {
            const auto angle = -2.0 * 3.14159265358979323846 * static_cast<double> (k * t) / static_cast<double> (n);
            const auto c = std::cos (angle);
            const auto s = std::sin (angle);
            outRe[static_cast<size_t> (k)] += re[static_cast<size_t> (t)] * c - im[static_cast<size_t> (t)] * s;
            outIm[static_cast<size_t> (k)] += re[static_cast<size_t> (t)] * s + im[static_cast<size_t> (t)] * c;
        }
    }
}

void testFft()
{
    section ("FFT");

    constexpr int n = 32;
    vortex::dsp::Fft fft (n);
    check (fft.isValid() && fft.size() == n, "Fft(32) is valid");
    check (vortex::dsp::Fft (24).isValid() == false, "non power-of-two size is rejected");

    std::vector<float> re (n), im (n, 0.0f);
    uint32_t seed = 12345;

    for (int i = 0; i < n; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        re[static_cast<size_t> (i)] = static_cast<float> (static_cast<double> (seed % 2000) / 1000.0 - 1.0);
        seed = seed * 1664525u + 1013904223u;
        im[static_cast<size_t> (i)] = static_cast<float> (static_cast<double> (seed % 2000) / 1000.0 - 1.0);
    }

    std::vector<double> inputRe (re.begin(), re.end());
    std::vector<double> inputIm (im.begin(), im.end());
    std::vector<double> refRe, refIm;
    naiveDft (inputRe, inputIm, refRe, refIm);

    fft.forward (re.data(), im.data());

    double maxError = 0.0;

    for (int k = 0; k < n; ++k)
    {
        maxError = std::max (maxError, std::abs (static_cast<double> (re[static_cast<size_t> (k)]) - refRe[static_cast<size_t> (k)]));
        maxError = std::max (maxError, std::abs (static_cast<double> (im[static_cast<size_t> (k)]) - refIm[static_cast<size_t> (k)]));
    }

    check (maxError < 1.0e-3, "forward FFT matches a naive DFT", "max error " + std::to_string (maxError));

    // Round trip: inverse(forward(x)) == x
    fft.inverse (re.data(), im.data());

    double roundTripError = 0.0;

    for (int i = 0; i < n; ++i)
    {
        roundTripError = std::max (roundTripError, std::abs (static_cast<double> (re[static_cast<size_t> (i)]) - inputRe[static_cast<size_t> (i)]));
        roundTripError = std::max (roundTripError, std::abs (static_cast<double> (im[static_cast<size_t> (i)]) - inputIm[static_cast<size_t> (i)]));
    }

    check (roundTripError < 1.0e-5, "inverse transform round-trips", "max error " + std::to_string (roundTripError));

    // A pure 1 kHz sine at 48 kHz must peak at the matching bin.
    const auto sampleRate = 48000.0;
    const auto sine = makeSine (sampleRate, 0.1, 1000.0, 0.5f, 1);
    vortex::dsp::Fft bigFft (1024);
    const auto window = vortex::dsp::hannWindow (1024);
    std::vector<float> magnitudes;
    vortex::dsp::magnitudeSpectrum (bigFft, sine.getRead (0), &window, magnitudes);

    int peakBin = 0;

    for (size_t i = 1; i < magnitudes.size(); ++i)
        if (magnitudes[i] > magnitudes[static_cast<size_t> (peakBin)])
            peakBin = static_cast<int> (i);

    const auto peakHz = static_cast<double> (peakBin) * sampleRate / 1024.0;
    checkNear (peakHz, 1000.0, sampleRate / 1024.0, "magnitude spectrum peaks at 1 kHz");
}

//==============================================================================
// AudioClip helpers
//==============================================================================

void testAudioClip()
{
    section ("AudioClip");

    auto clip = makeSine (48000.0, 0.5, 440.0, 0.5f, 2);
    check (clip.numChannels() == 2, "stereo clip has 2 channels");
    check (clip.numFrames() == 24000, "0.5 s at 48 kHz is 24000 frames");
    checkNear (clipPeak (clip), 0.5, 0.001, "peak matches the generated amplitude");
    checkNear (clipRms (clip), 0.5 / std::sqrt (2.0), 0.005, "RMS of a sine is amplitude / sqrt(2)");

    auto offset = clip;
    for (int ch = 0; ch < offset.numChannels(); ++ch)
        for (int64_t i = 0; i < offset.numFrames(); ++i)
            offset.getWrite (ch)[i] += 0.25f;

    checkNear (clipDcOffset (offset), 0.25, 1.0e-3, "DC offset is measured");
    vortex::removeDcOffset (offset);
    checkNear (clipDcOffset (offset), 0.0, 1.0e-3, "DC offset is removed");

    vortex::normalizePeak (clip, 0.9f);
    checkNear (clipPeak (clip), 0.9, 1.0e-4, "normalizePeak hits the target");

    // Common output level: RMS first, peak as a ceiling.
    {
        auto level = makeSine (48000.0, 0.5, 220.0, 0.8f, 2);
        vortex::matchLoudness (level);
        checkNear (clipRms (level), vortex::kLoopTargetRms, 1.0e-3, "matchLoudness hits the common level");
        check (clipPeak (level) <= vortex::kLoopPeakCeiling + 1.0e-6f,
               "matchLoudness keeps the peak under the ceiling");
    }

    const auto mono = vortex::toMono (makeSine (44100.0, 0.1, 220.0, 0.8f, 2));
    check (mono.numChannels() == 1, "toMono returns one channel");
    checkNear (clipPeak (mono), 0.8, 0.01, "toMono keeps the level of identical channels");

    // extractRange clamps to the clip instead of reading out of bounds.
    const auto tail = vortex::extractRange (clip, 20000, 10000);
    check (tail.numFrames() == 4000, "extractRange clamps to the end of the clip");

    // Content bounds ignore leading/trailing silence.
    auto padded = vortex::AudioClip::silent (1, 48000, 48000.0);
    const auto tone = makeSine (48000.0, 0.25, 440.0, 0.5f, 1);

    for (int64_t i = 0; i < tone.numFrames(); ++i)
        padded.getWrite (0)[12000 + i] = tone.sample (0, i);

    const auto bounds = vortex::findContentBounds (padded);
    checkNear (static_cast<double> (bounds.start), 12000.0, 3000.0, "findContentBounds finds the head");
    checkNear (static_cast<double> (bounds.end), 24000.0, 3000.0, "findContentBounds finds the tail");

    // Tiling must produce an exact length and stay click-free at the seams.
    const auto source = makeSine (48000.0, 0.25, 220.0, 0.5f, 2);
    const auto tiled = vortex::tileToLength (source, 60000, 240);
    check (tiled.numFrames() == 60000, "tileToLength returns the exact length");
    check (clipPeak (tiled) <= 0.75f, "tiled material stays below +3 dB", "peak " + std::to_string (clipPeak (tiled)));

    // Edges fade to (near) silence.
    auto faded = makeSine (48000.0, 0.2, 440.0, 0.9f, 1);
    vortex::fadeEdges (faded, 960, 960);
    check (std::abs (faded.sample (0, 0)) < 0.01f, "fade in starts at silence");
    check (std::abs (faded.sample (0, faded.numFrames() - 1)) < 0.01f, "fade out ends at silence");
}

//==============================================================================
// WAV I/O
//==============================================================================

void testWavIo()
{
    section ("WavIo");

    const auto dir = tempDir();
    const auto clip = makeSine (44100.0, 0.2, 330.0, 0.6f, 2);

    // --- 24-bit + ACID metadata --------------------------------------------
    vortex::io::WavMetadata meta;
    meta.hasLoopInfo = true;
    meta.tempoBpm = 128.5;
    meta.numBeats = 16;
    meta.rootNote = 57;
    meta.meterNumerator = 4;
    meta.meterDenominator = 4;

    const auto path24 = (dir / "roundtrip24.wav").string();
    std::string error;

    const bool wrote = vortex::io::writeWav24File (path24, clip, meta, &error);
    check (wrote, "24-bit WAV is written", error);

    vortex::AudioClip back;
    vortex::io::WavInfo info;

    const bool read = vortex::io::readWavFile (path24, back, &info, &error);
    check (read, "24-bit WAV reads back", error);

    if (read)
    {
        check (info.bitsPerSample == 24, "bit depth is 24");
        check (info.numChannels == 2, "channel count survives");
        check (info.sampleRate == 44100, "sample rate survives");
        check (back.numFrames() == clip.numFrames(), "frame count survives");
        check (info.hasAcidChunk, "ACID chunk is present");
        checkNear (info.metadata.tempoBpm, 128.5, 1.0e-3, "ACID tempo round-trips");
        check (info.metadata.numBeats == 16, "ACID beat count round-trips");
        check (info.metadata.rootNote == 57, "ACID root note round-trips");
        check (info.metadata.oneShot == false, "ACID loop flag round-trips");

        double maxError = 0.0;

        for (int64_t i = 0; i < back.numFrames(); i += 13)
            for (int ch = 0; ch < 2; ++ch)
                maxError = std::max (maxError, std::abs (static_cast<double> (back.sample (ch, i)) - clip.sample (ch, i)));

        check (maxError < 1.0e-5, "24-bit audio round-trips", "max error " + std::to_string (maxError));
    }

    // --- 16-bit ------------------------------------------------------------
    const auto path16 = (dir / "roundtrip16.wav").string();
    check (vortex::io::writeWav16File (path16, clip, {}, &error), "16-bit WAV is written", error);

    vortex::AudioClip back16;
    vortex::io::WavInfo info16;

    if (vortex::io::readWavFile (path16, back16, &info16, &error))
    {
        check (info16.bitsPerSample == 16 && ! info16.hasAcidChunk, "16-bit file has no ACID chunk");

        double maxError = 0.0;

        for (int64_t i = 0; i < back16.numFrames(); i += 11)
            maxError = std::max (maxError, std::abs (static_cast<double> (back16.sample (0, i)) - clip.sample (0, i)));

        check (maxError < 2.0e-4, "16-bit audio round-trips", "max error " + std::to_string (maxError));
    }
    else
    {
        check (false, "16-bit WAV reads back", error);
    }

    // --- float -------------------------------------------------------------
    const auto pathF = (dir / "roundtripF.wav").string();
    check (vortex::io::writeWavFloatFile (pathF, clip, {}, &error), "float WAV is written", error);

    vortex::AudioClip backF;
    vortex::io::WavInfo infoF;

    if (vortex::io::readWavFile (pathF, backF, &infoF, &error))
    {
        check (infoF.isFloat && infoF.bitsPerSample == 32, "float WAV is flagged as float32");

        double maxError = 0.0;

        for (int64_t i = 0; i < backF.numFrames(); i += 7)
            maxError = std::max (maxError, std::abs (static_cast<double> (backF.sample (1, i)) - clip.sample (1, i)));

        check (maxError < 1.0e-7, "float audio round-trips exactly", "max error " + std::to_string (maxError));
    }
    else
    {
        check (false, "float WAV reads back", error);
    }

    // --- failure paths -----------------------------------------------------
    vortex::AudioClip empty;
    check (! vortex::io::writeWav24File ((dir / "empty.wav").string(), empty, {}, &error), "empty clip is rejected");

    vortex::AudioClip dummy;
    check (! vortex::io::readWavFile ((dir / "does_not_exist.wav").string(), dummy, nullptr, &error),
           "missing file is reported");

    // --- malformed header guards -------------------------------------------
    const auto readAll = [] (const std::string& p)
    {
        std::ifstream s (p, std::ios::binary);
        return std::vector<uint8_t> ((std::istreambuf_iterator<char> (s)), std::istreambuf_iterator<char>());
    };
    const auto writeAll = [] (const std::string& p, const std::vector<uint8_t>& bytes)
    {
        std::ofstream s (p, std::ios::binary | std::ios::trunc);
        s.write (reinterpret_cast<const char*> (bytes.data()), static_cast<std::streamsize> (bytes.size()));
    };

    if (std::filesystem::exists (path16))
    {
        auto bytes = readAll (path16);

        // blockAlign field of the fmt chunk sits at byte 32; 1 is too small for
        // 16-bit stereo and used to make reads walk past the data chunk.
        if (bytes.size() > 34)
        {
            bytes[32] = 1;
            bytes[33] = 0;
            const auto badAlign = (dir / "bad_align.wav").string();
            writeAll (badAlign, bytes);
            vortex::AudioClip rejected;
            check (! vortex::io::readWavFile (badAlign, rejected, nullptr, &error)
                       && error.find ("block") != std::string::npos,
                   "malformed blockAlign is rejected");
        }
    }

    if (std::filesystem::exists (path24))
    {
        auto bytes = readAll (path24);
        size_t acidPos = std::string::npos;

        for (size_t i = 12; i + 4 <= bytes.size(); ++i)
        {
            if (bytes[i] == 'a' && bytes[i + 1] == 'c' && bytes[i + 2] == 'i' && bytes[i + 3] == 'd')
            {
                acidPos = i;
                break;
            }
        }

        // A 22-byte acid chunk is malformed (the tempo field ends at offset 24);
        // the reader must ignore it rather than read two bytes past the chunk.
        if (acidPos != std::string::npos && acidPos + 8 + 24 <= bytes.size())
        {
            bytes[acidPos + 4] = 22;
            bytes[acidPos + 5] = 0;
            bytes[acidPos + 6] = 0;
            bytes[acidPos + 7] = 0;
            bytes.erase (bytes.begin() + static_cast<std::ptrdiff_t> (acidPos + 8 + 22),
                         bytes.begin() + static_cast<std::ptrdiff_t> (acidPos + 8 + 24));
            const auto riffSize = static_cast<uint32_t> (bytes.size() - 8);
            bytes[4] = static_cast<uint8_t> (riffSize & 0xFF);
            bytes[5] = static_cast<uint8_t> ((riffSize >> 8) & 0xFF);
            bytes[6] = static_cast<uint8_t> ((riffSize >> 16) & 0xFF);
            bytes[7] = static_cast<uint8_t> ((riffSize >> 24) & 0xFF);

            const auto shortAcid = (dir / "short_acid.wav").string();
            writeAll (shortAcid, bytes);
            vortex::AudioClip audio;
            vortex::io::WavInfo shortInfo;
            check (vortex::io::readWavFile (shortAcid, audio, &shortInfo, &error),
                   "WAV with a short acid chunk still reads", error);
            check (! shortInfo.hasAcidChunk, "short acid chunk is ignored");
            check (audio.numFrames() == clip.numFrames(), "audio survives a malformed acid chunk");
        }
    }
}

} // namespace
namespace
{

//==============================================================================
// Onsets
//==============================================================================

void testOnsets()
{
    section ("OnsetDetector");

    const auto clicks = makeClickTrain (44100.0, 128.0, 8);
    const auto onsets = vortex::analysis::detectOnsets (clicks);

    check (onsets.valid, "click train produces onsets");
    check (onsets.times.size() >= 7 && onsets.times.size() <= 9,
           "onset count matches the 8 clicks (" + std::to_string (onsets.times.size()) + ")");

    const auto expectedInterval = 60.0 / 128.0;
    double worstError = 0.0;

    for (size_t i = 1; i < onsets.times.size(); ++i)
    {
        const auto interval = onsets.times[i] - onsets.times[i - 1];
        worstError = std::max (worstError, std::abs (interval - expectedInterval));
    }

    check (worstError < 0.03, "onset spacing tracks 128 BPM",
           "worst deviation " + std::to_string (worstError) + " s");

    if (! onsets.times.empty())
        check (std::abs (onsets.times.front()) < 0.03, "first onset lands on the first click");

    const auto silence = vortex::analysis::detectOnsets (makeSilence (44100.0, 0.5, 1));
    check (! silence.valid, "silence produces no onsets");

    const auto tooShort = vortex::analysis::detectOnsets (vortex::AudioClip::silent (1, 16, 44100.0));
    check (! tooShort.valid, "a tiny clip produces no onsets");
}

//==============================================================================
// Tempo
//==============================================================================

void testSliceFeatureExtractor()
{
    section ("SliceFeatureExtractor");

    auto clip = makeSilence (48000.0, 1.0, 2);
    for (int64_t i = 0; i < clip.numFrames(); ++i)
    {
        const auto t = static_cast<double> (i) / clip.sampleRate;
        const auto value = static_cast<float> (0.25 * std::sin (2.0 * 3.141592653589793 * 120.0 * t));
        clip.getWrite (0)[i] = value;
        clip.getWrite (1)[i] = value;
    }
    const std::vector<double> onsets { 0.25, 0.5, 0.75 };
    const std::vector<float> strengths { 0.4f, 0.8f, 1.0f };
    const auto features = vortex::analysis::extractSliceFeatures (clip, onsets, strengths);

    check (features.size() == 4, "onsets partition the clip into four regions");
    check (features.front().startSeconds == 0.0 && features.back().endSeconds == 1.0,
           "feature regions cover the complete clip");
    check (features[2].transientStrength == 0.8f, "transient strength follows its onset region");
    check (features[0].valid && features[0].rmsDb > -30.0,
           "non-silent stereo region has valid level features");
    check (features[0].spectralCentroidHz > 0.0 && features[0].spectralRolloffHz > 0.0,
           "spectral descriptors are populated");
    check (std::isfinite (features[0].zeroCrossingRate)
               && std::isfinite (features[0].lowBandEnergy + features[0].midBandEnergy + features[0].highBandEnergy),
           "time and band-energy descriptors are finite");

    const auto silent = vortex::analysis::extractSliceFeatures (makeSilence (44100.0, 0.2, 1), {});
    check (silent.size() == 1 && silent[0].valid && silent[0].silenceRatio == 1.0,
           "silent input returns a valid silent-region descriptor");

    auto shortClip = makeSilence (8000.0, 0.001, 1);
    shortClip.getWrite (0)[0] = 0.5f;
    const auto shortFeatures = vortex::analysis::extractSliceFeatures (shortClip, {});
    check (shortFeatures.size() == 1 && shortFeatures[0].valid,
           "sub-FFT short clips are analysed without invalid values");

    const auto empty = vortex::analysis::extractSliceFeatures (vortex::AudioClip {}, {});
    check (empty.empty(), "empty clip returns no features");

    const auto analysed = vortex::analysis::analyzeClip (makeClickTrain (44100.0, 120.0, 8));
    check (analysed.valid && ! analysed.sliceFeatures.empty(),
           "AudioAnalyzer exposes extracted per-region features");
    bool ordered = true;
    for (size_t i = 1; i < analysed.sliceFeatures.size(); ++i)
        ordered = ordered && analysed.sliceFeatures[i].startSeconds >= analysed.sliceFeatures[i - 1].endSeconds;
    check (ordered, "integrated feature regions remain ordered and non-overlapping");

    const auto source = makeClickTrain (44100.0, 120.0, 4);
    auto padded = makeSilence (44100.0, source.durationSeconds() + 0.2, 1);
    for (int64_t i = 0; i < source.numFrames(); ++i)
        padded.getWrite (0)[i + 8820] = source.sample (0, i);
    const auto trimmedAnalysis = vortex::analysis::analyzeClip (padded);
    check (trimmedAnalysis.valid && ! trimmedAnalysis.sliceFeatures.empty()
               && std::abs (trimmedAnalysis.sliceFeatures.front().startSeconds
                            - static_cast<double> (trimmedAnalysis.contentStart) / padded.sampleRate) < 1.0e-9,
           "feature timestamps preserve the original timeline after silence trimming");
}

void testTempo()
{
    section ("TempoEstimator");

    struct Case
    {
        double bpm;
        const char* label;
    };

    const Case cases[] { { 96.0, "96 BPM" }, { 128.0, "128 BPM" }, { 174.0, "174 BPM" }, { 72.0, "72 BPM" } };

    for (const auto& c : cases)
    {
        const auto clicks = makeClickTrain (44100.0, c.bpm, 10);
        const auto onsets = vortex::analysis::detectOnsets (clicks);
        const auto tempo = vortex::analysis::estimateTempo (onsets);

        check (tempo.valid, std::string (c.label) + " is detected as valid");
        checkNear (tempo.bpm, c.bpm, 1.5, std::string (c.label) + " tempo");
        check (tempo.confidence > 0.2, std::string (c.label) + " confidence is meaningful",
               "confidence " + std::to_string (tempo.confidence));
        check (! tempo.beatTimes.empty(), std::string (c.label) + " produces a beat grid");
    }

    const auto silentOnsets = vortex::analysis::detectOnsets (makeSilence (44100.0, 1.0, 1));
    const auto none = vortex::analysis::estimateTempo (silentOnsets);
    check (! none.valid, "silence has no tempo");

    // Median IOI fallback.
    std::vector<double> times { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5 };
    checkNear (vortex::analysis::estimateBpmFromOnsets (times), 120.0, 0.01, "IOI fallback gives 120 BPM");
}

//==============================================================================
// Key
//==============================================================================

void testKey()
{
    section ("KeyDetector");

    const auto cMajor = makeNoteSequence (44100.0, { 60, 62, 64, 65, 67, 69, 71, 72 }, 0.3, 3);
    const auto majorKey = vortex::analysis::detectKey (cMajor);

    check (majorKey.valid, "C major scale yields a key");
    check (majorKey.root == 0 && ! majorKey.minor,
           "C major scale is identified as C major",
           "got " + majorKey.name());
    check (majorKey.confidence > 0.3, "C major confidence is reasonable",
           "confidence " + std::to_string (majorKey.confidence));

    // A harmonic minor: A C E G# (the leading tone disambiguates it from C major).
    const auto aMinor = makeNoteSequence (44100.0, { 57, 60, 64, 68, 57, 64, 60, 68 }, 0.3, 3);
    const auto minorKey = vortex::analysis::detectKey (aMinor);

    check (minorKey.valid, "A harmonic minor yields a key");
    check (minorKey.root == 9 && minorKey.minor,
           "A harmonic minor is identified as A minor",
           "got " + minorKey.name());

    check (vortex::analysis::keyName (6, true) == "F# minor", "key names are formatted");
    check (vortex::analysis::rootNoteToMidi (9) == 69, "root note maps to MIDI");

    const auto silence = vortex::analysis::detectKey (makeSilence (44100.0, 0.2, 1));
    check (! silence.valid, "silence has no key");
}

//==============================================================================
// Time map
//==============================================================================

void testTimeMap()
{
    section ("TimeMap");

    using namespace vortex::loop;

    LoopSettings settings;
    settings.bars = 4;
    settings.slicesPerBar = 8;
    settings.targetBpm = 120.0;

    // Source: 4 bars at 96 BPM, 48 kHz -> 480000 frames.
    const auto source = makeSilence (48000.0, 4.0 * 4.0 * 60.0 / 96.0, 2);
    check (source.numFrames() == 480000, "fixture is 4 bars at 96 BPM");

    const auto plan = makeLoopPlan (source, 96.0, settings);

    check (plan.valid, "plan is valid", plan.error);
    check (plan.loopFrames == 384000, "4 bars at 120 BPM @ 48k = 384000 frames");
    checkNear (plan.timeRatio, 0.8, 1.0e-9, "96 -> 120 BPM ratio is 0.8");
    check (plan.sourceFramesNeeded == 480000, "source frames needed = loopFrames / ratio");
    checkNear (static_cast<double> (plan.sourceFramesNeeded) * plan.timeRatio,
               static_cast<double> (plan.loopFrames), 1.0,
               "needed * ratio == loop frames (the invariant that was inverted)");
    check (! plan.tiled, "4 bars of source are enough for a 4-bar loop");
    check (plan.sliceCount == 32, "4 bars x 8 slices = 32 slices");
    check (plan.sliceMarkers.size() == 33, "there is one marker per slice boundary");
    check (plan.sliceMarkers.front() == 0 && plan.sliceMarkers.back() == plan.loopFrames,
           "markers span the whole loop");

    bool monotonic = true;

    for (size_t i = 1; i < plan.sliceMarkers.size(); ++i)
        monotonic = monotonic && plan.sliceMarkers[i] > plan.sliceMarkers[i - 1];

    check (monotonic, "markers are strictly increasing");

    // 2 bars of source, 4 bar loop -> tiled.
    LoopSettings shortLoop;
    shortLoop.bars = 4;
    shortLoop.targetBpm = 120.0;
    const auto shortSource = makeSilence (48000.0, 2.0 * 4.0 * 60.0 / 120.0, 2);
    const auto tiledPlan = makeLoopPlan (shortSource, 120.0, shortLoop);
    check (tiledPlan.valid && tiledPlan.tiled, "short sources are tiled");
    check (tiledPlan.sourceFramesNeeded == tiledPlan.loopFrames, "1:1 tempo needs one loop's worth of source");

    // Extreme tempo is clamped and reported.
    LoopSettings extreme;
    extreme.targetBpm = 200.0;
    const auto clamped = makeLoopPlan (source, 60.0, extreme);
    check (clamped.valid, "extreme ratio still plans");
    check (clamped.timeRatio >= extreme.minTimeRatio - 1.0e-9, "ratio is clamped to the guard rail");
    check (! clamped.warnings.empty(), "clamping is reported as a warning");

    // Transient snapping moves markers onto onsets when they are close.
    std::vector<double> onsets;
    const auto gridSeconds = 60.0 / 96.0; // one beat at 96 BPM

    for (int beat = 0; beat < 16; ++beat)
        onsets.push_back (beat * gridSeconds + 0.012); // 12 ms late, like a real transient

    const auto snapped = makeLoopPlan (source, 96.0, settings, &onsets);
    check (snapped.valid, "snapped plan is valid");
    check (plan.sourceStartFrame == 0, "a plan without onsets starts at the head");
    check (snapped.sourceStartFrame == 576, "the loop starts on the first detected hit (12 ms)",
           "start " + std::to_string (snapped.sourceStartFrame));
    check (snapped.snappedSliceCount > 0,
           "slice markers snap to detected transients",
           "snapped " + std::to_string (snapped.snappedSliceCount));

    // Invalid settings are rejected with a message.
    LoopSettings badBars;
    badBars.bars = 3;
    const auto badPlan = makeLoopPlan (source, 96.0, badBars);
    check (! badPlan.valid && ! badPlan.error.empty(), "unsupported bar counts are rejected");

    LoopSettings badTempo;
    badTempo.targetBpm = 0.0;
    check (! makeLoopPlan (source, 96.0, badTempo).valid, "invalid target tempo is rejected");
    check (! makeLoopPlan (source, 0.0, settings).valid, "invalid source tempo is rejected");

    // Fixed musical chop lengths produce the matching slice counts.
    {
        auto lengthPlan = [&] (ChopLength length)
        {
            LoopSettings s;
            s.bars = 4;
            s.targetBpm = 120.0;
            s.chopLength = length;
            return makeLoopPlan (source, 96.0, s);
        };

        const auto quarter = lengthPlan (ChopLength::QuarterBar);
        check (quarter.valid && quarter.sliceCount == 16 && quarter.slicesPerBar == 4,
               "1/4 bar chops give 16 slices over 4 bars", "slices " + std::to_string (quarter.sliceCount));

        const auto half = lengthPlan (ChopLength::HalfBar);
        check (half.valid && half.sliceCount == 8 && half.slicesPerBar == 2,
               "1/2 bar chops give 8 slices over 4 bars", "slices " + std::to_string (half.sliceCount));

        const auto bar = lengthPlan (ChopLength::Bar);
        check (bar.valid && bar.sliceCount == 4 && bar.slicesPerBar == 1,
               "1 bar chops give 4 slices over 4 bars", "slices " + std::to_string (bar.sliceCount));

        const auto twoBars = lengthPlan (ChopLength::TwoBars);
        check (twoBars.valid && twoBars.sliceCount == 2, "2 bar chops give 2 slices over 4 bars");

        const auto fourBars = lengthPlan (ChopLength::FourBars);
        check (fourBars.valid && fourBars.sliceCount == 1, "4 bar chops give 1 slice over 4 bars");

        bool lengthMarkersOk = true;

        for (const auto* p : { &quarter, &half, &bar, &twoBars, &fourBars })
        {
            lengthMarkersOk = lengthMarkersOk && p->valid
                              && p->sliceMarkers.size() == static_cast<size_t> (p->sliceCount + 1)
                              && p->sliceMarkers.front() == 0 && p->sliceMarkers.back() == p->loopFrames;

            for (size_t i = 1; p->valid && i < p->sliceMarkers.size(); ++i)
                lengthMarkersOk = lengthMarkersOk && p->sliceMarkers[i] > p->sliceMarkers[i - 1];
        }

        check (lengthMarkersOk, "every chop length spans the loop with increasing markers");

        // Odd bar counts need variable-length markers for 2/4 bar slices.
        LoopSettings odd;
        odd.bars = 4;
        odd.targetBpm = 120.0;
        odd.chopLength = ChopLength::FourBars;
        const auto oneBarLoop = makeLoopPlan (source, 96.0, odd);
        check (oneBarLoop.valid, "4 bar chop length plans cleanly", oneBarLoop.error);
    }

    // Transient slicing places markers at detected onsets and survives with none.
    {
        std::vector<double> transients;

        for (int i = 0; i < 12; ++i)
            transients.push_back (0.6 + 0.45 * static_cast<double> (i));

        LoopSettings transient;
        transient.bars = 4;
        transient.targetBpm = 120.0;
        transient.chopLength = ChopLength::Transient;
        transient.transientSensitivity = 70.0;

        const auto transientPlan = makeLoopPlan (source, 96.0, transient, &transients);
        check (transientPlan.valid, "transient slicing plans", transientPlan.error);
        check (transientPlan.chopLength == ChopLength::Transient, "plan records transient slicing");
        check (! transientPlan.loopOnsets.empty(), "loop onsets are mapped into the loop domain");
        check (transientPlan.sliceCount >= 2 && transientPlan.variableSlices,
               "transient slicing produces variable markers",
               "slices " + std::to_string (transientPlan.sliceCount));

        bool markersOk = transientPlan.sliceMarkers.size() == static_cast<size_t> (transientPlan.sliceCount + 1)
                         && transientPlan.sliceMarkers.front() == 0
                         && transientPlan.sliceMarkers.back() == transientPlan.loopFrames;

        for (size_t i = 1; markersOk && i < transientPlan.sliceMarkers.size(); ++i)
            markersOk = transientPlan.sliceMarkers[i] > transientPlan.sliceMarkers[i - 1];

        check (markersOk, "transient markers are strictly increasing and cover the loop");

        const auto fallbackPlan = makeLoopPlan (source, 96.0, transient);
        check (fallbackPlan.valid && fallbackPlan.sliceCount == 32 && ! fallbackPlan.variableSlices,
               "transient slicing without onsets falls back to the regular grid");
    }

    // sliceAt() maps frames to slices.
    check (plan.sliceAt (0) == 0, "sliceAt(0) is the first slice");
    check (plan.sliceAt (plan.loopFrames - 1) == plan.sliceCount - 1, "sliceAt(last) is the final slice");
    check (plan.sliceAt (-1) == -1 && plan.sliceAt (plan.loopFrames) == -1, "sliceAt rejects out-of-range frames");
}

//==============================================================================
// Stretcher fallback
//==============================================================================

void testStretcher()
{
    section ("LinearResampleStretcher");

    const auto source = makeSine (48000.0, 1.0, 200.0, 0.5f, 2);

    vortex::LinearResampleStretcher stretcher;
    vortex::StretchSettings settings;
    vortex::AudioClip out;
    std::string error;

    settings.timeRatio = 1.5;
    check (stretcher.stretch (source, settings, out, &error), "linear stretch succeeds", error);
    check (out.numFrames() == 72000, "linear stretch length is exact");

    settings.timeRatio = 0.5;
    check (stretcher.stretch (source, settings, out, &error), "linear compression succeeds", error);
    check (out.numFrames() == 24000, "linear compression length is exact");

    // Independent pitch shifting is Rubber Band's job; the fallback must not
    // silently ignore pitchScale.
    vortex::StretchSettings pitched;
    pitched.pitchScale = 2.0;
    vortex::AudioClip rejected;
    check (! stretcher.stretch (source, pitched, rejected, &error)
               && error.find ("pitch") != std::string::npos,
           "linear fallback rejects independent pitch shifts");
    check (rejected.isEmpty(), "failed pitch shift leaves no partial output");

    // Cancellation must not return partial audio.
    std::atomic<bool> cancel { true };
    vortex::AudioClip cancelled;
    settings.timeRatio = 1.5;
    check (! stretcher.stretch (source, settings, cancelled, &error, &cancel) && error == "cancelled"
               && cancelled.isEmpty(),
           "linear fallback honours cancellation");
}

//==============================================================================
// Renderer
//==============================================================================

void testRenderer()
{
    section ("LoopRenderer");

    using namespace vortex::loop;

    const auto source = makeSilence (48000.0, 4.0 * 4.0 * 60.0 / 96.0, 2);

    // Fill with a tone so the renderer has something to normalise.
    auto material = makeSine (48000.0, source.durationSeconds(), 220.0, 0.4f, 2);

    LoopSettings settings;
    settings.bars = 4;
    settings.slicesPerBar = 4;
    settings.targetBpm = 120.0;

    const auto plan = makeLoopPlan (material, 96.0, settings);
    check (plan.valid, "render plan is valid", plan.error);

    vortex::LinearResampleStretcher stretcher;
    RenderSettings renderSettings;
    RenderedLoop rendered;
    std::string error;

    const bool ok = renderLoop (material, plan, stretcher, renderSettings, rendered, &error);
    check (ok, "renderLoop succeeds", error);

    if (ok)
    {
        check (rendered.audio.numFrames() == plan.loopFrames, "rendered loop is exactly the planned length");
        check (rendered.audio.numChannels() == 2, "channel count is preserved");
        checkNear (clipRms (rendered.audio), renderSettings.targetRms, 2.0e-3,
                   "loop is matched to the common output level");
        check (clipPeak (rendered.audio) <= renderSettings.targetPeak + 1.0e-3f,
               "loop stays under the -1 dBFS ceiling",
               "peak " + std::to_string (clipPeak (rendered.audio)));
        check (std::abs (rendered.audio.sample (0, 0)) < 0.01f, "loop starts at silence (fade)");
        check (std::abs (rendered.audio.sample (0, rendered.audio.numFrames() - 1)) < 0.01f, "loop ends at silence (fade)");

        bool finite = true;

        for (int64_t i = 0; i < rendered.audio.numFrames(); i += 997)
            finite = finite && std::isfinite (rendered.audio.sample (0, i));

        check (finite, "render has no NaN/Inf samples");

        // Regression: an inverted time ratio used to leave the last ~36 % of the
        // loop as padded silence. The tail must carry as much energy as the head.
        const auto frames = rendered.audio.numFrames();
        const auto window = frames / 10;
        double head = 0.0, tail = 0.0;

        for (int64_t i = 0; i < window; ++i)
        {
            const auto a = rendered.audio.sample (0, i);
            const auto b = rendered.audio.sample (0, frames - 1 - i);
            head += static_cast<double> (a) * a;
            tail += static_cast<double> (b) * b;
        }

        check (tail > head * 0.5, "rendered loop is filled end to end (no silent padding)",
               "head " + std::to_string (std::sqrt (head / window)) + ", tail "
                   + std::to_string (std::sqrt (tail / window)));

        const auto slice = extractSlice (rendered.audio, plan, 3);
        const auto expected = plan.sliceMarkers[4] - plan.sliceMarkers[3];
        check (slice.numFrames() == expected, "extractSlice returns the marker span");
        check (extractSlice (rendered.audio, plan, -1).isEmpty(), "invalid slice index is rejected");
    }

    // A failing stretcher must surface its error instead of silently returning audio.
    struct FailingStretcher final : vortex::IStretcher
    {
        bool stretch (const vortex::AudioClip&, const vortex::StretchSettings&, vortex::AudioClip&,
                      std::string* error, const std::atomic<bool>*) override
        {
            if (error != nullptr)
                *error = "backend exploded";

            return false;
        }
    };

    FailingStretcher failing;
    RenderedLoop unused;
    check (! renderLoop (material, plan, failing, renderSettings, unused, &error) && error == "backend exploded",
           "stretcher errors are propagated");

    // Cancellation before the stretch starts.
    std::atomic<bool> alreadyCancelled { true };
    RenderedLoop cancelled;
    error.clear();
    check (! renderLoop (material, plan, stretcher, renderSettings, cancelled, &error, &alreadyCancelled)
               && error == "cancelled" && cancelled.audio.isEmpty(),
           "renderLoop reports cancellation instead of a partial loop");

    // Cancellation raised while the stretcher runs is caught before cleanup.
    std::atomic<bool> cancelFlag { false };
    struct CancellingStretcher final : vortex::IStretcher
    {
        std::atomic<bool>* flag = nullptr;
        bool sawCancel = false;

        bool stretch (const vortex::AudioClip& input, const vortex::StretchSettings& settings,
                      vortex::AudioClip& output, std::string* stretchError,
                      const std::atomic<bool>* cancel) override
        {
            sawCancel = cancel != nullptr;
            vortex::LinearResampleStretcher linear;
            const bool ok = linear.stretch (input, settings, output, stretchError, cancel);

            if (flag != nullptr)
                flag->store (true);

            return ok;
        }
    };

    CancellingStretcher midCancel;
    midCancel.flag = &cancelFlag;
    RenderedLoop cancelledMid;
    error.clear();
    check (! renderLoop (material, plan, midCancel, renderSettings, cancelledMid, &error, &cancelFlag)
               && error == "cancelled" && cancelledMid.audio.isEmpty() && midCancel.sawCancel,
           "cancellation raised during stretching aborts the render");

    // Invalid plan.
    LoopPlan invalid;
    check (! renderLoop (material, invalid, stretcher, renderSettings, unused, &error), "invalid plan is rejected");
}

//==============================================================================
// Exporter
//==============================================================================

void testExporter()
{
    section ("LoopExporter");

    using namespace vortex::loop;

    const auto dir = tempDir() / "export";
    std::filesystem::remove_all (dir);

    auto material = makeSine (44100.0, 4.0 * 4.0 * 60.0 / 100.0, 330.0, 0.5f, 2);

    LoopSettings settings;
    settings.bars = 4;
    settings.slicesPerBar = 4;
    settings.targetBpm = 120.0;

    const auto plan = makeLoopPlan (material, 100.0, settings);

    vortex::LinearResampleStretcher stretcher;
    RenderSettings renderSettings;
    RenderedLoop rendered;
    std::string error;

    check (renderLoop (material, plan, stretcher, renderSettings, rendered, &error), "render for export", error);

    vortex::analysis::KeyResult key;
    key.valid = true;
    key.root = 9;
    key.minor = true;
    key.confidence = 0.8;

    vortex::io::ExportSettings exportSettings;
    exportSettings.directory = dir.string();
    exportSettings.baseName = "Test Loop: 01";  // illegal character on purpose
    exportSettings.writeSlices = true;

    vortex::io::ExportResult result;
    const bool ok = vortex::io::exportLoop (rendered.audio, plan, key, exportSettings, result, &error);
    check (ok, "exportLoop succeeds", error);
    check (std::filesystem::exists (result.loopPath), "loop file exists");
    check (result.loopPath.find ("Test Loop_ 01_120bpm_4bar_Amin.wav") != std::string::npos,
           "file name carries tempo, bars and key", result.loopPath);

    vortex::AudioClip reloaded;
    vortex::io::WavInfo info;

    if (vortex::io::readWavFile (result.loopPath, reloaded, &info, &error))
    {
        check (info.bitsPerSample == 24, "exported loop is 24-bit");
        check (info.hasAcidChunk, "exported loop carries an ACID chunk");
        checkNear (info.metadata.tempoBpm, 120.0, 1.0e-3, "exported tempo metadata is correct");
        check (info.metadata.numBeats == 16, "exported beat count is correct");
        check (info.metadata.rootNote == 69, "exported root note follows the key");
        check (reloaded.numFrames() == plan.loopFrames, "exported loop length is exact");
    }
    else
    {
        check (false, "exported loop reads back", error);
    }

    check (result.slicePaths.size() == static_cast<size_t> (plan.sliceCount), "every slice is exported");
    check (! result.slicePaths.empty() && std::filesystem::exists (result.slicePaths.front()), "slice files exist");

    // Second export to the same folder must not clobber the first one.
    vortex::io::ExportResult second;
    check (vortex::io::exportLoop (rendered.audio, plan, key, exportSettings, second, &error),
           "second export succeeds", error);
    check (second.loopPath != result.loopPath, "duplicate exports get unique names");

    check (vortex::io::sanitiseBaseName ("a/b:c?d") == "a_b_c_d", "illegal characters are replaced");
    check (vortex::io::sanitiseBaseName ("...") == "Vortex Loop", "dots-only names fall back to the default");
    check (vortex::io::sanitiseBaseName (" . ") == "Vortex Loop", "blank dot-only names fall back to the default");
    check (vortex::io::sanitiseBaseName ("Take 01... ") == "Take 01",
           "trailing dots and spaces are trimmed from ordinary names");

    const auto longName = vortex::io::sanitiseBaseName (std::string (94, 'a') + " ..tail");
    check (longName == std::string (94, 'a'),
           "truncation does not leave a trailing space or dot");

    const auto dottedLong = vortex::io::sanitiseBaseName (std::string (95, 'b') + ".tail");
    check (dottedLong.size() <= 96 && ! dottedLong.empty() && dottedLong.back() != '.' && dottedLong.back() != ' ',
           "long names stay within the 96-character limit without trailing dots");
    check (vortex::io::buildLoopFileName ("X", 128.4, -1, false, 8) == "X_128.4bpm_8bar.wav",
           "unknown key omits the suffix");
    check (vortex::io::buildLoopFileName ("X", 90.0, 0, false, 4) == "X_90bpm_4bar_Cmaj.wav",
           "integer tempos have no decimal point");

    // Phase 2: transposed exports move the key suffix and the ACID root note,
    // and variation suffixes are appended after the key.
    auto transposedPlan = plan;
    transposedPlan.pitchSemitones = 3;   // A minor -> C minor

    vortex::io::ExportSettings transposedSettings = exportSettings;
    transposedSettings.baseName = "Transposed";
    transposedSettings.writeSlices = false;
    transposedSettings.variantSuffix = "drop";

    vortex::io::ExportResult transposedResult;
    check (vortex::io::exportLoop (rendered.audio, transposedPlan, key, transposedSettings, transposedResult, &error),
           "transposed variation export succeeds", error);
    check (transposedResult.loopPath.find ("Transposed_120bpm_4bar_Cmin_drop.wav") != std::string::npos,
           "variation file name carries the transposed key and suffix", transposedResult.loopPath);

    vortex::AudioClip transposedClip;
    vortex::io::WavInfo transposedInfo;

    if (vortex::io::readWavFile (transposedResult.loopPath, transposedClip, &transposedInfo, &error))
    {
        check (transposedInfo.hasAcidChunk, "transposed export carries an ACID chunk");
        check (transposedInfo.metadata.rootNote == 72,
               "ACID root note moves +3 semitones (A -> C5)",
               "root note " + std::to_string (transposedInfo.metadata.rootNote));
    }
    else
    {
        check (false, "transposed export reads back", error);
    }

    check (vortex::io::buildLoopFileName ("X", 120.0, 0, true, 4, "roll") == "X_120bpm_4bar_Cmin_roll.wav",
           "file name helper appends the variation suffix after the key");

    vortex::analysis::KeyResult unknownKey;
    vortex::io::ExportSettings unknownSettings = exportSettings;
    unknownSettings.baseName = "UnknownKey";
    unknownSettings.writeSlices = false;
    vortex::io::ExportResult unknownResult;
    check (vortex::io::exportLoop (rendered.audio, plan, unknownKey, unknownSettings, unknownResult, &error),
           "export without a key succeeds", error);
    check (unknownResult.loopPath.find ("UnknownKey_120bpm_4bar.wav") != std::string::npos,
           "unknown key omits the key suffix", unknownResult.loopPath);
}

//==============================================================================
// Engine
//==============================================================================

void testEngine()
{
    section ("OfflineEngine");

    InMemoryDecoder decoder;
    decoder.clip = makeClickTrain (44100.0, 96.0, 8); // 2 bars of 4/4 at 96 BPM

    vortex::LinearResampleStretcher stretcher;
    vortex::engine::OfflineEngine engine (decoder, stretcher);

    vortex::engine::EngineRequest request;
    request.inputPath = "fixture.wav";
    request.loopSettings.bars = 4;
    request.loopSettings.slicesPerBar = 4;
    request.loopSettings.targetBpm = 120.0;

    std::vector<std::string> stages;
    const auto result = engine.run (request, [&] (vortex::engine::EngineStage stage, float, const std::string&)
    {
        stages.push_back (vortex::engine::toString (stage));
    });

    check (result.ok, "engine run succeeds", result.error);
    check (result.source != nullptr, "decoded source is returned as a shared clip");
    check (result.source != nullptr && result.source.use_count() == 1,
           "decoded source is owned once (no duplicate full-length copies)",
           "use_count " + std::to_string (result.source != nullptr ? result.source.use_count() : 0));
    check (result.sourceName == "fixture.wav", "source name is reported");
    check (result.sourceFormat.find ("synthetic") != std::string::npos, "format description is reported");

    if (result.ok)
    {
        checkNear (result.analysis.bpm, 96.0, 2.0, "engine detects the source tempo");
        check (result.analysis.valid, "analysis is valid");
        check (result.plan.valid, "plan is valid");
        check (result.plan.tiled, "2 bars of source are tiled into a 4-bar loop");
        check (result.loopAudio.numFrames() == vortex::tempo::totalSamplesForBars (4, 120.0, 44100.0, 4),
               "loop length comes from the host tempo");
        check (result.loopAudio.numChannels() == 2, "loop keeps stereo");
        check (result.decodeMs >= 0.0 && result.renderMs >= 0.0, "timings are filled in");
        check (! stages.empty() && stages.back() == "done", "progress reports the done stage");
        check (result.variations.size() == 6, "engine builds all six variations by default");
        check (result.arrangements.size() == 4,
               "offline engine returns all four intelligent arrangement maps");
        check (result.arrangementAudio.size() == 4,
               "offline engine renders all four intelligent arrangement audio outputs");
        bool arrangementAudioShapes = result.arrangementAudio.size() == 4;
        for (const auto& audio : result.arrangementAudio)
            arrangementAudioShapes = arrangementAudioShapes && ! audio.isEmpty()
                                     && audio.numFrames() == result.loopAudio.numFrames()
                                     && audio.numChannels() == result.loopAudio.numChannels()
                                     && audio.sampleRate == result.loopAudio.sampleRate;
        check (arrangementAudioShapes,
               "offline arrangement audio preserves loop length, channel count and sample rate");

        bool arrangementLevels = result.arrangementAudio.size() == 4;
        const auto loopRms = vortex::clipRms (result.loopAudio);

        // Transient-heavy material is stopped by the peak ceiling before it
        // reaches the RMS target, so the rule is "close to the loop level",
        // not an exact RMS match.
        for (const auto& audio : result.arrangementAudio)
        {
            const auto rms = vortex::clipRms (audio);
            arrangementLevels = arrangementLevels
                                && rms >= loopRms * 0.5 && rms <= loopRms * 1.5
                                && vortex::clipPeak (audio) <= vortex::kLoopPeakCeiling + 1.0e-3f;
        }

        check (arrangementLevels, "offline arrangement outputs stay near the loop level");

        bool arrangementShapes = result.arrangements.size() == 4;
        for (const auto& arrangement : result.arrangements)
            arrangementShapes = arrangementShapes
                                && arrangement.events.size()
                                       == static_cast<size_t> (arrangement.bars * result.plan.slicesPerBar);
        check (arrangementShapes, "offline engine arrangement maps match their requested grid dimensions");

        bool variationShapes = result.variations.size() == 6;

        for (const auto& variation : result.variations)
            variationShapes = variationShapes && variation.audio.numFrames() == result.loopAudio.numFrames()
                              && variation.audio.numChannels() == result.loopAudio.numChannels();

        check (variationShapes, "engine variations match the loop length and channel count");
    }

    // Manual tempo override wins over the detected one.
    InMemoryDecoder detuned;
    detuned.clip = makeClickTrain (44100.0, 96.0, 8);
    vortex::engine::OfflineEngine engine2 (detuned, stretcher);

    auto overrideRequest = request;
    overrideRequest.manualSourceBpm = 100.0;
    const auto overridden = engine2.run (overrideRequest);

    check (overridden.ok, "run with manual tempo succeeds", overridden.error);

    if (overridden.ok)
        checkNear (overridden.plan.sourceBpm, 100.0, 1.0e-9, "manual BPM overrides detection");

    // Out-of-range manual tempos are rejected by the shared BPM guard and the
    // detected tempo wins; the UI and session loader use the same predicate.
    check (vortex::tempo::isValidSourceBpm (20.0) && vortex::tempo::isValidSourceBpm (300.0)
               && ! vortex::tempo::isValidSourceBpm (19.99) && ! vortex::tempo::isValidSourceBpm (300.01)
               && ! vortex::tempo::isValidSourceBpm (0.0) && ! vortex::tempo::isValidSourceBpm (-120.0)
               && ! vortex::tempo::isValidSourceBpm (std::numeric_limits<double>::quiet_NaN())
               && ! vortex::tempo::isValidSourceBpm (std::numeric_limits<double>::infinity()),
           "manual source BPM range guard accepts only 20..300");
    checkNear (vortex::engine::OfflineEngine::resolveSourceBpm (overridden.analysis, 400.0),
               overridden.analysis.bpm, 1.0e-9,
               "out-of-range manual BPM falls back to the detected tempo");
    checkNear (vortex::engine::OfflineEngine::resolveSourceBpm (overridden.analysis, 0.0),
               overridden.analysis.bpm, 1.0e-9,
               "zero manual BPM keeps automatic detection");

    // Cancellation is observed between stages.
    std::atomic<bool> cancel { true };
    const auto cancelled = engine.run (request, {}, &cancel);
    check (! cancelled.ok && cancelled.error == "cancelled", "cancellation stops the run");

    // Cancellation during a long render is polled inside the renderer.
    std::atomic<bool> cancelDuringRender { false };
    const auto cancelledRender = engine.run (request, [&] (vortex::engine::EngineStage stage, float, const std::string&)
    {
        if (stage == vortex::engine::EngineStage::Rendering)
            cancelDuringRender.store (true);
    }, &cancelDuringRender);
    check (! cancelledRender.ok && cancelledRender.error == "cancelled",
           "cancellation during rendering stops the run");

    // Cancellation during variation generation is polled per style.
    std::atomic<bool> cancelDuringVariations { false };
    const auto cancelledVariations = engine.run (request, [&] (vortex::engine::EngineStage stage, float,
                                                                const std::string& message)
    {
        if (stage == vortex::engine::EngineStage::Rendering && message == "building variations")
            cancelDuringVariations.store (true);
    }, &cancelDuringVariations);
    check (! cancelledVariations.ok && cancelledVariations.error == "cancelled",
           "cancellation during variation generation stops the run");

    std::atomic<bool> cancelDuringArrangements { false };
    const auto cancelledArrangements = engine.run (request, [&] (vortex::engine::EngineStage stage, float,
                                                                  const std::string& message)
    {
        if (stage == vortex::engine::EngineStage::Planning && message == "planning intelligent arrangements")
            cancelDuringArrangements.store (true);
    }, &cancelDuringArrangements);
    check (! cancelledArrangements.ok && cancelledArrangements.error == "cancelled",
           "cancellation during intelligent arrangement planning stops the run");

    // Decoder failure is surfaced.
    InMemoryDecoder broken;
    broken.shouldFail = true;
    vortex::engine::OfflineEngine engine3 (broken, stretcher);
    const auto failed = engine3.run (request);
    check (! failed.ok && failed.error.find ("synthetic") != std::string::npos, "decoder errors are surfaced");

    // Empty path is rejected before touching the decoder.
    auto noPath = request;
    noPath.inputPath.clear();
    check (! engine.run (noPath).ok, "missing input path is rejected");

    // Phase 2: style filtering reaches the engine and stays deterministic.
    auto variationRequest = request;
    variationRequest.variationStyles = { vortex::arrangement::VariationStyle::Drop,
                                         vortex::arrangement::VariationStyle::Roll };
    variationRequest.variationSeed = 7;
    const auto varied = engine.run (variationRequest);

    check (varied.ok, "run with selected variation styles succeeds", varied.error);
    check (varied.ok && varied.variations.size() == 2
               && varied.variations[0].spec.style == vortex::arrangement::VariationStyle::Drop
               && varied.variations[1].spec.style == vortex::arrangement::VariationStyle::Roll,
           "only the requested variation styles are generated");

    const auto variedAgain = engine.run (variationRequest);
    bool sameVariations = varied.ok && variedAgain.ok && varied.variations.size() == variedAgain.variations.size();

    for (size_t i = 0; sameVariations && i < varied.variations.size(); ++i)
        sameVariations = varied.variations[i].spec.seed == variedAgain.variations[i].spec.seed
                         && varied.variations[i].audio.chans == variedAgain.variations[i].audio.chans;

    check (sameVariations, "the same engine request regenerates byte-identical variations");

    // The linear fallback cannot transpose; the engine must surface that
    // instead of silently returning an unshifted loop.
    auto pitchRequest = request;
    pitchRequest.loopSettings.transposeSemitones = 2;
    const auto pitched = engine.run (pitchRequest);
    check (! pitched.ok && pitched.error.find ("pitch") != std::string::npos,
           "linear fallback surfaces the pitch rejection through the engine", pitched.error);
}

//==============================================================================
// Arrangement helpers
//==============================================================================

vortex::AudioClip makeSliceTones (double sampleRate, int sliceCount, int64_t framesPerSlice)
{
    auto clip = vortex::AudioClip::silent (1, static_cast<int64_t> (sliceCount) * framesPerSlice, sampleRate);

    for (int slice = 0; slice < sliceCount; ++slice)
    {
        const auto frequency = 180.0 + 37.0 * static_cast<double> (slice);

        for (int64_t i = 0; i < framesPerSlice; ++i)
        {
            const auto edge = std::min (i, framesPerSlice - 1 - i);
            const auto fade = std::min (1.0, static_cast<double> (edge) / (sampleRate * 0.002));
            const auto t = static_cast<double> (i) / sampleRate;
            const auto value = 0.4 * fade * std::sin (2.0 * 3.14159265358979323846 * frequency * t);
            const auto index = static_cast<size_t> (static_cast<int64_t> (slice) * framesPerSlice + i);
            clip.getWrite (0)[index] = static_cast<float> (value);
        }
    }

    return clip;
}

bool sameSamples (const vortex::AudioClip& a, const vortex::AudioClip& b)
{
    if (a.numChannels() != b.numChannels() || a.numFrames() != b.numFrames())
        return false;

    for (int ch = 0; ch < a.numChannels(); ++ch)
        for (int64_t i = 0; i < a.numFrames(); ++i)
            if (a.sample (ch, i) != b.sample (ch, i))
                return false;

    return true;
}

double rmsRange (const vortex::AudioClip& clip, int64_t start, int64_t count)
{
    if (clip.isEmpty())
        return 0.0;

    const auto frames = clip.numFrames();
    start = std::clamp<int64_t> (start, 0, frames);
    count = std::clamp<int64_t> (count, 0, frames - start);

    if (count <= 0)
        return 0.0;

    const auto* data = clip.getRead (0);
    double sum = 0.0;

    for (int64_t i = 0; i < count; ++i)
    {
        const auto value = static_cast<double> (data[start + i]);
        sum += value * value;
    }

    return std::sqrt (sum / static_cast<double> (count));
}

double correlationBetween (const vortex::AudioClip& a, int64_t aStart,
                           const vortex::AudioClip& b, int64_t bStart, int64_t count)
{
    if (a.isEmpty() || b.isEmpty())
        return 0.0;

    aStart = std::clamp<int64_t> (aStart, 0, a.numFrames());
    bStart = std::clamp<int64_t> (bStart, 0, b.numFrames());
    count = std::min<int64_t> (count, std::min<int64_t> (a.numFrames() - aStart, b.numFrames() - bStart));

    if (count < 2)
        return 0.0;

    const auto* pa = a.getRead (0) + aStart;
    const auto* pb = b.getRead (0) + bStart;

    double meanA = 0.0, meanB = 0.0;

    for (int64_t i = 0; i < count; ++i)
    {
        meanA += static_cast<double> (pa[i]);
        meanB += static_cast<double> (pb[i]);
    }

    meanA /= static_cast<double> (count);
    meanB /= static_cast<double> (count);

    double numerator = 0.0, energyA = 0.0, energyB = 0.0;

    for (int64_t i = 0; i < count; ++i)
    {
        const auto da = static_cast<double> (pa[i]) - meanA;
        const auto db = static_cast<double> (pb[i]) - meanB;
        numerator += da * db;
        energyA += da * da;
        energyB += db * db;
    }

    if (energyA <= 1.0e-20 || energyB <= 1.0e-20)
        return 0.0;

    return numerator / std::sqrt (energyA * energyB);
}

double correlationRange (const vortex::AudioClip& a, const vortex::AudioClip& b, int64_t start, int64_t count)
{
    return correlationBetween (a, start, b, start, count);
}

double maxAdjacentStep (const vortex::AudioClip& clip)
{
    double maxStep = 0.0;

    for (int ch = 0; ch < clip.numChannels(); ++ch)
    {
        const auto* data = clip.getRead (ch);

        for (int64_t i = 1; i < clip.numFrames(); ++i)
            maxStep = std::max (maxStep, std::abs (static_cast<double> (data[i]) - static_cast<double> (data[i - 1])));
    }

    return maxStep;
}

double interiorRms (const vortex::AudioClip& clip, const vortex::loop::LoopPlan& plan, int sliceIndex)
{
    const auto start = plan.sliceMarkers[static_cast<size_t> (sliceIndex)];
    const auto end = plan.sliceMarkers[static_cast<size_t> (sliceIndex + 1)];
    const auto frames = end - start;
    const auto trim = std::min<int64_t> (300, frames / 4);
    return rmsRange (clip, start + trim, frames - 2 * trim);
}

const vortex::arrangement::LoopVariation* findVariation (const std::vector<vortex::arrangement::LoopVariation>& list,
                                                         vortex::arrangement::VariationStyle style)
{
    for (const auto& variation : list)
        if (variation.spec.style == style)
            return &variation;

    return nullptr;
}

//==============================================================================
// Phase 2: arrangement key mapping
//==============================================================================

void testArrangementMath()
{
    section ("Arrangement - key mapping");

    using namespace vortex::arrangement;

    vortex::analysis::KeyResult cMajor;
    cMajor.valid = true;
    cMajor.root = 0;
    cMajor.minor = false;
    cMajor.confidence = 0.9;

    auto aMinor = cMajor;
    aMinor.root = 9;
    aMinor.minor = true;

    const int majorDegrees[] { 0, 2, 4, 5, 7, 9, 11, 12 };
    bool majorOk = true;

    for (int degree = 0; degree < 8; ++degree)
        majorOk = majorOk && keyAwareSemitones (cMajor, degree) == majorDegrees[degree];

    check (majorOk, "major scale degrees map to 0 2 4 5 7 9 11 12");

    const int minorDegrees[] { 0, 2, 3, 5, 7, 8, 10, 12 };
    bool minorOk = true;

    for (int degree = 0; degree < 8; ++degree)
        minorOk = minorOk && keyAwareSemitones (aMinor, degree) == minorDegrees[degree];

    check (minorOk, "minor scale degrees map to 0 2 3 5 7 8 10 12");

    check (keyAwareSemitones (cMajor, -1) == -1
               && keyAwareSemitones (cMajor, -2) == -3
               && keyAwareSemitones (cMajor, -3) == -5,
           "negative scale degrees move down the scale");

    check (keyAwareSemitones (cMajor, 8) == 14 && keyAwareSemitones (aMinor, 9) == 15,
           "scale degree moves cross the octave");

    std::vector<std::string> warnings;
    auto unsure = aMinor;
    unsure.confidence = 0.1;
    const auto fallback = keyAwareSemitones (unsure, 5, &warnings);
    check (fallback == 5, "low-confidence key falls back to chromatic semitones");
    check (! warnings.empty(), "low-confidence key emits a warning");

    warnings.clear();
    vortex::analysis::KeyResult unknown;
    const auto unknownFallback = keyAwareSemitones (unknown, -4, &warnings);
    check (unknownFallback == -4 && ! warnings.empty(),
           "unknown key falls back to chromatic semitones with a warning");

    check (intervalSemitones (MusicalInterval::Unison) == 0, "unison = 0 semitones");
    check (intervalSemitones (MusicalInterval::MinorThird) == 3, "minor third = 3 semitones");
    check (intervalSemitones (MusicalInterval::PerfectFourth) == 5, "perfect fourth = 5 semitones");
    check (intervalSemitones (MusicalInterval::PerfectFifth) == 7, "perfect fifth = 7 semitones");
    check (intervalSemitones (MusicalInterval::Octave) == 12, "octave = 12 semitones");

    check (transposedKeyRoot (11, 2) == 1, "key root wraps upward");
    check (transposedKeyRoot (0, -1) == 11, "key root wraps downward");
    check (transposedKeyRoot (9, -9) == 0, "key root wraps to C");
    check (transposedKeyRoot (-1, 5) == -1, "unknown key root stays unknown");
    check (transposedRootMidiNote (9, 3) == 72, "A + 3 semitones = C5 (MIDI 72)");
    check (transposedRootMidiNote (0, 0) == 60, "C4 = MIDI 60");
    check (transposedRootMidiNote (0, -100) == 0, "root note clamps at MIDI 0");
    check (transposedRootMidiNote (11, 100) == 127, "root note clamps at MIDI 127");
    check (transposedRootMidiNote (-1, 4) == -1, "unknown root note has no MIDI value");

    vortex::loop::LoopPlan plan;
    plan.pitchSemitones = 3;
    warnings.clear();
    applyKeyContext (plan, aMinor, &warnings);
    check (plan.targetKeyRoot == 0, "applyKeyContext moves A minor +3 to C");
    check (warnings.empty(), "confident key needs no warning");

    plan.pitchSemitones = -5;
    warnings.clear();
    applyKeyContext (plan, aMinor, &warnings);
    check (plan.targetKeyRoot == 4, "applyKeyContext moves A minor -5 to E");
    check (warnings.empty(), "confident downward key needs no warning");

    plan.pitchSemitones = 2;
    warnings.clear();
    applyKeyContext (plan, unsure, &warnings);
    check (plan.targetKeyRoot == 11, "target key is still derived from a low-confidence root");
    check (! warnings.empty(), "applyKeyContext warns on low-confidence transposition");

    plan.pitchSemitones = 0;
    warnings.clear();
    applyKeyContext (plan, unsure, &warnings);
    check (warnings.empty(), "no warning when no transposition was requested");

    check (std::string (variationStyleName (VariationStyle::HalfTime)) == "Half Time", "style display name");
    check (std::string (variationStyleKey (VariationStyle::HalfTime)) == "halftime", "style file key");
    check (allVariationStyles().size() == 6, "allVariationStyles lists six styles");
    check (std::string (variationStyleName (VariationStyle::Straight)) == "Straight"
               && std::string (variationStyleName (VariationStyle::Drop)) == "Drop"
               && std::string (variationStyleName (VariationStyle::Stutter)) == "Stutter"
               && std::string (variationStyleName (VariationStyle::Roll)) == "Roll"
               && std::string (variationStyleName (VariationStyle::Reverse)) == "Reverse",
           "every style has a display name");
}

//==============================================================================
// Phase 2: variation engine
//==============================================================================

void testArrangement()
{
    section ("Arrangement - variations");

    using namespace vortex;

    loop::LoopSettings settings;
    settings.bars = 4;
    settings.slicesPerBar = 8;
    settings.targetBpm = 120.0;
    settings.quantizeSlices = false;

    constexpr double sr = 48000.0;
    const int64_t sliceFrames = 6000;
    const auto material = makeSliceTones (sr, 32, sliceFrames);
    const auto plan = loop::makeLoopPlan (material, 120.0, settings);
    check (plan.valid && plan.loopFrames == 384000, "arrangement fixture plan is valid", plan.error);
    check (plan.sliceCount == 32 && std::abs (plan.timeRatio - 1.0) < 1.0e-12, "fixture grid and ratio");

    vortex::LinearResampleStretcher stretcher;
    loop::RenderedLoop rendered;
    std::string error;
    check (loop::renderLoop (material, plan, stretcher, {}, rendered, &error), "fixture renders", error);

    const auto& base = rendered.audio;

    analysis::KeyResult key;
    key.valid = true;
    key.root = 9;
    key.minor = true;
    key.confidence = 0.9;

    arrangement::VariationRequest request;
    std::vector<arrangement::LoopVariation> variations;
    const bool generated = arrangement::generateVariations (base, plan, key, request, variations, &error);
    check (generated, "all variations generate", error);
    check (variations.size() == 6, "six variations are produced");

    if (! generated || variations.size() != 6)
        return;

    // --- shape, metadata, level and click-free splices ------------------------
    const auto styles = arrangement::allVariationStyles();
    const auto naturalStep = maxAdjacentStep (base);
    bool namesOk = true, metadataOk = true, lengthsOk = true, finiteOk = true, peaksOk = true;
    double worstStepRatio = 0.0;

    for (size_t i = 0; i < variations.size(); ++i)
    {
        const auto& variation = variations[i];

        namesOk = namesOk && variation.spec.style == styles[i]
                  && variation.name == arrangement::variationStyleName (styles[i]);
        metadataOk = metadataOk && variation.spec.transposeSemitones == 0
                     && variation.spec.seed != 0 && variation.acidRootNote == 69;
        lengthsOk = lengthsOk && variation.audio.numFrames() == plan.loopFrames
                    && variation.audio.numChannels() == base.numChannels()
                    && std::abs (variation.audio.sampleRate - sr) < 1.0e-9;

        bool finite = true;

        for (int ch = 0; ch < variation.audio.numChannels() && finite; ++ch)
            for (int64_t frame = 0; frame < variation.audio.numFrames(); frame += 37)
                finite = finite && std::isfinite (variation.audio.sample (ch, frame));

        finiteOk = finiteOk && finite;
        peaksOk = peaksOk && std::abs (clipRms (variation.audio) - request.targetRms) <= 0.01
                  && clipPeak (variation.audio) <= request.targetPeak + 1.0e-3f;

        const auto step = maxAdjacentStep (variation.audio);
        worstStepRatio = std::max (worstStepRatio, naturalStep > 0.0 ? step / naturalStep : 0.0);
    }

    check (namesOk, "variations follow the requested style order and names");
    check (metadataOk, "variation specs carry seed, transposition and ACID root note (A = MIDI 69)");
    check (lengthsOk, "every variation is exactly loopFrames long with the original channel count");
    check (finiteOk, "no variation contains NaN or Inf");
    check (peaksOk, "every variation sits at the common level under the -1 dBFS ceiling");
    check (worstStepRatio <= 1.5, "no splice step exceeds 1.5x the natural waveform slope",
           "worst ratio " + std::to_string (worstStepRatio));

    // --- Straight ------------------------------------------------------------
    const auto* straight = findVariation (variations, arrangement::VariationStyle::Straight);
    check (straight != nullptr && sameSamples (straight->audio, base),
           "Straight is byte-identical to the rendered loop");
    check (straight != nullptr && straight->focusSlice == -1 && straight->repeatCount == 0,
           "Straight has no splice metadata");

    // --- Drop ----------------------------------------------------------------
    const auto* drop = findVariation (variations, arrangement::VariationStyle::Drop);
    check (drop != nullptr, "Drop variation exists");

    if (drop != nullptr)
    {
        const auto focus = drop->focusSlice;
        check (focus == 2 * plan.slicesPerBar - 1 || focus == 4 * plan.slicesPerBar - 1,
               "Drop chooses the last slice of bar 2 or bar 4", "focus " + std::to_string (focus));
        check (focus > 0, "Drop never silences the first slice");

        if (focus > 0 && focus < plan.sliceCount)
        {
            const auto start = plan.sliceMarkers[static_cast<size_t> (focus)];
            const auto end = plan.sliceMarkers[static_cast<size_t> (focus + 1)];
            bool silent = true;

            for (int64_t frame = start; frame < end; ++frame)
                silent = silent && drop->audio.sample (0, frame) == 0.0f;

            check (silent, "the dropped slice is exactly silent");
            check (interiorRms (drop->audio, plan, 0) > 0.01, "Drop keeps the downbeat slice audible");

            bool othersAudible = true;

            for (int slice = 0; slice < plan.sliceCount; ++slice)
                if (slice != focus)
                    othersAudible = othersAudible && interiorRms (drop->audio, plan, slice) > 0.01;

            check (othersAudible, "Drop leaves every other slice audible");
        }
    }

    // --- Stutter -------------------------------------------------------------
    const auto* stutter = findVariation (variations, arrangement::VariationStyle::Stutter);
    check (stutter != nullptr, "Stutter variation exists");

    if (stutter != nullptr)
    {
        const auto focus = stutter->focusSlice;
        check (focus >= 1 && focus < plan.sliceCount, "Stutter never repeats the first slice",
               "focus " + std::to_string (focus));
        check (stutter->repeatCount >= 2 && stutter->repeatCount <= 4, "Stutter repeats the slice 2-4 times");

        if (focus >= 1 && focus < plan.sliceCount && stutter->repeatCount >= 2)
        {
            const auto start = plan.sliceMarkers[static_cast<size_t> (focus)];
            const auto end = plan.sliceMarkers[static_cast<size_t> (focus + 1)];
            const auto length = end - start;
            const auto repeats = stutter->repeatCount;
            constexpr int64_t margin = 220;

            bool partsUsable = true;
            double worstCorrelation = 1.0;

            for (int r = 0; r < repeats; ++r)
            {
                const auto partStart = start + (length * r) / repeats;
                const auto partEnd = start + (length * (r + 1)) / repeats;
                const auto inner = (partEnd - partStart) - 2 * margin;

                if (inner < 64)
                {
                    partsUsable = false;
                    continue;
                }

                worstCorrelation = std::min (worstCorrelation,
                    correlationBetween (stutter->audio, partStart + margin, base, start + margin, inner));
            }

            check (partsUsable && worstCorrelation > 0.999,
                   "Stutter repeats the chosen slice prefix exactly n times",
                   "worst correlation " + std::to_string (worstCorrelation));

            check (correlationRange (stutter->audio, base, 0, start) > 0.999,
                   "Stutter leaves everything before the repeated slice untouched");
            check (correlationRange (stutter->audio, base, end, base.numFrames() - end) > 0.999,
                   "Stutter leaves everything after the repeated slice untouched");
        }
    }

    // --- Roll ----------------------------------------------------------------
    const auto* roll = findVariation (variations, arrangement::VariationStyle::Roll);
    check (roll != nullptr && roll->focusSlice == plan.sliceCount - 1,
           "Roll repeats the last slice of the loop");
    check (roll != nullptr && roll->repeatCount == 4, "Roll repeats the last slice 4 times");

    if (roll != nullptr && roll->repeatCount > 0)
    {
        const auto focus = plan.sliceCount - 1;
        const auto start = plan.sliceMarkers[static_cast<size_t> (focus)];
        const auto end = plan.sliceMarkers[static_cast<size_t> (focus + 1)];
        const auto length = end - start;
        const auto repeats = roll->repeatCount;
        constexpr int64_t margin = 220;

        check (correlationRange (roll->audio, base, 0, start) > 0.999,
               "Roll leaves everything before the last slice untouched");

        bool partsUsable = true;
        double worstCorrelation = 1.0;

        for (int r = 0; r < repeats; ++r)
        {
            const auto partStart = start + (length * r) / repeats;
            const auto partEnd = start + (length * (r + 1)) / repeats;
            const auto inner = (partEnd - partStart) - 2 * margin;

            if (inner < 64)
            {
                partsUsable = false;
                continue;
            }

            worstCorrelation = std::min (worstCorrelation,
                correlationBetween (roll->audio, partStart + margin, base, start + margin, inner));
        }

        check (partsUsable && worstCorrelation > 0.999,
               "each Roll repeat is a 1/n copy of the last slice",
               "worst correlation " + std::to_string (worstCorrelation));
    }

    // --- Reverse -------------------------------------------------------------
    const auto* reverse = findVariation (variations, arrangement::VariationStyle::Reverse);
    check (reverse != nullptr && reverse->focusSlice == -1 && reverse->repeatCount == 0,
           "Reverse has no slice focus metadata");

    if (reverse != nullptr)
    {
        const auto finalBarIndex = (plan.bars - 1) * plan.slicesPerBar;
        const auto finalBarStart = plan.sliceMarkers[static_cast<size_t> (finalBarIndex)];

        check (correlationRange (reverse->audio, base, 0, finalBarStart) > 0.999,
               "Reverse leaves all bars before the last one untouched");

        const auto expected = arrangement::reverseFinalBar (base, plan);
        const auto tailCorrelation = correlationBetween (reverse->audio, finalBarStart, expected, finalBarStart,
                                                         plan.loopFrames - finalBarStart);
        check (tailCorrelation > 0.99, "Reverse plays the final bar backwards",
               "correlation " + std::to_string (tailCorrelation));

        const auto roundTrip = arrangement::reverseFinalBar (arrangement::reverseFinalBar (base, plan), plan);
        check (sameSamples (roundTrip, base), "reverseFinalBar is its own inverse");

        const auto reversedBase = arrangement::reverseFinalBar (base, plan);
        bool exactReverse = reversedBase.numFrames() == base.numFrames();

        for (int64_t i = 0; exactReverse && i < 500; ++i)
            exactReverse = reversedBase.sample (0, finalBarStart + i) == base.sample (0, plan.loopFrames - 1 - i);

        check (exactReverse, "reverseFinalBar reverses exactly the frames of the final bar");
    }

    // --- Half Time -----------------------------------------------------------
    const auto* halfTime = findVariation (variations, arrangement::VariationStyle::HalfTime);
    check (halfTime != nullptr && halfTime->focusSlice == -1 && halfTime->repeatCount == 0,
           "Half Time has no slice focus metadata");

    if (halfTime != nullptr)
    {
        constexpr int64_t margin = 220;
        bool slotsUsable = true;
        double worstCorrelation = 1.0;
        int compared = 0;

        for (int pairBar = 0; pairBar + 1 < plan.bars; pairBar += 2)
        {
            for (int j = 0; j < plan.slicesPerBar; ++j)
            {
                const auto sourceIndex = pairBar * plan.slicesPerBar + j;
                const auto sourceStart = plan.sliceMarkers[static_cast<size_t> (sourceIndex)];
                const auto sourceLength = plan.sliceMarkers[static_cast<size_t> (sourceIndex + 1)] - sourceStart;

                for (int copy = 0; copy < 2; ++copy)
                {
                    const auto slotIndex = pairBar * plan.slicesPerBar + j * 2 + copy;
                    const auto destStart = plan.sliceMarkers[static_cast<size_t> (slotIndex)];
                    const auto destLength = plan.sliceMarkers[static_cast<size_t> (slotIndex + 1)] - destStart;
                    const auto count = std::min (sourceLength, destLength) - 2 * margin;

                    if (count < 64)
                    {
                        slotsUsable = false;
                        continue;
                    }

                    worstCorrelation = std::min (worstCorrelation,
                        correlationBetween (halfTime->audio, destStart + margin, base, sourceStart + margin, count));
                    ++compared;
                }
            }
        }

        check (slotsUsable && compared == plan.sliceCount,
               "Half Time fills every slot from the two-bar source slices",
               "compared " + std::to_string (compared) + " slots");
        check (worstCorrelation > 0.999, "each Half Time slot is a copy of its source slice",
               "worst correlation " + std::to_string (worstCorrelation));
    }

    // --- Determinism and seed ------------------------------------------------
    std::vector<arrangement::LoopVariation> again;
    check (arrangement::generateVariations (base, plan, key, request, again, &error),
           "regenerating with the same seed succeeds", error);

    bool deterministic = again.size() == variations.size();

    for (size_t i = 0; deterministic && i < again.size(); ++i)
        deterministic = again[i].spec.seed == variations[i].spec.seed
                        && sameSamples (again[i].audio, variations[i].audio);

    check (deterministic, "same request and seed produce byte-identical variations");

    auto reseededRequest = request;
    reseededRequest.baseSeed = request.baseSeed + 1;
    const auto reseeded = arrangement::generateVariations (base, plan, key, reseededRequest);
    bool seedChangedSomething = reseeded.size() == variations.size();

    if (seedChangedSomething)
    {
        bool anyDifference = false;

        for (size_t i = 0; i < reseeded.size(); ++i)
            anyDifference = anyDifference
                            || reseeded[i].spec.seed != variations[i].spec.seed
                            || ! sameSamples (reseeded[i].audio, variations[i].audio);

        seedChangedSomething = anyDifference;
    }

    check (seedChangedSomething, "a different seed changes the generated variations");

    // --- Style filtering and transposed metadata -----------------------------
    arrangement::VariationRequest dropOnly;
    dropOnly.styles = { arrangement::VariationStyle::Drop };
    const auto single = arrangement::generateVariations (base, plan, key, dropOnly);
    check (single.size() == 1 && single.front().spec.style == arrangement::VariationStyle::Drop
               && single.front().name == "Drop",
           "requesting one style produces only that variation");

    auto transposedPlan = plan;
    transposedPlan.pitchSemitones = 3;
    std::vector<std::string> warnings;
    arrangement::applyKeyContext (transposedPlan, key, &warnings);
    const auto transposed = arrangement::generateVariations (base, transposedPlan, key, request);
    bool rootsOk = transposed.size() == 6;

    for (const auto& variation : transposed)
        rootsOk = rootsOk && variation.acidRootNote == 72 && variation.spec.transposeSemitones == 3
                  && variation.audio.numFrames() == plan.loopFrames;

    check (rootsOk, "variation metadata follows a +3 semitone transposition (A -> C, MIDI 72)");

    analysis::KeyResult unknownKey;
    const auto unknown = arrangement::generateVariations (base, plan, unknownKey, dropOnly);
    check (unknown.size() == 1 && unknown.front().acidRootNote == -1,
           "unknown key leaves the variation root note unset");

    // --- Validation ----------------------------------------------------------
    auto shortLoop = base;
    resizeTo (shortLoop, base.numFrames() - 1);
    check (! arrangement::generateVariations (shortLoop, plan, key, request, again, &error),
           "a loop shorter than the plan is rejected");
    check (! error.empty(), "rejection carries an error message");

    auto badMarkersPlan = plan;
    badMarkersPlan.sliceMarkers.pop_back();
    check (! arrangement::generateVariations (base, badMarkersPlan, key, request, again, &error),
           "a plan with incomplete slice markers is rejected");

    auto nonIncreasingPlan = plan;
    nonIncreasingPlan.sliceMarkers[2] = nonIncreasingPlan.sliceMarkers[1];
    check (! arrangement::generateVariations (base, nonIncreasingPlan, key, request, again, &error),
           "non-increasing slice markers are rejected");

    auto badFade = request;
    badFade.spliceFadeMs = -1.0;
    check (! arrangement::generateVariations (base, plan, key, badFade, again, &error),
           "negative splice fade is rejected");

    auto hugeFade = request;
    hugeFade.spliceFadeMs = 200.0;
    check (! arrangement::generateVariations (base, plan, key, hugeFade, again, &error),
           "excessive splice fade is rejected");

    auto zeroPeak = request;
    zeroPeak.targetPeak = 0.0f;
    check (! arrangement::generateVariations (base, plan, key, zeroPeak, again, &error),
           "zero target peak is rejected");

    auto loudPeak = request;
    loudPeak.targetPeak = 1.5f;
    check (! arrangement::generateVariations (base, plan, key, loudPeak, again, &error),
           "target peak above 1 is rejected");

    loop::LoopPlan invalidPlan;
    check (! arrangement::generateVariations (base, invalidPlan, key, request, again, &error),
           "an invalid plan is rejected");
}

//==============================================================================
// Phase 2: every style x bars x grid keeps the exact loop length
//==============================================================================

void testIntelligentArrangementEngine()
{
    section ("Intelligent Arrangement Engine");

    using namespace vortex;

    loop::LoopSettings settings;
    settings.bars = 4;
    settings.slicesPerBar = 8;
    settings.targetBpm = 120.0;
    settings.quantizeSlices = false;

    const auto source = makeSliceTones (48000.0, 32, 6000);
    const auto plan = loop::makeLoopPlan (source, 120.0, settings);
    check (plan.valid, "intelligent arrangement fixture plan is valid", plan.error);

    std::vector<analysis::SliceFeatures> features (32);
    for (size_t i = 0; i < features.size(); ++i)
    {
        auto& feature = features[i];
        feature.valid = true;
        feature.rmsDb = -38.0 + static_cast<double> ((i * 7) % 13) * 2.2;
        feature.transientStrength = static_cast<float> ((i * 5) % 10) / 10.0f;
    }

    arrangement::ArrangementRequest request;
    request.bars = 8;
    request.creativity = 0.9f;
    request.fidelity = 0.2f;
    request.seed = 12345;

    std::vector<arrangement::IntelligentArrangement> generated;
    std::string error;
    const auto ok = arrangement::generateIntelligentArrangements (plan, features, request, generated, &error);
    check (ok, "four feature-aware arrangement plans generate", error);
    check (generated.size() == 4, "planner returns Faithful Flow, Energy Arc, Broken Groove and Breakdown Return");

    if (! ok || generated.size() != 4)
        return;

    bool dimensions = true;
    bool coordinates = true;
    bool sourceBounds = true;
    bool downbeats = true;
    bool metrics = true;

    for (const auto& arrangement : generated)
    {
        dimensions = dimensions && arrangement.bars == request.bars
                     && arrangement.events.size() == static_cast<size_t> (request.bars * plan.slicesPerBar);
        for (size_t i = 0; i < arrangement.events.size(); ++i)
        {
            const auto& event = arrangement.events[i];
            const auto expectedBar = static_cast<int> (i / static_cast<size_t> (plan.slicesPerBar));
            const auto expectedSlot = static_cast<int> (i % static_cast<size_t> (plan.slicesPerBar));
            coordinates = coordinates && event.destinationBar == expectedBar && event.destinationSlice == expectedSlot;
            sourceBounds = sourceBounds && (event.rest ? event.sourceSlice == -1
                                                       : event.sourceSlice >= 0 && event.sourceSlice < plan.sliceCount);
            if ((arrangement.kind == arrangement::ArrangementKind::BrokenGroove
                 || arrangement.kind == arrangement::ArrangementKind::BreakdownReturn)
                && expectedSlot == 0)
                downbeats = downbeats && ! event.rest;
        }
        metrics = metrics && std::abs (arrangement.fidelityScore + arrangement.structuralChange - 1.0) < 1.0e-12;
    }

    check (dimensions, "all arrangements have the requested bar count and exact grid size");
    check (coordinates, "destination event coordinates are complete and ordered");
    check (sourceBounds, "all source references are valid and rests use sourceSlice -1");
    check (downbeats, "Broken Groove and Breakdown Return preserve every downbeat");
    check (metrics, "fidelity and structural-change metrics are complementary");

    const auto renderedBase = makeSliceTones (48000.0, plan.sliceCount, 12000);
    auto audioRequest = request;
    audioRequest.bars = plan.bars;
    std::vector<arrangement::IntelligentArrangement> audioPlans;
    check (arrangement::generateIntelligentArrangements (plan, features, audioRequest, audioPlans, &error),
           "arrangement audio fixture uses the plugin's current bar count", error);
    bool audioMapsValid = true, faithfulAudioExact = false, restSlotsSilent = true;
    for (size_t i = 0; i < audioPlans.size(); ++i)
    {
        AudioClip audio; std::string audioError;
        const bool audioOk = arrangement::renderIntelligentArrangementAudio (renderedBase, plan, audioPlans[i], audio, &audioError);
        audioMapsValid = audioMapsValid && audioOk && audio.numChannels() == renderedBase.numChannels()
                         && audio.numFrames() == plan.loopFrames && audio.sampleRate == renderedBase.sampleRate;
        if (i == 0 && audioOk) faithfulAudioExact = sameSamples (audio, renderedBase);
        if (i == 3 && audioOk)
            for (const auto& event : audioPlans[i].events) if (event.rest)
            {
                const auto slice = event.destinationBar * plan.slicesPerBar + event.destinationSlice;
                for (auto frame = plan.sliceMarkers[static_cast<size_t> (slice)]; frame < plan.sliceMarkers[static_cast<size_t> (slice + 1)]; ++frame)
                    restSlotsSilent = restSlotsSilent && audio.sample (0, frame) == 0.0f;
            }
    }
    check (audioMapsValid, "all four arrangement maps render to complete audio clips on the loop grid");
    check (faithfulAudioExact, "Faithful Flow audio is sample-identical to the source loop");
    check (restSlotsSilent, "Breakdown Return renders explicit rest events as silence");

    check (generated[0].structuralChange == 0.0 && generated[0].fidelityScore == 1.0,
           "Faithful Flow preserves the original slice order");
    check (generated[1].structuralChange > 0.0,
           "Energy Arc changes source-bar selection using the feature energy contour");
    check (generated[2].structuralChange > 0.0,
           "Broken Groove introduces offbeat-only structural edits");
    check (generated[3].structuralChange > 0.0,
           "Breakdown Return introduces explicit rests");

    std::vector<arrangement::IntelligentArrangement> repeated;
    check (arrangement::generateIntelligentArrangements (plan, features, request, repeated, &error),
           "same-seed arrangement generation succeeds", error);
    bool deterministic = repeated.size() == generated.size();
    for (size_t i = 0; deterministic && i < generated.size(); ++i)
    {
        deterministic = repeated[i].seed == generated[i].seed
                        && repeated[i].events.size() == generated[i].events.size();
        for (size_t j = 0; deterministic && j < generated[i].events.size(); ++j)
        {
            const auto& a = repeated[i].events[j];
            const auto& b = generated[i].events[j];
            deterministic = a.sourceSlice == b.sourceSlice && a.destinationBar == b.destinationBar
                            && a.destinationSlice == b.destinationSlice && a.rest == b.rest;
        }
    }
    check (deterministic, "identical request and seed produce byte-stable event maps");

    auto otherSeed = request;
    otherSeed.seed += 1;
    std::vector<arrangement::IntelligentArrangement> reseeded;
    check (arrangement::generateIntelligentArrangements (plan, features, otherSeed, reseeded, &error),
           "different-seed generation succeeds", error);
    bool seedChangesPattern = reseeded.size() == generated.size();
    bool anyPatternDifference = false;
    for (size_t i = 0; seedChangesPattern && i < generated.size(); ++i)
        for (size_t j = 0; j < generated[i].events.size(); ++j)
            anyPatternDifference = anyPatternDifference
                || reseeded[i].events[j].sourceSlice != generated[i].events[j].sourceSlice
                || reseeded[i].events[j].rest != generated[i].events[j].rest;
    check (seedChangesPattern && anyPatternDifference, "changing the seed can produce a different structural plan");

    std::vector<arrangement::IntelligentArrangement> noFeatures;
    check (arrangement::generateIntelligentArrangements (plan, {}, request, noFeatures, &error)
               && noFeatures.size() == 4,
           "planner remains deterministic and usable when analysis features are unavailable", error);

    auto malformedPlan = plan;
    malformedPlan.bars = std::numeric_limits<int>::max();
    malformedPlan.slicesPerBar = 2;
    malformedPlan.sliceCount = 1;
    check (! arrangement::generateIntelligentArrangements (malformedPlan, features, request, repeated, &error)
               && repeated.empty(),
           "malformed loop dimensions are rejected before integer multiplication");

    auto invalid = request;
    invalid.creativity = 1.5f;
    check (! arrangement::generateIntelligentArrangements (plan, features, invalid, repeated, &error)
               && repeated.empty(),
           "invalid creativity is rejected without partial output", error);

    invalid = request;
    invalid.bars = 65;
    check (! arrangement::generateIntelligentArrangements (plan, features, invalid, repeated, &error)
               && repeated.empty(),
           "arrangement length is bounded to 64 bars", error);

    std::atomic<bool> cancel { true };
    check (! arrangement::generateIntelligentArrangements (plan, features, request, repeated, &error, &cancel)
               && repeated.empty() && error == "cancelled",
           "cancellation is observed before planning");
}


void testArrangementDimensions()
{
    section ("Arrangement - length invariant");

    constexpr double sr = 48000.0;
    const auto source = makeSine (sr, 8.0 * 2.0, 330.0, 0.4f, 2); // 8 bars at 120 BPM

    vortex::LinearResampleStretcher stretcher;

    vortex::analysis::KeyResult key;
    key.valid = true;
    key.root = 9;
    key.minor = true;
    key.confidence = 0.9;

    bool allValid = true;
    bool allSix = true;
    bool allLengths = true;
    bool allPeaks = true;
    bool allFinite = true;
    int cells = 0;

    const int barOptions[] { 2, 4, 8, 16 };
    const int gridOptions[] { 2, 4, 8, 16 };

    for (const auto bars : barOptions)
    {
        for (const auto grid : gridOptions)
        {
            vortex::loop::LoopSettings settings;
            settings.bars = bars;
            settings.slicesPerBar = grid;
            settings.targetBpm = 120.0;
            settings.quantizeSlices = false;

            const auto plan = vortex::loop::makeLoopPlan (source, 120.0, settings);
            vortex::loop::RenderedLoop rendered;
            std::string error;
            const auto renderedOk = plan.valid
                                    && vortex::loop::renderLoop (source, plan, stretcher, {}, rendered, &error);

            allValid = allValid && renderedOk;

            const auto variations = vortex::arrangement::generateVariations (rendered.audio, plan, key);
            allSix = allSix && variations.size() == 6;

            for (const auto& variation : variations)
            {
                allLengths = allLengths && variation.audio.numFrames() == plan.loopFrames;
                allPeaks = allPeaks && std::abs (vortex::clipRms (variation.audio) - vortex::kLoopTargetRms) <= 0.01
                           && vortex::clipPeak (variation.audio) <= vortex::kLoopPeakCeiling + 1.0e-3f;
                allFinite = allFinite && ! variation.audio.isEmpty()
                            && std::isfinite (variation.audio.sample (0, variation.audio.numFrames() / 2));
            }

            ++cells;
        }
    }

    // A one-bar loop exercises the odd-bar paths of Drop and Half Time.
    {
        vortex::loop::LoopSettings settings;
        settings.bars = 1;
        settings.slicesPerBar = 8;
        settings.targetBpm = 120.0;
        settings.quantizeSlices = false;

        const auto plan = vortex::loop::makeLoopPlan (source, 120.0, settings);
        vortex::loop::RenderedLoop rendered;
        std::string error;
        const auto renderedOk = plan.valid
                                && vortex::loop::renderLoop (source, plan, stretcher, {}, rendered, &error);

        allValid = allValid && renderedOk;

        const auto variations = vortex::arrangement::generateVariations (rendered.audio, plan, key);
        allSix = allSix && variations.size() == 6;

        for (const auto& variation : variations)
        {
            allLengths = allLengths && variation.audio.numFrames() == plan.loopFrames;
            allPeaks = allPeaks && std::abs (vortex::clipRms (variation.audio) - vortex::kLoopTargetRms) <= 0.01
                       && vortex::clipPeak (variation.audio) <= vortex::kLoopPeakCeiling + 1.0e-3f;
        }

        ++cells;
    }

    check (cells == 17, "seventeen bar/grid cells were exercised");
    check (allValid, "every bar/grid cell renders");
    check (allSix, "all six styles are produced for every bar/grid cell");
    check (allLengths, "every style x bars x grid keeps exactly loopFrames");
    check (allPeaks, "every variation sits at the common level across the matrix");
    check (allFinite, "every variation contains finite samples across the matrix");
}

void testChops()
{
    section ("Chops");

    using namespace vortex;

    loop::LoopSettings settings;
    settings.bars = 4;
    settings.slicesPerBar = 8;
    settings.targetBpm = 120.0;
    settings.quantizeSlices = false;

    constexpr double sr = 48000.0;
    constexpr int64_t sliceFrames = 12000;
    constexpr int sliceCount = 32;
    const auto material = makeSliceTones (sr, sliceCount, sliceFrames);
    const auto plan = loop::makeLoopPlan (material, 120.0, settings);
    check (plan.valid && plan.loopFrames == 384000, "chops fixture plan is valid", plan.error);

    LinearResampleStretcher linearStretcher;
    loop::RenderedLoop rendered;
    std::string error;
    check (loop::renderLoop (material, plan, linearStretcher, {}, rendered, &error), "chops fixture renders", error);
    const auto& base = rendered.audio;

    const auto defaults = chops::defaultChops (plan);
    check (static_cast<int> (defaults.size()) == plan.sliceCount, "default chops contain every slice once");
    check (chops::validateChops (plan, defaults), "default chops validate");

    chops::ChopsRequest clean;
    clean.spliceFadeMs = 0.0;
    clean.removeDc = false;
    clean.normalize = false;

    AudioClip output;
    check (chops::renderChops (base, plan, clean, linearStretcher, output, &error), "default chops render", error);
    check (sameSamples (output, base), "unedited chops reproduce the rendered loop exactly");
    check (output.numFrames() == plan.loopFrames && output.numChannels() == base.numChannels(),
           "chop render keeps exact loop length and channel count");

    // Reorder: slot 0 takes the slice originally at 3, slot 1 takes slice 1.
    {
        auto edits = defaults;
        std::swap (edits[0], edits[3]);
        clean.edits = edits;
        AudioClip reordered;
        check (chops::renderChops (base, plan, clean, linearStretcher, reordered, &error),
               "reordered chops render", error);
        const auto slice0 = loop::extractSlice (base, plan, 3);
        const auto slice3 = loop::extractSlice (base, plan, 0);
        const auto out0 = loop::extractSlice (reordered, plan, 0);
        const auto out3 = loop::extractSlice (reordered, plan, 3);
        check (sameSamples (out0, slice0) && sameSamples (out3, slice3),
               "reordering swaps the rendered material between slots");
        check (reordered.numFrames() == plan.loopFrames, "reordered chops keep the exact loop length");
    }

    // Reverse.
    {
        auto edits = defaults;
        edits[2].reverse = true;
        clean.edits = edits;
        AudioClip reversedLoop;
        check (chops::renderChops (base, plan, clean, linearStretcher, reversedLoop, &error),
               "reversed chop renders", error);
        auto expected = loop::extractSlice (base, plan, 2);
        for (auto& channel : expected.chans)
            std::reverse (channel.begin(), channel.end());
        check (sameSamples (loop::extractSlice (reversedLoop, plan, 2), expected),
               "reverse plays the selected slice backwards inside its slot");
        check (sameSamples (loop::extractSlice (reversedLoop, plan, 1), loop::extractSlice (base, plan, 1)),
               "reverse leaves neighbouring chops untouched");
    }

    // Mute.
    {
        auto edits = defaults;
        edits[1].muted = true;
        clean.edits = edits;
        AudioClip mutedLoop;
        check (chops::renderChops (base, plan, clean, linearStretcher, mutedLoop, &error),
               "muted chop renders", error);
        check (isSilent (loop::extractSlice (mutedLoop, plan, 1), 0.0f), "muted chop is exactly silent");
        check (sameSamples (loop::extractSlice (mutedLoop, plan, 0), loop::extractSlice (base, plan, 0)),
               "muting one chop leaves others intact");
    }

    // Repeat x2, x3, x4 all keep the slot length and reuse the chopped prefix.
    {
        bool repeatsOk = true;

        for (const int repeat : { 2, 3, 4 })
        {
            auto edits = defaults;
            edits[4].repeat = repeat;
            clean.edits = edits;
            AudioClip repeated;
            std::string repeatError;

            if (! chops::renderChops (base, plan, clean, linearStretcher, repeated, &repeatError))
            {
                repeatsOk = false;
                break;
            }

            const auto start = plan.sliceMarkers[4];
            const auto length = plan.sliceMarkers[5] - start;
            const auto source = loop::extractSlice (base, plan, 4);

            for (int r = 0; r < repeat && repeatsOk; ++r)
            {
                const auto segStart = start + (length * r) / repeat;
                const auto segEnd = start + (length * (r + 1)) / repeat;

                for (auto f = segStart; f < segEnd && repeatsOk; f += 97)
                    repeatsOk = std::abs (repeated.sample (0, f) - source.sample (0, f - segStart)) < 1.0e-7f;
            }
        }

        check (repeatsOk, "repeat x2/x3/x4 copies the chop prefix into the same slot length");
    }

    // Pitch + cache: the fake stretcher records calls and keeps the slot length.
    {
        struct RecordingPitchStretcher final : IStretcher
        {
            int calls = 0;
            std::vector<StretchSettings> seen;

            bool stretch (const AudioClip& input, const StretchSettings& stretchSettings,
                          AudioClip& stretched, std::string* stretchError,
                          const std::atomic<bool>* cancel) override
            {
                if (cancel != nullptr && cancel->load())
                {
                    if (stretchError != nullptr)
                        *stretchError = "cancelled";

                    return false;
                }

                ++calls;
                seen.push_back (stretchSettings);
                stretched = input;
                applyGain (stretched, 0.5f);
                return true;
            }
        };

        RecordingPitchStretcher pitchStretcher;
        auto edits = defaults;
        edits[5].pitchSemitones = 7;
        edits[5].repeat = 3;
        edits[7].pitchSemitones = 7;
        clean.edits = edits;

        AudioClip pitched;
        check (chops::renderChops (base, plan, clean, pitchStretcher, pitched, &error),
               "pitched chops render", error);
        check (pitchStretcher.calls == 2,
               "pitch cache stretches once per edited slice, not once per repeat",
               "calls " + std::to_string (pitchStretcher.calls));
        check (! pitchStretcher.seen.empty()
                   && std::abs (pitchStretcher.seen.front().timeRatio - 1.0) < 1.0e-12
                   && std::abs (pitchStretcher.seen.front().pitchScale - tempo::pitchScaleForSemitones (7.0)) < 1.0e-12,
               "pitch edits keep timeRatio 1.0 and apply the semitone pitch scale");
        check (pitched.numFrames() == plan.loopFrames, "pitched chops keep the exact loop length");
        const auto pitchedStart = plan.sliceMarkers[5];
        const auto pitchedSource = loop::extractSlice (base, plan, 5);
        bool pitchedSamplesOk = true;
        const auto pitchedLength = plan.sliceMarkers[6] - pitchedStart;
        const auto segmentLength = pitchedLength / edits[5].repeat;

        // Repeat seams get a 3 ms anti-click fade, so the first frames of each
        // repeat are not sample-exact by design.
        const auto seamFade = static_cast<int64_t> (0.003 * sr);

        for (int64_t i = 0; i < segmentLength; i += 37)
        {
            const auto expected = 0.5f * pitchedSource.sample (0, i);
            pitchedSamplesOk = pitchedSamplesOk
                && std::abs (pitched.sample (0, pitchedStart + i) - expected) < 1.0e-6f;

            if (i < seamFade)
                continue;

            for (int r = 1; r < edits[5].repeat; ++r)
                pitchedSamplesOk = pitchedSamplesOk
                    && std::abs (pitched.sample (0, pitchedStart + segmentLength * r + i) - expected) < 1.0e-6f;
        }

        check (pitchedSamplesOk, "pitched chop uses the stretched audio at the original slot length");
        check (std::abs (pitchStretcher.seen.front().pitchScale - std::pow (2.0, 7.0 / 12.0)) < 1.0e-12,
               "pitch scale uses 2^(semitones/12)");
    }

    // Splice fades + normalisation on a flat-step loop so the boundary is clear.
    {
        AudioClip steps = AudioClip::silent (1, plan.loopFrames, sr);

        for (int slice = 0; slice < plan.sliceCount; ++slice)
            std::fill_n (steps.getWrite (0) + plan.sliceMarkers[static_cast<size_t> (slice)],
                         plan.sliceMarkers[static_cast<size_t> (slice + 1)] - plan.sliceMarkers[static_cast<size_t> (slice)],
                         static_cast<float> (0.05 + 0.02 * static_cast<double> (slice)));

        chops::ChopsRequest faded;
        faded.spliceFadeMs = 3.0;
        faded.normalize = true;
        faded.targetPeak = 0.891f;
        AudioClip fadedOutput;
        check (chops::renderChops (steps, plan, faded, linearStretcher, fadedOutput, &error),
               "normalised chops with splice fades render", error);
        check (std::abs (clipRms (fadedOutput) - faded.targetRms) <= 0.01
                   && clipPeak (fadedOutput) <= faded.targetPeak + 1.0e-3f,
               "chop render is matched to the common level under the ceiling");
        const auto marker = plan.sliceMarkers[4];

        chops::ChopsRequest noFade = faded;
        noFade.spliceFadeMs = 0.0;
        noFade.normalize = false;
        AudioClip plainSteps;
        check (chops::renderChops (steps, plan, noFade, linearStretcher, plainSteps, &error),
               "unfaded step chops render", error);
        check (std::abs (fadedOutput.sample (0, marker - 1)) < std::abs (plainSteps.sample (0, marker - 1)) * 0.25f
                   && std::abs (fadedOutput.sample (0, marker)) < std::abs (plainSteps.sample (0, marker)) * 0.25f,
               "splice fade attenuates samples on both sides of a slot join");
        check (std::abs (fadedOutput.sample (0, 0)) < 0.01f
                   && std::abs (fadedOutput.sample (0, plan.loopFrames - 1)) < 0.01f,
               "chop loop edges fade to silence");
    }

    // Free placement: the same slice may sit in several slots and a slot may
    // be left empty.
    {
        auto edits = defaults;
        edits[0].sliceIndex = 2;
        edits[1].sliceIndex = 2;
        edits[2].sliceIndex = chops::kEmptySlice;
        clean.edits = edits;
        check (chops::validateChops (plan, edits), "duplicate and empty chop slots validate");

        AudioClip placed;
        check (chops::renderChops (base, plan, clean, linearStretcher, placed, &error),
               "placed chops render", error);
        const auto slice2 = loop::extractSlice (base, plan, 2);
        check (sameSamples (loop::extractSlice (placed, plan, 0), slice2)
                   && sameSamples (loop::extractSlice (placed, plan, 1), slice2),
               "the same slice can be placed in two slots");
        check (isSilent (loop::extractSlice (placed, plan, 2), 0.0f),
               "an empty slot stays exactly silent");
        check (sameSamples (loop::extractSlice (placed, plan, 3), loop::extractSlice (base, plan, 3)),
               "placement leaves untouched slots as they were");
    }

    // Validation and cancellation.
    {
        auto bad = defaults;
        bad.pop_back();
        std::string validationError;
        check (! chops::validateChops (plan, bad, &validationError)
                   && validationError.find ("one entry per output slot") != std::string::npos,
               "incomplete chop pad is rejected");
        bad = defaults;
        bad[1].sliceIndex = plan.sliceCount;
        check (! chops::validateChops (plan, bad), "chop slice index above the grid is rejected");
        bad = defaults;
        bad[1].sliceIndex = -2;
        check (! chops::validateChops (plan, bad), "chop slice index below -1 is rejected");
        bad = defaults;
        bad[0].pitchSemitones = 13;
        check (! chops::validateChops (plan, bad), "pitch above +12 is rejected");
        bad = defaults;
        bad[0].pitchSemitones = -13;
        check (! chops::validateChops (plan, bad), "pitch below -12 is rejected");
        bad = defaults;
        bad[0].repeat = 5;
        check (! chops::validateChops (plan, bad), "repeat above x4 is rejected");
        bad = defaults;
        bad[0].repeat = 0;
        check (! chops::validateChops (plan, bad), "repeat below 1 is rejected");

        bad = defaults;
        bad[0].pitchSemitones = 99;
        clean.edits = bad;
        AudioClip rejected;
        check (! chops::renderChops (base, plan, clean, linearStretcher, rejected, &error),
               "render rejects invalid chop edits");
        check (rejected.isEmpty(), "failed chop validation leaves output empty");

        clean.edits = defaults;
        std::atomic<bool> cancelFlag { true };
        AudioClip cancelled;
        error.clear();
        check (! chops::renderChops (base, plan, clean, linearStretcher, cancelled, &error, &cancelFlag)
                   && error == "cancelled" && cancelled.isEmpty(),
               "cancelled chop render returns no partial audio");
    }

    // Final-loop-only export: one 24-bit ACID WAV, no per-chop files.
    {
        const auto dir = tempDir() / "chops_export";
        std::filesystem::remove_all (dir);

        chops::ChopsRequest exportRequest;
        exportRequest.edits = defaults;
        exportRequest.spliceFadeMs = 3.0;
        exportRequest.normalize = true;
        exportRequest.targetPeak = 0.891f;

        AudioClip finalLoop;
        error.clear();
        check (chops::renderChops (base, plan, exportRequest, linearStretcher, finalLoop, &error),
               "chops final loop renders for export", error);

        vortex::analysis::KeyResult key;
        key.valid = true;
        key.root = 2;
        key.minor = false;
        key.confidence = 0.9;

        vortex::io::ExportSettings exportSettings;
        exportSettings.directory = dir.string();
        exportSettings.baseName = "Chops Test";
        exportSettings.writeSlices = false;
        exportSettings.variantSuffix = "Chops";

        vortex::io::ExportResult result;
        error.clear();
        const bool exported = vortex::io::exportLoop (finalLoop, plan, key, exportSettings, result, &error);
        check (exported, "chops final loop exports", error);
        check (result.slicePaths.empty(), "chops export writes no per-chop WAV files");
        check (result.loopPath.find ("Chops Test_120bpm_4bar_Dmaj_Chops.wav") != std::string::npos,
               "chops export file name carries tempo, bars, key and Chops suffix", result.loopPath);

        int fileCount = 0;
        int subdirCount = 0;
        std::error_code ec;

        for (const auto& entry : std::filesystem::directory_iterator (dir, ec))
        {
            if (entry.is_directory())
                ++subdirCount;
            else if (entry.is_regular_file())
                ++fileCount;
        }

        check (fileCount == 1 && subdirCount == 0,
               "chops export folder contains only the final loop WAV",
               "files " + std::to_string (fileCount) + ", folders " + std::to_string (subdirCount));

        AudioClip reloaded;
        vortex::io::WavInfo info;

        if (vortex::io::readWavFile (result.loopPath, reloaded, &info, &error))
        {
            check (info.bitsPerSample == 24, "chops exported loop is 24-bit");
            check (info.hasAcidChunk, "chops exported loop carries an ACID chunk");
            check (reloaded.numFrames() == plan.loopFrames, "chops exported loop length is exact");
            checkNear (info.metadata.tempoBpm, 120.0, 1.0e-3, "chops export tempo metadata is correct");
            check (info.metadata.numBeats == plan.bars * plan.beatsPerBar, "chops export beat count is correct");
            check (clipPeak (reloaded) <= exportRequest.targetPeak + 0.002f,
                   "chops exported loop stays under the peak ceiling");
        }
        else
        {
            check (false, "chops exported loop reads back", error);
        }
    }
}

void testEdgeCasesAndGolden()
{
    section ("Edge cases and golden render");

    constexpr double sr = 48000.0;

    // 1-bar loop and 16-bar/fine-grid plans keep exact lengths and grids.
    {
        const auto source = makeSine (sr, 8.0, 330.0, 0.4f, 2);
        vortex::loop::LoopSettings oneBar;
        oneBar.bars = 1;
        oneBar.slicesPerBar = 16;
        oneBar.targetBpm = 120.0;
        oneBar.quantizeSlices = false;

        const auto plan = vortex::loop::makeLoopPlan (source, 120.0, oneBar);
        check (plan.valid, "1-bar plan is valid", plan.error);
        check (plan.loopFrames == 96000, "1-bar loop at 120 BPM / 48 kHz is 96000 frames");
        check (plan.sliceCount == 16 && plan.sliceMarkers.size() == 17, "1-bar 16-grid has 16 slices");
        check (plan.sliceMarkers.front() == 0 && plan.sliceMarkers.back() == plan.loopFrames,
               "1-bar grid markers span the exact loop");

        vortex::loop::LoopSettings sixteenBars;
        sixteenBars.bars = 16;
        sixteenBars.slicesPerBar = 16;
        sixteenBars.targetBpm = 120.0;
        sixteenBars.quantizeSlices = false;
        const auto bigPlan = vortex::loop::makeLoopPlan (source, 120.0, sixteenBars);
        check (bigPlan.valid, "16-bar 16-grid plan is valid", bigPlan.error);
        check (bigPlan.loopFrames == 1536000 && bigPlan.sliceCount == 256,
               "16 bars x 16 slices plans the full grid");
        check (bigPlan.sliceMarkers.size() == 257 && bigPlan.sliceMarkers.back() == bigPlan.loopFrames,
               "16-bar grid markers span the exact loop");

        // Both clamp extremes are reported and still render valid plans.
        vortex::loop::LoopSettings fast;
        fast.bars = 1;
        fast.slicesPerBar = 8;
        fast.targetBpm = 300.0;
        fast.quantizeSlices = false;
        const auto clampedLow = vortex::loop::makeLoopPlan (source, 120.0, fast);
        check (clampedLow.valid && std::abs (clampedLow.timeRatio - fast.minTimeRatio) < 1.0e-9
                   && ! clampedLow.warnings.empty(),
               "extreme speed-up clamps to minTimeRatio with a warning");

        vortex::loop::LoopSettings slow;
        slow.bars = 1;
        slow.slicesPerBar = 8;
        slow.targetBpm = 20.0;
        slow.quantizeSlices = false;
        const auto clampedHigh = vortex::loop::makeLoopPlan (source, 120.0, slow);
        check (clampedHigh.valid && std::abs (clampedHigh.timeRatio - slow.maxTimeRatio) < 1.0e-9
                   && ! clampedHigh.warnings.empty(),
               "extreme slow-down clamps to maxTimeRatio with a warning");

        vortex::LinearResampleStretcher linear;
        vortex::loop::RenderedLoop rendered;
        std::string error;
        check (vortex::loop::renderLoop (source, plan, linear, {}, rendered, &error),
               "1-bar loop renders", error);
        check (rendered.audio.numFrames() == plan.loopFrames
                   && vortex::clipPeak (rendered.audio) <= vortex::kLoopPeakCeiling + 1.0e-3f,
               "1-bar render keeps exact length under the peak ceiling");
    }

    // 96 kHz mono source: render and 24-bit ACID export round-trip.
    {
        const auto mono96 = makeSine (96000.0, 2.0, 440.0, 0.6f, 1);
        vortex::loop::LoopSettings settings;
        settings.bars = 1;
        settings.slicesPerBar = 16;
        settings.targetBpm = 120.0;
        settings.quantizeSlices = false;
        const auto plan = vortex::loop::makeLoopPlan (mono96, 120.0, settings);
        check (plan.valid && plan.loopFrames == 192000, "96 kHz mono 1-bar plan is exact", plan.error);

        vortex::LinearResampleStretcher linear;
        vortex::loop::RenderedLoop rendered;
        std::string error;
        check (vortex::loop::renderLoop (mono96, plan, linear, {}, rendered, &error),
               "96 kHz mono loop renders", error);
        check (rendered.audio.numChannels() == 1 && rendered.audio.numFrames() == plan.loopFrames,
               "96 kHz mono render keeps channel count and length");

        const auto dir = tempDir() / "hardening_export";
        std::filesystem::remove_all (dir);
        vortex::analysis::KeyResult key;
        key.valid = true;
        key.root = 9;
        key.minor = false;
        key.confidence = 0.9;
        vortex::io::ExportSettings exportSettings;
        exportSettings.directory = dir.string();
        exportSettings.baseName = "96k Mono";
        exportSettings.writeSlices = false;
        vortex::io::ExportResult exported;
        error.clear();
        check (vortex::io::exportLoop (rendered.audio, plan, key, exportSettings, exported, &error),
               "96 kHz mono loop exports", error);

        vortex::AudioClip reloaded;
        vortex::io::WavInfo info;
        error.clear();
        if (vortex::io::readWavFile (exported.loopPath, reloaded, &info, &error))
        {
            check (info.bitsPerSample == 24 && info.sampleRate == 96000 && info.numChannels == 1,
                   "96 kHz mono export keeps 24-bit, rate and mono layout");
            check (info.hasAcidChunk && info.metadata.numBeats == 4,
                   "96 kHz mono export carries ACID metadata");
            check (reloaded.numFrames() == plan.loopFrames, "96 kHz mono export has exact loop length");
        }
        else
        {
            check (false, "96 kHz mono export reads back", error);
        }

        // Chops cancellation inside a pitch-stretch boundary.
        struct FlagStretcher final : vortex::IStretcher
        {
            vortex::LinearResampleStretcher inner;
            std::atomic<bool>* flag = nullptr;

            bool stretch (const vortex::AudioClip& input, const vortex::StretchSettings& settingsToUse,
                          vortex::AudioClip& output, std::string* errorOut,
                          const std::atomic<bool>* cancel) override
            {
                const bool ok = inner.stretch (input, settingsToUse, output, errorOut, cancel);

                if (flag != nullptr)
                    flag->store (true);

                return ok;
            }
        };

        auto edits = vortex::chops::defaultChops (plan);
        edits[0].pitchSemitones = 5;
        vortex::chops::ChopsRequest chopsRequest;
        chopsRequest.edits = edits;
        std::atomic<bool> chopCancel { false };
        FlagStretcher flagStretcher;
        flagStretcher.flag = &chopCancel;
        vortex::AudioClip cancelledChops;
        error.clear();
        check (! vortex::chops::renderChops (rendered.audio, plan, chopsRequest, flagStretcher,
                                             cancelledChops, &error, &chopCancel)
                   && error == "cancelled" && cancelledChops.isEmpty(),
               "chops cancellation after pitch stretch returns no partial loop");

        vortex::arrangement::VariationRequest varRequest;
        vortex::analysis::KeyResult varKey;
        varKey.valid = true;
        varKey.root = 9;
        varKey.minor = true;
        varKey.confidence = 0.9;
        std::vector<vortex::arrangement::LoopVariation> variations;
        std::atomic<bool> variationCancel { true };
        error.clear();
        check (! vortex::arrangement::generateVariations (rendered.audio, plan, varKey, varRequest,
                                                          variations, &error, &variationCancel)
                   && error == "cancelled" && variations.empty(),
               "variation generation honours pre-cancellation");
    }

    // Cancellation at analysis/planning stage boundaries in the offline engine.
    {
        InMemoryDecoder decoder;
        decoder.clip = makeClickTrain (44100.0, 96.0, 8);
        vortex::LinearResampleStretcher linear;
        vortex::engine::OfflineEngine engine (decoder, linear);
        vortex::engine::EngineRequest request;
        request.inputPath = "fixture.wav";
        request.loopSettings.bars = 2;
        request.loopSettings.slicesPerBar = 4;
        request.loopSettings.targetBpm = 120.0;

        for (const auto boundary : { vortex::engine::EngineStage::Decoding,
                                     vortex::engine::EngineStage::Analysing,
                                     vortex::engine::EngineStage::Planning })
        {
            std::atomic<bool> cancelAtBoundary { false };
            const auto result = engine.run (request, [&] (vortex::engine::EngineStage stage, float, const std::string&)
            {
                if (stage == boundary)
                    cancelAtBoundary.store (true);
            }, &cancelAtBoundary);
            check (! result.ok && result.error == "cancelled",
                   std::string ("cancellation at ") + vortex::engine::toString (boundary) + " boundary stops before output");
        }
    }

    // Golden render hash: catches unintended DSP changes in the loop or variations.
    {
        const auto source = makeSine (48000.0, 8.0, 330.0, 0.4f, 2);
        vortex::loop::LoopSettings settings;
        settings.bars = 4;
        settings.slicesPerBar = 8;
        settings.targetBpm = 120.0;
        settings.quantizeSlices = false;
        const auto plan = vortex::loop::makeLoopPlan (source, 120.0, settings);
        vortex::LinearResampleStretcher linear;
        vortex::loop::RenderedLoop rendered;
        std::string error;
        const bool renderedOk = plan.valid && vortex::loop::renderLoop (source, plan, linear, {}, rendered, &error);

        vortex::analysis::KeyResult key;
        key.valid = true;
        key.root = 9;
        key.minor = true;
        key.confidence = 0.9;
        std::vector<vortex::arrangement::LoopVariation> variations;
        const bool variationsOk = renderedOk && vortex::arrangement::generateVariations (
            rendered.audio, plan, key, vortex::arrangement::VariationRequest {}, variations, &error);

        check (renderedOk && variationsOk && variations.size() == 6, "golden fixture renders", error);

        if (renderedOk && variationsOk && variations.size() == 6)
        {
            std::uint64_t hash = 14695981039346656037ULL;
            const auto mixByte = [&hash] (std::uint8_t byte)
            {
                hash ^= byte;
                hash *= 1099511628211ULL;
            };
            const auto mixU32 = [&mixByte] (std::uint32_t value)
            {
                for (int i = 0; i < 4; ++i)
                    mixByte (static_cast<std::uint8_t> ((value >> (8 * i)) & 0xFFu));
            };
            const auto mixU64 = [&mixU32] (std::uint64_t value)
            {
                mixU32 (static_cast<std::uint32_t> (value & 0xFFFFFFFFu));
                mixU32 (static_cast<std::uint32_t> (value >> 32));
            };
            const auto mixClip = [&mixU32, &mixU64] (const vortex::AudioClip& clip)
            {
                mixU32 (static_cast<std::uint32_t> (clip.numChannels()));
                mixU64 (static_cast<std::uint64_t> (clip.numFrames()));
                mixU64 (std::bit_cast<std::uint64_t> (clip.sampleRate));

                for (int ch = 0; ch < clip.numChannels(); ++ch)
                    for (int64_t i = 0; i < clip.numFrames(); ++i)
                        mixU32 (std::bit_cast<std::uint32_t> (clip.sample (ch, i)));
            };

            mixU32 (static_cast<std::uint32_t> (plan.bars));
            mixU32 (static_cast<std::uint32_t> (plan.slicesPerBar));
            mixU32 (static_cast<std::uint32_t> (plan.sliceCount));
            mixU64 (static_cast<std::uint64_t> (plan.loopFrames));
            mixU64 (std::bit_cast<std::uint64_t> (plan.timeRatio));
            mixClip (rendered.audio);

            for (const auto& variation : variations)
            {
                for (const auto c : variation.name)
                    mixByte (static_cast<std::uint8_t> (c));

                mixU32 (static_cast<std::uint32_t> (variation.spec.seed));
                mixU32 (static_cast<std::uint32_t> (variation.acidRootNote + 128));
                mixClip (variation.audio);
            }

            constexpr std::uint64_t kGoldenHash = 0x884bc8c89dd42c41ULL;
            std::ostringstream detail;
            detail << "computed 0x" << std::hex << std::setw (16) << std::setfill ('0') << hash;
            check (hash == kGoldenHash, "golden loop + six variations hash matches", detail.str());
        }
    }
}

void testPreviewPlayback()
{
    section ("PreviewPlayback");

    constexpr int kBlock = 480;

    auto makeConstant = [] (double sampleRate, int64_t frames, int channels, float value)
    {
        auto clip = vortex::AudioClip::silent (channels, frames, sampleRate);

        for (int c = 0; c < channels; ++c)
            for (int64_t i = 0; i < frames; ++i)
                clip.getWrite (c)[i] = value;

        return clip;
    };

    std::vector<float> left (kBlock, 0.0f);
    std::vector<float> right (kBlock, 0.0f);
    float* outs[2] { left.data(), right.data() };

    auto clearBlock = [&] { std::fill (left.begin(), left.end(), 0.0f); std::fill (right.begin(), right.end(), 0.0f); };

    vortex::preview::HostTransport freeRun;
    freeRun.bpm = 120.0;
    freeRun.hasBpm = true;

    {
        vortex::preview::PreviewPlayer player;
        player.prepare (48000.0);

        const auto mono = makeConstant (48000.0, 4800, 1, 0.5f);

        for (int i = 0; i < kBlock; ++i)
        {
            left[static_cast<size_t> (i)] = 7.0f;
            right[static_cast<size_t> (i)] = 7.0f;
        }

        auto info = player.render (&mono, freeRun, false, outs, 2, kBlock);
        check (! info.audible && info.phase == -1.0f && left[0] == 0.0f && right[kBlock - 1] == 0.0f,
               "disabled preview is silent and reports phase -1");

        // The processor relies on the player to zero the whole block (it no
        // longer pre-cleans the stereo pair), so every sample must be written.
        bool fullyZeroed = true;

        for (int i = 0; fullyZeroed && i < kBlock; ++i)
            fullyZeroed = left[static_cast<size_t> (i)] == 0.0f
                          && right[static_cast<size_t> (i)] == 0.0f;

        check (fullyZeroed, "disabled preview clears the entire output block");

        clearBlock();
        info = player.render (nullptr, freeRun, true, outs, 2, kBlock);
        check (! info.audible && left[100] == 0.0f && right[100] == 0.0f,
               "missing clip renders silence");
    }

    {
        vortex::preview::PreviewPlayer player;
        player.prepare (48000.0);

        const auto mono = makeConstant (48000.0, 4800, 1, 0.5f);
        clearBlock();

        auto info = player.render (&mono, freeRun, true, outs, 2, kBlock);
        check (info.audible, "free-run preview renders even when the host transport is stopped");
        checkNear (info.phase, 0.1, 1.0e-4, "free-run phase advances at the clip's loop rate");

        check (left[0] == 0.0f, "fade-in starts from silence");
        checkNear (left[kBlock - 1], 0.425, 1.0e-4, "mono clip plays on the left output after fade-in");
        checkNear (right[kBlock - 1], 0.425, 1.0e-4, "mono clip is mirrored to the right output");

        for (int block = 2; block <= 10; ++block)
        {
            clearBlock();
            info = player.render (&mono, freeRun, true, outs, 2, kBlock);
        }

        check (info.audible, "free-run keeps playing across the loop boundary");
        checkNear (info.phase, 0.0, 1.0e-4, "free-run phase wraps after ten blocks of a 4800-frame loop");
        checkNear (left[kBlock - 1], 0.425, 1.0e-4, "loop wrap keeps the signal continuous for a constant clip");
    }

    const auto oneBar = makeConstant (48000.0, 96000, 1, 0.25f);

    {
        vortex::preview::PreviewPlayer player;
        player.prepare (48000.0);

        vortex::preview::HostTransport synced;
        synced.playing = true;
        synced.hasBpm = true;
        synced.bpm = 120.0;
        synced.hasPpq = true;
        synced.ppq = 1.0;
        synced.hasTimeSamples = true;
        synced.timeSamples = 99999.0; // must be ignored while PPQ is available

        clearBlock();
        auto info = player.render (&oneBar, synced, true, outs, 2, kBlock);
        check (info.hostSynced, "PPQ transport is used for sync when available");
        checkNear (info.phase, 0.255, 1.0e-4, "PPQ 1.0 at 120 BPM lands one beat into the bar");

        synced.ppq = 4.0;
        clearBlock();
        info = player.render (&oneBar, synced, true, outs, 2, kBlock);
        check (info.hostSynced, "bar-line PPQ is host-synced");
        checkNear (info.phase, 0.005, 1.0e-4, "PPQ 4.0 wraps to the bar start");

        synced.ppq = -1.0;
        clearBlock();
        info = player.render (&oneBar, synced, true, outs, 2, kBlock);
        checkNear (info.phase, 0.755, 1.0e-4, "negative PPQ wraps forward into the loop");

        synced.ppq = 1.0;
        synced.bpm = 60.0;
        clearBlock();
        info = player.render (&oneBar, synced, true, outs, 2, kBlock);
        checkNear (info.phase, 0.505, 1.0e-4, "the same PPQ at half tempo lands twice as far into the loop");
    }

    {
        vortex::preview::PreviewPlayer player;
        player.prepare (48000.0);

        auto bySamples = freeRun;
        bySamples.playing = true;
        bySamples.hasPpq = false;
        bySamples.hasTimeSamples = true;
        bySamples.timeSamples = 12000.0;

        clearBlock();
        const auto info = player.render (&oneBar, bySamples, true, outs, 2, kBlock);
        check (info.hostSynced, "sample-position transport is used when PPQ is missing");
        checkNear (info.phase, 0.13, 1.0e-4, "timeInSamples positions the loop");
    }

    {
        vortex::preview::PreviewPlayer player;
        player.prepare (48000.0);

        const auto clip441 = makeConstant (44100.0, 4410, 1, 0.4f);

        vortex::preview::HostTransport atBar;
        atBar.playing = true;
        atBar.hasBpm = true;
        atBar.bpm = 120.0;
        atBar.hasPpq = true;
        atBar.ppq = 0.0;

        clearBlock();
        auto info = player.render (&clip441, atBar, true, outs, 2, kBlock);
        check (info.hostSynced, "host-synced 44.1 kHz clip is positioned from the transport");
        checkNear (info.phase, 0.1, 1.0e-4, "44.1 kHz clip on a 48 kHz host advances by host frames");
        checkNear (left[kBlock - 1], 0.34, 1.0e-4, "44.1 kHz clip is resampled to the host rate");
        checkNear (right[kBlock - 1], 0.34, 1.0e-4, "resampled mono clip is mirrored");

        clearBlock();
        info = player.render (&clip441, atBar, false, outs, 2, kBlock);
        check (info.audible && info.phase == -1.0f, "stopping fades out during the block and reports phase -1");
        checkNear (left[0], 0.34, 1.0e-4, "fade-out starts from the current gain");
        check (left[kBlock - 1] == 0.0f && right[kBlock - 1] == 0.0f, "fade-out reaches silence inside the block");

        clearBlock();
        info = player.render (&clip441, atBar, false, outs, 2, kBlock);
        check (! info.audible && left[0] == 0.0f && right[100] == 0.0f,
               "stopped preview stays silent on later blocks");
    }

    {
        vortex::preview::PreviewPlayer player;
        player.prepare (48000.0);

        auto stereo = makeConstant (96000.0, 9600, 2, 0.0f);
        std::fill_n (stereo.getWrite (0), 9600, 0.3f);
        std::fill_n (stereo.getWrite (1), 9600, -0.6f);

        vortex::preview::HostTransport atBar;
        atBar.playing = true;
        atBar.hasBpm = true;
        atBar.bpm = 120.0;
        atBar.hasPpq = true;
        atBar.ppq = 0.0;

        clearBlock();
        auto info = player.render (&stereo, atBar, true, outs, 2, kBlock);
        check (info.hostSynced, "96 kHz stereo clip is host-synced");
        checkNear (info.phase, 0.1, 1.0e-4, "96 kHz clip advances at half the host rate");
        checkNear (left[kBlock - 1], 0.255, 1.0e-4, "stereo left channel keeps its level after resampling");
        checkNear (right[kBlock - 1], -0.51, 1.0e-4, "stereo right channel stays separate after resampling");

        vortex::preview::PreviewPlayer rightOnlyPlayer;
        rightOnlyPlayer.prepare (48000.0);
        float* rightOnly[2] { nullptr, right.data() };
        std::fill (right.begin(), right.end(), 0.0f);

        const auto rightInfo = rightOnlyPlayer.render (&stereo, atBar, true, rightOnly, 2, kBlock);
        check (rightInfo.audible && std::abs (right[kBlock - 1] + 0.51f) < 1.0e-4f,
               "preview writes the right output even when the left buffer is absent");
    }
}


void testMusicalEventModel()
{
    section ("Musical Event Model");

    auto clip = makeSilence (1000.0, 4.0, 1);
    // Two energetic regions separated by a silent region; deterministic
    // synthetic material keeps this test independent of audio hardware.
    for (int i = 0; i < 500; ++i)
        clip.getWrite (0)[i] = 0.4f;
    for (int i = 2000; i < 2500; ++i)
        clip.getWrite (0)[i] = 0.3f;

    const std::vector<double> onsets { 2.0, 0.5, 0.5, -1.0, 9.0,
                                       std::numeric_limits<double>::quiet_NaN() };
    const std::vector<float> strengths { 0.9f, 0.8f, 0.6f, 1.0f, 1.0f, 1.0f };
    const auto timeline = vortex::music::buildEventTimeline (clip, onsets, strengths, 120.0, 0.0);

    check (timeline.valid, "valid clip produces an event timeline", timeline.error);
    check (timeline.events.size() == 3, "unsorted and duplicate onsets are normalized");
    if (timeline.valid && timeline.events.size() == 3)
    {
        check (timeline.events.front().sourceStartFrame == 0
                   && timeline.events.back().sourceEndFrame == clip.numFrames(),
               "event ranges cover the complete source");
        check (timeline.events[0].sourceEndFrame == timeline.events[1].sourceStartFrame
                   && timeline.events[1].sourceEndFrame == timeline.events[2].sourceStartFrame,
               "event ranges are contiguous and non-overlapping");
        check (timeline.events[2].kind == vortex::music::EventKind::Transient,
               "strong onset is represented as a transient");
        check (timeline.events[1].kind == vortex::music::EventKind::Silence,
               "silent region is represented as silence");
        checkNear (timeline.events[1].startBeat, 1.0, 1.0e-9,
                   "beat position is derived from BPM");
        check (timeline.events[1].barIndex == 0, "bar index is zero-based");
        checkNear (timeline.events[2].beatInBar, 0.0, 1.0e-9,
                   "bar-relative beat wraps at the bar boundary");
    }

    const auto repeated = vortex::music::buildEventTimeline (clip, onsets, strengths, 120.0, 0.0);
    check (repeated.valid && repeated.events.size() == timeline.events.size(),
           "same inputs produce the same event count");
    if (repeated.valid && timeline.valid && repeated.events.size() == timeline.events.size())
        for (std::size_t i = 0; i < timeline.events.size(); ++i)
            check (repeated.events[i].id == timeline.events[i].id,
                   "event IDs are deterministic");

    const auto beforeGrid = vortex::music::buildEventTimeline (clip, {}, {}, 120.0, 1.0);
    check (beforeGrid.valid && beforeGrid.events.front().startBeat < 0.0
               && beforeGrid.events.front().barIndex < 0,
           "events before the beat-grid origin retain negative musical positions");

    const auto badTempo = vortex::music::buildEventTimeline (clip, {}, {}, 0.0);
    check (! badTempo.valid && ! badTempo.error.empty(), "invalid BPM is rejected");
    const auto extremeGrid = vortex::music::buildEventTimeline (
        clip, {}, {}, 120.0, std::numeric_limits<double>::max());
    check (! extremeGrid.valid, "unrepresentable beat-grid positions are rejected safely");
    const auto badMeter = vortex::music::buildEventTimeline (
        clip, {}, {}, 120.0, 0.0, vortex::music::EventModelSettings { 0 });
    check (! badMeter.valid, "invalid meter is rejected");
    const auto empty = vortex::music::buildEventTimeline (vortex::AudioClip {}, {}, {}, 120.0);
    check (! empty.valid, "empty source clip is rejected");
}

void testFx()
{
    section ("Effect Rack");

    constexpr double sampleRate = 48000.0;
    constexpr double bpm = 120.0;

    auto rms = [] (const vortex::AudioClip& clip)
    {
        double sum = 0.0;
        int64_t count = 0;

        for (int ch = 0; ch < clip.numChannels(); ++ch)
            for (int64_t i = 0; i < clip.numFrames(); ++i)
            {
                const double value = clip.getRead (ch)[i];
                sum += value * value;
                ++count;
            }

        return count > 0 ? std::sqrt (sum / static_cast<double> (count)) : 0.0;
    };

    const auto sine = makeSine (sampleRate, 1.0, 8000.0, 0.5f, 2);
    std::string error;

    {
        vortex::fx::FxChain empty;
        vortex::AudioClip output;

        check (vortex::fx::processChain (sine, empty, bpm, output, &error),
               "an empty chain processes the loop", error);
        check (output.numFrames() == sine.numFrames() && output.numChannels() == sine.numChannels()
                   && std::abs (output.sampleRate - sine.sampleRate) < 1.0e-9,
               "the chain keeps length, channels and sample rate");
        check (rms (output) == rms (sine), "an empty chain returns the input unchanged");
    }

    auto slotFor = [] (vortex::fx::FxKind kind, int amount)
    {
        vortex::fx::FxSlot slot;
        slot.kind = kind;
        slot.amount = amount;
        slot.enabled = true;
        return slot;
    };

    {
        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Drive, 80));

        vortex::fx::FxMasterSettings bypass;
        bypass.bypassAll = true;
        vortex::AudioClip bypassed;

        check (vortex::fx::processRack (sine, chain, bpm, bypass, bypassed, &error),
               "bypass all processes the loop", error);
        check (bypassed.numFrames() == sine.numFrames() && rms (bypassed) == rms (sine),
               "bypass all returns the dry loop untouched");

        vortex::fx::FxMasterSettings fxOnly;
        fxOnly.fxOnly = true;
        vortex::AudioClip wetOnly;
        vortex::AudioClip full;

        check (vortex::fx::processRack (sine, chain, bpm, fxOnly, wetOnly, &error),
               "FX-only mode processes the loop", error);
        check (vortex::fx::processRack (sine, chain, bpm, vortex::fx::FxMasterSettings {}, full, &error),
               "full mix processes the loop", error);

        bool subtractsDry = wetOnly.numFrames() == full.numFrames();

        for (int64_t i = 0; subtractsDry && i < full.numFrames(); ++i)
            subtractsDry = std::abs (wetOnly.sample (0, i) - (full.sample (0, i) - sine.sample (0, i))) < 1.0e-5f;

        check (subtractsDry, "FX-only output is the wet signal without the dry loop");

        vortex::fx::FxMasterSettings tail;
        tail.includeTail = true;
        tail.tailSeconds = 1.0;
        vortex::AudioClip tailed;

        check (vortex::fx::processRack (sine, chain, bpm, tail, tailed, &error),
               "FX tail processes the loop", error);
        check (tailed.numFrames() == sine.numFrames() + static_cast<int64_t> (sampleRate),
               "include tail appends the requested silent tail");

        vortex::fx::FxMasterSettings filter;
        filter.lowPassHz = 2000.0;
        vortex::AudioClip filtered;

        check (vortex::fx::processRack (sine, vortex::fx::FxChain {}, bpm, filter, filtered, &error),
               "master low-pass processes the loop", error);
        check (rms (filtered) < rms (sine) * 0.5, "master low-pass removes an 8 kHz tone");

        vortex::fx::FxMasterSettings halfMix;
        halfMix.mixPercent = 50;
        vortex::AudioClip mixed;

        check (vortex::fx::processRack (sine, chain, bpm, halfMix, mixed, &error),
               "FX mix processes the loop", error);

        vortex::fx::FxChain halfChain;
        halfChain.slots.push_back (slotFor (vortex::fx::FxKind::Drive, 40));
        vortex::AudioClip expected;
        check (vortex::fx::processChain (sine, halfChain, bpm, expected, &error),
               "half depth chain processes the loop", error);

        bool mixMatches = mixed.numFrames() == expected.numFrames();

        for (int64_t i = 0; mixMatches && i < expected.numFrames(); ++i)
            mixMatches = std::abs (mixed.sample (0, i) - expected.sample (0, i)) < 1.0e-5f;

        check (mixMatches, "FX mix scales the depth of every slot");

        vortex::fx::FxMasterSettings invalid;
        invalid.highPassHz = 5000.0;
        invalid.lowPassHz = 1000.0;
        vortex::AudioClip unused;
        check (! vortex::fx::processRack (sine, chain, bpm, invalid, unused, &error),
               "master filter rejects high-pass above low-pass");
    }

    {
        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::LowPass, 100));
        vortex::AudioClip output;

        check (vortex::fx::processChain (sine, chain, bpm, output, &error),
               "low pass processes the loop", error);
        check (rms (output) < rms (sine) * 0.5, "low pass removes most of a high tone");

        chain.slots[0].kind = vortex::fx::FxKind::HighPass;
        vortex::AudioClip highPassed;
        check (vortex::fx::processChain (sine, chain, bpm, highPassed, &error),
               "high pass processes the loop", error);
        check (rms (highPassed) > rms (sine) * 0.5, "high pass keeps a high tone");

        chain.slots[0].kind = vortex::fx::FxKind::Drive;
        vortex::AudioClip driven;
        check (vortex::fx::processChain (sine, chain, bpm, driven, &error),
               "drive processes the loop", error);
        check (driven.numFrames() == sine.numFrames(), "drive keeps the loop length");
    }

    {
        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Drive, 0));

        vortex::AudioClip open;
        check (vortex::fx::processChain (sine, chain, bpm, open, &error),
               "open-tone chain processes the loop", error);
        check (rms (open) == rms (sine), "default tone 100 leaves the effect output untouched");

        chain.slots[0].tone = 20;
        vortex::AudioClip dark;
        check (vortex::fx::processChain (sine, chain, bpm, dark, &error),
               "dark-tone chain processes the loop", error);
        check (rms (dark) < rms (open) * 0.5, "tone 20 low-passes an 8 kHz tone");

        chain.slots[0].tone = 101;
        check (! vortex::fx::validateChain (chain, &error), "a tone above 100 is rejected");
        chain.slots[0].tone = -1;
        check (! vortex::fx::validateChain (chain, &error), "a negative tone is rejected");
    }

    {
        auto impulse = makeSilence (sampleRate, 1.0, 1);
        impulse.getWrite (0)[0] = 1.0f;

        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Delay, 50));
        vortex::AudioClip output;

        check (vortex::fx::processChain (impulse, chain, bpm, output, &error),
               "delay processes the loop", error);
        checkNear (output.sample (0, 0), 0.75, 1.0e-4, "delay keeps the dry signal at unity minus half the mix");
        checkNear (output.sample (0, 12000), 0.275, 1.0e-4, "delay echoes one eighth note later");
        check (std::abs (output.sample (0, 6000)) < 1.0e-6, "delay leaves the gap between echoes empty");
    }

    {
        auto flat = makeSilence (sampleRate, 1.0, 1);
        std::fill_n (flat.getWrite (0), flat.numFrames(), 0.8f);

        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Gate, 100));
        vortex::AudioClip output;

        check (vortex::fx::processChain (flat, chain, bpm, output, &error),
               "gate processes the loop", error);
        check (std::abs (output.sample (0, 200)) > 0.6, "gate keeps the open part of the step");
        check (std::abs (output.sample (0, 5900)) < 0.05, "gate closes between steps");
    }

    {
        auto input = makeSine (sampleRate, 1.0, 220.0, 0.4f, 1);
        const auto original = input;

        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Chorus, 60));
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Reverb, 60));
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Stutter, 60));
        vortex::AudioClip output;

        check (vortex::fx::processChain (input, chain, bpm, output, &error),
               "chorus, reverb and stutter process the loop", error);

        bool finite = true;

        for (int64_t i = 0; i < output.numFrames(); ++i)
            finite = finite && std::isfinite (output.sample (0, i));

        check (finite, "the rack produces finite samples");
        check (input.sample (0, 100) == original.sample (0, 100), "the rack leaves its input untouched");
    }

    {
        vortex::fx::FxChain chain;

        for (int i = 0; i < vortex::fx::kMaxSlots + 1; ++i)
            chain.slots.push_back (slotFor (vortex::fx::FxKind::Drive, 50));

        check (! vortex::fx::validateChain (chain, &error), "a rack with too many slots is rejected");

        chain.slots.resize (vortex::fx::kMaxSlots);
        check (vortex::fx::validateChain (chain, &error), "a rack with eight slots is accepted");
        check (vortex::fx::anyEnabled (chain), "an enabled slot is reported");

        chain.slots[0].amount = 150;
        check (! vortex::fx::validateChain (chain, &error), "an amount above 100 is rejected");

        check (static_cast<int> (vortex::fx::defaultChain().size()) == vortex::fx::kMaxSlots,
               "the default rack has eight slots");
        check (vortex::fx::allFxKinds().size() == 14, "the rack offers fourteen effects");

        vortex::fx::FxKind kind = vortex::fx::FxKind::LowPass;
        check (vortex::fx::fxKindFromKey ("stutter", kind) && kind == vortex::fx::FxKind::Stutter,
               "effect keys restore from session state");
        check (! vortex::fx::fxKindFromKey ("unknown", kind), "unknown effect keys are rejected");
    }

    {
        const auto presets = vortex::fx::fxPresets();
        check (! presets.empty(), "the rack ships with presets");

        bool named = true;
        bool eightSlots = true;
        bool valid = true;
        bool unique = true;
        std::set<std::string> names;

        for (int i = 0; i < static_cast<int> (presets.size()); ++i)
        {
            const auto slots = vortex::fx::fxPresetSlots (i);
            vortex::fx::FxChain chain;
            chain.slots = slots;
            named = named && ! presets[static_cast<size_t> (i)].name.empty();
            unique = unique && names.insert (presets[static_cast<size_t> (i)].name).second;
            eightSlots = eightSlots && static_cast<int> (slots.size()) == vortex::fx::kMaxSlots;
            valid = valid && vortex::fx::validateChain (chain, &error);
        }

        check (named, "every preset has a name");
        check (unique, "every built-in preset name is unique");
        check (eightSlots, "every preset fills the full slot count");
        check (presets.size() > 200, "the rack ships with 200+ FX presets");
        check (valid, "every preset is a valid chain");
        check (! presets.empty() && presets[0].name == "Off", "the Off preset is listed first");

        for (const auto& slot : vortex::fx::fxPresetSlots (0))
            check (! slot.enabled, "the Off preset has no enabled slot");

        const auto fallback = vortex::fx::fxPresetSlots (-1);
        vortex::fx::FxChain fallbackChain;
        fallbackChain.slots = fallback;
        check (static_cast<int> (fallback.size()) == vortex::fx::kMaxSlots,
               "an out-of-range preset index falls back to the eight-slot default rack");
        check (! vortex::fx::anyEnabled (fallbackChain),
               "the fallback rack has every slot off");
    }

    {
        auto defaults = vortex::fx::defaultChain();
        vortex::fx::FxChain defaultRack;
        defaultRack.slots = defaults;

        bool inRange = true;

        for (const auto& slot : defaults)
            inRange = inRange && slot.amount == 50 && slot.variant == 0
                      && slot.tone == vortex::fx::kMaxTone && ! slot.enabled;

        check (! vortex::fx::anyEnabled (defaultRack), "the default rack starts with every slot off");
        check (inRange, "the default rack starts at amount 50, mode 0 and open tone");
        check (vortex::fx::validateChain (defaultRack, &error), "the default rack is valid");

        vortex::fx::FxChain chain;
        chain.slots.push_back (slotFor (vortex::fx::FxKind::Drive, 100));
        chain.slots[0].enabled = false;

        vortex::AudioClip output;
        check (vortex::fx::processChain (sine, chain, bpm, output, &error),
               "a rack of disabled slots processes the loop", error);
        check (rms (output) == rms (sine), "disabled slots pass the input through unchanged");

        chain.slots[0].enabled = true;
        chain.slots[0].amount = -1;
        check (! vortex::fx::validateChain (chain, &error), "a negative amount is rejected");
        chain.slots[0].amount = 101;
        check (! vortex::fx::validateChain (chain, &error), "an amount above 100 is rejected");
        chain.slots[0].amount = 50;
        chain.slots[0].variant = vortex::fx::fxVariantCount (chain.slots[0].kind);
        check (! vortex::fx::validateChain (chain, &error), "an out-of-range effect variant is rejected");
        chain.slots[0].variant = 0;
        chain.slots[0].tone = vortex::fx::kMinTone;
        check (vortex::fx::validateChain (chain, &error), "tone 0 is accepted");
        chain.slots[0].tone = vortex::fx::kMaxTone;
        check (vortex::fx::validateChain (chain, &error), "tone 100 is accepted");
    }

    {
        const auto input = makeSine (sampleRate, 1.0, 330.0, 0.4f, 2);
        const auto original = input;

        bool keysRoundTrip = true;
        bool namesReadable = true;
        bool variantsNamed = true;
        bool chainsValid = true;
        bool allProcessed = true;
        bool allFormatsKept = true;
        bool allFinite = true;
        int variantTotal = 0;

        for (const auto kind : vortex::fx::allFxKinds())
        {
            vortex::fx::FxKind parsed = vortex::fx::FxKind::LowPass;
            const auto name = vortex::fx::fxName (kind);
            const auto shortName = vortex::fx::fxShortName (kind);
            keysRoundTrip = keysRoundTrip && vortex::fx::fxKindFromKey (vortex::fx::fxKindKey (kind), parsed)
                            && parsed == kind;
            namesReadable = namesReadable && name != nullptr && *name != '\0'
                            && shortName != nullptr && *shortName != '\0';

            const int count = vortex::fx::fxVariantCount (kind);
            variantsNamed = variantsNamed && count >= 1;
            variantTotal += count;

            for (int variant = 0; variant < count; ++variant)
            {
                const auto variantName = vortex::fx::fxVariantName (kind, variant);
                variantsNamed = variantsNamed && variantName != nullptr && *variantName != '\0';

                vortex::fx::FxChain chain;
                chain.slots.push_back (slotFor (kind, 65));
                chain.slots[0].variant = variant;
                chainsValid = chainsValid && vortex::fx::validateChain (chain, &error);

                vortex::AudioClip output;
                const bool processed = vortex::fx::processChain (input, chain, bpm, output, &error);
                allProcessed = allProcessed && processed;
                allFormatsKept = allFormatsKept && processed
                                 && output.numFrames() == input.numFrames()
                                 && output.numChannels() == input.numChannels()
                                 && std::abs (output.sampleRate - input.sampleRate) < 1.0e-9;

                if (processed)
                {
                    for (int ch = 0; ch < output.numChannels() && allFinite; ++ch)
                        for (int64_t i = 0; i < output.numFrames(); ++i)
                            if (! std::isfinite (output.sample (ch, i)))
                            {
                                allFinite = false;
                                break;
                            }
                }
            }
        }

        bool inputUntouched = input.numFrames() == original.numFrames()
                              && input.numChannels() == original.numChannels();

        for (int ch = 0; ch < input.numChannels() && inputUntouched; ++ch)
            for (int64_t i = 0; i < input.numFrames(); ++i)
                if (input.sample (ch, i) != original.sample (ch, i))
                {
                    inputUntouched = false;
                    break;
                }

        check (keysRoundTrip, "every effect key round-trips through session state parsing");
        check (namesReadable, "every effect has a readable name and short name");
        check (variantsNamed && variantTotal > static_cast<int> (vortex::fx::allFxKinds().size()),
               "every effect exposes named mode variants");
        check (chainsValid, "every effect and mode validates in a chain");
        check (allProcessed, "every effect and mode processes the loop", error);
        check (allFormatsKept, "every effect and mode keeps length, channels and sample rate");
        check (allFinite, "every effect and mode produces finite samples");
        check (inputUntouched, "processing every effect leaves its input untouched");
    }

    {
        vortex::loop::LoopPlan plan;
        plan.valid = true;
        plan.sliceCount = 24;

        const auto first = vortex::chops::randomChops (plan, 7);
        const auto second = vortex::chops::randomChops (plan, 7);
        const auto other = vortex::chops::randomChops (plan, 8);

        check (static_cast<int> (first.size()) == plan.sliceCount, "random pad fills every slot");
        check (first.size() == second.size()
                   && std::equal (first.begin(), first.end(), second.begin(),
                                  [] (const auto& a, const auto& b)
                                  {
                                      return a.sliceIndex == b.sliceIndex && a.pitchSemitones == b.pitchSemitones
                                          && a.repeat == b.repeat && a.reverse == b.reverse && a.muted == b.muted;
                                  }),
               "the same seed builds the same pad");

        bool differs = false;
        bool inRange = true;

        for (size_t i = 0; i < std::min (first.size(), other.size()); ++i)
        {
            differs = differs || first[i].sliceIndex != other[i].sliceIndex;
            inRange = inRange && first[i].sliceIndex >= vortex::chops::kEmptySlice
                      && first[i].sliceIndex < plan.sliceCount
                      && first[i].pitchSemitones >= vortex::chops::kMinPitchSemitones
                      && first[i].pitchSemitones <= vortex::chops::kMaxPitchSemitones
                      && first[i].repeat >= 1 && first[i].repeat <= vortex::chops::kMaxRepeat;
        }

        check (differs, "a new seed builds a different pad");
        check (inRange, "random edits stay inside the allowed ranges");

        vortex::loop::LoopPlan emptyPlan;
        check (vortex::chops::randomChops (emptyPlan, 7).empty(), "an invalid plan makes no pad");
    }
}

} // namespace

int main()
{
    std::cout << "VortexCoreTests\n";

    testFft();
    testAudioClip();
    testWavIo();
    testOnsets();
    testSliceFeatureExtractor();
    testTempo();
    testKey();
    testTimeMap();
    testStretcher();
    testRenderer();
    testExporter();
    testEngine();
    testArrangementMath();
    testArrangement();
    testIntelligentArrangementEngine();
    testArrangementDimensions();
    testChops();
    testFx();
    testEdgeCasesAndGolden();
    testPreviewPlayback();
    testMusicalEventModel();

    std::cout << "\n" << gChecks << " checks, " << gFailures << " failed\n";
    return gFailures == 0 ? 0 : 1;
}