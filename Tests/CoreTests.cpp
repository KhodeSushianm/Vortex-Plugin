// JUCE-free test suite for the Phase 1 offline engine.
// Builds and runs on any platform with just a C++23 compiler:
//   g++ -std=c++23 -O2 -I Source Tests/CoreTests.cpp Source/Core/AudioClip.cpp ... -o core_tests
// (see CMakeLists.txt target VortexCoreTests for the exact file list)

#include "Core/Analysis/AudioAnalyzer.h"
#include "Core/AudioClip.h"
#include "Core/Dsp/Fft.h"
#include "Core/LoopExporter.h"
#include "Core/LoopRenderer.h"
#include "Core/OfflineEngine.h"
#include "Core/Stretcher.h"
#include "Core/TempoMath.h"
#include "Core/TimeMap.h"
#include "Core/WavIo.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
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
        checkNear (clipPeak (rendered.audio), renderSettings.targetPeak, 2.0e-3, "loop is normalised to -1 dBFS");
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
        bool stretch (const vortex::AudioClip&, const vortex::StretchSettings&, vortex::AudioClip&, std::string* error) override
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
    check (vortex::io::buildLoopFileName ("X", 128.4, -1, false, 8) == "X_128.4bpm_8bar.wav",
           "unknown key omits the suffix");
    check (vortex::io::buildLoopFileName ("X", 90.0, 0, false, 4) == "X_90bpm_4bar_Cmaj.wav",
           "integer tempos have no decimal point");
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

    // Cancellation is observed between stages.
    std::atomic<bool> cancel { true };
    const auto cancelled = engine.run (request, {}, &cancel);
    check (! cancelled.ok && cancelled.error == "cancelled", "cancellation stops the run");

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
}

} // namespace

int main()
{
    std::cout << "VortexCoreTests\n";

    testFft();
    testAudioClip();
    testWavIo();
    testOnsets();
    testTempo();
    testKey();
    testTimeMap();
    testStretcher();
    testRenderer();
    testExporter();
    testEngine();

    std::cout << "\n" << gChecks << " checks, " << gFailures << " failed\n";
    return gFailures == 0 ? 0 : 1;
}