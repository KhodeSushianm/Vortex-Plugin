#include "Core/PreviewPlayback.h"
#include "Core/AudioClip.h"

#include <algorithm>
#include <cmath>

namespace vortex::preview
{

namespace
{

constexpr double kFadeSeconds = 0.008;
constexpr double kMasterGain = 0.85;
constexpr double kFallbackBpm = 120.0;

double wrapPositive (double value, double period) noexcept
{
    if (! (period > 0.0) || ! std::isfinite (value))
        return 0.0;

    auto wrapped = std::fmod (value, period);

    if (wrapped < 0.0)
        wrapped += period;

    return wrapped;
}

/** 4-point, 3rd-order Hermite interpolation with wrap-around indexing. */
float readWrappedHermite (const float* channel, int64_t frames, double position) noexcept
{
    auto i0 = static_cast<int64_t> (std::floor (position));

    if (i0 < 0)
        i0 = 0;

    i0 %= frames;

    const auto i1 = (i0 + 1) % frames;
    const auto i2 = (i0 + 2) % frames;
    const auto im1 = (i0 == 0) ? (frames - 1) : (i0 - 1);
    const auto t = position - std::floor (position);

    const double ym1 = channel[im1];
    const double y0  = channel[i0];
    const double y1  = channel[i1];
    const double y2  = channel[i2];

    const double c0 = y0;
    const double c1 = 0.5 * (y1 - ym1);
    const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
    const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);

    return static_cast<float> (((c3 * t + c2) * t + c1) * t + c0);
}

} // namespace

void PreviewPlayer::prepare (double newHostSampleRate) noexcept
{
    hostSampleRate = (newHostSampleRate > 0.0 && std::isfinite (newHostSampleRate)) ? newHostSampleRate : 48000.0;
    reset();
}

void PreviewPlayer::reset() noexcept
{
    activeClip = nullptr;
    freePhaseHostFrames = 0.0;
    fadeGain = 0.0;
    lastPhase = -1.0f;
}

RenderInfo PreviewPlayer::render (const AudioClip* clip,
                                  const HostTransport& host,
                                  bool enabled,
                                  float* const* output,
                                  int numOutputChannels,
                                  int numFrames) noexcept
{
    RenderInfo info;

    if (output == nullptr || numOutputChannels <= 0 || numFrames <= 0)
        return info;

    for (int ch = 0; ch < numOutputChannels; ++ch)
    {
        if (output[ch] != nullptr)
            std::fill_n (output[ch], numFrames, 0.0f);
    }

    if (hostSampleRate <= 0.0 || clip == nullptr || clip->isEmpty() || clip->sampleRate <= 0.0)
    {
        reset();
        return info;
    }

    if (clip != activeClip)
    {
        activeClip = clip;
        freePhaseHostFrames = 0.0;
        fadeGain = 0.0;
    }

    const auto clipFrames = clip->numFrames();
    const auto clipChannels = clip->numChannels();

    if (clipFrames <= 0 || clipChannels <= 0)
    {
        reset();
        return info;
    }

    const double clipRate = clip->sampleRate;
    const double clipFramesD = static_cast<double> (clipFrames);
    const double loopHostFrames = clipFramesD * hostSampleRate / clipRate;

    if (! (loopHostFrames > 0.0) || ! std::isfinite (loopHostFrames))
    {
        reset();
        return info;
    }

    const bool wantPlay = enabled;

    if (! wantPlay && fadeGain <= 0.0)
    {
        freePhaseHostFrames = 0.0;
        lastPhase = -1.0f;
        info.audible = false;
        info.phase = -1.0f;
        return info;
    }

    const double bpm = (host.hasBpm && std::isfinite (host.bpm) && host.bpm > 1.0) ? host.bpm : kFallbackBpm;

    bool hostSynced = false;
    double startPhaseHost = freePhaseHostFrames;

    if (wantPlay && host.playing)
    {
        if (host.hasPpq && std::isfinite (host.ppq))
        {
            const double framesPerBeat = 60.0 / bpm * hostSampleRate;
            startPhaseHost = wrapPositive (host.ppq * framesPerBeat, loopHostFrames);
            hostSynced = true;
        }
        else if (host.hasTimeSamples && std::isfinite (host.timeSamples))
        {
            startPhaseHost = wrapPositive (host.timeSamples, loopHostFrames);
            hostSynced = true;
        }
    }

    const double fadeStep = 1.0 / std::max (1.0, kFadeSeconds * hostSampleRate);
    const double targetGain = wantPlay ? 1.0 : 0.0;
    const double clipFramesPerHostFrame = clipRate / hostSampleRate;
    double position = std::fmod (startPhaseHost * clipFramesPerHostFrame, clipFramesD);

    if (position < 0.0)
        position += clipFramesD;

    const bool writeLeft = output[0] != nullptr;
    bool wroteAudio = false;

    for (int n = 0; n < numFrames; ++n)
    {
        const auto gainNow = static_cast<float> (fadeGain * kMasterGain);

        if (gainNow > 0.0f)
        {
            wroteAudio = true;

            if (writeLeft)
            {
                output[0][n] = readWrappedHermite (clip->getRead (0), clipFrames, position) * gainNow;
            }

            if (numOutputChannels > 1 && output[1] != nullptr)
            {
                const auto src = clipChannels > 1 ? 1 : 0;
                output[1][n] = readWrappedHermite (clip->getRead (src), clipFrames, position) * gainNow;
            }
        }

        if (fadeGain < targetGain)
            fadeGain = std::min (targetGain, fadeGain + fadeStep);
        else if (fadeGain > targetGain)
            fadeGain = std::max (targetGain, fadeGain - fadeStep);

        position += clipFramesPerHostFrame;

        while (position >= clipFramesD)
            position -= clipFramesD;
    }

    freePhaseHostFrames = wrapPositive (startPhaseHost + static_cast<double> (numFrames), loopHostFrames);

    const bool stillAudible = wantPlay || wroteAudio || fadeGain > 0.0;

    info.audible = stillAudible;
    info.hostSynced = hostSynced;

    if (wantPlay)
    {
        lastPhase = static_cast<float> (position / clipFramesD);
        info.phase = lastPhase;
    }
    else
    {
        lastPhase = -1.0f;
        info.phase = -1.0f;
    }

    return info;
}

} // namespace vortex::preview
