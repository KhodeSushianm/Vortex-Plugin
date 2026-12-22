#include "Core/LoopRenderer.h"
#include "Core/TempoMath.h"

#include <algorithm>
#include <cmath>

namespace vortex::loop
{

bool renderLoop (const AudioClip& source,
                 const LoopPlan& plan,
                 IStretcher& stretcher,
                 const RenderSettings& settings,
                 RenderedLoop& output,
                 std::string* error,
                 const std::atomic<bool>* cancel)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    auto cancelled = [cancel]
    {
        return cancel != nullptr && cancel->load();
    };

    if (cancelled())
        return fail ("cancelled");

    if (source.isEmpty())
        return fail ("source is empty");

    if (! plan.valid)
        return fail (plan.error.empty() ? "invalid loop plan" : plan.error);

    if (plan.loopFrames <= 0)
        return fail ("loop length is zero");

    // 1. Material: start on the planned hit and repeat the source if it is
    //    shorter than the loop needs.
    const auto startFrame = std::clamp<int64_t> (plan.sourceStartFrame, 0, source.numFrames());
    const auto tail = extractRange (source, startFrame, source.numFrames() - startFrame);
    AudioClip material;

    if (plan.sourceFramesNeeded > tail.numFrames())
    {
        const auto crossfade = static_cast<int64_t> (settings.tileCrossfadeMs * 0.001 * source.sampleRate);
        material = tileToLength (tail, plan.sourceFramesNeeded, crossfade);
    }
    else
    {
        material = extractRange (tail, 0, plan.sourceFramesNeeded);
    }

    if (cancelled())
        return fail ("cancelled");

    if (material.isEmpty())
        return fail ("could not build source material");

    // 2. One single stretch pass for the whole loop. A ratio that is already
    //    within half a percent stays untouched: every stretch costs some
    //    definition, so there is no point paying it for a rounding difference.
    AudioClip stretched;
    const bool materialFitsLoop = std::llabs (material.numFrames() - plan.loopFrames) <= 2;
    const bool needsStretch = std::abs (plan.timeRatio - 1.0) > 0.005
                              || plan.pitchSemitones != 0
                              || ! materialFitsLoop;

    if (! needsStretch)
    {
        stretched = std::move (material);
    }
    else
    {
        StretchSettings stretchSettings;
        stretchSettings.timeRatio = plan.timeRatio;
        stretchSettings.pitchScale = tempo::pitchScaleForSemitones (static_cast<double> (plan.pitchSemitones));
        stretchSettings.quality = StretchQuality::Finer;
        stretchSettings.preserveFormants = settings.preserveFormants;

        std::string stretchError;

        if (! stretcher.stretch (material, stretchSettings, stretched, &stretchError, cancel))
        {
            if (cancelled())
                return fail ("cancelled");

            return fail (stretchError.empty() ? "time stretch failed" : stretchError);
        }
    }

    if (cancelled())
        return fail ("cancelled");

    if (stretched.isEmpty())
        return fail ("time stretch produced no audio");

    // The interface promises an exact length. Only a handful of frames of
    // rounding are acceptable; anything more means the backend or the plan is
    // wrong, and silently padding would ship a loop with a silent tail.
    if (stretched.numFrames() != plan.loopFrames)
    {
        const auto delta = std::llabs (stretched.numFrames() - plan.loopFrames);

        // The interface promises an exact length. Only a handful of frames of
        // rounding are acceptable; anything more means the backend or the plan
        // is wrong, and silently padding would ship a loop with a silent tail.
        if (delta > 4)
            return fail ("stretcher returned " + std::to_string (stretched.numFrames())
                         + " frames, expected " + std::to_string (plan.loopFrames));

        resizeTo (stretched, plan.loopFrames);
    }

    // 3. Clean-up.
    if (settings.removeDc)
        removeDcOffset (stretched);

    const auto fadeFrames = static_cast<int64_t> (settings.edgeFadeMs * 0.001 * stretched.sampleRate);

    if (fadeFrames > 0)
        fadeEdges (stretched, fadeFrames, fadeFrames);

    // Common output level: RMS first so every loop sits at the same loudness,
    // then a ceiling for the loudest transient.
    if (settings.normalize)
        matchLoudness (stretched, settings.targetRms, settings.targetPeak);

    if (cancelled())
        return fail ("cancelled");

    if (! std::isfinite (clipPeak (stretched)))
        return fail ("render produced invalid samples");

    output.audio = std::move (stretched);
    output.plan = plan;
    return true;
}

AudioClip extractSlice (const AudioClip& renderedLoop, const LoopPlan& plan, int sliceIndex)
{
    if (sliceIndex < 0 || sliceIndex >= plan.sliceCount)
        return {};

    if (plan.sliceMarkers.size() < static_cast<size_t> (plan.sliceCount + 1))
        return {};

    const auto start = plan.sliceMarkers[static_cast<size_t> (sliceIndex)];
    const auto end = plan.sliceMarkers[static_cast<size_t> (sliceIndex + 1)];

    return extractRange (renderedLoop, start, end - start);
}

} // namespace vortex::loop