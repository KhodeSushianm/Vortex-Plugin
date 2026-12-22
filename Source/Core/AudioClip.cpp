#include "Core/AudioClip.h"

#include <algorithm>
#include <cmath>

namespace vortex
{

AudioClip AudioClip::silent (int numChannels, int64_t frames, double sampleRate)
{
    AudioClip clip;
    clip.sampleRate = sampleRate;
    clip.chans.assign (static_cast<size_t> (std::max (0, numChannels)),
                       std::vector<float> (static_cast<size_t> (std::max<int64_t> (0, frames)), 0.0f));
    return clip;
}

float clipPeak (const AudioClip& clip) noexcept
{
    float peak = 0.0f;

    for (const auto& channel : clip.chans)
        for (const auto s : channel)
            peak = std::max (peak, std::abs (s));

    return peak;
}

double clipRms (const AudioClip& clip) noexcept
{
    if (clip.isEmpty())
        return 0.0;

    double sum = 0.0;
    int64_t counted = 0;

    for (const auto& channel : clip.chans)
    {
        for (const auto s : channel)
        {
            const double v = static_cast<double> (s);
            sum += v * v;
            ++counted;
        }
    }

    return counted > 0 ? std::sqrt (sum / static_cast<double> (counted)) : 0.0;
}

double clipDcOffset (const AudioClip& clip) noexcept
{
    if (clip.isEmpty())
        return 0.0;

    double sum = 0.0;
    int64_t counted = 0;

    for (const auto& channel : clip.chans)
    {
        for (const auto s : channel)
        {
            sum += static_cast<double> (s);
            ++counted;
        }
    }

    return counted > 0 ? sum / static_cast<double> (counted) : 0.0;
}

AudioClip toMono (const AudioClip& clip)
{
    AudioClip mono;
    mono.sampleRate = clip.sampleRate;

    const auto frames = clip.numFrames();
    const auto channels = clip.numChannels();

    if (frames <= 0 || channels <= 0)
        return mono;

    mono.chans.assign (1, std::vector<float> (static_cast<size_t> (frames), 0.0f));
    auto& dst = mono.chans[0];
    const float scale = 1.0f / static_cast<float> (channels);

    for (const auto& channel : clip.chans)
        for (int64_t i = 0; i < frames; ++i)
            dst[static_cast<size_t> (i)] += channel[static_cast<size_t> (i)] * scale;

    return mono;
}

void clampChannelCount (AudioClip& clip, int maxChannels)
{
    if (maxChannels <= 0 || clip.numChannels() <= maxChannels)
        return;

    clip.chans.resize (static_cast<size_t> (maxChannels));
}

void applyGain (AudioClip& clip, float gain) noexcept
{
    if (gain == 1.0f)
        return;

    for (auto& channel : clip.chans)
        for (auto& s : channel)
            s *= gain;
}

void removeDcOffset (AudioClip& clip)
{
    const auto dc = static_cast<float> (clipDcOffset (clip));

    if (std::abs (dc) < 1.0e-7f)
        return;

    for (auto& channel : clip.chans)
        for (auto& s : channel)
            s -= dc;
}

void normalizePeak (AudioClip& clip, float targetPeak)
{
    const auto peak = clipPeak (clip);

    if (peak <= 0.0f)
        return;

    applyGain (clip, targetPeak / peak);
}

void matchLoudness (AudioClip& clip, float targetRms, float peakCeiling)
{
    if (clip.isEmpty() || targetRms <= 0.0f || peakCeiling <= 0.0f)
        return;

    const auto rms = clipRms (clip);

    if (rms <= 1.0e-9)
        return;

    applyGain (clip, static_cast<float> (static_cast<double> (targetRms) / rms));

    // A loud transient can push the peak over the ceiling after the RMS gain, so
    // trim the whole clip rather than clipping it.
    const auto peak = clipPeak (clip);

    if (peak > peakCeiling)
        applyGain (clip, peakCeiling / peak);
}

void fadeRangeIn (AudioClip& clip, int64_t start, int64_t frames)
{
    if (frames <= 0 || clip.isEmpty())
        return;

    const auto from = std::clamp<int64_t> (start, 0, clip.numFrames());
    const auto count = std::min (frames, clip.numFrames() - from);

    if (count <= 0)
        return;

    for (auto& channel : clip.chans)
    {
        for (int64_t i = 0; i < count; ++i)
        {
            const auto x = (static_cast<double> (i) + 0.5) / static_cast<double> (count);
            channel[static_cast<size_t> (from + i)] *= static_cast<float> (std::sin (x * 1.5707963267948966));
        }
    }
}

void fadeRangeOut (AudioClip& clip, int64_t start, int64_t frames)
{
    if (frames <= 0 || clip.isEmpty())
        return;

    const auto from = std::clamp<int64_t> (start, 0, clip.numFrames());
    const auto count = std::min (frames, clip.numFrames() - from);

    if (count <= 0)
        return;

    for (auto& channel : clip.chans)
    {
        for (int64_t i = 0; i < count; ++i)
        {
            const auto x = (static_cast<double> (i) + 0.5) / static_cast<double> (count);
            channel[static_cast<size_t> (from + i)] *= static_cast<float> (std::cos (x * 1.5707963267948966));
        }
    }
}

AudioClip extractRange (const AudioClip& clip, int64_t start, int64_t count)
{
    AudioClip out;
    out.sampleRate = clip.sampleRate;

    const auto frames = clip.numFrames();
    const auto channels = clip.numChannels();

    if (frames <= 0 || channels <= 0 || count <= 0)
        return out;

    const auto from = std::clamp<int64_t> (start, 0, frames);
    const auto to = std::clamp<int64_t> (start + count, from, frames);
    const auto len = to - from;

    out.chans.assign (static_cast<size_t> (channels), std::vector<float> (static_cast<size_t> (len), 0.0f));

    for (int ch = 0; ch < channels; ++ch)
        std::copy_n (clip.getRead (ch) + from, static_cast<size_t> (len), out.chans[static_cast<size_t> (ch)].begin());

    return out;
}

void fadeEdges (AudioClip& clip, int64_t fadeInFrames, int64_t fadeOutFrames)
{
    const auto frames = clip.numFrames();

    if (frames <= 0 || clip.numChannels() <= 0)
        return;

    const auto fadeIn = std::clamp<int64_t> (fadeInFrames, 0, frames / 2);
    const auto fadeOut = std::clamp<int64_t> (fadeOutFrames, 0, frames / 2);

    for (auto& channel : clip.chans)
    {
        for (int64_t i = 0; i < fadeIn; ++i)
        {
            // Equal-power (sin) ramp: keeps perceived level constant on overlaps.
            const auto x = (static_cast<double> (i) + 0.5) / static_cast<double> (fadeIn);
            channel[static_cast<size_t> (i)] *= static_cast<float> (std::sin (x * 1.5707963267948966));
        }

        for (int64_t i = 0; i < fadeOut; ++i)
        {
            // Distance from the end: 0.5 frames at the last sample -> gain ~0.
            const auto x = (static_cast<double> (i) + 0.5) / static_cast<double> (fadeOut);
            const auto idx = frames - 1 - i;
            channel[static_cast<size_t> (idx)] *= static_cast<float> (std::sin (x * 1.5707963267948966));
        }
    }
}

bool isSilent (const AudioClip& clip, float threshold) noexcept
{
    for (const auto& channel : clip.chans)
        for (const auto s : channel)
            if (std::abs (s) > threshold)
                return false;

    return true;
}

ContentBounds findContentBounds (const AudioClip& clip, float thresholdDb, double minSilenceMs)
{
    ContentBounds bounds { 0, clip.numFrames() };

    if (clip.isEmpty())
        return bounds;

    const auto peak = clipPeak (clip);

    if (peak <= 0.0f)
        return { 0, 0 };

    const auto threshold = peak * static_cast<float> (dbToGain (static_cast<double> (thresholdDb)));
    const auto frames = clip.numFrames();

    int64_t first = -1;
    int64_t last = -1;

    for (int64_t i = 0; i < frames; ++i)
    {
        float loudest = 0.0f;

        for (int ch = 0; ch < clip.numChannels(); ++ch)
            loudest = std::max (loudest, std::abs (clip.sample (ch, i)));

        if (loudest > threshold)
        {
            if (first < 0)
                first = i;

            last = i;
        }
    }

    if (first < 0)
        return { 0, 0 };

    // Keep a small pre-roll so transients are not clipped, and never eat into
    // a real silent gap longer than minSilenceMs.
    const auto guard = static_cast<int64_t> (std::llround (std::max (0.0, minSilenceMs) * 0.001 * clip.sampleRate));
    bounds.start = std::clamp<int64_t> (first - guard, 0, frames);
    bounds.end = std::clamp<int64_t> (last + 1 + guard, bounds.start, frames);
    return bounds;
}

AudioClip tileToLength (const AudioClip& source, int64_t frames, int64_t crossfadeFrames)
{
    if (frames <= 0 || source.isEmpty())
        return {};

    const auto srcFrames = source.numFrames();

    if (frames <= srcFrames)
        return extractRange (source, 0, frames);

    const auto channels = source.numChannels();
    const auto xfade = std::clamp<int64_t> (crossfadeFrames, 0, srcFrames / 2);
    const auto stride = srcFrames - xfade; // each repetition advances by this much

    if (stride <= 0)
        return extractRange (source, 0, frames);

    auto out = AudioClip::silent (channels, frames, source.sampleRate);

    const auto halfPi = 1.5707963267948966;
    int64_t offset = 0;

    for (int rep = 0; offset < frames; ++rep)
    {
        const bool hasPrevious = rep > 0;
        const bool hasNext = offset + stride < frames;

        for (int64_t i = 0; i < srcFrames; ++i)
        {
            const auto dstIndex = offset + i;

            if (dstIndex >= frames)
                break;

            double gain = 1.0;

            // Equal-power blend at both seams: sin^2 + cos^2 == 1, so tiled
            // material keeps a constant perceived level through the join.
            if (hasPrevious && i < xfade)
                gain *= std::sin (halfPi * (static_cast<double> (i) + 0.5) / static_cast<double> (xfade));

            if (hasNext && i >= stride)
                gain *= std::cos (halfPi * (static_cast<double> (i - stride) + 0.5) / static_cast<double> (xfade));

            for (int ch = 0; ch < channels; ++ch)
                out.getWrite (ch)[static_cast<size_t> (dstIndex)]
                    += static_cast<float> (gain) * source.getRead (ch)[static_cast<size_t> (i)];
        }

        offset += stride;
    }

    return out;
}

void resizeTo (AudioClip& clip, int64_t frames)
{
    if (frames < 0)
        frames = 0;

    for (auto& channel : clip.chans)
        channel.resize (static_cast<size_t> (frames), 0.0f);
}

} // namespace vortex