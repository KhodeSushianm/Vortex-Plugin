#include "Core/Analysis/AudioAnalyzer.h"

#include <algorithm>
#include <cmath>

namespace vortex::analysis
{

namespace
{

// Folds a detected tempo into a sane musical range and flags obvious half/double
// readings so the UI can offer the alternative.
void foldTempo (AnalysisResult& result, const AnalysisSettings& settings)
{
    if (! result.bpmDetected || result.bpm <= 0.0)
        return;

    const auto minBpm = settings.tempo.minBpm;
    const auto maxBpm = settings.tempo.maxBpm;

    while (result.bpm > maxBpm && result.bpm * 0.5 >= minBpm)
        result.bpm *= 0.5;

    while (result.bpm < minBpm && result.bpm * 2.0 <= maxBpm)
        result.bpm *= 2.0;
}

} // namespace

AnalysisResult analyzeClip (const AudioClip& clip, const AnalysisSettings& settings)
{
    AnalysisResult result;

    if (clip.isEmpty() || clip.sampleRate <= 0.0)
    {
        result.error = "sample is empty";
        return result;
    }

    result.sampleRate = clip.sampleRate;
    result.durationSeconds = clip.durationSeconds();

    if (result.durationSeconds < settings.minDurationSeconds)
    {
        result.error = "sample is too short to analyse";
        return result;
    }

    const auto peak = clipPeak (clip);
    const auto rms = clipRms (clip);

    result.peakDb = gainToDb (peak);
    result.rmsDb = gainToDb (rms);
    result.crestFactor = rms > 0.0 ? peak / rms : 0.0;
    result.dcOffset = clipDcOffset (clip);

    if (peak <= 1.0e-6f)
    {
        result.error = "sample is silent";
        return result;
    }

    if (result.peakDb > -0.05)
        result.warnings.push_back ("sample is close to 0 dBFS; consider trimming the source");

    if (std::abs (result.dcOffset) > 0.002)
        result.warnings.push_back ("sample has a DC offset; it will be removed on render");

    // Trim leading/trailing silence so onsets and loop length are not thrown off
    // by sloppy sample tails.
    auto contentStart = int64_t { 0 };
    auto contentEnd = clip.numFrames();

    if (settings.trimSilence)
    {
        const auto bounds = findContentBounds (clip, settings.silenceThresholdDb);

        if (bounds.end > bounds.start)
        {
            contentStart = bounds.start;
            contentEnd = bounds.end;
        }
    }

    result.contentStart = contentStart;
    result.contentEnd = contentEnd;

    const auto content = extractRange (clip, contentStart, contentEnd - contentStart);

    if (content.durationSeconds() < settings.minDurationSeconds)
    {
        result.error = "sample has no audible content";
        return result;
    }

    const auto offsetSeconds = static_cast<double> (contentStart) / clip.sampleRate;

    // --- onsets -------------------------------------------------------------
    auto onsets = detectOnsets (content, settings.onset);

    if (onsets.valid)
    {
        for (auto& t : onsets.times)
            t += offsetSeconds;
    }

    result.onsetDetail = onsets;
    auto contentOnsets = onsets.times;
    for (auto& time : contentOnsets)
        time -= offsetSeconds;
    result.sliceFeatures = extractSliceFeatures (content, contentOnsets, onsets.strengths, settings.sliceFeatures);

    // Feature timestamps are clip-relative, matching the public onset timeline.
    for (auto& feature : result.sliceFeatures)
    {
        feature.startSeconds += offsetSeconds;
        feature.endSeconds += offsetSeconds;
    }
    result.onsets = onsets.times;
    result.onsetCount = static_cast<int> (onsets.times.size());
    result.onsetRatePerSecond = content.durationSeconds() > 0.0
                                    ? static_cast<double> (result.onsetCount) / content.durationSeconds()
                                    : 0.0;

    // --- tempo --------------------------------------------------------------
    auto tempo = estimateTempo (onsets, settings.tempo);

    if (tempo.valid && tempo.bpm > 0.0)
    {
        result.bpm = tempo.bpm;
        result.bpmConfidence = tempo.confidence;
        result.bpmDetected = true;
        result.firstBeatSeconds = tempo.firstBeatSeconds + offsetSeconds;
        result.alternativeBpm = tempo.alternativeBpm;
    }
    else
    {
        const auto fallback = estimateBpmFromOnsets (onsets.times, settings.tempo.minBpm, settings.tempo.maxBpm);

        if (fallback > 0.0)
        {
            result.bpm = fallback;
            result.bpmConfidence = 0.25;
            result.warnings.push_back ("tempo estimated from onset spacing only; please confirm");
        }
        else
        {
            result.bpm = settings.fallbackBpm;
            result.bpmConfidence = 0.0;
            result.warnings.push_back ("tempo could not be detected; using the project tempo");
        }
    }

    foldTempo (result, settings);

    if (result.bpmDetected && result.bpmConfidence < 0.35)
        result.warnings.push_back ("tempo confidence is low; check the detected value");

    if (result.onsetCount == 0)
        result.warnings.push_back ("no transients detected; slicing will use the plain grid");

    // --- key ----------------------------------------------------------------
    result.key = detectKey (content, settings.key);

    if (result.key.valid && result.key.confidence < 0.2)
        result.warnings.push_back ("key is ambiguous; transposition may need a manual override");

    result.valid = true;
    return result;
}

} // namespace vortex::analysis