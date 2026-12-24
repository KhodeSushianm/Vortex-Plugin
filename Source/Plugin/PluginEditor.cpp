#include "Plugin/PluginEditor.h"

#include "Core/Arrangement.h"
#include "Core/LoopExporter.h"
#include "Core/TempoMath.h"
#include "Core/WavIo.h"

#include <algorithm>
#include <cmath>
#include <utility>

#ifndef VORTEX_VERSION
 #define VORTEX_VERSION "0.0.0-dev"
#endif

namespace
{
//==============================================================================
// Data helpers
//==============================================================================
juce::String arrowRight() { return juce::String::charToString (static_cast<juce::juce_wchar> (0x2192)); }

juce::String signedInt (int value)
{
    return (value > 0 ? "+" : "") + juce::String (value);
}

std::vector<float> computePeaks (const vortex::AudioClip& clip, int bins)
{
    std::vector<float> result;

    if (bins <= 0 || clip.isEmpty())
        return result;

    result.assign (static_cast<size_t> (bins), 0.0f);

    const auto frames = clip.numFrames();
    const auto channels = clip.numChannels();
    float maxValue = 0.0f;

    for (int b = 0; b < bins; ++b)
    {
        const auto start = frames * static_cast<int64_t> (b) / bins;
        const auto end = std::max (start + 1, frames * static_cast<int64_t> (b + 1) / bins);
        const auto step = std::max<int64_t> (1, (end - start) / 256);
        float peak = 0.0f;

        for (auto f = start; f < end; f += step)
        {
            for (int c = 0; c < channels; ++c)
            {
                const auto value = std::abs (clip.chans[static_cast<size_t> (c)][static_cast<size_t> (f)]);

                if (value > peak)
                    peak = value;
            }
        }

        result[static_cast<size_t> (b)] = peak;
        maxValue = std::max (maxValue, peak);
    }

    if (maxValue > 0.0f)
    {
        for (auto& value : result)
            value = std::min (1.0f, value / maxValue);
    }

    return result;
}

juce::String describeVariation (const vortex::arrangement::LoopVariation& variation)
{
    using vortex::arrangement::VariationStyle;

    switch (variation.spec.style)
    {
        case VariationStyle::Straight:
            return "Original render";

        case VariationStyle::Drop:
            return variation.focusSlice >= 0
                       ? "Silence at slice " + juce::String (variation.focusSlice + 1)
                       : "Breathing gap";

        case VariationStyle::Stutter:
            return variation.repeatCount > 0
                       ? "Repeat slice x" + juce::String (variation.repeatCount)
                       : "Repeated slice";

        case VariationStyle::Roll:
        {
            const auto count = variation.repeatCount > 0 ? variation.repeatCount : 4;
            return "Last slice x" + juce::String (count);
        }

        case VariationStyle::Reverse:
            return "Last bar reversed";

        case VariationStyle::HalfTime:
            return "Two bars into one";
    }

    return "Variation";
}

juce::String multiplySign() { return juce::String::charToString (static_cast<juce::juce_wchar> (0x00D7)); }

juce::String describeArrangement (const vortex::arrangement::IntelligentArrangement& arrangement)
{
    using vortex::arrangement::ArrangementKind;

    switch (arrangement.kind)
    {
        case ArrangementKind::FaithfulFlow:    return "Source bar order, clean joins";
        case ArrangementKind::EnergyArc:       return "Energy rises across four bars";
        case ArrangementKind::BrokenGroove:    return "Slices swap inside each bar";
        case ArrangementKind::BreakdownReturn: return "Sparse middle, full return";
    }

    return "Structural arrangement";
}

juce::String arrangementKindKey (vortex::arrangement::ArrangementKind kind)
{
    using vortex::arrangement::ArrangementKind;
    switch (kind)
    {
        case ArrangementKind::FaithfulFlow: return "FaithfulFlow";
        case ArrangementKind::EnergyArc: return "EnergyArc";
        case ArrangementKind::BrokenGroove: return "BrokenGroove";
        case ArrangementKind::BreakdownReturn: return "BreakdownReturn";
    }
    return "Arrangement";
}

juce::String describeChopEdit (const vortex::chops::ChopEdit& edit)
{
    if (edit.sliceIndex == vortex::chops::kEmptySlice)
        return "Empty";

    juce::StringArray parts;

    if (edit.reverse)
        parts.add ("Reverse");

    if (edit.pitchSemitones != 0)
        parts.add ("Pitch " + signedInt (edit.pitchSemitones) + " st");

    if (edit.repeat > 1)
        parts.add ("Repeat " + multiplySign() + juce::String (edit.repeat));

    if (edit.muted)
        parts.add ("Mute");

    return parts.isEmpty() ? juce::String ("Original") : parts.joinIntoString (" " + onyx::midDot() + " ");
}

std::vector<float> computeRangePeaks (const vortex::AudioClip& clip, int64_t startFrame, int64_t endFrame, int bins)
{
    std::vector<float> result;

    if (bins <= 0 || clip.isEmpty())
        return result;

    const auto frames = clip.numFrames();
    startFrame = juce::jlimit<int64_t> (0, frames, startFrame);
    endFrame = juce::jlimit<int64_t> (0, frames, endFrame);

    if (endFrame <= startFrame)
        return result;

    const auto span = endFrame - startFrame;

    result.assign (static_cast<size_t> (bins), 0.0f);
    const auto channels = clip.numChannels();
    float maxValue = 0.0f;

    for (int b = 0; b < bins; ++b)
    {
        const auto start = std::min (endFrame - 1, startFrame + span * static_cast<int64_t> (b) / bins);
        const auto end = std::min (endFrame, std::max (start + 1, startFrame + span * static_cast<int64_t> (b + 1) / bins));
        const auto step = std::max<int64_t> (1, (end - start) / 128);
        float peak = 0.0f;

        for (auto f = start; f < end; f += step)
        {
            for (int c = 0; c < channels; ++c)
            {
                const auto value = std::abs (clip.chans[static_cast<size_t> (c)][static_cast<size_t> (f)]);

                if (value > peak)
                    peak = value;
            }
        }

        result[static_cast<size_t> (b)] = peak;
        maxValue = std::max (maxValue, peak);
    }

    if (maxValue > 0.0f)
    {
        for (auto& value : result)
            value = std::min (1.0f, value / maxValue);
    }

    return result;
}

/** Clips whose audio thread ack never arrived during editor teardown (host not processing). */
std::vector<std::shared_ptr<const vortex::AudioClip>>& zombiePreviews()
{
    static auto* zombies = new std::vector<std::shared_ptr<const vortex::AudioClip>>();
    return *zombies;
}

//==============================================================================
// Small paint helpers
//==============================================================================
void drawVortexMark (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    constexpr float source = 24.0f;
    const float scale = area.getWidth() / source;
    const auto toArea = [&] (juce::Path path)
    {
        path.applyTransform (juce::AffineTransform::scale (scale).translated (area.getX(), area.getY()));
        return path;
    };

    const auto stroke = [&] (const juce::Path& path, float alpha, float thickness)
    {
        g.setColour (colour.withAlpha (alpha));
        g.strokePath (toArea (path), juce::PathStrokeType (thickness * scale, juce::PathStrokeType::curved,
                                                           juce::PathStrokeType::rounded));
    };

    {
        juce::Path outer;
        outer.addEllipse (12.0f - 9.2f, 12.0f - 9.2f, 18.4f, 18.4f);
        stroke (outer, 0.35f, 1.1f);
    }
    {
        juce::Path inner;
        inner.addEllipse (12.0f - 5.6f, 12.0f - 5.6f, 11.2f, 11.2f);
        stroke (inner, 0.60f, 1.1f);
    }
    {
        juce::Path cross;
        cross.startNewSubPath (12.0f, 2.8f);
        cross.lineTo (12.0f, 21.2f);
        cross.startNewSubPath (2.8f, 12.0f);
        cross.lineTo (21.2f, 12.0f);
        stroke (cross, 0.22f, 1.1f);
    }
    stroke (onyx::vortexMarkArcPath(), 0.80f, 1.1f);

    g.setColour (colour);
    const float dot = 1.7f * scale;
    g.fillEllipse (area.getX() + 12.0f * scale - dot, area.getY() + 12.0f * scale - dot, dot * 2.0f, dot * 2.0f);
}

void drawHudItem (juce::Graphics& g,
                  float x,
                  const juce::String& label,
                  const juce::String& value,
                  const juce::String& unit)
{
    const auto labelFont = onyx::uiFont (10.0f, true, 0.18f);
    const auto valueFont = onyx::uiFont (14.0f, true, 0.02f);
    const auto unitFont = onyx::uiFont (11.5f, false, 0.06f);
    const float valueW = onyx::textWidth (valueFont, value);
    const float unitW = unit.isEmpty() ? 0.0f : onyx::textWidth (unitFont, unit);

    g.setColour (onyx::faint.interpolatedWith (onyx::muted, 0.45f));
    g.setFont (labelFont);
    g.drawText (label.toUpperCase(), juce::Rectangle<float> (x, 10.0f, 100.0f, 11.0f),
                juce::Justification::centredLeft, false);

    g.setColour (onyx::text);
    g.setFont (valueFont);
    g.drawText (value, juce::Rectangle<float> (x, 21.0f, valueW + 4.0f, 18.0f),
                juce::Justification::centredLeft, false);

    if (unit.isNotEmpty())
    {
        g.setColour (onyx::muted);
        g.setFont (unitFont);
        g.drawText (unit.toUpperCase(),
                    juce::Rectangle<float> (x + valueW + 4.0f, 23.0f, unitW + 6.0f, 16.0f),
                    juce::Justification::centredLeft, false);
    }
}

float hudItemWidth (const juce::String& value, const juce::String& unit)
{
    const float valueW = onyx::textWidth (onyx::uiFont (14.0f, true, 0.02f), value);
    const float unitW = unit.isEmpty() ? 0.0f
                                       : onyx::textWidth (onyx::uiFont (11.5f, false, 0.06f), unit) + 4.0f;
    return std::max (44.0f, valueW + unitW);
}

std::uint32_t hashNoise (int x, int y, std::uint32_t seed)
{
    std::uint32_t n = static_cast<std::uint32_t> (x) * 374761393u
                    + static_cast<std::uint32_t> (y) * 668265263u
                    + seed;
    n = (n ^ (n >> 13)) * 1274126177u;
    return n ^ (n >> 16);
}
} // namespace

//==============================================================================
namespace m
{
// One design canvas in pixels. Every control and every paint call uses these
// numbers, so the layout has a single source of truth instead of duplicated
// literals.
inline constexpr float designW    = 980.0f;
inline constexpr float designH    = 680.0f;
inline constexpr float margin     = 24.0f;
inline constexpr float topBarH    = 52.0f;
inline constexpr float displayY   = 70.0f;
inline constexpr float displayW   = 588.0f;
inline constexpr float displayH   = 240.0f;
inline constexpr float mainRowY   = 326.0f;
inline constexpr float mainRowW   = 588.0f;
inline constexpr float mainRowH   = 56.0f;
inline constexpr float tabsTrackY = 398.0f;
inline constexpr float tabsTrackH = 28.0f;
inline constexpr float tabsTrackW = 197.0f;
inline constexpr float tabsY      = 401.0f;
inline constexpr float tilesY     = 442.0f;
inline constexpr int   tileW      = 188;
inline constexpr int   tileWide   = 288;
inline constexpr int   tileH      = 84;
inline constexpr int   tileGap    = 12;

// Chop pad: two rows of eight, forward on top and reversed below, like the
// RevChop pad. One page holds `padSlots` output slots.
inline constexpr int   padCols    = 8;
inline constexpr int   padSlots   = 8;
inline constexpr int   padX       = 24;
inline constexpr int   padW       = 932;
inline constexpr int   padGap     = 8;
inline constexpr int   padRowH    = 60;
inline constexpr int   padRow0Y   = 430;
inline constexpr int   padRow1Y   = 510;
inline constexpr float rightX     = 636.0f;
inline constexpr float rightW     = 320.0f;

// Bottom strip: fade / pitch knobs on the left, the big mix knob in the
// middle, output on the right, plus the export tile and the renders button.
inline constexpr float footerTop  = 578.0f;
inline constexpr float footerH    = 102.0f;
inline constexpr float stripKnobY = 582.0f;
inline constexpr int   stripKnobW = 96;

inline juce::String formatBpm (double bpm)
{
    auto text = juce::String (bpm, 1);

    if (text.endsWith (".0"))
        text = text.dropLastCharacters (2);

    return text;
}
} // namespace m

//==============================================================================
/** Hosts every control on the fixed design canvas. The editor scales this one
    component when the window grows or shrinks, so the whole UI keeps its
    proportions and nothing has to know about the current window size. */
class VortexSurface final : public juce::Component
{
public:
    explicit VortexSurface (VortexAudioProcessorEditor& owner) : editor (owner) {}

    void resized() override { editor.layoutSurface(); }

private:
    VortexAudioProcessorEditor& editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexSurface)
};

//==============================================================================
/** Cached procedural Onyx backdrop: the static surface (brushed hatch, dot
    grid, film grain, vignette) is baked once into an opaque RGB image and only
    re-blitted on resize. A single component re-composites that image with a
    light ambient pass, so animating the background never rebuilds the surface
    from scratch. The ambient clock runs at a modest rate and stops completely
    when the window is hidden. */
class VortexBackdrop final : public juce::Component,
                             private juce::Timer
{
public:
    VortexBackdrop()
    {
        setInterceptsMouseClicks (false, false);
        setOpaque (true);
    }

    void resized() override
    {
        texture = {};
        buildTexture();
        updateAnimation();
    }

    void visibilityChanged() override { updateAnimation(); }
    void parentHierarchyChanged() override { updateAnimation(); }

    /** Stops the ambient clock and leaves a still surface when motion is reduced. */
    void setReduceMotion (bool shouldReduce)
    {
        if (reduceMotion == shouldReduce)
            return;

        reduceMotion = shouldReduce;
        updateAnimation();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.drawImageAt (texture, 0, 0);
        paintAmbient (g);
    }

private:
    void updateAnimation()
    {
        if (! reduceMotion && isVisible() && isShowing())
        {
            if (! isTimerRunning())
            {
                lastTickMs = juce::Time::getMillisecondCounterHiRes();
                // The ambient drift is extremely slow, so 15 Hz still reads as
                // smooth and costs less than the old 20/24 Hz clocks.
                startTimerHz (15);
            }
        }
        else
        {
            stopTimer();
        }
    }

    void timerCallback() override
    {
        if (reduceMotion)
            return;

        ambientTime += onyx::tickSeconds (lastTickMs);

        if (ambientTime > 7200.0f)
            ambientTime -= 7200.0f;

        repaint();
    }

    void buildTexture()
    {
        const int w = std::max (1, getWidth());
        const int h = std::max (1, getHeight());
        // Opaque surface: RGB (no alpha channel) uses ~25% less memory than ARGB.
        texture = juce::Image (juce::Image::RGB, w, h, false);

        {
            juce::Graphics g (texture);

            juce::ColourGradient wash (onyx::bg1, 0.0f, 0.0f, onyx::bg2, 0.0f, static_cast<float> (h), false);
            wash.addColour (0.58, onyx::bg0);
            g.setGradientFill (wash);
            g.fillRect (0, 0, w, h);

            // Broad cool steel pools give the surface depth before the grain.
            {
                const auto poolA = juce::Colour::fromRGB (62, 72, 88);
                const auto poolB = juce::Colour::fromRGB (40, 46, 58);
                juce::ColourGradient a (poolA.withAlpha (0.16f), w * 0.18f, h * 0.06f,
                                        poolA.withAlpha (0.0f), w * 0.18f + h * 0.62f, h * 0.06f, true);
                g.setGradientFill (a);
                g.fillRect (0.0f, 0.0f, static_cast<float> (w), static_cast<float> (h) * 0.72f);

                juce::ColourGradient b (poolB.withAlpha (0.16f), w * 0.88f, h * 0.92f,
                                        poolB.withAlpha (0.0f), w * 0.88f - h * 0.58f, h * 0.92f, true);
                g.setGradientFill (b);
                g.fillRect (0.0f, static_cast<float> (h) * 0.34f, static_cast<float> (w), static_cast<float> (h) * 0.66f);
            }

            // Diagonal brushed hatch (two crossing families of hairline etch).
            {
                for (int i = -h, index = 0; i < w + h; i += 8, ++index)
                {
                    const auto n = hashNoise (index, 3, 0x9E3779B9u);
                    const float alpha = 0.008f + 0.014f * static_cast<float> (n & 0xFFu) / 255.0f;
                    g.setColour (juce::Colours::white.withAlpha (alpha));
                    g.drawLine (static_cast<float> (i), 0.0f,
                                static_cast<float> (i) + static_cast<float> (h) * 0.58f, static_cast<float> (h), 1.0f);
                }

                for (int i = -h, index = 0; i < w + h; i += 19, ++index)
                {
                    const auto n = hashNoise (index, 11, 0x85EBCA6Bu);
                    const float alpha = 0.006f + 0.010f * static_cast<float> (n & 0xFFu) / 255.0f;
                    g.setColour (juce::Colours::black.withAlpha (alpha));
                    g.drawLine (static_cast<float> (i), static_cast<float> (h),
                                static_cast<float> (i) + static_cast<float> (h) * 0.58f, 0.0f, 1.0f);
                }
            }

            // Fine horizontal brushed streaks.
            for (int y = 0; y < h; y += 3)
            {
                const auto n = hashNoise (y, 7, 0xC2B2AE35u);
                const float alpha = static_cast<float> (n & 0xFFu) / 255.0f * 0.022f;
                g.setColour ((n & 0x100u) != 0 ? juce::Colours::white.withAlpha (alpha)
                                                : juce::Colours::black.withAlpha (alpha * 1.4f));
                g.fillRect (0, y, w, 1);
            }

            // Engraved micro-dot grid.
            {
                constexpr int step = 28;
                for (int y = 14, row = 0; y < h; y += step, ++row)
                {
                    for (int x = 14 + (row & 1) * (step / 2), col = 0; x < w; x += step, ++col)
                    {
                        const auto n = hashNoise (col, row, 0x27D4EB2Fu);
                        const float alpha = 0.018f + 0.026f * static_cast<float> (n & 0xFFu) / 255.0f;
                        g.setColour (juce::Colours::white.withAlpha (alpha));
                        g.fillEllipse (static_cast<float> (x), static_cast<float> (y), 1.4f, 1.4f);
                    }
                }
            }

            // Vignette: darken the outer frame so the centre reads as lit.
            {
                const float cx = static_cast<float> (w) * 0.5f;
                const float cy = static_cast<float> (h) * 0.44f;
                const float radius = std::sqrt (static_cast<float> (w * w + h * h)) * 0.62f;
                juce::ColourGradient vignette (juce::Colours::black.withAlpha (0.0f), cx, cy,
                                               juce::Colours::black.withAlpha (0.44f), cx + radius, cy, true);
                g.setGradientFill (vignette);
                g.fillRect (0, 0, w, h);
            }

            // Faint top gloss + top edge highlight.
            {
                juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.030f), 0.0f, 0.0f,
                                            juce::Colours::white.withAlpha (0.0f), 0.0f, static_cast<float> (h) * 0.22f, false);
                g.setGradientFill (sheen);
                g.fillRect (0.0f, 0.0f, static_cast<float> (w), static_cast<float> (h) * 0.22f);
            }
        }

        // Per-pixel film grain, baked once into the cached texture.
        {
            juce::Image::BitmapData data (texture, juce::Image::BitmapData::readWrite);

            for (int y = 0; y < h; ++y)
            {
                auto* line = data.data + y * data.lineStride;

                for (int x = 0; x < w; ++x)
                {
                    auto* px = line + x * data.pixelStride;
                    const auto n = hashNoise (x, y, 0x165667B1u);
                    const int delta = static_cast<int> (n & 0x0Fu) - 6;

                    for (int channel = 0; channel < 3; ++channel)
                        px[channel] = static_cast<std::uint8_t> (juce::jlimit (0, 255, static_cast<int> (px[channel]) + delta));
                }
            }
        }
    }

    void paintAmbient (juce::Graphics& g) const
    {
        const float w = static_cast<float> (getWidth());
        const float h = static_cast<float> (getHeight());
        const float t = ambientTime;

        auto drawGlow = [&g] (float cx, float cy, float radius, juce::Colour colour, float alpha)
        {
            juce::ColourGradient glow (colour.withAlpha (alpha), cx, cy, colour.withAlpha (0.0f), cx + radius, cy, true);
            g.setGradientFill (glow);
            g.fillRect (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
        };

        // Two slow counter-drifting light pools.
        drawGlow (w * 0.26f + std::sin (t * 0.17f) * w * 0.05f,
                  h * 0.16f + std::cos (t * 0.13f) * h * 0.04f,
                  h * 0.62f, juce::Colour::fromRGB (205, 216, 235), 0.050f);

        drawGlow (w * 0.80f + std::cos (t * 0.12f + 1.4f) * w * 0.045f,
                  h * 0.72f + std::sin (t * 0.15f + 0.6f) * h * 0.045f,
                  h * 0.54f, juce::Colour::fromRGB (150, 162, 182), 0.038f);

        // A very slow sheen band sweeping diagonally. Drawn as a slim diagonal
        // band rather than a full-window gradient so far fewer pixels are
        // rasterised every frame.
        {
            const float phase = std::fmod (t * 0.035f, 1.0f);
            const float bandW = w * 0.34f;
            const float centre = -bandW + phase * (w + bandW);
            const juce::ColourGradient sweep (juce::Colours::white.withAlpha (0.0f), centre - bandW * 0.5f, 0.0f,
                                              juce::Colours::white.withAlpha (0.028f), centre, h * 0.45f, false);
            g.setGradientFill (sweep);
            g.fillRect (centre - bandW * 0.5f, 0.0f, bandW, h);
        }

        // A modest handful of slow dust motes.
        constexpr int moteCount = 18;
        for (int i = 0; i < moteCount; ++i)
        {
            const auto n1 = hashNoise (i, 1, 0xA511E9B3u);
            const auto n2 = hashNoise (i, 2, 0x63D83595u);
            const float fx = static_cast<float> (n1 & 0xFFFFu) / 65535.0f;
            const float fy = static_cast<float> (n2 & 0xFFFFu) / 65535.0f;
            const float phase = fx * 6.2831853f + fy * 4.0f;
            const float drift = std::fmod (t * (0.008f + fy * 0.010f), 1.0f);
            const float x = fx * w + std::sin (t * 0.21f + phase) * 10.0f;
            const float y = std::fmod (fy + drift, 1.0f) * h + std::cos (t * 0.17f + phase) * 8.0f;
            const float twinkle = 0.35f + 0.65f * (0.5f + 0.5f * std::sin (t * (0.6f + fx * 0.8f) + phase));
            const float size = 1.0f + fy * 1.4f;
            g.setColour (onyx::silver.withAlpha (0.10f * twinkle));
            g.fillEllipse (x, y, size, size);
        }
    }

    juce::Image texture;
    float ambientTime = 0.0f;
    double lastTickMs = 0.0;
    bool reduceMotion = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexBackdrop)
};

//==============================================================================
/** Transparent layer that paints every piece of chrome above the backdrop and
    below the interactive controls. */
class VortexChromeLayer final : public juce::Component
{
public:
    explicit VortexChromeLayer (VortexAudioProcessorEditor& owner) : editor (owner)
    {
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override
    {
        editor.paintChrome (g);
    }

private:
    VortexAudioProcessorEditor& editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VortexChromeLayer)
};

//==============================================================================
/** Runs the offline engine without touching the message thread. */
class VortexEngineJob final : public juce::Thread
{
public:
    using Callback = std::function<void (vortex::engine::EngineResult, bool wasRender)>;
    using StatusCallback = std::function<void (const juce::String&)>;

    VortexEngineJob (vortex::engine::OfflineEngine& engineToUse,
                     vortex::engine::EngineRequest requestToRun,
                     bool renderOnly,
                     std::shared_ptr<const vortex::AudioClip> cachedSource,
                     vortex::analysis::AnalysisResult cachedAnalysis,
                     std::atomic<float>& progressRef,
                     StatusCallback statusCallback,
                     Callback callback)
        : juce::Thread ("Vortex engine job"),
          engine (engineToUse),
          request (std::move (requestToRun)),
          source (std::move (cachedSource)),
          analysis (std::move (cachedAnalysis)),
          isRender (renderOnly),
          progress (progressRef),
          onStatus (std::move (statusCallback)),
          onFinished (std::move (callback))
    {
    }

    /** Asks the worker to stop; polled inside decode/render stages too. */
    void requestCancel()
    {
        cancelRequested.store (true);
        signalThreadShouldExit();
    }

    void run() override
    {
        auto reportProgress = [this] (vortex::engine::EngineStage stage, float value, const std::string& message)
        {
            progress.store (value);

            if (onStatus != nullptr)
                onStatus (juce::String (vortex::engine::toString (stage)) + "  " + onyx::midDot() + "  " + juce::String (message));
        };

        vortex::engine::EngineResult result;

        if (isRender)
        {
            result.source = source;
            result.analysis = analysis;
            result.sourceName = request.inputPath;
            result.decodeMs = 0.0;
            result.analysisMs = 0.0;

            std::string error;
            if (source == nullptr)
            {
                result.ok = false;
                result.error = "no analysed source to render";
            }
            else
            {
                result.ok = engine.renderFromAnalysis (*source, analysis, request, result.plan,
                                                       result.loopAudio, result.warnings, &error,
                                                       reportProgress, &result.variations, &cancelRequested,
                                                       &result.arrangements, &result.arrangementAudio);
            }

            if (! result.ok)
                result.error = error;
        }
        else
        {
            result = engine.loadAndAnalyze (request, reportProgress);
        }

        if (threadShouldExit() || cancelRequested.load())
            return;

        auto callback = onFinished;
        const auto wasRender = isRender;

        juce::MessageManager::callAsync ([callback, result, wasRender]() mutable
        {
            if (callback != nullptr)
                callback (std::move (result), wasRender);
        });
    }

private:
    vortex::engine::OfflineEngine& engine;
    vortex::engine::EngineRequest request;
    std::shared_ptr<const vortex::AudioClip> source;
    vortex::analysis::AnalysisResult analysis;
    bool isRender = false;
    std::atomic<float>& progress;
    std::atomic<bool> cancelRequested { false };
    StatusCallback onStatus;
    Callback onFinished;
};

//==============================================================================
/** Renders the edited chops (including Rubber Band pitch shifts) off the UI thread. */
class VortexChopsJob final : public juce::Thread
{
public:
    using Callback = std::function<void (vortex::AudioClip, const juce::String&)>;

    VortexChopsJob (vortex::AudioClip loopToUse,
                    vortex::loop::LoopPlan planToUse,
                    std::vector<vortex::chops::ChopEdit> editsToUse,
                    vortex::fx::FxChain chainToUse,
                    vortex::fx::FxMasterSettings masterToUse,
                    double fadeMsToUse,
                    vortex::IStretcher& stretcherToUse,
                    Callback callback)
        : juce::Thread ("Vortex chops job"),
          loop (std::move (loopToUse)),
          plan (std::move (planToUse)),
          edits (std::move (editsToUse)),
          chain (std::move (chainToUse)),
          master (masterToUse),
          fadeMs (fadeMsToUse),
          stretcher (stretcherToUse),
          onFinished (std::move (callback))
    {
    }

    ~VortexChopsJob() override
    {
        requestCancel();
        stopThread (-1);
    }

    void requestCancel()
    {
        cancelRequested.store (true);
        signalThreadShouldExit();
    }

    void run() override
    {
        vortex::chops::ChopsRequest request;
        request.edits = edits;
        request.spliceFadeMs = fadeMs;

        vortex::AudioClip rendered;
        std::string error;
        bool ok = vortex::chops::renderChops (loop, plan, request, stretcher, rendered, &error,
                                              &cancelRequested);

        // The rack and its master controls run on the assembled loop, so the
        // effects hear the pad exactly as it will be exported.
        if (ok)
        {
            vortex::AudioClip processed;
            std::string fxError;

            if (! vortex::fx::processRack (rendered, chain, plan.targetBpm, master,
                                           processed, &fxError, &cancelRequested))
                error = fxError;
            else
                rendered = std::move (processed);

            ok = error.empty();
        }

        if (threadShouldExit() || cancelRequested.load())
            return;

        auto callback = onFinished;
        const auto errorText = ok ? juce::String() : juce::String (error.empty() ? "chop render failed" : error);

        juce::MessageManager::callAsync ([callback, rendered = std::move (rendered), errorText]() mutable
        {
            if (callback != nullptr)
                callback (std::move (rendered), errorText);
        });
    }

private:
    vortex::AudioClip loop;
    vortex::loop::LoopPlan plan;
    std::vector<vortex::chops::ChopEdit> edits;
    vortex::fx::FxChain chain;
    vortex::fx::FxMasterSettings master;
    double fadeMs = 3.0;
    vortex::IStretcher& stretcher;
    std::atomic<bool> cancelRequested { false };
    Callback onFinished;
};

//==============================================================================
// Preset browser overlay
//==============================================================================
VortexPresetBrowser::VortexPresetBrowser()
{
    setWantsKeyboardFocus (true);

    auto wire = [this] (VortexGhostButton& button, std::function<void()> onClick)
    {
        button.setSegment (true);
        button.onClick = std::move (onClick);
        addAndMakeVisible (button);
    };

    closeButton.setSegment (false);
    closeButton.onClick = [this]
    {
        close();

        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible (closeButton);

    wire (scopeChopsButton, [this] { switchScope (Scope::Chops); });
    wire (scopeFxButton, [this] { switchScope (Scope::Fx); });
    wire (moreButton, [this] { switchTab (Tab::More); });
    wire (favouritesButton, [this] { switchTab (Tab::Favourites); });
    wire (overwriteTabButton, [this] { switchTab (Tab::Overwrite); });
    wire (addButton, [this]
    {
        if (onAdd != nullptr)
            onAdd (nameEditor.getText().trim());
    });
    wire (overwriteButton, [this]
    {
        if (onOverwrite != nullptr)
            onOverwrite (nameEditor.getText().trim());
    });
    wire (deleteButton, [this]
    {
        if (onDelete != nullptr)
            onDelete();
    });
    wire (loadButton, [this]
    {
        if (onLoad != nullptr)
            onLoad();
    });

    for (auto* button : { &scopeChopsButton, &scopeFxButton, &moreButton, &favouritesButton,
                          &overwriteTabButton, &addButton, &overwriteButton, &deleteButton, &loadButton })
        button->setPill (false);

    nameEditor.setMultiLine (false);
    nameEditor.setReturnKeyStartsNewLine (false);
    nameEditor.setSelectAllWhenFocused (true);
    nameEditor.setInputRestrictions (40);
    nameEditor.setFont (onyx::uiFont (11.0f, true, 0.04f));
    nameEditor.setIndents (8, 4);
    nameEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour::fromRGB (17, 19, 23));
    nameEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour::fromRGB (41, 45, 53));
    nameEditor.setColour (juce::TextEditor::focusedOutlineColourId, onyx::white.withAlpha (0.60f));
    nameEditor.setColour (juce::TextEditor::textColourId, onyx::text);
    nameEditor.setColour (juce::TextEditor::highlightColourId, onyx::white.withAlpha (0.18f));
    nameEditor.setColour (juce::TextEditor::highlightedTextColourId, onyx::white);
    nameEditor.setTextToShowWhenEmpty ("Preset name", onyx::ghost);
    nameEditor.onReturnKey = [this]
    {
        if (tab == Tab::Overwrite && getSelectedRow() != nullptr && getSelectedRow()->user)
        {
            if (onOverwrite != nullptr)
                onOverwrite (nameEditor.getText().trim());
        }
        else if (onAdd != nullptr)
        {
            onAdd (nameEditor.getText().trim());
        }
    };
    nameEditor.onEscapeKey = [this]
    {
        nameEditor.giveAwayKeyboardFocus();
        close();

        if (onClose != nullptr)
            onClose();
    };
    addAndMakeVisible (nameEditor);

    clearNotice();
    updateActionState();
}

juce::Rectangle<int> VortexPresetBrowser::rowsArea() const
{
    return { 24, 140, 712, 270 };
}

int VortexPresetBrowser::rowAt (juce::Point<int> position) const
{
    const auto area = rowsArea();

    if (! area.contains (position))
        return -1;

    const int visibleIndex = (position.y - area.getY()) / (rowHeight + rowGap);

    if (visibleIndex < 0 || visibleIndex >= visibleRows)
        return -1;

    const int rowTop = area.getY() + visibleIndex * (rowHeight + rowGap);

    if (position.y >= rowTop + rowHeight)
        return -1;

    const int index = scroll + visibleIndex;
    return index >= 0 && index < static_cast<int> (rows.size()) ? index : -1;
}

bool VortexPresetBrowser::starAt (juce::Point<int> position) const
{
    const int visibleIndex = (position.y - rowsArea().getY()) / (rowHeight + rowGap);
    const int rowTop = rowsArea().getY() + visibleIndex * (rowHeight + rowGap);
    const juce::Rectangle<int> starRect (rowsArea().getRight() - 44, rowTop, 44, rowHeight);
    return starRect.contains (position);
}

juce::String VortexPresetBrowser::suggestedName() const
{
    return scope == Scope::Fx ? juce::String ("My FX Rack") : juce::String ("My Chop Pad");
}

void VortexPresetBrowser::open (Scope newScope)
{
    scope = newScope;
    tab = Tab::More;
    selected = -1;
    hover = -1;
    scroll = 0;
    clearNotice();
    updateActionState();
    nameEditor.setText (suggestedName(), false);
    refresh();
    setVisible (true);
    toFront (false);
    repaint();
}

void VortexPresetBrowser::close()
{
    setVisible (false);
    selected = -1;
    hover = -1;
}

void VortexPresetBrowser::setRows (std::vector<Row> newRows)
{
    rows = std::move (newRows);

    if (selected >= static_cast<int> (rows.size()))
        selected = static_cast<int> (rows.size()) - 1;

    const int maxScroll = std::max (0, static_cast<int> (rows.size()) - visibleRows);
    scroll = juce::jlimit (0, maxScroll, scroll);
    updateActionState();
    repaint();
}

void VortexPresetBrowser::setNotice (const juce::String& text, bool warning)
{
    notice = text;
    noticeWarning = warning;
    repaint();
}

void VortexPresetBrowser::clearNotice()
{
    notice.clear();
    noticeWarning = false;
    repaint();
}

const VortexPresetBrowser::Row* VortexPresetBrowser::getSelectedRow() const
{
    if (selected < 0 || selected >= static_cast<int> (rows.size()))
        return nullptr;

    return &rows[static_cast<size_t> (selected)];
}

void VortexPresetBrowser::refresh()
{
    if (onRefresh != nullptr)
        onRefresh();
}

void VortexPresetBrowser::switchScope (Scope newScope)
{
    if (scope == newScope)
        return;

    scope = newScope;
    selected = -1;
    hover = -1;
    scroll = 0;
    clearNotice();
    updateActionState();
    nameEditor.setText (suggestedName(), false);
    refresh();
}

void VortexPresetBrowser::switchTab (Tab newTab)
{
    if (tab == newTab)
        return;

    tab = newTab;
    selected = -1;
    hover = -1;
    scroll = 0;
    clearNotice();
    updateActionState();
    refresh();
}

void VortexPresetBrowser::updateActionState()
{
    scopeChopsButton.setSelected (scope == Scope::Chops);
    scopeFxButton.setSelected (scope == Scope::Fx);
    moreButton.setSelected (tab == Tab::More);
    favouritesButton.setSelected (tab == Tab::Favourites);
    overwriteTabButton.setSelected (tab == Tab::Overwrite);

    const auto* selectedRow = getSelectedRow();
    loadButton.setEnabled (selectedRow != nullptr);
    deleteButton.setEnabled (selectedRow != nullptr && selectedRow->user);
    overwriteButton.setEnabled (selectedRow != nullptr && selectedRow->user);
    addButton.setEnabled (true);
}

void VortexPresetBrowser::resized()
{
    closeButton.setBounds (VortexGhostButton::layoutBounds ({ 660, 12, 76, 26 }));
    scopeChopsButton.setBounds (VortexGhostButton::layoutBounds ({ 24, 56, 150, 26 }));
    scopeFxButton.setBounds (VortexGhostButton::layoutBounds ({ 178, 56, 130, 26 }));
    moreButton.setBounds (VortexGhostButton::layoutBounds ({ 24, 96, 120, 26 }));
    favouritesButton.setBounds (VortexGhostButton::layoutBounds ({ 148, 96, 140, 26 }));
    overwriteTabButton.setBounds (VortexGhostButton::layoutBounds ({ 292, 96, 140, 26 }));

    nameEditor.setBounds (24, 436, 236, 28);
    addButton.setBounds (VortexGhostButton::layoutBounds ({ 268, 436, 72, 28 }));
    overwriteButton.setBounds (VortexGhostButton::layoutBounds ({ 348, 436, 108, 28 }));
    deleteButton.setBounds (VortexGhostButton::layoutBounds ({ 464, 436, 86, 28 }));
    loadButton.setBounds (VortexGhostButton::layoutBounds ({ 558, 436, 88, 28 }));
}

void VortexPresetBrowser::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    // Soft shadow + Onyx panel.
    for (int i = 4; i >= 1; --i)
    {
        const float fi = static_cast<float> (i);
        g.setColour (juce::Colours::black.withAlpha (0.08f));
        g.fillRoundedRectangle (bounds.translated (0.0f, fi * 2.0f).expanded (fi * 1.4f), 16.0f + fi);
    }

    const juce::ColourGradient panel (juce::Colour::fromRGB (18, 20, 25), bounds.getX(), bounds.getY(),
                                      juce::Colour::fromRGB (10, 11, 14), bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill (panel);
    g.fillRoundedRectangle (bounds, 16.0f);

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (bounds, 16.0f);
        g.reduceClipRegion (clip);
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (bounds.withHeight (1.0f));
    }

    g.setColour (juce::Colour::fromRGB (42, 46, 54));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, 1.0f);

    // Recessed tracks behind the segmented switches.
    auto drawTrack = [&g] (juce::Rectangle<float> track)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (track.translated (0.0f, 1.0f), track.getHeight() * 0.5f);
        g.setColour (juce::Colour::fromRGB (8, 9, 11));
        g.fillRoundedRectangle (track, track.getHeight() * 0.5f);
        g.setColour (juce::Colour::fromRGB (30, 33, 39));
        g.drawRoundedRectangle (track.reduced (0.5f), track.getHeight() * 0.5f, 1.0f);
    };

    drawTrack ({ 20.0f, 52.0f, 294.0f, 34.0f });
    drawTrack ({ 20.0f, 92.0f, 418.0f, 34.0f });

    // Header.
    const auto titleFont = onyx::uiFont (14.0f, true, 0.22f);
    g.setColour (onyx::text);
    g.setFont (titleFont);
    g.drawText ("PRESET BROWSER", juce::Rectangle<float> (24.0f, 14.0f, 300.0f, 20.0f),
                juce::Justification::centredLeft, false);

    const auto subFont = onyx::bodyFont (10.0f, false, 0.02f);
    g.setColour (onyx::faint);
    g.setFont (subFont);
    g.drawText (scope == Scope::Fx ? "Effect rack presets" : "Chop pad presets",
                juce::Rectangle<float> (24.0f, 32.0f, 300.0f, 14.0f),
                juce::Justification::centredLeft, false);

    const auto hintFont = onyx::uiFont (9.0f, true, 0.14f);
    g.setColour (onyx::ghost);
    g.setFont (hintFont);
    g.drawText (juce::String ("SELECT A PRESET  ") + onyx::midDot() + "  LOAD OR DOUBLE-CLICK TO APPLY",
                juce::Rectangle<float> (322.0f, 18.0f, 320.0f, 18.0f),
                juce::Justification::centredRight, false);

    // Rows panel.
    const auto area = rowsArea().toFloat();
    g.setColour (juce::Colour::fromRGB (8, 9, 11));
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (juce::Colour::fromRGB (30, 33, 39));
    g.drawRoundedRectangle (area.reduced (0.5f), 10.0f, 1.0f);

    if (rows.empty())
    {
        const auto emptyFont = onyx::bodyFont (11.5f, false, 0.02f);
        juce::String message;

        if (tab == Tab::Favourites)
            message = juce::String ("No favourites yet ") + onyx::midDot()
                      + " click the heart on any preset to keep it here.";
        else if (tab == Tab::Overwrite)
            message = juce::String ("No saved presets yet ") + onyx::midDot()
                      + " type a name below and press Add.";
        else
            message = "No presets available.";

        g.setColour (onyx::muted);
        g.setFont (emptyFont);
        g.drawText (message, area, juce::Justification::centred, true);
    }
    else
    {
        const auto nameFont = onyx::uiFont (12.0f, true, 0.04f);
        const auto descFont = onyx::uiFont (9.5f, true, 0.10f);
        const auto maxScroll = std::max (0, static_cast<int> (rows.size()) - visibleRows);

        for (int visibleIndex = 0; visibleIndex < visibleRows; ++visibleIndex)
        {
            const int index = scroll + visibleIndex;

            if (index < 0 || index >= static_cast<int> (rows.size()))
                break;

            const auto& row = rows[static_cast<size_t> (index)];
            const int rowTop = rowsArea().getY() + visibleIndex * (rowHeight + rowGap);
            const juce::Rectangle<float> rowBounds (28.0f, static_cast<float> (rowTop),
                                                    704.0f, static_cast<float> (rowHeight));
            const bool isSelected = index == selected;
            const bool isHover = index == hover;

            g.setColour (juce::Colour::fromRGB (20, 22, 27)
                             .interpolatedWith (juce::Colour::fromRGB (28, 31, 38), isHover ? 0.65f : 0.0f)
                             .interpolatedWith (juce::Colour::fromRGB (34, 38, 46), isSelected ? 1.0f : 0.0f));
            g.fillRoundedRectangle (rowBounds, 8.0f);

            g.setColour (isSelected ? onyx::white.withAlpha (0.30f)
                                    : juce::Colour::fromRGB (32, 35, 42)
                                          .interpolatedWith (juce::Colour::fromRGB (48, 53, 62), isHover ? 1.0f : 0.0f));
            g.drawRoundedRectangle (rowBounds.reduced (0.5f), 8.0f, 1.0f);

            if (row.user)
            {
                const juce::Rectangle<float> pill (rowBounds.getX() + 12.0f, rowBounds.getY() + 8.0f, 36.0f, 16.0f);
                g.setColour (onyx::white.withAlpha (0.08f));
                g.fillRoundedRectangle (pill, 8.0f);
                g.setColour (onyx::silver);
                g.setFont (onyx::uiFont (7.5f, true, 0.12f));
                g.drawText ("USER", pill, juce::Justification::centred, false);
            }

            const float nameX = rowBounds.getX() + (row.user ? 56.0f : 14.0f);
            const float nameW = 300.0f - (row.user ? 42.0f : 0.0f);
            g.setColour (isSelected ? onyx::white : onyx::text);
            g.setFont (nameFont);
            g.drawText (onyx::ellipsize (nameFont, row.name, nameW),
                        juce::Rectangle<float> (nameX, rowBounds.getY() + 6.0f, nameW, 20.0f),
                        juce::Justification::centredLeft, false);

            if (row.description.isNotEmpty())
            {
                g.setColour (onyx::faint);
                g.setFont (descFont);
                g.drawText (onyx::ellipsize (descFont, row.description.toUpperCase(), 310.0f),
                            juce::Rectangle<float> (rowBounds.getX() + 340.0f, rowBounds.getY() + 8.0f, 310.0f, 16.0f),
                            juce::Justification::centredRight, false);
            }

            // Heart / favourite toggle.
            {
                const float cx = rowBounds.getRight() - 22.0f;
                const float cy = rowBounds.getCentreY() - 1.0f;
                juce::Path heart;
                heart.startNewSubPath (cx, cy + 5.0f);
                heart.cubicTo (cx - 8.0f, cy - 1.0f, cx - 5.0f, cy - 7.0f, cx, cy - 3.0f);
                heart.cubicTo (cx + 5.0f, cy - 7.0f, cx + 8.0f, cy - 1.0f, cx, cy + 5.0f);
                heart.closeSubPath();

                if (row.favourite)
                {
                    g.setColour (onyx::white);
                    g.fillPath (heart);
                }
                else
                {
                    g.setColour (onyx::ghost.withAlpha (isHover ? 0.95f : 0.65f));
                    g.strokePath (heart, juce::PathStrokeType (1.2f));
                }
            }
        }

        // Slim scroll indicator when the list overflows.
        if (maxScroll > 0)
        {
            const float trackX = area.getRight() - 5.0f;
            const float trackH = area.getHeight() - 16.0f;
            const float thumbH = std::max (18.0f, trackH * static_cast<float> (visibleRows)
                                                     / static_cast<float> (rows.size()));
            const float thumbY = area.getY() + 8.0f
                                 + (trackH - thumbH) * static_cast<float> (scroll) / static_cast<float> (maxScroll);
            g.setColour (juce::Colour::fromRGB (34, 38, 45));
            g.fillRoundedRectangle (trackX, area.getY() + 8.0f, 2.0f, trackH, 1.0f);
            g.setColour (onyx::ghost);
            g.fillRoundedRectangle (trackX, thumbY, 2.0f, thumbH, 1.0f);
        }
    }

    // Notice line.
    if (notice.isNotEmpty())
    {
        g.setColour (noticeWarning ? onyx::err : onyx::silver);
        g.setFont (onyx::bodyFont (10.5f, false, 0.01f));
        g.drawText (onyx::ellipsize (onyx::bodyFont (10.5f, false, 0.01f), notice, 712.0f),
                    juce::Rectangle<float> (24.0f, 414.0f, 712.0f, 18.0f),
                    juce::Justification::centredLeft, false);
    }
    else
    {
        g.setColour (onyx::ghost);
        g.setFont (onyx::uiFont (9.5f, true, 0.10f));
        const juce::String hint = tab == Tab::Overwrite
                                      ? "SELECT A SAVED PRESET TO OVERWRITE OR DELETE IT WITH THE CURRENT STATE"
                                      : "NAME THE CURRENT STATE AND PRESS ADD TO SAVE A USER PRESET";
        g.drawText (hint, juce::Rectangle<float> (24.0f, 414.0f, 712.0f, 18.0f),
                    juce::Justification::centredLeft, false);
    }

    // Track behind the bottom action buttons.
    g.setColour (juce::Colour::fromRGB (42, 46, 54));
    g.setFont (onyx::uiFont (8.5f, true, 0.14f));
    g.drawText (scope == Scope::Fx ? "SAVES THE CURRENT EFFECT RACK"
                                   : "SAVES THE CURRENT CHOP PAD",
                juce::Rectangle<float> (652.0f, 438.0f, 90.0f, 24.0f),
                juce::Justification::centredRight, false);
}

void VortexPresetBrowser::mouseMove (const juce::MouseEvent& e)
{
    const int newHover = rowAt (e.getPosition());

    if (newHover != hover)
    {
        hover = newHover;
        repaint();
    }
}

void VortexPresetBrowser::mouseExit (const juce::MouseEvent&)
{
    if (hover != -1)
    {
        hover = -1;
        repaint();
    }
}

void VortexPresetBrowser::mouseDown (const juce::MouseEvent& e)
{
    const int index = rowAt (e.getPosition());

    if (index < 0)
        return;

    if (starAt (e.getPosition()))
    {
        selected = index;
        updateActionState();

        if (onToggleFavourite != nullptr)
            onToggleFavourite();

        return;
    }

    selected = index;
    updateActionState();
    repaint();

    if (e.getNumberOfClicks() >= 2 && onLoad != nullptr)
        onLoad();
}

void VortexPresetBrowser::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! rowsArea().contains (e.getPosition()))
        return;

    const int maxScroll = std::max (0, static_cast<int> (rows.size()) - visibleRows);

    if (maxScroll <= 0)
        return;

    const float delta = std::abs (wheel.deltaY) >= std::abs (wheel.deltaX) ? wheel.deltaY : wheel.deltaX;
    const int step = delta > 0.0f ? -1 : (delta < 0.0f ? 1 : 0);

    if (step != 0)
    {
        const int newScroll = juce::jlimit (0, maxScroll, scroll + step);

        if (newScroll != scroll)
        {
            scroll = newScroll;
            hover = -1;
            repaint();
        }
    }
}

//==============================================================================
VortexAudioProcessorEditor::VortexAudioProcessorEditor (VortexAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      engine (decoder, stretcher)
{
    setOpaque (true);
    setResizable (true, true);
    setResizeLimits (juce::roundToInt (m::designW * 0.75f), juce::roundToInt (m::designH * 0.75f),
                     juce::roundToInt (m::designW * 1.5f), juce::roundToInt (m::designH * 1.5f));

    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio (m::designW / m::designH);

    setSize (juce::roundToInt (m::designW), juce::roundToInt (m::designH));
    setLookAndFeel (&lookAndFeel);
    setTitle ("Vortex audio loop slicer");
    setDescription ("Import a melodic sample, adjust loop settings, render a tempo-matched loop and variations, audition results, and access exported WAV files.");
    setWantsKeyboardFocus (true);
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
    tooltipWindow = std::make_unique<juce::TooltipWindow> (this, 700);

    surface = std::make_unique<VortexSurface> (*this);
    surface->setInterceptsMouseClicks (false, true);
    addAndMakeVisible (*surface);

    backdrop = std::make_unique<VortexBackdrop>();
    surface->addAndMakeVisible (*backdrop);

    chromeLayer = std::make_unique<VortexChromeLayer> (*this);
    surface->addAndMakeVisible (*chromeLayer);

    surface->addAndMakeVisible (waveView);
    waveView.setTitle ("Sample waveform");
    waveView.setDescription ("Visual overview of the imported audio. Use the Input audition control to play the original sample.");
    waveView.setInterceptsMouseClicks (false, false);

    inputButton.onClick = [this] { onInputClicked(); };
    inputButton.setExplicitFocusOrder (3);
    surface->addAndMakeVisible (inputButton);

    loadButton.onClick = [this]
    {
        if (job != nullptr || chopsRendering)
            cancelJobFromUi();
        else
            showLoadMenu();
    };
    loadButton.setExplicitFocusOrder (1);
    surface->addAndMakeVisible (loadButton);

    previewButton.onClick = [this] { togglePreview(); };
    previewButton.setExplicitFocusOrder (2);
    surface->addAndMakeVisible (previewButton);

    heroButton.onClick = [this]
    {
        if ((chopsMode || fxMode) && viewState() == ViewState::Ready)
            beginRenderChops();
        else
            beginSlice();
    };
    heroButton.setExplicitFocusOrder (4);
    surface->addAndMakeVisible (heroButton);

    barsKnob.onChange = [this] (int bars) { applyBars (bars); };
    barsKnob.onReset = [this] { applyBars (4); };
    gridKnob.onChange = [this] (int slices) { applyGrid (slices); };
    gridKnob.onReset = [this] { applyGrid (8); };
    transposeKnob.onChange = [this] (int semitones) { applyTranspose (semitones); };
    transposeKnob.onReset = [this] { applyTranspose (0); };
    barsKnob.setExplicitFocusOrder (5);
    surface->addAndMakeVisible (barsKnob);
    gridKnob.setExplicitFocusOrder (6);
    surface->addAndMakeVisible (gridKnob);
    transposeKnob.setExplicitFocusOrder (7);
    surface->addAndMakeVisible (transposeKnob);

    seedButton.onClick = [this]
    {
        if (chopsMode) shuffleChopPad();
        else if (! fxMode) shuffleSeed();
    };
    seedButton.setExplicitFocusOrder (8);
    surface->addAndMakeVisible (seedButton);

    mainRow.onDragStart = [this] { startExportDrag(); };
    mainRow.onClick = [this] { onTileClicked (-1); };
    mainRow.onKeyboardExport = [this] { revealExportedLoop(); };
    mainRow.setAppearance (0.35f, true, false);
    mainRow.setExplicitFocusOrder (9);
    surface->addAndMakeVisible (mainRow);

    // Manual source tempo override: AUTO by default, or a 20..300 BPM value.
    sourceBpmEditor.setMultiLine (false);
    sourceBpmEditor.setReturnKeyStartsNewLine (false);
    sourceBpmEditor.setSelectAllWhenFocused (true);
    sourceBpmEditor.setJustification (juce::Justification::centred);
    sourceBpmEditor.setInputRestrictions (8, "0123456789.AUTOauto ");
    sourceBpmEditor.setFont (onyx::uiFont (11.0f, true, 0.04f));
    sourceBpmEditor.setIndents (4, 2);
    sourceBpmEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour::fromRGB (17, 19, 23));
    sourceBpmEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour::fromRGB (41, 45, 53));
    sourceBpmEditor.setColour (juce::TextEditor::focusedOutlineColourId, onyx::white.withAlpha (0.60f));
    sourceBpmEditor.setColour (juce::TextEditor::textColourId, onyx::text);
    sourceBpmEditor.setColour (juce::TextEditor::highlightColourId, onyx::white.withAlpha (0.18f));
    sourceBpmEditor.setColour (juce::TextEditor::highlightedTextColourId, onyx::white);
    sourceBpmEditor.onReturnKey = [this] { commitSourceBpmEditor(); };
    sourceBpmEditor.onFocusLost = [this] { commitSourceBpmEditor(); };
    sourceBpmEditor.onEscapeKey = [this]
    {
        refreshSourceBpmEditor (true);
        sourceBpmEditor.giveAwayKeyboardFocus();
    };
    sourceBpmEditor.setExplicitFocusOrder (16);
    surface->addAndMakeVisible (sourceBpmEditor);

    renderFolderButton.setExplicitFocusOrder (17);
    renderFolderButton.setDescription ("Open, choose or reset the folder where rendered WAV files are saved.");
    renderFolderButton.setTooltip ("Renders folder: open, choose a custom folder, or reset to the default.");
    renderFolderButton.onClick = [this] { showRenderFolderMenu(); };
    surface->addAndMakeVisible (renderFolderButton);

    loadButton.setTooltip ("Load a melodic sample, record the DAW input, or cancel the current operation.");
    previewButton.setTooltip ("Preview or pause the selected loop/variation (Space).");
    seedButton.setTooltip ("Shuffle the chop pad or the variation seed.");
    seedButton.setTitle ("Shuffle");
    seedButton.setDescription ("Build a new random chop pad, or shuffle the variation seed outside Chops mode.");
    sourceBpmEditor.setTooltip ("Source BPM (20-300), or AUTO to use the detected tempo.");

    // Mode switch + chop pager header in the 3x2 grid area.
    variationsTab.setSegment (true);
    variationsTab.setExplicitFocusOrder (9);
    variationsTab.setTitle ("Variations mode");
    variationsTab.setDescription ("Show the six seeded loop variations.");
    variationsTab.setTooltip ("Show the six seeded variations.");
    variationsTab.onClick = [this] { setArrangementMode (false); };
    // Vortex is a chop pad: the automatic variation and arrangement tabs are
    // hidden, and the engine behind them stays for the session format.
    surface->addAndMakeVisible (variationsTab);
    variationsTab.setVisible (false);
    arrangementsTab.setSegment (true);
    arrangementsTab.setExplicitFocusOrder (10);
    arrangementsTab.setTitle ("Intelligent arrangements mode");
    arrangementsTab.setDescription ("Show four feature-aware structural arrangements generated from the current loop.");
    arrangementsTab.setTooltip ("Show Faithful Flow, Energy Arc, Broken Groove and Breakdown Return.");
    arrangementsTab.onClick = [this] { setArrangementMode (true); };
    surface->addAndMakeVisible (arrangementsTab);
    arrangementsTab.setVisible (false);

    chopsTab.setSegment (true);
    chopsTab.setExplicitFocusOrder (11);
    chopsTab.setTitle ("Chops mode");
    chopsTab.setDescription ("Build the loop chop by chop: drag a chop onto a slot to place it, then right-click for Reverse, Pitch, Repeat, Mute, Clear or Reset.");
    chopsTab.setTooltip ("Open Chops: drag a chop onto a slot to place it, right-click for its edit menu.");
    chopsTab.onClick = [this] { setChopsMode (true); };
    surface->addAndMakeVisible (chopsTab);

    fxTab.setSegment (true);
    fxTab.setExplicitFocusOrder (12);
    fxTab.setTitle ("Effect rack mode");
    fxTab.setDescription ("Process the loop with a chain of six effect slots.");
    fxTab.setTooltip ("Open the effect rack: click a slot to toggle, wheel for amount, right-click for the full menu.");
    fxTab.onClick = [this] { setFxMode (true); };
    surface->addAndMakeVisible (fxTab);

    chopPrevButton.setPill (true);
    chopPrevButton.setExplicitFocusOrder (12);
    chopPrevButton.setTitle ("Previous chop page");
    chopPrevButton.setDescription ("Show the previous eight chops.");
    chopPrevButton.setTooltip ("Previous page of chops.");
    chopPrevButton.onClick = [this] { turnChopPage (-1); };
    surface->addAndMakeVisible (chopPrevButton);

    chopNextButton.setPill (true);
    chopNextButton.setExplicitFocusOrder (13);
    chopNextButton.setTitle ("Next chop page");
    chopNextButton.setDescription ("Show the next eight chops.");
    chopNextButton.setTooltip ("Next page of chops.");
    chopNextButton.onClick = [this] { turnChopPage (1); };
    surface->addAndMakeVisible (chopNextButton);

    // Top bar: generate, undo/redo and the effect rack preset menu.
    generateButton.setExplicitFocusOrder (18);
    generateButton.setTitle ("Generate");
    generateButton.setDescription ("Slice the loaded sample, or render the edited chop pad.");
    generateButton.setTooltip ("Generate: slice the sample, re-slice it, or render the chop pad.");
    generateButton.onClick = [this]
    {
        if (job != nullptr || chopsRendering)
            return;

        if ((chopsMode || fxMode) && viewState() == ViewState::Ready)
            showGenerateMenu();
        else
            beginSlice();
    };
    surface->addAndMakeVisible (generateButton);

    undoButton.setExplicitFocusOrder (19);
    undoButton.setTitle ("Undo");
    undoButton.setDescription ("Step back to the previous chop edit.");
    undoButton.setTooltip ("Undo the last chop edit (Ctrl+Z).");
    undoButton.onClick = [this] { undoChopEdit(); };
    surface->addAndMakeVisible (undoButton);

    redoButton.setExplicitFocusOrder (20);
    redoButton.setTitle ("Redo");
    redoButton.setDescription ("Repeat the chop edit that was just undone.");
    redoButton.setTooltip ("Redo the last undone chop edit (Ctrl+Shift+Z).");
    redoButton.onClick = [this] { redoChopEdit(); };
    surface->addAndMakeVisible (redoButton);

    presetButton.setExplicitFocusOrder (21);
    presetButton.setTitle ("Presets");
    presetButton.setDescription ("Open the preset browser for chop pads and effect racks.");
    presetButton.setTooltip ("Open the preset browser: More, Favourites, Overwrite, Add and Delete.");
    presetButton.onClick = [this] { showPresetMenu(); };
    surface->addAndMakeVisible (presetButton);

    // Bottom strip: the wide export tile accepts a drag into the DAW.
    exportTile.setExplicitFocusOrder (22);
    exportTile.setTitle ("Drag to export");
    exportTile.setDescription ("Drag the finished loop into the DAW playlist, or click to open the exported file.");
    exportTile.setTooltip ("Drag the finished loop into FL Studio, or click to open the exported file.");
    exportTile.onDragStart = [this] { startExportDrag(); };
    exportTile.onClick = [this] { revealExportedLoop(); };
    surface->addAndMakeVisible (exportTile);

    fadeKnob.onChange = [this] (int ms)
    {
        chopFadeMs = ms;
        auto state = processorRef.getSessionState();
        state.chopFadeMs = chopFadeMs;
        processorRef.setSessionState (state);
        clearChopsFinalOutput();
        setStatus ("Chop fade " + juce::String (ms) + " ms.", false);
        updateControls();
    };
    fadeKnob.onReset = [this]
    {
        chopFadeMs = 3.0;
        fadeKnob.setValue (3);
        auto state = processorRef.getSessionState();
        state.chopFadeMs = chopFadeMs;
        processorRef.setSessionState (state);
    };
    fadeKnob.setExplicitFocusOrder (23);
    surface->addAndMakeVisible (fadeKnob);

    pitchKnob.onChange = [this] (int semitones) { applyTranspose (semitones); };
    pitchKnob.onReset = [this] { applyTranspose (0); };
    pitchKnob.setExplicitFocusOrder (24);
    surface->addAndMakeVisible (pitchKnob);

    mixKnob.onChange = [this] (int percent)
    {
        fxMixPercent = percent;
        auto state = processorRef.getSessionState();
        state.fxMixPercent = fxMixPercent;
        processorRef.setSessionState (state);
        clearChopsFinalOutput();
        setStatus ("Effect depth " + juce::String (percent) + "%.", false);
        updateControls();
    };
    mixKnob.onReset = [this]
    {
        fxMixPercent = 100;
        mixKnob.setValue (100);
        auto state = processorRef.getSessionState();
        state.fxMixPercent = fxMixPercent;
        processorRef.setSessionState (state);
    };
    mixKnob.setExplicitFocusOrder (25);
    surface->addAndMakeVisible (mixKnob);

    outputDb = juce::roundToInt (juce::Decibels::gainToDecibels (processorRef.getOutputGain(), -60.0f));
    outputKnob.setValue (outputDb);
    outputKnob.onChange = [this] (int db)
    {
        outputDb = db;
        processorRef.setOutputGain (juce::Decibels::decibelsToGain (static_cast<float> (db)));

        auto state = processorRef.getSessionState();
        state.outputGain = processorRef.getOutputGain();
        processorRef.setSessionState (state);
    };
    outputKnob.onReset = [this]
    {
        outputDb = 0;
        outputKnob.setValue (0);
        processorRef.setOutputGain (1.0f);

        auto state = processorRef.getSessionState();
        state.outputGain = 1.0f;
        processorRef.setSessionState (state);
    };
    outputKnob.setExplicitFocusOrder (26);
    surface->addAndMakeVisible (outputKnob);

    // Chop length segmented switch plus transient sensitivity knob.
    {
        auto wireLength = [this] (VortexGhostButton& button, int mode)
        {
            button.setSegment (true);
            button.onClick = [this, mode]
            {
                applyChopLengthMode (chopLengthMode == mode ? -1 : mode);
            };
        };

        wireLength (lengthQuarterButton, 0);
        wireLength (lengthHalfButton, 1);
        wireLength (lengthBarButton, 2);
        wireLength (lengthTwoBarsButton, 3);
        wireLength (lengthFourBarsButton, 4);
        wireLength (lengthTransientButton, 5);

        lengthQuarterButton.setTitle ("Chop length 1/4 bar");
        lengthHalfButton.setTitle ("Chop length 1/2 bar");
        lengthBarButton.setTitle ("Chop length 1 bar");
        lengthTwoBarsButton.setTitle ("Chop length 2 bars");
        lengthFourBarsButton.setTitle ("Chop length 4 bars");
        lengthTransientButton.setTitle ("Transient slicing");
        lengthQuarterButton.setTooltip ("Slice once per beat. Click the active length again for the Grid knob.");
        lengthHalfButton.setTooltip ("Slice every half bar. Click the active length again for the Grid knob.");
        lengthBarButton.setTooltip ("Slice once per bar. Click the active length again for the Grid knob.");
        lengthTwoBarsButton.setTooltip ("Slice every two bars. Click the active length again for the Grid knob.");
        lengthFourBarsButton.setTooltip ("Slice every four bars. Click the active length again for the Grid knob.");
        lengthTransientButton.setTooltip ("Slice at detected transients. Click again for the Grid knob.");

        for (auto* button : { &lengthQuarterButton, &lengthHalfButton, &lengthBarButton,
                              &lengthTwoBarsButton, &lengthFourBarsButton, &lengthTransientButton })
            surface->addAndMakeVisible (*button);

        transientKnob.onChange = [this] (int percent)
        {
            if (job != nullptr || chopsRendering)
                return;

            transientSensitivity = juce::jlimit (0, 100, percent);
            auto state = processorRef.getSessionState();
            state.transientSensitivity = transientSensitivity;
            processorRef.setSessionState (state);

            if (chopLengthMode == 5 && analysed.ok)
            {
                setStatus ("Transient sensitivity " + juce::String (transientSensitivity) + "% - reslicing...", false);
                beginSlice();
            }
            else
            {
                setStatus ("Transient sensitivity " + juce::String (transientSensitivity) + "%.", false);
                updateReadouts();
                updateControls();
            }
        };
        transientKnob.onReset = [this]
        {
            transientSensitivity = 50;
            transientKnob.setValue (50);
            auto state = processorRef.getSessionState();
            state.transientSensitivity = transientSensitivity;
            processorRef.setSessionState (state);
            updateControls();
        };
        transientKnob.setExplicitFocusOrder (27);
        surface->addAndMakeVisible (transientKnob);
    }

    // FX page master filter knobs and global processing toggles.
    masterHpKnob.onChange = [this] (int hz) { applyMasterFilter (static_cast<double> (hz), masterLpHz); };
    masterHpKnob.onReset = [this] { applyMasterFilter (20.0, masterLpHz); };
    masterHpKnob.setExplicitFocusOrder (28);
    surface->addAndMakeVisible (masterHpKnob);

    masterLpKnob.onChange = [this] (int hz) { applyMasterFilter (masterHpHz, static_cast<double> (hz)); };
    masterLpKnob.onReset = [this] { applyMasterFilter (masterHpHz, 20000.0); };
    masterLpKnob.setExplicitFocusOrder (29);
    surface->addAndMakeVisible (masterLpKnob);

    auto wireFxToggle = [this] (VortexGhostButton& button, int which)
    {
        button.setSegment (true);
        button.onClick = [this, which] { applyFxToggle (which, ! (which == 0 ? fxBypassAll : (which == 1 ? fxCollapseUnused
                                                                                                    : (which == 2 ? fxOnly : includeFxTail)))); };
        surface->addAndMakeVisible (button);
    };

    wireFxToggle (fxBypassButton, 0);
    wireFxToggle (fxCollapseButton, 1);
    wireFxToggle (fxOnlyButton, 2);
    wireFxToggle (fxTailButton, 3);
    fxBypassButton.setTitle ("Bypass all FX");
    fxBypassButton.setTooltip ("Skip every effect slot and the master filter.");
    fxCollapseButton.setTitle ("Collapse unused FX");
    fxCollapseButton.setTooltip ("Hide disabled effect slots from the rack.");
    fxOnlyButton.setTitle ("FX only");
    fxOnlyButton.setTooltip ("Output only the wet effect signal, without the dry loop.");
    fxTailButton.setTitle ("Include FX tail");
    fxTailButton.setTooltip ("Append a two second silent tail so delays and reverbs can ring out.");
    fxBypassButton.setExplicitFocusOrder (30);
    fxCollapseButton.setExplicitFocusOrder (31);
    fxOnlyButton.setExplicitFocusOrder (32);
    fxTailButton.setExplicitFocusOrder (33);

    mainRow.setExplicitFocusOrder (13);

    for (int i = 0; i < m::padCols * 2; ++i)
    {
        auto tile = std::make_unique<VortexChopTile>();
        tile->setExplicitFocusOrder (14 + i);
        const int slot = i % m::padCols;
        const bool reversedRow = i >= m::padCols;

        tile->onContextMenu = [this, slot] (juce::Point<int> screenPos)
        {
            if (fxMode) showFxMenu (slot, screenPos);
            else showChopMenu (slot, screenPos);
        };

        if (reversedRow)
        {
            // The lower row is the reversed copy of the upper row: a click
            // flips the slot, a drag would be ambiguous, so it stays click-only.
            tile->onClick = [this, slot] { toggleChopReverse (slot); };
        }
        else
        {
            tile->onClick = [this, slot] { toggleFxSlotEnabled (slot); };
            tile->onDragStart = [this, slot] (juce::Point<int> screenPos)
            {
                if (fxMode)
                    beginFxAmountDrag (slot, screenPos);
                else
                    beginChopDrag (slot);
            };
            tile->onDragMove = [this, slot] (juce::Point<int> screenPos)
            {
                if (fxMode)
                    updateFxAmountDrag (slot, screenPos);
                else
                    updateChopDrag (slot, screenPos);
            };
            tile->onDragEnd = [this, slot] (juce::Point<int> screenPos)
            {
                if (fxMode)
                    endFxAmountDrag (slot, screenPos);
                else
                    endChopDrag (slot, screenPos);
            };
        }

        tile->onScroll = [this, slot] (int direction)
        {
            if (fxMode)
                adjustFxSlotAmount (slot, direction);
            else
                turnChopPage (direction);
        };
        tile->setVisible (false);
        surface->addAndMakeVisible (*tile);
        chopTiles.push_back (std::move (tile));
    }

    // Preset browser overlay: added last so it sits above the pad and every
    // other child control while open.
    presetBrowser.onRefresh = [this] { refreshPresetBrowser(); };
    presetBrowser.onLoad = [this] { loadPresetBrowserSelection(); };
    presetBrowser.onToggleFavourite = [this] { togglePresetBrowserFavourite(); };
    presetBrowser.onAdd = [this] (const juce::String& name) { addUserPresetFromCurrent (name); };
    presetBrowser.onOverwrite = [this] (const juce::String&) { overwriteUserPresetFromCurrent(); };
    presetBrowser.onDelete = [this] { deleteSelectedUserPreset(); };
    presetBrowser.onClose = [this] { updateControls(); };
    presetBrowser.setVisible (false);
    surface->addAndMakeVisible (presetBrowser);

    // Restore the session (sample path, bars, grid, transpose, seed, mode).
    const auto state = processorRef.getSessionState();
    barsKnob.setValue (state.bars);
    gridKnob.setValue (state.slicesPerBar);
    transposeKnob.setValue (state.transposeSemitones);
    chopsMode = state.chopsMode;
    chopEdits = state.chopEdits;
    fxMode = state.fxMode;
    fxSlots = state.fxSlots;
    chopFadeMs = state.chopFadeMs;
    fxMixPercent = state.fxMixPercent;
    chopLengthMode = state.chopLengthMode;
    transientSensitivity = state.transientSensitivity;
    fxBypassAll = state.fxBypassAll;
    fxCollapseUnused = state.fxCollapseUnused;
    fxOnly = state.fxOnly;
    includeFxTail = state.includeFxTail;
    masterHpHz = state.masterHpHz;
    masterLpHz = state.masterLpHz;
    fadeKnob.setValue (juce::roundToInt (chopFadeMs));
    mixKnob.setValue (fxMixPercent);
    transientKnob.setValue (transientSensitivity);
    masterHpKnob.setValue (juce::roundToInt (masterHpHz));
    masterLpKnob.setValue (juce::roundToInt (masterLpHz));

    if (fxSlots.empty())
        fxSlots = vortex::fx::defaultChain();

    if (static_cast<int> (fxSlots.size()) > vortex::fx::kMaxSlots)
        fxSlots.resize (static_cast<size_t> (vortex::fx::kMaxSlots));

    if (backdrop != nullptr)
        backdrop->setReduceMotion (state.reduceMotion);

    resized();
    waveRevision = 0;
    lastWaveRevision = -1;
    setStatus ("Load a melodic sample to begin.", false);
    applyStateToUi();
    updateReadouts();

    startTimerHz (30);

    if (state.samplePath.isNotEmpty())
    {
        const juce::File saved (state.samplePath);

        if (saved.existsAsFile())
            beginLoad (saved, true);
        else
            setStatus ("Previous sample not found: " + state.samplePath, true);
    }
}

VortexAudioProcessorEditor::~VortexAudioProcessorEditor()
{
    stopTimer();
    cancelJob();

    for (auto& retired : retiredJobs)
    {
        if (retired != nullptr)
        {
            retired->requestCancel();
            retired->stopThread (-1);
        }
    }

    retiredJobs.clear();

    activeChopsJobId = 0;

    if (chopsJob != nullptr)
    {
        chopsJob->requestCancel();
        chopsJob->stopThread (-1);
        chopsJob.reset();
    }

    for (auto& retired : retiredChopsJobs)
    {
        if (retired != nullptr)
        {
            retired->requestCancel();
            retired->stopThread (-1);
        }
    }

    retiredChopsJobs.clear();

    // Preview teardown: stop, let the audio thread fade out, drop the clip and
    // wait briefly for the acknowledgement so the retired buffers can be freed
    // without racing a block that still references them.
    previewOn = false;
    processorRef.setPreviewEnabled (false);

    if (installedPreviewClip != nullptr)
    {
        juce::Thread::sleep (30);
        publishPreview (nullptr);
    }

    const auto waitFor = installedPreviewGeneration;
    const double deadline = juce::Time::getMillisecondCounterHiRes() + 300.0;

    while (waitFor > processorRef.getAcknowledgedPreviewGeneration()
           && juce::Time::getMillisecondCounterHiRes() < deadline)
        juce::Thread::sleep (2);

    const auto acked = processorRef.getAcknowledgedPreviewGeneration();

    for (auto& retired : retiredPreviews)
    {
        if (retired.generation >= acked && retired.clip != nullptr)
            zombiePreviews().push_back (std::move (retired.clip));
    }

    retiredPreviews.clear();
    setLookAndFeel (nullptr);
}

//==============================================================================
// Painted chrome
//==============================================================================
void VortexAudioProcessorEditor::paint (juce::Graphics& g)
{
    // Only the letterbox around a non-16:10 window shows this colour; the
    // animated backdrop and all chrome live in child layers of the surface.
    g.fillAll (juce::Colour::fromRGB (6, 7, 9));
}

void VortexAudioProcessorEditor::paintChrome (juce::Graphics& g) const
{
    paintTopBar (g);
    paintDisplay (g);
    paintRightColumn (g);
    paintGridHeader (g);
    paintGridEmptyNote (g);
    paintChopRows (g);
    paintChopsPager (g);
    paintFooter (g);
}

void VortexAudioProcessorEditor::paintTopBar (juce::Graphics& g) const
{
    const float width = m::designW;
    constexpr float barHeight = m::topBarH;

    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillRect (0.0f, 0.0f, width, barHeight);
    g.setColour (onyx::lineSoft);
    g.fillRect (0.0f, barHeight - 1.0f, width, 1.0f);

    // Brand.
    drawVortexMark (g, { 24.0f, 13.0f, 26.0f, 26.0f }, onyx::silver);

    const auto wordFont = onyx::uiFont (15.5f, true, 0.30f);
    const float wordW = onyx::textWidth (wordFont, "VORTEX");
    g.setColour (onyx::text);
    g.setFont (wordFont);
    g.drawText ("VORTEX", juce::Rectangle<float> (61.0f, 11.0f, wordW + 8.0f, 34.0f),
                juce::Justification::centredLeft, false);

    // HUD: tempo / key.
    const float brandRight = 24.0f + 26.0f + 11.0f + std::max (0.0f, wordW - 2.0f);
    float hudX = brandRight + 26.0f + 10.0f;

    const double bpm = processorRef.hasHostTempo() ? processorRef.getHostBpm() : effectiveTargetBpm();
    const juce::String bpmText = m::formatBpm (bpm);

    drawHudItem (g, hudX, "Tempo", bpmText, "BPM");
    hudX += hudItemWidth (bpmText, "BPM");

    hudX += 22.0f;
    g.setColour (onyx::lineSoft);
    g.fillRect (std::round (hudX), 15.0f, 1.0f, 24.0f);
    hudX += 1.0f + 22.0f;

    const auto keyRoot = keyRootText();
    drawHudItem (g, hudX, "Key", keyRoot, keyUnitText());

    // Manual source tempo (the editable field is a child component). Its
    // position follows the measured HUD widths so wide keys can never overlap.
    {
        const float sourceX = sourceBpmX();
        g.setColour (onyx::lineSoft);
        g.fillRect (std::round (sourceX - 14.0f), 15.0f, 1.0f, 24.0f);

        const auto labelFont = onyx::uiFont (10.0f, true, 0.18f);
        g.setColour (onyx::faint.interpolatedWith (onyx::muted, 0.45f));
        g.setFont (labelFont);
        g.drawText ("SOURCE BPM", juce::Rectangle<float> (sourceX, 9.0f, 120.0f, 11.0f),
                    juce::Justification::centredLeft, false);
    }

    // Top-right: LED + status label (the preview and renders buttons are child
    // components flanking the label on the left).
    const auto state = viewState();
    const auto label = statusLabel().toUpperCase();
    const auto statusFont = onyx::uiFont (10.0f, true, 0.16f);
    const float statusW = onyx::textWidth (statusFont, label);
    const float rightEdge = m::designW - m::margin;
    const float textX = rightEdge - statusW;
    const float textIn = juce::jlimit (0.0f, 1.0f, chromeTextT);
    const float textAlpha = 0.35f + 0.65f * textIn;
    const float textShift = (1.0f - textIn) * 2.0f;

    g.setColour ((statusWarning ? onyx::err : onyx::muted).withMultipliedAlpha (textAlpha));
    g.setFont (statusFont);
    g.drawText (label, juce::Rectangle<float> (textX - 2.0f, textShift, statusW + 4.0f, barHeight),
                juce::Justification::centredLeft, false);

    const juce::Point<float> led (textX - 7.0f - 5.0f, 26.0f);
    juce::Colour ledColour = juce::Colour::fromRGB (111, 119, 131);
    bool glow = false;

    if (statusWarning)
    {
        ledColour = onyx::err;
        glow = true;
    }
    else if (chopsRendering)
    {
        const float pulse = 0.35f + 0.65f * (0.5f + 0.5f * std::sin (ledPhase));
        ledColour = onyx::silver.withAlpha (pulse);
    }
    else switch (state)
    {
        case ViewState::Empty:
            ledColour = juce::Colour::fromRGB (60, 65, 74);
            break;

        case ViewState::Analysed:
            ledColour = previewOn ? onyx::white : juce::Colour::fromRGB (111, 119, 131);
            glow = previewOn;
            break;

        case ViewState::Rendering:
        {
            const float pulse = 0.35f + 0.65f * (0.5f + 0.5f * std::sin (ledPhase));
            ledColour = onyx::silver.withAlpha (pulse);
            break;
        }

        case ViewState::Stale:
            ledColour = onyx::muted;
            break;

        case ViewState::Ready:
            ledColour = onyx::white;
            glow = true;
            break;
    }

    if (glow && ledColour.getAlpha() > 0.4f)
    {
        const float halo = juce::jlimit (0.0f, 1.0f, ledGlowT);

        if (halo > 0.001f)
        {
            const auto haloColour = statusWarning ? onyx::err : onyx::white;
            const float spread = halo * 1.5f;
            g.setColour (haloColour.withAlpha (0.16f * halo));
            g.fillEllipse (led.x - 4.5f - spread, led.y - 4.5f - spread, 14.0f + spread * 2.0f, 14.0f + spread * 2.0f);
            g.setColour (haloColour.withAlpha (0.08f * halo));
            g.fillEllipse (led.x - 7.0f - spread, led.y - 7.0f - spread, 19.0f + spread * 2.0f, 19.0f + spread * 2.0f);
        }
    }

    g.setColour (ledColour);
    g.fillEllipse (led.x - 2.5f, led.y - 2.5f, 5.0f, 5.0f);
}

void VortexAudioProcessorEditor::paintDisplay (juce::Graphics& g) const
{
    const juce::Rectangle<float> panel (m::margin, m::displayY, m::displayW, m::displayH);
    const auto state = viewState();
    const auto session = processorRef.getSessionState();
    const float textIn = juce::jlimit (0.0f, 1.0f, chromeTextT);
    const float textAlpha = 0.35f + 0.65f * textIn;
    const float textShift = (1.0f - textIn) * 2.0f;

    // Panel.
    {
        // Soft drop shadow so the display lifts off the background.
        for (int i = 4; i >= 1; --i)
        {
            const float fi = static_cast<float> (i);
            g.setColour (juce::Colours::black.withAlpha (0.055f));
            g.fillRoundedRectangle (panel.translated (0.0f, 3.0f + fi * 1.6f).expanded (fi * 1.1f), 14.0f + fi);
        }

        juce::ColourGradient body (juce::Colour::fromRGB (12, 13, 16), panel.getX(), panel.getY(),
                                   juce::Colour::fromRGB (7, 8, 10), panel.getX(), panel.getBottom(), false);
        body.addColour (0.55, juce::Colour::fromRGB (9, 10, 12));
        g.setGradientFill (body);
        g.fillRoundedRectangle (panel, 14.0f);

        {
            juce::Graphics::ScopedSaveState save (g);
            juce::Path clip;
            clip.addRoundedRectangle (panel, 14.0f);
            g.reduceClipRegion (clip);
            const juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.030f), panel.getX(), panel.getY(),
                                              juce::Colours::white.withAlpha (0.0f), panel.getX(), panel.getY() + 64.0f, false);
            g.setGradientFill (sheen);
            g.fillRect (panel.withHeight (64.0f));
        }

        g.setColour (juce::Colour::fromRGB (30, 33, 39));
        g.drawRoundedRectangle (panel.reduced (0.5f), 14.0f, 1.0f);

        g.setColour (juce::Colours::white.withAlpha (0.045f));
        g.fillRect (panel.getX() + 16.0f, panel.getY() + 1.0f, panel.getWidth() - 32.0f, 1.0f);
    }

    // Header: note badge, file name, file sub-line (load button is a child).
    {
        const juce::Rectangle<float> note (40.0f, 78.0f, 26.0f, 26.0f);
        g.setColour (juce::Colour::fromRGB (20, 22, 26));
        g.fillEllipse (note);
        g.setColour (juce::Colour::fromRGB (42, 46, 53));
        g.drawEllipse (note.reduced (0.5f), 1.0f);
        onyx::drawNoteGlyph (g, { 47.5f, 84.5f, 11.0f, 13.0f }, onyx::silver);
    }

    juce::String fileName;
    juce::String fileSub;

    if (state == ViewState::Empty)
    {
        fileName = "No sample loaded";
        fileSub = "Drop a wav, aiff, flac or mp3";
    }
    else if (job != nullptr && ! analysed.ok)
    {
        fileName = pendingLoadName.isNotEmpty() ? pendingLoadName : juce::String ("Loading") + onyx::ellipsis();
        fileSub = "Reading audio";
    }
    else
    {
        fileName = juce::File (juce::String (analysed.sourceName)).getFileName();

        if (job != nullptr)
            fileSub = "Rendering " + onyx::midDot() + " Rubber Band";
        else
            fileSub = "Analysed " + onyx::midDot() + " " + juce::String (analysed.analysis.durationSeconds, 1) + " s";
    }

    {
        const auto nameFont = onyx::uiFont (13.5f, true, 0.01f);
        const auto subFont = onyx::uiFont (10.5f, false, 0.06f);

        g.setColour ((state == ViewState::Empty ? onyx::muted : onyx::text).withMultipliedAlpha (textAlpha));
        g.setFont (nameFont);
        g.drawText (fileName, juce::Rectangle<float> (76.0f, 74.0f + textShift, 392.0f, 18.0f),
                    juce::Justification::centredLeft, true);

        g.setColour (onyx::muted.withMultipliedAlpha (textAlpha));
        g.setFont (subFont);
        g.drawText (fileSub.toUpperCase(), juce::Rectangle<float> (76.0f, 94.0f + textShift, 392.0f, 14.0f),
                    juce::Justification::centredLeft, true);
    }

    // Foot: meta line (left) and display-state (right).
    const auto displayStateFont = onyx::uiFont (10.0f, true, 0.10f);
    juce::String displayState;
    juce::Colour displayStateColour = onyx::faint;

    if (statusWarning)
    {
        displayState = statusText;
        displayStateColour = onyx::err;
    }
    else
    {
        switch (state)
        {
            case ViewState::Empty:
                displayState = "Waiting for a sample";
                displayStateColour = onyx::muted;
                break;

            case ViewState::Analysed:
                displayState = "Ready to slice " + onyx::midDot() + " " + juce::String (session.bars) + " bars";
                displayStateColour = onyx::muted;
                break;

            case ViewState::Rendering:
                displayState = (analysed.ok ? juce::String ("Rendering ") + onyx::midDot() + " 6 variations"
                                            : juce::String ("Analysing ") + onyx::midDot() + " reading audio");
                displayStateColour = onyx::faint;
                break;

            case ViewState::Stale:
                displayState = "Settings changed " + onyx::midDot() + " press slice";
                displayStateColour = onyx::faint;
                break;

            case ViewState::Ready:
                if (chopsRendering)
                {
                    displayState = "Rendering chops " + onyx::midDot() + " building final loop";
                    displayStateColour = onyx::faint;
                    break;
                }

                if (chopsMode || fxMode)
                {
                    if (chopsOutputReady && chopsFinalClip != nullptr)
                    {
                        displayState = "Final chops loop ready " + onyx::midDot() + " "
                                     + juce::String (rendered.plan.bars) + " bars " + onyx::midDot() + " "
                                     + juce::String (rendered.plan.sliceCount) + " chops";
                        displayStateColour = onyx::white;
                    }
                    else
                    {
                        displayState = "Chops ready " + onyx::midDot() + " press render chops";
                        displayStateColour = onyx::muted;
                    }

                    if (renderNotice.isNotEmpty())
                        displayState << " " << onyx::midDot() << " " << renderNotice;

                    break;
                }

                displayState = "Ready " + onyx::midDot() + " " + juce::String (rendered.plan.bars) + " bars "
                             + onyx::midDot() + " " + juce::String (rendered.plan.sliceCount) + " slices";

                if (renderNotice.isNotEmpty())
                    displayState << " " << onyx::midDot() << " " << renderNotice;

                displayStateColour = onyx::white;
                break;
        }
    }

    if (! statusWarning)
        displayState = displayState.toUpperCase();

    displayState = onyx::ellipsize (displayStateFont, displayState, 290.0f);

    const float stateW = onyx::textWidth (displayStateFont, displayState);
    const float footY = 278.0f;
    const float footH = 18.0f;
    g.setColour (displayStateColour.withMultipliedAlpha (textAlpha));
    g.setFont (displayStateFont);
    g.drawText (displayState, juce::Rectangle<float> (596.0f - stateW - 4.0f, footY + textShift, stateW + 4.0f, footH),
                juce::Justification::centredRight, true);

    // Meta line.
    {
        const auto regular = onyx::uiFont (10.5f, false, 0.02f);
        const auto bold = onyx::uiFont (10.5f, true, 0.02f);
        float x = 40.0f;

        juce::Graphics::ScopedSaveState clipState (g);
        const float metaMaxW = std::max (0.0f, 596.0f - stateW - 14.0f - 40.0f);

        if (metaMaxW < 24.0f)
            return;

        g.reduceClipRegion (juce::Rectangle<int> (40, 275, static_cast<int> (metaMaxW), 24));

        auto drawSeg = [&] (const juce::String& text, const juce::Font& font, juce::Colour colour)
        {
            g.setColour (colour);
            g.setFont (font);
            g.drawText (text, juce::Rectangle<float> (x, footY, onyx::textWidth (font, text) + 4.0f, footH),
                        juce::Justification::centredLeft, false);
            x += onyx::textWidth (font, text);
        };

        if (! analysed.ok)
        {
            drawSeg (onyx::emDash(), regular, onyx::muted);
        }
        else
        {
            const auto dot = " " + onyx::midDot() + " ";
            drawSeg (juce::String (analysed.analysis.durationSeconds, 1) + " s", regular, onyx::muted);
            drawSeg (dot, regular, onyx::faint);
            drawSeg (juce::String (analysed.analysis.sampleRate / 1000.0, 1) + " kHz", regular, onyx::muted);
            drawSeg (dot, regular, onyx::faint);
            drawSeg (analysed.source != nullptr && analysed.source->numChannels() > 1 ? "Stereo" : "Mono",
                     regular, onyx::muted);

            // Show the stretch factor so a wrong tempo reading is visible instead
            // of only audible.
            if (rendered.ok && std::abs (rendered.plan.timeRatio - 1.0) > 0.001)
            {
                drawSeg (dot, regular, onyx::faint);
                drawSeg (juce::String (rendered.plan.timeRatio, 2) + "x stretch", regular,
                         std::abs (rendered.plan.timeRatio - 1.0) > 0.15 ? onyx::err : onyx::muted);
            }

            juce::String keyPhrase;
            bool haveKey = false;
            const bool sourceKeyValid = analysed.analysis.key.valid;
            const bool sourceMinor = analysed.analysis.key.minor; // key mode is preserved by transpose

            auto keyWithMode = [sourceMinor] (int root) -> juce::String
            {
                return juce::String (vortex::analysis::keyName (root, sourceMinor));
            };

            if (state == ViewState::Stale)
            {
                if (sourceKeyValid)
                {
                    const int transpose = session.transposeSemitones;
                    const auto sourceName = keyWithMode (analysed.analysis.key.root);

                    if (transpose != 0)
                    {
                        const int targetRoot = ((analysed.analysis.key.root + transpose) % 12 + 12) % 12;
                        keyPhrase = sourceName + " " + arrowRight() + " " + keyWithMode (targetRoot)
                                  + " (" + signedInt (transpose) + ")";
                    }
                    else
                    {
                        keyPhrase = sourceName;
                    }

                    haveKey = true;
                }
            }
            else if (rendered.ok)
            {
                const bool renderedSourceValid = rendered.analysis.key.valid;
                const bool renderedMinor = rendered.analysis.key.minor;
                const int targetRoot = rendered.plan.targetKeyRoot;

                auto renderedKey = [renderedMinor] (int root) -> juce::String
                {
                    return juce::String (vortex::analysis::keyName (root, renderedMinor));
                };

                if (targetRoot >= 0 && targetRoot <= 11)
                {
                    const auto targetName = renderedKey (targetRoot);
                    const int transpose = rendered.plan.pitchSemitones;

                    if (transpose != 0 && renderedSourceValid)
                        keyPhrase = renderedKey (rendered.analysis.key.root) + " " + arrowRight() + " "
                                  + targetName + " (" + signedInt (transpose) + ")";
                    else
                        keyPhrase = targetName;

                    haveKey = true;
                }
                else if (renderedSourceValid)
                {
                    keyPhrase = renderedKey (rendered.analysis.key.root);
                    haveKey = true;
                }
            }
            else if (sourceKeyValid)
            {
                keyPhrase = keyWithMode (analysed.analysis.key.root);
                haveKey = true;
            }

            if (haveKey && keyPhrase.isNotEmpty())
            {
                drawSeg (dot, regular, onyx::faint);
                drawSeg (keyPhrase, bold, onyx::text);
            }
        }
    }
}

void VortexAudioProcessorEditor::paintGridHeader (juce::Graphics& g) const
{
    // Recessed track behind the Chops / FX segmented switch.
    const juce::Rectangle<float> track (m::margin, m::tabsTrackY, m::tabsTrackW, m::tabsTrackH);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (track.translated (0.0f, 1.0f), 14.0f);

    g.setColour (juce::Colour::fromRGB (8, 9, 11));
    g.fillRoundedRectangle (track, 14.0f);

    g.setColour (juce::Colour::fromRGB (30, 33, 39));
    g.drawRoundedRectangle (track.reduced (0.5f), 14.0f, 1.0f);

    g.setColour (juce::Colours::white.withAlpha (0.025f));
    g.fillRect (track.getX() + 14.0f, track.getY() + 1.0f, track.getWidth() - 28.0f, 1.0f);
}

void VortexAudioProcessorEditor::paintGridEmptyNote (juce::Graphics& g) const
{
    const auto state = viewState();

    if (! chopsMode && (state == ViewState::Ready || state == ViewState::Stale))
        return;

    if (chopsMode && state == ViewState::Ready)
        return;

    const juce::Rectangle<float> area (static_cast<float> (m::padX), static_cast<float> (m::padRow0Y),
                                       static_cast<float> (m::padW),
                                       static_cast<float> (m::padRow1Y + m::padRowH - m::padRow0Y));
    onyx::drawDashedRoundedRect (g, area.reduced (0.5f), 12.0f, juce::Colour::fromRGB (32, 36, 42), 1.0f, 4.0f, 3.0f);

    juce::String title;
    juce::String body;

    if (chopsMode)
    {
        switch (state)
        {
            case ViewState::Empty:
                title = "Nothing to chop yet";
                body = "Drop a melodic sample above, choose the grid, then press SLICE.";
                break;

            case ViewState::Analysed:
                title = "Press slice first";
                body = "Render the loop, then edit its chops here.";
                break;

            case ViewState::Rendering:
                if (analysed.ok)
                {
                    title = "Rendering";
                    body = "Stretching, chopping and building six variations" + onyx::ellipsis();
                }
                else
                {
                    title = "Reading audio";
                    body = "Decoding and analysing your sample" + onyx::ellipsis();
                }
                break;

            case ViewState::Stale:
                title = "Chops reset with the new settings";
                body = "Press RE-SLICE to render a fresh loop, then edit its chops.";
                break;

            case ViewState::Ready:
                return;
        }
    }
    else if (arrangementMode)
    {
        title = "Arrange needs a loop";
        body = "Press SLICE first. Then this area shows four structural versions of the same slices: "
               "Faithful Flow, Energy Arc, Broken Groove and Breakdown Return.";
    }
    else
    {
        switch (state)
        {
            case ViewState::Empty:
                title = "Nothing sliced yet";
                body = "Drop a melodic sample above, choose the grid, then press SLICE.";
                break;

            case ViewState::Analysed:
                title = "Press slice";
                body = "Your main loop and six variations will appear here.";
                break;

            case ViewState::Rendering:
                if (analysed.ok)
                {
                    title = "Rendering";
                    body = "Stretching, chopping and building six variations" + onyx::ellipsis();
                }
                else
                {
                    title = "Reading audio";
                    body = "Decoding and analysing your sample" + onyx::ellipsis();
                }
                break;

            case ViewState::Ready:
            case ViewState::Stale:
                return;
        }
    }

    const auto titleFont = onyx::uiFont (12.0f, true, 0.16f);
    const auto stateBodyFont = onyx::bodyFont (11.0f, false, 0.01f);
    constexpr float bodyLineH = 17.0f;
    constexpr float maxBodyW = 400.0f;
    const int lineCount = onyx::textWidth (stateBodyFont, body) <= maxBodyW ? 1 : 2;
    const float titleH = 15.0f;
    const float gap = 8.0f;
    const float bodyH = static_cast<float> (lineCount) * bodyLineH;
    const float top = area.getCentreY() - (titleH + gap + bodyH) * 0.5f;

    const float textIn = juce::jlimit (0.0f, 1.0f, chromeTextT);
    const float textAlpha = 0.35f + 0.65f * textIn;
    const float textShift = (1.0f - textIn) * 2.0f;

    g.setColour (onyx::muted.withMultipliedAlpha (textAlpha));
    g.setFont (titleFont);
    g.drawText (title.toUpperCase(), juce::Rectangle<float> (area.getX(), top + textShift, area.getWidth(), titleH),
                juce::Justification::centred, false);

    onyx::drawWrappedCentredText (g, body, stateBodyFont,
                                  onyx::faint.withMultipliedAlpha (textAlpha), area.getCentreX(),
                                  top + titleH + gap + textShift, maxBodyW, bodyLineH, 2);
}

void VortexAudioProcessorEditor::paintRightColumn (juce::Graphics& g) const
{
    const float textIn = juce::jlimit (0.0f, 1.0f, chromeTextT);
    const float textAlpha = 0.35f + 0.65f * textIn;
    const float textShift = (1.0f - textIn) * 2.0f;

    // Recessed track behind the chop-length switch in Chops mode.
    if (chopsMode && ! fxMode)
    {
        const juce::Rectangle<float> track (m::margin, 297.0f,
                                            static_cast<float> (m::designW) - m::margin * 2.0f
                                                - 344.0f, 26.0f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (track.translated (0.0f, 1.0f), 13.0f);
        g.setColour (juce::Colour::fromRGB (8, 9, 11));
        g.fillRoundedRectangle (track, 13.0f);
        g.setColour (juce::Colour::fromRGB (30, 33, 39));
        g.drawRoundedRectangle (track.reduced (0.5f), 13.0f, 1.0f);
    }

    // Hero caption.
    {
        const auto captionFont = onyx::uiFont (10.0f, true, 0.18f);
        g.setColour (onyx::muted.interpolatedWith (onyx::faint, 0.55f).withMultipliedAlpha (textAlpha));
        g.setFont (captionFont);
        g.drawText (heroCaptionText().toUpperCase(), juce::Rectangle<float> (636.0f, 306.0f + textShift, 320.0f, 18.0f),
                    juce::Justification::centred, false);
    }

}

void VortexAudioProcessorEditor::paintFooter (juce::Graphics& g) const
{
    const float width = m::designW;
    constexpr float footerTop = m::footerTop;
    constexpr float footerHeight = m::footerH;

    // Control strip: a recessed band that carries the fade, pitch, mix and
    // output knobs, the export tile and the renders button.
    {
        const juce::ColourGradient band (juce::Colour::fromRGB (10, 11, 14).withAlpha (0.55f), 0.0f, footerTop,
                                         juce::Colours::black.withAlpha (0.30f), 0.0f, footerTop + footerHeight, false);
        g.setGradientFill (band);
        g.fillRect (0.0f, footerTop, width, footerHeight);

        g.setColour (juce::Colours::white.withAlpha (0.020f));
        g.fillRect (0.0f, footerTop + 1.0f, width, 1.0f);
    }

    g.setColour (onyx::lineSoft);
    g.fillRect (0.0f, footerTop, width, 1.0f);

    // Group hairlines between the knob clusters.
    for (const float x : { 236.0f, 440.0f, 620.0f, 856.0f })
    {
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.fillRect (x, footerTop + 12.0f, 1.0f, footerHeight - 24.0f);
    }

    // Seed / random pad readout next to the shuffle button.
    {
        const auto labelFont = onyx::uiFont (9.5f, true, 0.18f);
        const auto valueFont = onyx::uiFont (12.5f, true, 0.08f);
        const juce::String label (chopsMode ? "RANDOM" : "SEED");
        const juce::String value (seedHex());
        const float labelW = onyx::textWidth (labelFont, label);
        const float valueW = onyx::textWidth (valueFont, value);
        const float total = labelW + 8.0f + valueW;
        const float startX = 372.0f - 10.0f - total;

        g.setColour (onyx::faint);
        g.setFont (labelFont);
        g.drawText (label, juce::Rectangle<float> (startX, 596.0f, labelW + 4.0f, 26.0f),
                    juce::Justification::centredLeft, false);

        g.setColour (onyx::text);
        g.setFont (valueFont);
        g.drawText (value, juce::Rectangle<float> (startX + labelW + 8.0f, 596.0f, valueW + 4.0f, 26.0f),
                    juce::Justification::centredLeft, false);
    }

    // The footer only carries facts that are not shown anywhere else: the real
    // export rate (never a hard-coded one), the format and the build version.
    const auto footerFont = onyx::uiFont (10.0f, true, 0.12f);
    const double sampleRate = processorRef.getHostSampleRate();
    const auto rateText = sampleRate > 0.0
                              ? juce::String (juce::roundToInt (sampleRate / 1000.0)) + " KHZ"
                              : juce::String ("-- KHZ");

    g.setColour (onyx::faint);
    g.setFont (footerFont);
    g.drawText (rateText + "  " + onyx::midDot() + "  24-BIT WAV + ACID",
                juce::Rectangle<float> (236.0f, 638.0f, 202.0f, 14.0f),
                juce::Justification::centred, false);

    g.setColour (onyx::ghost);
    g.drawText ("V" VORTEX_VERSION "  " + onyx::midDot() + "  ONYX",
                juce::Rectangle<float> (236.0f, 654.0f, 202.0f, 14.0f),
                juce::Justification::centred, false);
}

juce::Rectangle<int> VortexAudioProcessorEditor::loadButtonBounds() const
{
    return VortexGhostButton::layoutBounds ({ 484, 78, 112, 30 });
}

juce::Rectangle<int> VortexAudioProcessorEditor::seedButtonBounds() const
{
    // The shuffle button sits in the bottom strip, right of the seed readout.
    return VortexIconButton::layoutBounds ({ 372, 596, 26, 26 });
}

float VortexAudioProcessorEditor::sourceBpmX() const
{
    const auto wordFont = onyx::uiFont (15.5f, true, 0.30f);
    const float wordW = onyx::textWidth (wordFont, "VORTEX");
    const float brandRight = 24.0f + 26.0f + 11.0f + std::max (0.0f, wordW - 2.0f);
    float hudX = brandRight + 26.0f + 10.0f;
    const double bpm = processorRef.hasHostTempo() ? processorRef.getHostBpm() : effectiveTargetBpm();
    const juce::String bpmText (bpm, 1);

    hudX += hudItemWidth (bpmText, "BPM");
    hudX += 22.0f + 1.0f + 22.0f;
    hudX += hudItemWidth (keyRootText(), keyUnitText());
    hudX += 22.0f;

    return hudX + 14.0f;
}

std::unique_ptr<juce::AccessibilityHandler> VortexAudioProcessorEditor::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
}

void VortexAudioProcessorEditor::paintOverChildren (juce::Graphics& g)
{
    if (! chopDragGhost.isValid())
        return;

    // Translucent snapshot of the dragged chop follows the cursor above every
    // tile, so the user always sees which chop is being carried.
    const juce::Rectangle<float> ghost (chopDragCursor.x - chopDragGhost.getWidth() * 0.5f,
                                        chopDragCursor.y - chopDragGhost.getHeight() * 0.5f,
                                        static_cast<float> (chopDragGhost.getWidth()),
                                        static_cast<float> (chopDragGhost.getHeight()));

    {
        const juce::Graphics::ScopedSaveState state (g);
        g.setOpacity (0.30f);
        g.setColour (juce::Colours::black);
        g.fillRoundedRectangle (ghost.reduced (8.0f).translated (0.0f, 8.0f), 12.0f);
    }

    {
        const juce::Graphics::ScopedSaveState state (g);
        g.setOpacity (0.88f);
        g.drawImage (chopDragGhost, ghost);
    }
}

void VortexAudioProcessorEditor::resized()
{
    if (surface == nullptr)
        return;

    // One canvas scaled as a whole: the layout keeps its proportions at every
    // window size and stays centred if the host forces a different ratio.
    const float scale = juce::jmin (static_cast<float> (getWidth()) / m::designW,
                                    static_cast<float> (getHeight()) / m::designH);
    const float offX = (static_cast<float> (getWidth()) - m::designW * scale) * 0.5f;
    const float offY = (static_cast<float> (getHeight()) - m::designH * scale) * 0.5f;

    surface->setBounds (0, 0, juce::roundToInt (m::designW), juce::roundToInt (m::designH));
    surface->setTransform (juce::AffineTransform::scale (scale).translated (offX, offY));
}

void VortexAudioProcessorEditor::layoutSurface()
{
    const juce::Rectangle<int> bounds (0, 0, juce::roundToInt (m::designW), juce::roundToInt (m::designH));

    if (backdrop != nullptr)
        backdrop->setBounds (bounds);

    if (chromeLayer != nullptr)
        chromeLayer->setBounds (bounds);

    presetBrowser.setBounds (110, 94, 760, 476);

    waveView.setBounds (40, 118, 556, 150);
    inputButton.setBounds (VortexInputButton::layoutBounds ({ 464, 127, 122, 28 }));
    loadButton.setBounds (loadButtonBounds());

    const int previewBodyX = juce::roundToInt (m::designW) - 24 - 74 - 12 - 28;
    previewButton.setBounds (VortexIconButton::layoutBounds ({ previewBodyX, 12, 28, 28 }));
    heroButton.setBounds (VortexHeroButton::layoutBounds ({ 684, 74, 224, 224 }));

    // Top bar controls: preset pill, generate, undo and redo.
    presetButton.setBounds (VortexGhostButton::layoutBounds ({ 482, 14, 118, 24 }));
    generateButton.setBounds (VortexGhostButton::layoutBounds ({ 608, 12, 96, 28 }));
    undoButton.setBounds (VortexGhostButton::layoutBounds ({ 714, 14, 44, 24 }));
    redoButton.setBounds (VortexGhostButton::layoutBounds ({ 764, 14, 44, 24 }));

    // Bottom strip: knobs, export tile and the renders button.
    fadeKnob.setBounds (24, juce::roundToInt (m::stripKnobY), m::stripKnobW, 96);
    pitchKnob.setBounds (128, juce::roundToInt (m::stripKnobY), m::stripKnobW, 96);
    mixKnob.setBounds (442, juce::roundToInt (m::stripKnobY), m::stripKnobW, 96);
    outputKnob.setBounds (860, juce::roundToInt (m::stripKnobY), m::stripKnobW, 96);
    exportTile.setBounds (VortexGhostButton::layoutBounds ({ 628, 592, 222, 36 }));
    renderFolderButton.setBounds (VortexGhostButton::layoutBounds ({ 628, 638, 222, 26 }));

    barsKnob.setBounds (636, 330, 100, 98);
    gridKnob.setBounds (746, 330, 100, 98);
    transposeKnob.setBounds (856, 330, 100, 98);

    // Chops page: horizontal length switch across the strip above the main
    // loop row; the right column keeps Bars/Grid plus Transpose (or the
    // transient sensitivity knob while Transient slicing is active).
    constexpr int lengthButtonW = 92;
    constexpr int lengthButtonGap = 7;
    VortexGhostButton* const lengthButtons[] { &lengthQuarterButton, &lengthHalfButton, &lengthBarButton,
                                               &lengthTwoBarsButton, &lengthFourBarsButton, &lengthTransientButton };

    for (int i = 0; i < 6; ++i)
        lengthButtons[i]->setBounds (VortexGhostButton::layoutBounds (
            { 24 + i * (lengthButtonW + lengthButtonGap), 300, lengthButtonW, 20 }));

    transientKnob.setBounds (858, 326, 96, 98);

    // FX page: master filter knobs in the right column, global switches in the
    // free lower pad row.
    masterHpKnob.setBounds (636, 330, 100, 98);
    masterLpKnob.setBounds (746, 330, 100, 98);
    fxBypassButton.setBounds (VortexGhostButton::layoutBounds ({ 24, 528, 200, 28 }));
    fxCollapseButton.setBounds (VortexGhostButton::layoutBounds ({ 268, 528, 200, 28 }));
    fxOnlyButton.setBounds (VortexGhostButton::layoutBounds ({ 512, 528, 200, 28 }));
    fxTailButton.setBounds (VortexGhostButton::layoutBounds ({ 756, 528, 200, 28 }));

    seedButton.setBounds (seedButtonBounds());
    mainRow.setBounds (juce::roundToInt (m::margin), juce::roundToInt (m::mainRowY),
                       juce::roundToInt (m::mainRowW), juce::roundToInt (m::mainRowH));
    sourceBpmEditor.setBounds (juce::roundToInt (sourceBpmX()), 23, 62, 19);

    // Grid header: segmented mode switch on the left, pager on the right.
    variationsTab.setBounds (VortexGhostButton::layoutBounds ({ 27, 401, 86, 22 }));
    arrangementsTab.setBounds (VortexGhostButton::layoutBounds ({ 115, 401, 98, 22 }));
    chopsTab.setBounds (VortexGhostButton::layoutBounds ({ 27, 401, 120, 22 }));
    fxTab.setBounds (VortexGhostButton::layoutBounds ({ 153, 401, 60, 22 }));
    chopPrevButton.setBounds (VortexGhostButton::layoutBounds ({ 816, 401, 48, 22 }));
    chopNextButton.setBounds (VortexGhostButton::layoutBounds ({ 872, 401, 48, 22 }));

    // Tiles keep a paint margin for hover lifts, halos and swap flashes. Arrange
    // mode shows four wider tiles in two columns, so the grid never has holes.
    constexpr int tilePad = 4;
    const bool wideTiles = arrangementMode && ! chopsMode;
    const int columns = wideTiles ? 2 : 3;
    const int cellW = wideTiles ? m::tileWide : m::tileW;

    auto cellBounds = [&] (int index)
    {
        const int col = index % columns;
        const int row = index / columns;
        return juce::Rectangle<int> (juce::roundToInt (m::margin) - tilePad + col * (cellW + m::tileGap),
                                     juce::roundToInt (m::tilesY) - tilePad + row * (m::tileH + m::tileGap),
                                     cellW + tilePad * 2, m::tileH + tilePad * 2);
    };

    for (size_t i = 0; i < variationTiles.size(); ++i)
        variationTiles[i]->setBounds (cellBounds (static_cast<int> (i)));

    // Chop pad: full-width rows of eight so the pad reads like a chop strip.
    const int padTileW = (m::padW - m::padGap * (m::padCols - 1)) / m::padCols;

    for (size_t i = 0; i < chopTiles.size(); ++i)
    {
        const int col = static_cast<int> (i) % m::padCols;
        const int row = static_cast<int> (i) / m::padCols;
        const int y = row == 0 ? m::padRow0Y : m::padRow1Y;

        chopTiles[i]->setHomeBounds ({ m::padX - tilePad + col * (padTileW + m::padGap),
                                       y - tilePad,
                                       padTileW + tilePad * 2,
                                       m::padRowH + tilePad * 2 });
    }
}

//==============================================================================
// State, readouts and sync
//==============================================================================
VortexAudioProcessorEditor::ViewState VortexAudioProcessorEditor::viewState() const
{
    if (job != nullptr)
        return ViewState::Rendering;

    if (! analysed.ok)
        return ViewState::Empty;

    if (renderStale)
        return ViewState::Stale;

    if (rendered.ok)
        return ViewState::Ready;

    return ViewState::Analysed;
}

juce::String VortexAudioProcessorEditor::statusLabel() const
{
    if (statusWarning)
        return "Error";

    if (chopsRendering)
        return "Chopping";

    switch (viewState())
    {
        case ViewState::Empty:     return "Empty";
        case ViewState::Rendering: return "Working";
        case ViewState::Stale:     return "Stale";
        case ViewState::Ready:     return previewOn ? "Playing" : "Ready";
        case ViewState::Analysed:  return previewOn ? "Playing" : "Loaded";
    }

    return {};
}

juce::String VortexAudioProcessorEditor::keyRootText() const
{
    int root = -1;

    if (rendered.ok && rendered.plan.targetKeyRoot >= 0 && rendered.plan.targetKeyRoot <= 11)
        root = rendered.plan.targetKeyRoot;
    else if (analysed.ok && analysed.analysis.key.valid)
        root = analysed.analysis.key.root;

    if (root < 0 || root > 11)
        return onyx::emDash();

    auto name = juce::String (vortex::analysis::keyName (root, false));

    if (name.endsWith (" major"))
        name = name.dropLastCharacters (6);

    return name;
}

juce::String VortexAudioProcessorEditor::keyUnitText() const
{
    if (rendered.ok && rendered.plan.targetKeyRoot >= 0 && rendered.plan.targetKeyRoot <= 11)
        return rendered.analysis.key.minor ? "minor" : "major";

    if (analysed.ok && analysed.analysis.key.valid)
        return analysed.analysis.key.minor ? "minor" : "major";

    return {};
}

juce::String VortexAudioProcessorEditor::seedHex() const
{
    const auto state = processorRef.getSessionState();
    return juce::String::toHexString (static_cast<juce::int64> (state.variationSeed))
               .toUpperCase().paddedLeft ('0', 4);
}

juce::String VortexAudioProcessorEditor::heroCaptionText() const
{
    if (chopsRendering)
        return "Rendering chops";

    if (fxMode && viewState() == ViewState::Ready)
        return "Process the rack";

    if (chopsMode && viewState() == ViewState::Ready)
        return "Render chops";

    switch (viewState())
    {
        case ViewState::Empty:
            return "Load a sample first";

        case ViewState::Analysed:
        case ViewState::Ready:
            return "Slice loop";

        case ViewState::Rendering:
        {
            const float progress = juce::jlimit (0.0f, 1.0f, jobProgress.load());
            const int percent = juce::jlimit (0, 100, juce::roundToInt (progress * 100.0f));
            return (analysed.ok ? juce::String ("Rendering ") : juce::String ("Analysing "))
                   + juce::String (percent) + "%";
        }

        case ViewState::Stale:
            return "Rebuild with new settings";
    }

    return {};
}

void VortexAudioProcessorEditor::updateWaveDisplay()
{
    const auto state = viewState();
    const bool showingSource = previewOn && previewSelection == sourceSelection && analysed.ok;

    if (showingSource)
    {
        waveView.setPeaks (sourceWavePeaks);
        waveView.setStructure (0, 0, 0, false, false);
        waveView.setShowEmpty (false);
        waveView.setWaveOpacity (1.0f);
        return;
    }

    if (state == ViewState::Empty || (state == ViewState::Rendering && ! analysed.ok))
    {
        waveView.setPeaks ({});
        waveView.setStructure (0, 0, 0, false, false);
        waveView.setShowEmpty (true);
        waveView.setWaveOpacity (1.0f);
    }
    else if (state == ViewState::Stale)
    {
        waveView.setPeaks (lastRenderedPeaks);
        waveView.setStructure (lastRenderedBars, lastRenderedBars * lastRenderedSlicesPerBar,
                               lastRenderedSlicesPerBar, true, true);
        waveView.setShowEmpty (false);
        waveView.setWaveOpacity (1.0f);
    }
    else if (state == ViewState::Ready)
    {
        waveView.setPeaks (chopsMode && chopsOutputReady && ! chopsFinalPeaks.empty() ? chopsFinalPeaks : renderedWavePeaks);
        waveView.setStructure (rendered.plan.bars, rendered.plan.sliceCount, rendered.plan.slicesPerBar, true, true);
        waveView.setShowEmpty (false);
        waveView.setWaveOpacity (1.0f);
    }
    else if (state == ViewState::Rendering)
    {
        waveView.setPeaks (sourceWavePeaks);
        waveView.setStructure (0, 0, 0, false, false);
        waveView.setShowEmpty (false);
        waveView.setWaveOpacity (0.55f);
    }
    else
    {
        waveView.setPeaks (sourceWavePeaks);
        waveView.setStructure (0, 0, 0, false, false);
        waveView.setShowEmpty (false);
        waveView.setWaveOpacity (1.0f);
    }
}

bool VortexAudioProcessorEditor::hasAnyPreviewClip() const
{
    if (mainPreviewClip != nullptr || chopsFinalClip != nullptr || sourcePreviewClip != nullptr)
        return true;

    for (const auto& variation : exportedVariations)
    {
        if (variation.previewClip != nullptr)
            return true;
    }

    return false;
}

void VortexAudioProcessorEditor::applyStateToUi()
{
    const auto state = viewState();
    const auto session = processorRef.getSessionState();
    const bool busy = job != nullptr || chopsRendering;

    if (busy && presetBrowser.isOpen())
        presetBrowser.close();

    // Knobs and buttons.
    barsKnob.setValue (session.bars);
    gridKnob.setValue (session.slicesPerBar);
    transposeKnob.setValue (session.transposeSemitones);
    pitchKnob.setValue (session.transposeSemitones);
    fadeKnob.setValue (juce::roundToInt (chopFadeMs));
    mixKnob.setValue (fxMixPercent);
    outputKnob.setValue (outputDb);
    transientKnob.setValue (transientSensitivity);
    masterHpKnob.setValue (juce::roundToInt (masterHpHz));
    masterLpKnob.setValue (juce::roundToInt (masterLpHz));

    barsKnob.setInteractive (! busy);
    gridKnob.setInteractive (! busy);
    transposeKnob.setInteractive (! busy);
    pitchKnob.setInteractive (! busy);
    fadeKnob.setInteractive (! busy);
    mixKnob.setInteractive (! busy);
    transientKnob.setInteractive (! busy);
    masterHpKnob.setInteractive (! busy);
    masterLpKnob.setInteractive (! busy);
    seedButton.setEnabled (! busy);

    // Right column and pad row change function with the active page. Bars and
    // grid stay available while chopping; in FX mode the column carries the
    // master filter instead (switch to Chops to change bars/grid).
    const bool chopsPageActive = chopsMode && ! fxMode;
    const bool fxPageActive = fxMode && ! chopsMode;
    barsKnob.setVisible (! fxPageActive);
    gridKnob.setVisible (! fxPageActive);
    transposeKnob.setVisible (! fxPageActive && ! (chopsPageActive && chopLengthMode == 5));
    transientKnob.setVisible (chopsPageActive && chopLengthMode == 5);

    for (auto* button : { &lengthQuarterButton, &lengthHalfButton, &lengthBarButton,
                          &lengthTwoBarsButton, &lengthFourBarsButton, &lengthTransientButton })
        button->setVisible (chopsPageActive);

    lengthQuarterButton.setSelected (chopLengthMode == 0);
    lengthHalfButton.setSelected (chopLengthMode == 1);
    lengthBarButton.setSelected (chopLengthMode == 2);
    lengthTwoBarsButton.setSelected (chopLengthMode == 3);
    lengthFourBarsButton.setSelected (chopLengthMode == 4);
    lengthTransientButton.setSelected (chopLengthMode == 5);

    for (auto* button : { &lengthQuarterButton, &lengthHalfButton, &lengthBarButton,
                          &lengthTwoBarsButton, &lengthFourBarsButton, &lengthTransientButton })
        button->setEnabled (! busy);

    masterHpKnob.setVisible (fxPageActive);
    masterLpKnob.setVisible (fxPageActive);

    fxBypassButton.setVisible (fxPageActive);
    fxCollapseButton.setVisible (fxPageActive);
    fxOnlyButton.setVisible (fxPageActive);
    fxTailButton.setVisible (fxPageActive);
    fxBypassButton.setSelected (fxBypassAll);
    fxCollapseButton.setSelected (fxCollapseUnused);
    fxOnlyButton.setSelected (fxOnly);
    fxTailButton.setSelected (includeFxTail);
    fxBypassButton.setEnabled (! busy);
    fxCollapseButton.setEnabled (! busy);
    fxOnlyButton.setEnabled (! busy);
    fxTailButton.setEnabled (! busy);

    // Top bar actions and the export tile.
    const bool ready = state == ViewState::Ready;
    generateButton.setEnabled (! busy && state != ViewState::Empty);
    undoButton.setEnabled (! busy && ! chopUndoStack.empty());
    redoButton.setEnabled (! busy && ! chopRedoStack.empty());
    presetButton.setEnabled (! busy);

    {
        // RevChop shows the loaded preset name in the top bar; fall back to
        // the button's purpose when the rack is custom or a chop preset is active.
        const auto presetFont = onyx::uiFont (11.0f, true, 0.08f);
        juce::String presetText = "Presets";

        if (fxMode)
        {
            const auto presets = vortex::fx::fxPresets();

            if (session.fxPresetIndex >= 0 && session.fxPresetIndex < static_cast<int> (presets.size()))
                presetText = onyx::ellipsize (presetFont,
                                              juce::String (presets[static_cast<size_t> (session.fxPresetIndex)].name.c_str())
                                                  .toUpperCase(),
                                              102.0f);
            else
                presetText = "FX Custom";
        }
        else if (chopsMode)
        {
            presetText = "Chop Presets";
        }

        if (presetButton.getButtonText() != presetText)
            presetButton.setButtonText (presetText);
    }

    exportTile.setEnabled (ready);
    const bool recording = processorRef.isRecordingArmed() || recordingStopPending;
    loadButton.setButtonText (busy ? "Cancel" : (recording ? "Stop rec" : "Load sample"));
    const auto loadTitle = busy ? juce::String ("Cancel operation")
                                : (recording ? juce::String ("Stop recording") : juce::String ("Load sample"));
    if (loadButton.getTitle() != loadTitle)
    {
        loadButton.setTitle (loadTitle);
        loadButton.setDescription (busy ? "Stop the current analysis or render operation." : "Choose an audio sample to analyse.");
        if (auto* handler = loadButton.getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
    }
    loadButton.setEnabled (true);
    previewButton.setEnabled (hasAnyPreviewClip() && ! busy);
    previewButton.setPlaying (previewOn);

    // Mode switch + chop pager header in the 3x2 grid area.
    variationsTab.setSelected (! chopsMode && ! arrangementMode);
    arrangementsTab.setSelected (! chopsMode && arrangementMode);
    chopsTab.setSelected (chopsMode);
    fxTab.setSelected (fxMode);
    variationsTab.setEnabled (! busy);
    // The mode switch always shows all three tabs. Hiding one left a gap in
    // the recessed track and made Arrange impossible to find.
    const bool arrangeReady = state == ViewState::Ready
                              && rendered.arrangements.size() == 4
                              && rendered.arrangementAudio.size() == 4;
    arrangementsTab.setEnabled (! busy && arrangeReady);
    arrangementsTab.setVisible (false);
    arrangementsTab.setTooltip (arrangeReady
                                    ? "Show Faithful Flow, Energy Arc, Broken Groove and Breakdown Return."
                                    : "Press SLICE to build the four arrangements.");
    chopsTab.setEnabled (! busy);
    fxTab.setEnabled (! busy);

    const bool showPager = chopsMode && state == ViewState::Ready;
    chopPrevButton.setVisible (showPager);
    chopNextButton.setVisible (showPager);
    chopPrevButton.setEnabled (showPager && ! busy && chopsPage > 0);
    chopNextButton.setEnabled (showPager && ! busy && chopsPage + 1 < chopPageCount());

    // Hero.
    {
        juce::String label = "SLICE";
        VortexHeroButton::Look look = VortexHeroButton::Look::Active;
        juce::String sub;

        switch (state)
        {
            case ViewState::Empty:
                look = VortexHeroButton::Look::Disabled;
                break;

            case ViewState::Analysed:
                look = VortexHeroButton::Look::Active;
                break;

            case ViewState::Rendering:
                look = VortexHeroButton::Look::Rendering;
                label = "S L I C E";
                break;

            case ViewState::Stale:
                look = VortexHeroButton::Look::Pulse;
                label = "RE-SLICE";
                break;

            case ViewState::Ready:
                if (chopsMode || fxMode)
                {
                    label = chopsRendering ? "P R O C E S S" : (fxMode ? "PROCESS" : "RENDER CHOPS");
                    look = chopsRendering ? VortexHeroButton::Look::Rendering : VortexHeroButton::Look::Active;

                    if (chopsRendering)
                    {
                        sub = "Building the final loop";
                    }
                    else if (fxMode)
                    {
                        int enabledCount = 0;

                        for (const auto& slot : fxSlots)
                            if (slot.enabled)
                                ++enabledCount;

                        sub = enabledCount > 0 ? juce::String (enabledCount) + " effects on"
                                               : juce::String ("effect rack off");
                    }
                    else
                    {
                        int edited = 0;

                        for (const auto& edit : chopEdits)
                            if (edit.sliceIndex == vortex::chops::kEmptySlice
                                || edit.pitchSemitones != 0 || edit.repeat != 1
                                || edit.reverse || edit.muted)
                                ++edited;

                        sub = juce::String (rendered.plan.sliceCount) + " chops " + onyx::midDot() + " "
                            + (edited > 0 ? juce::String (edited) + " edited" : juce::String ("original"));
                    }
                }
                else
                {
                    look = VortexHeroButton::Look::Active;
                }
                break;
        }

        if (sub.isEmpty())
            sub = juce::String (session.bars) + " bars " + onyx::midDot() + " "
                + juce::String (session.bars * session.slicesPerBar) + " slices";

        heroButton.setLook (look);
        heroButton.setContent (label, sub);

        if (chopsRendering)
            heroButton.setTooltip ("Rendering the edited chops into the final loop and exporting its WAV.");
        else if ((chopsMode || fxMode) && state == ViewState::Ready)
            heroButton.setTooltip ("Render the chop pad through the effect rack and export its WAV.");

        const float progress = job != nullptr ? juce::jlimit (0.0f, 1.0f, jobProgress.load())
                                              : (chopsRendering ? 0.65f : (analysed.ok ? 1.0f : 0.0f));
        heroButton.setProgress (progress);
    }

    // Input audition pill inside the waveform well.
    inputButton.setVisible (analysed.ok && state != ViewState::Rendering && job == nullptr && ! chopsRendering);
    inputButton.setPlaying (previewOn && previewSelection == sourceSelection);

    // Main loop / final-output row.
    {
        float rowOpacity = 1.0f;
        bool dashed = false;
        bool interactive = false;
        juce::String rowSub = "CLICK TO AUDITION " + onyx::midDot() + " DRAG TO FL STUDIO";

        switch (state)
        {
            case ViewState::Empty:
                rowOpacity = 0.35f; dashed = true; rowSub = "LOAD A MELODIC SAMPLE TO START";
                break;

            case ViewState::Analysed:
                rowOpacity = 0.45f; dashed = true; rowSub = "PRESS SLICE TO RENDER THE LOOP";
                break;

            case ViewState::Rendering:
                rowOpacity = 0.40f; dashed = true; rowSub = "RENDERING YOUR LOOP";
                break;

            case ViewState::Stale:
                rowOpacity = 0.42f; dashed = false; rowSub = "PRESS RE-SLICE TO REBUILD";
                break;

            case ViewState::Ready:
                if (chopsMode || fxMode)
                {
                    if (chopsRendering)
                    {
                        rowOpacity = 0.45f; dashed = true; rowSub = "RENDERING CHOPS...";
                    }
                    else if (chopsFinalClip != nullptr)
                    {
                        rowOpacity = 1.00f; dashed = false; interactive = true;
                    }
                    else
                    {
                        rowOpacity = 0.45f; dashed = true; rowSub = "PRESS RENDER CHOPS TO BUILD THE LOOP";
                    }
                }
                else
                {
                    rowOpacity = 1.00f; dashed = false; interactive = true;
                }
                break;
        }

        const bool finalMode = chopsMode || fxMode;
        mainRow.setTexts (finalMode ? "Final output" : "Main loop", rowSub);
        mainRow.setAppearance (rowOpacity, dashed, interactive);
        mainRow.setSelected (previewSelection == -1);

        if (state == ViewState::Ready)
        {
            if (finalMode)
                mainRow.setPeaks (chopsFinalClip != nullptr ? chopsFinalPeaks : std::vector<float> {});
            else
                mainRow.setPeaks (renderedMainRowPeaks);
        }
        else if (state == ViewState::Stale)
        {
            mainRow.setPeaks (lastRenderedMainPeaks);
        }
        else
        {
            mainRow.setPeaks ({});
        }
    }

    // Variation tiles (hidden while Chops mode is active).
    for (size_t i = 0; i < variationTiles.size(); ++i)
    {
        const auto itemIndex = i + (arrangementMode ? size_t { 6 } : size_t { 0 });
        const bool available = ! chopsMode && ! fxMode && itemIndex < exportedVariations.size()
                            && (state == ViewState::Ready || state == ViewState::Stale);
        variationTiles[i]->setVisible (available);
        variationTiles[i]->setDimmed (state == ViewState::Stale);
        variationTiles[i]->setInteractive (available && state == ViewState::Ready && ! chopsRendering && job == nullptr);
        variationTiles[i]->setSelected (available && previewSelection == static_cast<int> (itemIndex));
    }

    updateChopTiles();

    if (waveRevision != lastWaveRevision)
    {
        lastWaveRevision = waveRevision;
        updateWaveDisplay();
    }

    const auto statusKey = statusLabel() + "|" + juce::String (statusWarning ? 1 : 0)
                         + "|" + juce::String (static_cast<int> (state))
                         + "|" + juce::String (chopsMode ? 1 : 0)
                         + "|" + juce::String (chopsRendering ? 1 : 0);

    if (statusKey != lastStatusKey)
    {
        lastStatusKey = statusKey;
        chromeTextT = 0.0f;
        repaint (0, 0, getWidth(), 52);
        repaint (24, 70, 588, 256);
        repaint (636, 302, 320, 28);
    }

    if (lastChopUiRevision != chopUiRevision)
    {
        lastChopUiRevision = chopUiRevision;
        chromeTextT = 0.0f;
        repaint (24, 398, 932, 246);
    }

    if (state != currentState)
    {
        currentState = state;
        chromeTextT = 0.0f;
        repaint();
    }
}

void VortexAudioProcessorEditor::updateReadouts()
{
    const auto session = processorRef.getSessionState();
    barsKnob.setValue (session.bars);
    gridKnob.setValue (session.slicesPerBar);
    transposeKnob.setValue (session.transposeSemitones);

    const double bpm = processorRef.hasHostTempo() ? processorRef.getHostBpm() : effectiveTargetBpm();
    lastTopBarBpmTenths = juce::roundToInt (bpm * 10.0);
    lastTopBarWaveRevision = waveRevision;

    refreshSourceBpmEditor();
    repaint();
}

void VortexAudioProcessorEditor::updateControls()
{
    applyStateToUi();
}

//==============================================================================
void VortexAudioProcessorEditor::timerCallback()
{
    const float dt = onyx::tickSeconds (lastLedTickMs);

    reapRetiredJobs();
    reapRetiredChopsJobs();
    reapRetiredPreviews();

    // Nothing visible to keep in sync while the window is closed; the worker
    // reaps above still release finished jobs so threads never pile up.
    if (! isShowing())
        return;

    // Host tempo / key readouts. Key text only ever changes when the analysis
    // or render does, which always bumps waveRevision, so compare cheap integer
    // values first and only repaint (and rebuild strings) when they change.
    {
        const double bpm = processorRef.hasHostTempo() ? processorRef.getHostBpm() : effectiveTargetBpm();
        const int bpmTenths = juce::roundToInt (bpm * 10.0);

        if (bpmTenths != lastTopBarBpmTenths || waveRevision != lastTopBarWaveRevision)
        {
            lastTopBarBpmTenths = bpmTenths;
            lastTopBarWaveRevision = waveRevision;
            repaint (0, 0, getWidth(), 52);
        }
    }

    // The whole component-state sync (kinds, enabled flags, tile loops, several
    // juce::String builds) only matters when one of its cheap inputs changed;
    // otherwise skip it so an idle tick is nearly free.
    const auto state = viewState();
    const bool busy = job != nullptr || chopsRendering;

    // A stopped take is copied only when the audio thread is out of the buffer
    // and the frame count has stopped moving.
    if (recordingStopPending)
    {
        const int frames = processorRef.getRecordingFrames();

        if (! processorRef.isRecordingArmed() && ! processorRef.isRecordingActive()
            && frames == recordingSeenFrames)
            finishRecording();
        else
            recordingSeenFrames = frames;
    }

    // Smooth status LED halo, busy pulse and chrome text transitions.
    {
        float glowTarget = 0.0f;

        if (! busy)
        {
            if (statusWarning)
                glowTarget = 1.0f;
            else if (state == ViewState::Ready)
                glowTarget = 1.0f;
            else if (state == ViewState::Analysed && previewOn)
                glowTarget = 1.0f;
        }

        const float oldGlow = ledGlowT;
        const float oldText = chromeTextT;
        const float oldPhase = ledPhase;

        onyx::easeTowards (ledGlowT, glowTarget, dt, 0.09f);

        if (busy)
        {
            ledPhase += dt * juce::MathConstants<float>::twoPi / 1.1f;

            if (ledPhase > juce::MathConstants<float>::twoPi)
                ledPhase -= juce::MathConstants<float>::twoPi;
        }
        else
        {
            ledPhase = 0.0f;
        }

        if (chromeTextT < 1.0f)
            onyx::easeTowards (chromeTextT, 1.0f, dt, 0.085f);

        ++timerTick;

        // Throttle the busy LED pulse to ~15 Hz (every other 30 Hz tick); the
        // glow/text crossfades still repaint smoothly at the full rate.
        if (busy)
        {
            if (ledGlowT != oldGlow || ((timerTick & 1) == 0))
                repaint (0, 0, getWidth(), 52);
        }
        else if (ledGlowT != oldGlow || ledPhase != oldPhase)
        {
            repaint (0, 0, getWidth(), 52);
        }

        if (chromeTextT != oldText)
        {
            repaint (0, 0, getWidth(), 52);
            repaint (24, 70, 588, 256);
            repaint (636, 302, 320, 28);
            repaint (24, 398, 932, 246);
        }
    }

    const std::uint64_t uiSig = static_cast<std::uint64_t> (static_cast<int> (state) & 0xF)
                              | (busy ? std::uint64_t { 1 } << 4 : std::uint64_t { 0 })
                              | (statusWarning ? std::uint64_t { 1 } << 5 : std::uint64_t { 0 })
                              | (previewOn ? std::uint64_t { 1 } << 6 : std::uint64_t { 0 })
                              | (chopsMode ? std::uint64_t { 1 } << 7 : std::uint64_t { 0 })
                              | (chopsRendering ? std::uint64_t { 1 } << 8 : std::uint64_t { 0 })
                              | (chopsOutputReady ? std::uint64_t { 1 } << 9 : std::uint64_t { 0 })
                              | (static_cast<std::uint64_t> (chopsPage & 0xF) << 10)
                              | (static_cast<std::uint64_t> (previewSelection + 4) << 14)
                              | (static_cast<std::uint64_t> (waveRevision & 0xFFFFFF) << 19)
                              | (static_cast<std::uint64_t> (chopUiRevision & 0xFFFFF) << 44);

    if (busy || uiSig != lastUiSig)
    {
        lastUiSig = uiSig;
        applyStateToUi();
    }

    if (job != nullptr)
    {
        const int percent = juce::jlimit (0, 100, juce::roundToInt (juce::jlimit (0.0f, 1.0f, jobProgress.load()) * 100.0f));

        if (percent != heroPercent)
        {
            heroPercent = percent;
            repaint (636, 304, 320, 24);
        }
    }
    else if (heroPercent != -1)
    {
        heroPercent = -1;
        repaint (636, 304, 320, 24);
    }

    if (job == nullptr && rendered.ok && std::abs (effectiveTargetBpm() - rendered.plan.targetBpm) > 0.01)
    {
        // The host tempo moved after the loop was rendered: the exported WAV no
        // longer matches the session, so do not let it be dragged by mistake.
        invalidateRender ("Host tempo changed - press SLICE to re-render at the new tempo.");
    }

    if (previewOn)
    {
        lastPreviewPhase = processorRef.isPreviewAudible() ? processorRef.getPreviewPhase() : -1.0f;
        updatePlayheads (lastPreviewPhase);
    }
    else if (lastPreviewPhase != -1.0f)
    {
        lastPreviewPhase = -1.0f;
        updatePlayheads (-1.0f);
    }
}

void VortexAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    if (job == nullptr && ! chopsRendering && analysed.ok && waveView.getBounds().contains (e.getPosition()))
        onInputClicked();
}

bool VortexAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (presetBrowser.isOpen() && key == juce::KeyPress::escapeKey)
    {
        presetBrowser.close();
        updateControls();
        return true;
    }

    if (job != nullptr || chopsRendering)
    {
        if (key == juce::KeyPress::escapeKey)
            cancelJobFromUi();

        return false;
    }

    // Chop edits can always be stepped back, like any editor.
    if (key.getModifiers().isCommandDown())
    {
        const auto code = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

        if (code == 'z')
        {
            if (key.getModifiers().isShiftDown())
                redoChopEdit();
            else
                undoChopEdit();

            return true;
        }

        if (code == 'y')
        {
            redoChopEdit();
            return true;
        }

        if (code == 'm')
        {
            toggleReduceMotion();
            return true;
        }
    }

    if (key == juce::KeyPress::spaceKey)
    {
        togglePreview();
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        if ((chopsMode || fxMode) && viewState() == ViewState::Ready)
            beginRenderChops();
        else
            beginSlice();

        return true;
    }

    return false;
}

//==============================================================================
// Import / analyse / render
//==============================================================================
void VortexAudioProcessorEditor::showLoadMenu()
{
    const bool recording = processorRef.isRecordingArmed() || recordingStopPending;

    juce::PopupMenu menu;
    menu.addItem (1, "Load sample...");
    menu.addItem (2, recording ? "Stop recording and use take"
                               : "Record from DAW input (sidechain)");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result == 1)
                                safe->chooseSample();
                            else if (result == 2 && (safe->processorRef.isRecordingArmed()
                                                     || safe->recordingStopPending))
                                safe->stopRecordingAndLoad();
                            else if (result == 2)
                                safe->startRecording();
                        });
}

void VortexAudioProcessorEditor::startRecording()
{
    if (job != nullptr || chopsRendering)
        return;

    stopPreviewAndClearClip();
    processorRef.armRecording();
    recordingStopPending = false;
    recordingSeenFrames = -1;
    setStatus ("Recording the sidechain input " + onyx::midDot()
                   + " press Load > Stop recording and use take.",
               false);
    updateControls();
}

void VortexAudioProcessorEditor::stopRecordingAndLoad()
{
    if (! processorRef.isRecordingArmed() && ! recordingStopPending)
        return;

    processorRef.disarmRecording();
    recordingStopPending = true;
    recordingSeenFrames = -1;
    setStatus ("Finishing the take...", false);
    updateControls();
}

void VortexAudioProcessorEditor::finishRecording()
{
    recordingStopPending = false;

    vortex::AudioClip take;

    if (! processorRef.copyRecording (take) || take.isEmpty())
    {
        setStatus ("The take is empty " + onyx::midDot()
                       + " route audio to the Vortex sidechain input and record again.",
                   true);
        updateControls();
        return;
    }

    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                      .getChildFile ("Vortex")
                      .getChildFile ("Recordings");
    folder.createDirectory();

    auto file = folder.getNonexistentChildFile ("Vortex Take "
                                                    + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S"),
                                                ".wav",
                                                false);
    std::string error;

    if (! vortex::io::writeWav24File (file.getFullPathName().toStdString(), take, {}, &error))
    {
        setStatus ("Could not save the take: " + juce::String (error), true);
        updateControls();
        return;
    }

    setStatus ("Recorded " + file.getFileName() + " " + onyx::midDot() + " analysing...", false);
    beginLoad (file);
}

void VortexAudioProcessorEditor::chooseSample()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a melodic sample",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fileChooser)
                          {
                              if (safe == nullptr)
                                  return;

                              const auto file = fileChooser.getResult();

                              if (file.existsAsFile())
                                  safe->beginLoad (file);
                          });
}

void VortexAudioProcessorEditor::beginLoad (const juce::File& file, bool preserveChops)
{
    cancelJob();
    cancelChopsJob();
    stopPreviewAndClearClip();

    if (! preserveChops)
    {
        chopEdits.clear();
        chopPeaks.clear();
        chopsPage = 0;
        persistChopsState();
    }

    clearChopsFinalOutput();
    ++chopUiRevision;

    const auto jobId = ++nextJobId;
    activeJobId = jobId;

    auto state = processorRef.getSessionState();
    state.samplePath = file.getFullPathName();
    processorRef.setSessionState (state);

    analysed = {};
    rendered = {};
    renderStale = false;
    lastExportedFile = juce::File();
    mainPreviewClip.reset();
    sourcePreviewClip.reset();
    sourceWavePeaks.clear();
    renderedWavePeaks.clear();
    renderNotice.clear();
    clearExportedVariations();

    lastRenderedPeaks.clear();
    lastRenderedMainPeaks.clear();
    lastRenderedBars = 0;
    lastRenderedSlicesPerBar = 0;

    pendingLoadName = file.getFileName();
    jobProgress.store (0.0f);
    heroPercent = -1;
    ++waveRevision;

    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = "Decoding " + file.getFileName();
    }

    setStatus ("Reading " + file.getFileName() + "...", false);
    updateReadouts();
    updateControls();

    auto statusCallback = [this] (const juce::String& text)
    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = text;
    };

    auto finished = [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this), jobId]
                    (vortex::engine::EngineResult result, bool wasRender)
    {
        if (safe != nullptr)
            safe->onJobFinished (std::move (result), wasRender, jobId);
    };

    job = std::make_unique<VortexEngineJob> (engine,
                                             makeRequest(),
                                             false,
                                             nullptr,
                                             vortex::analysis::AnalysisResult {},
                                             jobProgress,
                                             std::move (statusCallback),
                                             std::move (finished));

    job->startThread (juce::Thread::Priority::normal);
    updateControls();
}

void VortexAudioProcessorEditor::beginSlice()
{
    if (job != nullptr || chopsRendering || ! analysed.ok)
        return;

    cancelChopsJob();
    clearChopsFinalOutput();
    chopPeaks.clear();
    chopsPage = 0;
    ++chopUiRevision;
    stopPreviewAndClearClip();

    const auto jobId = ++nextJobId;
    activeJobId = jobId;

    rendered = {};
    renderStale = false;
    lastExportedFile = juce::File();
    mainPreviewClip.reset();
    renderedWavePeaks.clear();
    renderNotice.clear();
    clearExportedVariations();

    lastRenderedPeaks.clear();
    lastRenderedMainPeaks.clear();
    lastRenderedBars = 0;
    lastRenderedSlicesPerBar = 0;

    jobProgress.store (0.0f);
    heroPercent = -1;
    ++waveRevision;

    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = "Planning the slices";
    }

    setStatus ("Slicing " + juce::File (juce::String (analysed.sourceName)).getFileName() + "...", false);
    updateReadouts();
    updateControls();

    auto statusCallback = [this] (const juce::String& text)
    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = text;
    };

    auto finished = [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this), jobId]
                    (vortex::engine::EngineResult result, bool wasRender)
    {
        if (safe != nullptr)
            safe->onJobFinished (std::move (result), wasRender, jobId);
    };

    job = std::make_unique<VortexEngineJob> (engine,
                                             makeRequest(),
                                             true,
                                             analysed.source,
                                             analysed.analysis,
                                             jobProgress,
                                             std::move (statusCallback),
                                             std::move (finished));

    job->startThread (juce::Thread::Priority::normal);
    updateControls();
}

void VortexAudioProcessorEditor::onJobFinished (vortex::engine::EngineResult result, bool wasRender, std::uint64_t jobId)
{
    // A late callback from a cancelled/superseded job must never touch the
    // current job or its results; otherwise it could stop the new worker and
    // leave the editor stuck in the busy state forever.
    if (jobId == 0 || jobId != activeJobId || job == nullptr)
        return;

    activeJobId = 0;
    job->signalThreadShouldExit();
    job->stopThread (2000);

    if (! job->isThreadRunning())
        job.reset();
    else
        retiredJobs.push_back (std::move (job)); // never destroy a running thread

    jobProgress.store (result.ok ? 1.0f : 0.0f);
    heroPercent = -1;

    if (! result.ok)
    {
        pendingLoadName.clear();
        renderNotice.clear();
        ++waveRevision;
        setStatus ("Failed: " + juce::String (result.error), true);
        updateReadouts();
        updateControls();
        return;
    }

    if (wasRender)
    {
        rendered = std::move (result);
        renderStale = false;
        ++waveRevision;

        // A fresh render opens the pad, which is the main view of the plugin.
        if (! fxMode)
        {
            chopsMode = true;
            arrangementMode = false;
        }

        syncChopsFromRender();
        exportRenderedLoop();
    }
    else
    {
        analysed = std::move (result);
        pendingLoadName.clear();
        renderNotice.clear();

        if (analysed.source != nullptr && ! analysed.source->isEmpty())
        {
            // Share the decoded clip instead of duplicating it for audition.
            sourcePreviewClip = analysed.source;
            sourceWavePeaks = computePeaks (*analysed.source, 220);
        }
        else
        {
            sourcePreviewClip.reset();
            sourceWavePeaks.clear();
        }

        ++waveRevision;
        updateReadouts();
        updateControls();

        const auto name = juce::File (juce::String (analysed.sourceName)).getFileName();

        if (! analysed.warnings.empty())
            setStatus ("Analysed " + name + " " + onyx::midDot() + " Note: " + juce::String (analysed.warnings.front())
                           + " " + onyx::midDot() + " press SLICE.",
                       false);
        else
            setStatus ("Analysed " + name + " " + onyx::midDot() + " tempo, key and transients found " + onyx::midDot()
                           + " press SLICE.",
                       false);
    }

    updateControls();
}

void VortexAudioProcessorEditor::cancelJob()
{
    activeJobId = 0;

    if (job == nullptr)
        return;

    // Do not block the message thread waiting for Rubber Band: retire the job
    // and let reapRetiredJobs() destroy it once the worker has wound down. Its
    // late callback is ignored because activeJobId no longer matches.
    job->requestCancel();
    retiredJobs.push_back (std::move (job));
    jobProgress.store (0.0f);
    heroPercent = -1;
}

void VortexAudioProcessorEditor::cancelJobFromUi()
{
    if (chopsRendering || chopsJob != nullptr)
    {
        cancelChopsJob();
        setStatus ("Chop render cancelled. Press RENDER CHOPS to try again.", false);
        updateReadouts();
        updateControls();
        return;
    }

    if (job == nullptr)
        return;

    cancelJob();
    pendingLoadName.clear();
    setStatus ("Operation cancelled. You can load another sample or slice again.", false);
    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::reapRetiredJobs()
{
    for (auto it = retiredJobs.begin(); it != retiredJobs.end();)
    {
        if (it->get() == nullptr || ! (*it)->isThreadRunning())
            it = retiredJobs.erase (it);
        else
            ++it;
    }
}

void VortexAudioProcessorEditor::cancelChopsJob()
{
    activeChopsJobId = 0;

    if (chopsJob == nullptr)
    {
        chopsRendering = false;
        return;
    }

    chopsJob->requestCancel();
    retiredChopsJobs.push_back (std::move (chopsJob));
    chopsRendering = false;
    heroPercent = -1;
    ++chopUiRevision;
}

void VortexAudioProcessorEditor::reapRetiredChopsJobs()
{
    for (auto it = retiredChopsJobs.begin(); it != retiredChopsJobs.end();)
    {
        if (it->get() == nullptr || ! (*it)->isThreadRunning())
            it = retiredChopsJobs.erase (it);
        else
            ++it;
    }
}

void VortexAudioProcessorEditor::invalidateRender (const juce::String& reason)
{
    cancelChopsJob();
    stopPreviewAndClearClip();
    clearChopsFinalOutput();
    chopEdits.clear();
    chopPeaks.clear();
    chopsPage = 0;
    ++chopUiRevision;

    if (rendered.ok)
    {
        lastRenderedPeaks = computePeaks (rendered.loopAudio, 220);
        lastRenderedMainPeaks = computePeaks (rendered.loopAudio, 80);
        lastRenderedBars = rendered.plan.bars;
        lastRenderedSlicesPerBar = rendered.plan.slicesPerBar;
    }

    renderStale = true;
    rendered = {};
    persistChopsState();

    // Drop the exported WAVs and preview clips, but keep the tile metadata so
    // the stale grid can still show what will be rebuilt.
    if (lastExportedFile.existsAsFile())
        lastExportedFile.deleteFile();

    lastExportedFile = juce::File();
    mainPreviewClip.reset();
    renderedWavePeaks.clear();
    renderNotice.clear();

    for (auto& variation : exportedVariations)
    {
        if (variation.file.existsAsFile())
            variation.file.deleteFile();

        variation.file = juce::File();
        variation.previewClip.reset();
    }

    ++waveRevision;
    updateReadouts();
    updateControls();

    if (analysed.ok && reason.isNotEmpty())
        setStatus (reason, false);
}

double VortexAudioProcessorEditor::effectiveTargetBpm() const
{
    const auto hostBpm = processorRef.getHostBpm();
    return (hostBpm >= 20.0 && hostBpm <= 300.0) ? hostBpm : 120.0;
}

void VortexAudioProcessorEditor::setStatus (const juce::String& text, bool isWarning)
{
    auto line = text.replace ("\n", juce::String (" ") + onyx::midDot() + " ").trim();

    if (line.isEmpty())
        return;

    // Long errors are ellipsized in the strip, so the tooltip keeps the full text.
    setTooltip (isWarning ? line : juce::String());

    if (line == statusText && isWarning == statusWarning)
        return;

    statusText = line;
    statusWarning = isWarning;
    juce::AccessibilityHandler::postAnnouncement (line, isWarning
        ? juce::AccessibilityHandler::AnnouncementPriority::high
        : juce::AccessibilityHandler::AnnouncementPriority::medium);
    repaint (0, 0, getWidth(), 52);
    repaint (24, 70, 588, 256);
}

void VortexAudioProcessorEditor::togglePreview()
{
    if (job != nullptr || chopsRendering)
        return;

    if (previewOn)
    {
        setPreviewOn (false);
        return;
    }

    // The round header button and space bar audition rendered output. They
    // prefer the primary output (main loop or final chops loop), then any
    // variation, and only fall back to the raw input when no rendered clip
    // exists yet; the INPUT pill handles source.
    int selection = previewSelection;

    if (selection == sourceSelection || previewClipForSelection (selection) == nullptr)
    {
        const bool primaryAvailable = (chopsMode || fxMode) ? chopsFinalClip != nullptr : mainPreviewClip != nullptr;

        if (primaryAvailable)
        {
            selection = -1;
        }
        else
        {
            selection = sourceSelection;

            if (! chopsMode && ! fxMode)
            {
                for (size_t i = 0; i < exportedVariations.size(); ++i)
                {
                    if (exportedVariations[i].previewClip != nullptr)
                    {
                        selection = static_cast<int> (i);
                        break;
                    }
                }
            }
        }
    }

    if (previewClipForSelection (selection) != nullptr)
        selectPreview (selection, true);
}

//==============================================================================
// Export + drag
//==============================================================================
void VortexAudioProcessorEditor::exportRenderedLoop()
{
    stopPreviewAndClearClip();
    mainPreviewClip.reset();
    renderNotice.clear();
    clearExportedVariations();
    renderStale = false;

    vortex::io::ExportSettings settings;
    settings.directory = renderFolder().getFullPathName().toStdString();
    settings.baseName = baseNameForFile().toStdString();
    settings.writeSlices = false;

    vortex::io::ExportResult exportResult;
    std::string error;

    if (! vortex::io::exportLoop (rendered.loopAudio, rendered.plan, rendered.analysis.key,
                                  settings, exportResult, &error))
    {
        rendered = {};
        renderedWavePeaks.clear();
        lastExportedFile = juce::File();
        ++waveRevision;
        setStatus ("Loop rendered, but the WAV could not be written: " + juce::String (error), true);
        updateReadouts();
        updateControls();
        return;
    }

    lastExportedFile = juce::File (juce::String (exportResult.loopPath));
    renderedWavePeaks = computePeaks (rendered.loopAudio, 220);

    if (! rendered.loopAudio.isEmpty())
        mainPreviewClip = std::make_shared<vortex::AudioClip> (rendered.loopAudio);

    mainRow.setPeaks (computePeaks (rendered.loopAudio, 80));

    const auto& plan = rendered.plan;
    int failedVariationExports = 0;

    for (const auto& variation : rendered.variations)
    {
        auto variationSettings = settings;
        variationSettings.variantSuffix = vortex::arrangement::variationStyleKey (variation.spec.style);

        vortex::io::ExportResult variationResult;
        std::string variationError;

        if (! vortex::io::exportLoop (variation.audio, plan, rendered.analysis.key,
                                      variationSettings, variationResult, &variationError))
        {
            ++failedVariationExports;
            continue;
        }

        ExportedVariation exported;
        exported.file = juce::File (juce::String (variationResult.loopPath));
        exported.title = juce::String (vortex::arrangement::variationStyleName (variation.spec.style));
        exported.subtitle = describeVariation (variation);

        if (! variation.audio.isEmpty())
        {
            exported.previewClip = std::make_shared<vortex::AudioClip> (variation.audio);
            exported.peaks = computePeaks (variation.audio, 44);
        }

        exportedVariations.push_back (std::move (exported));
    }

    int failedArrangementExports = 0;
    const auto arrangementCount = std::min (rendered.arrangements.size(), rendered.arrangementAudio.size());
    for (size_t i = 0; i < arrangementCount; ++i)
    {
        const auto& arrangementPlan = rendered.arrangements[i];
        const auto& audio = rendered.arrangementAudio[i];
        auto arrangementSettings = settings;
        arrangementSettings.variantSuffix = arrangementKindKey (arrangementPlan.kind).toStdString();
        vortex::io::ExportResult arrangementResult;
        std::string arrangementError;
        const bool arrangementExported = vortex::io::exportLoop (audio, plan, rendered.analysis.key,
                                                                  arrangementSettings, arrangementResult, &arrangementError);
        if (! arrangementExported) ++failedArrangementExports;
        ExportedVariation exported;
        if (arrangementExported)
            exported.file = juce::File (juce::String (arrangementResult.loopPath));
        exported.title = juce::String (arrangementPlan.name);
        exported.subtitle = describeArrangement (arrangementPlan);
        exported.previewClip = std::make_shared<vortex::AudioClip> (audio);
        exported.peaks = computePeaks (audio, 44);
        exportedVariations.push_back (std::move (exported));
    }

    renderNotice.clear();

    if (failedVariationExports + failedArrangementExports > 0)
        renderNotice = juce::String (failedVariationExports + failedArrangementExports)
                     + " output export(s) failed - check Renders folder permissions and free space";
    else if (plan.tiled)
        renderNotice = "Source tiled";
    else if (! rendered.warnings.empty())
        renderNotice = juce::String (rendered.warnings.front());

    rebuildVariationTiles();
    ++waveRevision;
    updateReadouts();
    updateControls();

    juce::String text;
    text << "Loop ready: " << juce::String (plan.bars) << " bars at "
         << juce::String (plan.targetBpm, 1) << " BPM " << onyx::midDot() << " "
         << juce::String (plan.sliceCount) << " slices";

    if (plan.pitchSemitones != 0)
        text << " " << onyx::midDot() << " transpose " << signedInt (plan.pitchSemitones) << " st";

    if (! exportedVariations.empty())
        text << " " << onyx::midDot() << " " << juce::String (static_cast<int> (exportedVariations.size()))
             << " variations ready";

    // Non-fatal engine warnings stay informational: the loop is usable, so the
    // status never turns into an error. The foot line shows a compact notice.
    if (renderNotice.isNotEmpty())
        text << " " << onyx::midDot() << " " << renderNotice;

    setStatus (text, false);
}

bool VortexAudioProcessorEditor::exportVariationFile (int index)
{
    if (index < 0 || static_cast<size_t> (index) >= exportedVariations.size())
        return false;

    if (! rendered.ok)
    {
        setStatus ("The rendered variation is no longer available. Re-slice to create it again.", true);
        return false;
    }

    const auto targetTitle = exportedVariations[static_cast<size_t> (index)].title;
    const bool isArrangement = index >= 6;
    const vortex::AudioClip* audio = nullptr;
    juce::String suffix;
    if (isArrangement)
    {
        const auto arrangementIndex = static_cast<size_t> (index - 6);
        if (arrangementIndex >= rendered.arrangements.size() || arrangementIndex >= rendered.arrangementAudio.size()) return false;
        audio = &rendered.arrangementAudio[arrangementIndex];
        suffix = arrangementKindKey (rendered.arrangements[arrangementIndex].kind);
    }
    else
    {
        const auto variation = std::find_if (rendered.variations.begin(), rendered.variations.end(),
                                             [&targetTitle] (const vortex::arrangement::LoopVariation& item)
                                             {
                                                 return juce::String (vortex::arrangement::variationStyleName (item.spec.style)) == targetTitle;
                                             });
        if (variation == rendered.variations.end())
        {
            setStatus ("The selected variation could not be matched to the current render. Re-slice to rebuild it.", true);
            return false;
        }
        audio = &variation->audio;
        suffix = vortex::arrangement::variationStyleKey (variation->spec.style);
    }
    vortex::io::ExportSettings settings;
    settings.directory = renderFolder().getFullPathName().toStdString();
    settings.baseName = baseNameForFile().toStdString();
    settings.writeSlices = false;
    settings.variantSuffix = suffix.toStdString();
    vortex::io::ExportResult result;
    std::string error;
    if (audio == nullptr || ! vortex::io::exportLoop (*audio, rendered.plan, rendered.analysis.key, settings, result, &error))
    {
        setStatus ("Could not recover " + targetTitle + " WAV: " + juce::String (error), true);
        return false;
    }

    exportedVariations[static_cast<size_t> (index)].file = juce::File (juce::String (result.loopPath));
    setStatus (targetTitle + " WAV recovered in the Renders folder.", false);
    return true;
}

void VortexAudioProcessorEditor::revealExportedLoop()
{
    if (chopsMode || fxMode)
    {
        if (viewState() != ViewState::Ready || chopsFinalClip == nullptr)
        {
            setStatus ("Render chops before opening the final loop WAV.", true);
            return;
        }

        if (! ensureChopsFinalFile())
        {
            setStatus ("The final chops WAV is unavailable. Check Renders folder permissions and free space.", true);
            return;
        }

        chopsFinalFile.revealToUser();
        setStatus ("Showing the final chops loop WAV in the Renders folder.", false);
        return;
    }

    if (! lastExportedFile.existsAsFile())
    {
        if (! rendered.ok)
        {
            setStatus ("Render a loop before opening its WAV file.", true);
            return;
        }

        exportRenderedLoop();
    }

    if (lastExportedFile.existsAsFile())
    {
        lastExportedFile.revealToUser();
        setStatus ("Showing the main loop WAV in the Renders folder.", false);
    }
    else
    {
        setStatus ("The main loop WAV is unavailable. Re-slice to render it again.", true);
    }
}

void VortexAudioProcessorEditor::revealExportedVariation (int index)
{
    if (index < 0 || static_cast<size_t> (index) >= exportedVariations.size())
        return;

    if (! exportedVariations[static_cast<size_t> (index)].file.existsAsFile()
        && ! exportVariationFile (index))
        return;

    const auto& file = exportedVariations[static_cast<size_t> (index)].file;
    if (! file.existsAsFile())
    {
        setStatus ("This variation WAV is unavailable. Check Renders folder permissions and free space.", true);
        return;
    }

    file.revealToUser();
    setStatus ("Showing " + exportedVariations[static_cast<size_t> (index)].title + " WAV in the Renders folder.", false);
}

void VortexAudioProcessorEditor::clearExportedVariations()
{
    exportedVariations.clear();
    variationTiles.clear();
}

void VortexAudioProcessorEditor::rebuildVariationTiles()
{
    variationTiles.clear();

    const size_t first = arrangementMode ? size_t { 6 } : size_t { 0 };
    const size_t last = arrangementMode ? std::min (exportedVariations.size(), size_t { 10 })
                                        : std::min (exportedVariations.size(), size_t { 6 });
    for (size_t i = first; i < last; ++i)
    {
        const auto localIndex = i - first;
        auto tile = std::make_unique<VortexResultTile>();
        tile->setContent (exportedVariations[i].title, exportedVariations[i].subtitle, exportedVariations[i].peaks);
        tile->onDragStart = [this, i] { startVariationDrag (static_cast<int> (i)); };
        tile->onClick = [this, i] { onTileClicked (static_cast<int> (i)); };
        tile->onKeyboardExport = [this, i] { revealExportedVariation (static_cast<int> (i)); };
        tile->setExplicitFocusOrder (22 + static_cast<int> (localIndex));
        surface->addAndMakeVisible (*tile);
        variationTiles.push_back (std::move (tile));
    }

    layoutSurface();
    updatePreviewVisuals();
}

juce::File VortexAudioProcessorEditor::defaultRenderFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Vortex")
        .getChildFile ("Renders");
}

juce::File VortexAudioProcessorEditor::renderFolder() const
{
    const auto state = processorRef.getSessionState();

    if (state.renderFolderPath.isNotEmpty())
    {
        const juce::File custom (state.renderFolderPath);

        if (juce::File::isAbsolutePath (state.renderFolderPath))
            return custom;
    }

    return defaultRenderFolder();
}

void VortexAudioProcessorEditor::setRenderFolder (const juce::File& folder)
{
    auto state = processorRef.getSessionState();
    const auto normalized = folder == juce::File() ? juce::String() : folder.getFullPathName();

    if (state.renderFolderPath == normalized)
        return;

    state.renderFolderPath = normalized;
    processorRef.setSessionState (state);

    const auto effective = renderFolder();
    setStatus ("Renders will be saved to " + effective.getFullPathName() + ".", false);
}

void VortexAudioProcessorEditor::chooseRenderFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose renders folder", renderFolder(), "*");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe] (const juce::FileChooser& fileChooser)
                          {
                              if (safe == nullptr)
                                  return;

                              const auto folder = fileChooser.getResult();

                              if (folder == juce::File() || ! folder.isDirectory())
                                  return;

                              safe->setRenderFolder (folder);
                          });
}

void VortexAudioProcessorEditor::showRenderFolderMenu()
{
    juce::PopupMenu menu;
    const auto current = renderFolder();
    const bool custom = processorRef.getSessionState().renderFolderPath.isNotEmpty();

    menu.addItem (1, "Open renders folder");
    menu.addItem (2, "Choose renders folder" + onyx::ellipsis());
    menu.addItem (3, "Reset to default folder", custom);
    menu.addSeparator();
    menu.addItem (4, current.getFullPathName(), false, false);

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&renderFolderButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (result == 1)
                            {
                                const auto folder = safe->renderFolder();
                                folder.createDirectory();
                                folder.revealToUser();
                            }
                            else if (result == 2)
                            {
                                safe->chooseRenderFolder();
                            }
                            else if (result == 3)
                            {
                                safe->setRenderFolder (juce::File());
                            }
                        });
}

void VortexAudioProcessorEditor::applyManualSourceBpm (double bpm)
{
    const double normalized = vortex::tempo::isValidSourceBpm (bpm) ? bpm : 0.0;
    auto state = processorRef.getSessionState();

    if (std::abs (state.manualSourceBpm - normalized) < 1.0e-9)
        return;

    state.manualSourceBpm = normalized;
    processorRef.setSessionState (state);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
    {
        invalidateRender ("Source BPM changed - press SLICE to render the new loop.");
        return;
    }

    if (normalized > 0.0)
        setStatus ("Source tempo set to " + juce::String (normalized, 2) + " BPM.", false);
    else
        setStatus ("Source tempo set to automatic.", false);
}

void VortexAudioProcessorEditor::refreshSourceBpmEditor (bool force)
{
    if (! force && sourceBpmEditor.hasKeyboardFocus (true))
        return;

    const auto state = processorRef.getSessionState();
    const bool manual = vortex::tempo::isValidSourceBpm (state.manualSourceBpm);
    auto text = juce::String ("AUTO");

    if (manual)
    {
        text = juce::String (state.manualSourceBpm, 2);

        while (text.endsWith ("0"))
            text = text.dropLastCharacters (1);

        if (text.endsWith ("."))
            text = text.dropLastCharacters (1);
    }

    if (sourceBpmEditor.getText() != text)
        sourceBpmEditor.setText (text, false);

    juce::String description;

    if (manual)
        description = "Source BPM " + text + " (manual). Type a value from 20 to 300, or AUTO to use the detected tempo.";
    else if (analysed.ok && analysed.analysis.valid && analysed.analysis.bpm > 0.0)
        description = "Source BPM automatic (detected " + juce::String (analysed.analysis.bpm, 1)
                    + "). Type a value from 20 to 300 to override.";
    else
        description = "Source BPM automatic. Type a value from 20 to 300 to override.";

    if (sourceBpmEditor.getDescription() != description)
    {
        sourceBpmEditor.setDescription (description);
        sourceBpmEditor.setTitle (description);

        if (auto* handler = sourceBpmEditor.getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
    }
}

void VortexAudioProcessorEditor::commitSourceBpmEditor()
{
    const auto raw = sourceBpmEditor.getText().trim();

    if (raw.isEmpty() || raw.equalsIgnoreCase ("AUTO"))
    {
        applyManualSourceBpm (0.0);
        refreshSourceBpmEditor (true);
        return;
    }

    bool numeric = raw.isNotEmpty();
    int dotCount = 0;

    for (int i = 0; i < raw.length(); ++i)
    {
        const auto ch = raw[i];
        numeric = numeric && ((ch >= '0' && ch <= '9') || ch == '.');

        if (ch == '.')
            ++dotCount;
    }

    numeric = numeric && dotCount <= 1;
    const double parsed = numeric ? raw.getDoubleValue() : 0.0;

    if (! numeric || ! vortex::tempo::isValidSourceBpm (parsed))
    {
        setStatus ("Enter a source BPM from 20 to 300, or AUTO to use the detected tempo.", true);
        refreshSourceBpmEditor (true);
        return;
    }

    applyManualSourceBpm (parsed);
    refreshSourceBpmEditor (true);
}

juce::String VortexAudioProcessorEditor::baseNameForFile() const
{
    if (analysed.ok)
    {
        const juce::File source (juce::String (analysed.sourceName));
        return source.getFileNameWithoutExtension();
    }

    return "Vortex Loop";
}

vortex::engine::EngineRequest VortexAudioProcessorEditor::makeRequest() const
{
    const auto state = processorRef.getSessionState();

    vortex::engine::EngineRequest request;
    request.inputPath = state.samplePath.toStdString();
    request.loopSettings.bars = state.bars;
    request.loopSettings.beatsPerBar = 4;
    request.loopSettings.slicesPerBar = state.slicesPerBar;
    request.loopSettings.targetBpm = effectiveTargetBpm();
    request.loopSettings.transposeSemitones = state.transposeSemitones;
    request.loopSettings.transientSensitivity = static_cast<double> (state.transientSensitivity);

    switch (state.chopLengthMode)
    {
        case 0:  request.loopSettings.chopLength = vortex::loop::ChopLength::QuarterBar; break;
        case 1:  request.loopSettings.chopLength = vortex::loop::ChopLength::HalfBar; break;
        case 2:  request.loopSettings.chopLength = vortex::loop::ChopLength::Bar; break;
        case 3:  request.loopSettings.chopLength = vortex::loop::ChopLength::TwoBars; break;
        case 4:  request.loopSettings.chopLength = vortex::loop::ChopLength::FourBars; break;
        case 5:  request.loopSettings.chopLength = vortex::loop::ChopLength::Transient; break;
        default: request.loopSettings.chopLength = vortex::loop::ChopLength::Grid; break;
    }
    request.manualSourceBpm = state.manualSourceBpm;
    request.variationSeed = state.variationSeed;
    request.arrangementRequest.bars = state.bars;
    request.arrangementRequest.seed = state.variationSeed;

    // Onyx renders all six seeded variations every time; legacy saved
    // variationStyle values are read but ignored by design.
    request.variationStyles.clear();
    return request;
}

void VortexAudioProcessorEditor::startVariationDrag (int index)
{
    if (index < 0 || static_cast<size_t> (index) >= exportedVariations.size())
        return;

    // Recover only this variation. Rebuilding the tile collection from
    // inside its mouse callback would destroy the component mid-event.
    if (! exportedVariations[static_cast<size_t> (index)].file.existsAsFile()
        && ! exportVariationFile (index))
        return;

    const auto& file = exportedVariations[static_cast<size_t> (index)].file;

    if (! file.existsAsFile())
        return;

    const int localIndex = index - (arrangementMode ? 6 : 0);
    auto* source = localIndex >= 0 && localIndex < static_cast<int> (variationTiles.size())
                       ? variationTiles[static_cast<size_t> (localIndex)].get()
                       : nullptr;

    performExternalDragDropOfFiles ({ file.getFullPathName() }, false, source,
                                    [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this)]
                                    {
                                        if (safe != nullptr)
                                            safe->setStatus ("Variation drag finished - keep the file wherever you dropped it.", false);
                                    });
}

void VortexAudioProcessorEditor::startExportDrag()
{
    if (viewState() != ViewState::Ready)
        return;

    juce::File fileToDrag;

    if (chopsMode || fxMode)
    {
        if (chopsFinalClip == nullptr)
            return;

        if (! ensureChopsFinalFile())
            return;

        fileToDrag = chopsFinalFile;
    }
    else
    {
        if (! lastExportedFile.existsAsFile())
        {
            if (! rendered.ok)
                return;

            exportRenderedLoop();
        }

        fileToDrag = lastExportedFile;
    }

    if (! fileToDrag.existsAsFile())
        return;

    performExternalDragDropOfFiles ({ fileToDrag.getFullPathName() }, false, &mainRow,
                                    [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this)]
                                    {
                                        if (safe != nullptr)
                                            safe->setStatus ("Drag finished - keep the file wherever you dropped it.", false);
                                    });
}

bool VortexAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (files.size() != 1)
        return false;

    const auto extension = juce::File (files[0]).getFileExtension().toLowerCase();
    return extension == ".wav" || extension == ".aif" || extension == ".aiff"
        || extension == ".flac" || extension == ".mp3" || extension == ".ogg";
}

void VortexAudioProcessorEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dropHighlight = true;
    waveView.setDropHighlight (true);
    repaint (24, 70, 588, 256);
}

void VortexAudioProcessorEditor::fileDragExit (const juce::StringArray&)
{
    dropHighlight = false;
    waveView.setDropHighlight (false);
    repaint (24, 70, 588, 256);
}

void VortexAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHighlight = false;
    waveView.setDropHighlight (false);
    repaint (24, 70, 588, 256);

    if (files.isEmpty())
        return;

    const juce::File dropped (files[0]);

    if (dropped.existsAsFile())
        beginLoad (dropped);
}

//==============================================================================
// Synced preview
//==============================================================================
std::shared_ptr<const vortex::AudioClip> VortexAudioProcessorEditor::previewClipForSelection (int selection) const
{
    if (selection == sourceSelection)
        return sourcePreviewClip;

    if (selection == -1)
        return (chopsMode || fxMode) ? chopsFinalClip : mainPreviewClip;

    if (selection < 0)
        return nullptr;

    if (static_cast<size_t> (selection) >= exportedVariations.size())
        return nullptr;

    return exportedVariations[static_cast<size_t> (selection)].previewClip;
}

void VortexAudioProcessorEditor::publishPreview (const std::shared_ptr<const vortex::AudioClip>& clip)
{
    if (clip == installedPreviewClip)
        return;

    if (installedPreviewGeneration != 0 && installedPreviewClip != nullptr)
        retiredPreviews.push_back ({ installedPreviewGeneration, installedPreviewClip });

    installedPreviewClip = clip;
    installedPreviewGeneration = ++nextPreviewGeneration;
    processorRef.installPreviewClip (installedPreviewClip.get(), installedPreviewGeneration);
}

void VortexAudioProcessorEditor::reapRetiredPreviews()
{
    // A retired clip is safe to free only once the audio thread has completed
    // a block on a *newer* generation. ack == retired.generation would still
    // allow a block that is currently using that clip to be in flight.
    const auto acked = processorRef.getAcknowledgedPreviewGeneration();

    retiredPreviews.erase (std::remove_if (retiredPreviews.begin(), retiredPreviews.end(),
                                           [acked] (const RetiredPreview& retired)
                                           {
                                               return retired.generation < acked;
                                           }),
                           retiredPreviews.end());
}

void VortexAudioProcessorEditor::applyPreviewClip (int selection)
{
    const auto clip = previewClipForSelection (selection);

    if (clip == nullptr)
    {
        previewOn = false;
        previewSelection = noSelection;
        processorRef.setPreviewEnabled (false);
        updatePreviewVisuals();
        updatePlayheads (-1.0f);
        return;
    }

    previewSelection = selection;
    publishPreview (clip);
    processorRef.setPreviewEnabled (true);
    previewOn = true;
    updatePreviewVisuals();
}

void VortexAudioProcessorEditor::selectPreview (int selection, bool startPlaying)
{
    if (previewClipForSelection (selection) == nullptr)
        return;

    if (! startPlaying)
    {
        setPreviewOn (false);
        return;
    }

    // Swapping the clip (or starting on a previously paused one) while the
    // previous clip is still installed: fade out first, then publish and
    // re-enable so the new clip fades in cleanly instead of clicking.
    const auto clip = previewClipForSelection (selection);
    const bool needsFadeSwitch = installedPreviewClip != nullptr && installedPreviewClip != clip;

    if (needsFadeSwitch)
    {
        previewSelection = selection;
        previewOn = true;
        const int token = ++previewSwitchToken;
        processorRef.setPreviewEnabled (false);
        updatePreviewVisuals();
        updatePlayheads (-1.0f);

        auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);
        juce::Timer::callAfterDelay (45, [safe, token, selection]
        {
            if (safe == nullptr || safe->previewSwitchToken != token || ! safe->previewOn)
                return;

            safe->applyPreviewClip (selection);
            safe->reapRetiredPreviews();
        });
        return;
    }

    ++previewSwitchToken;
    applyPreviewClip (selection);
}

void VortexAudioProcessorEditor::setPreviewOn (bool shouldPlay)
{
    if (shouldPlay)
        return;

    ++previewSwitchToken;
    previewOn = false;
    processorRef.setPreviewEnabled (false);
    updatePreviewVisuals();
    updatePlayheads (-1.0f);
}

void VortexAudioProcessorEditor::stopPreviewAndClearClip()
{
    previewOn = false;
    previewSelection = noSelection;
    processorRef.setPreviewEnabled (false);
    const int token = ++previewSwitchToken;

    updatePreviewVisuals();
    updatePlayheads (-1.0f);

    if (installedPreviewClip == nullptr)
        return;

    // Let the audio thread fade out (~8 ms) before dropping the clip; clear the
    // installed clip a little after that so the fade is not cut short.
    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);
    juce::Timer::callAfterDelay (45, [safe, token]
    {
        if (safe == nullptr || safe->previewSwitchToken != token)
            return;

        safe->publishPreview (nullptr);
        safe->reapRetiredPreviews();
    });
}

void VortexAudioProcessorEditor::onTileClicked (int selection)
{
    if (previewClipForSelection (selection) == nullptr)
        return;

    if (previewOn && previewSelection == selection)
        setPreviewOn (false);
    else
        selectPreview (selection, true);
}

void VortexAudioProcessorEditor::updatePreviewVisuals()
{
    previewButton.setPlaying (previewOn);
    previewButton.setEnabled (hasAnyPreviewClip() && job == nullptr && ! chopsRendering);
    inputButton.setVisible (analysed.ok && job == nullptr && ! chopsRendering && viewState() != ViewState::Rendering);
    inputButton.setPlaying (previewOn && previewSelection == sourceSelection);
    mainRow.setSelected (previewSelection == -1);

    const auto tileOffset = arrangementMode ? size_t { 6 } : size_t { 0 };
    for (size_t i = 0; i < variationTiles.size(); ++i)
        variationTiles[i]->setSelected (previewSelection == static_cast<int> (i + tileOffset));

    updateWaveDisplay();

    if (! previewOn)
        updatePlayheads (-1.0f);

    repaint (0, 0, getWidth(), 52);
    repaint (24, 70, 588, 256);
}

void VortexAudioProcessorEditor::updatePlayheads (float phase)
{
    const bool mainPlaying = previewOn && previewSelection == -1;
    const bool sourcePlaying = previewOn && previewSelection == sourceSelection;

    waveView.setPlayhead (mainPlaying || sourcePlaying ? phase : -1.0f);
    mainRow.setPlayhead (mainPlaying ? phase : -1.0f);

    const auto tileOffset = arrangementMode ? size_t { 6 } : size_t { 0 };
    for (size_t i = 0; i < variationTiles.size(); ++i)
    {
        const bool selected = previewOn && previewSelection == static_cast<int> (i + tileOffset);
        variationTiles[i]->setPlayhead (selected ? phase : -1.0f);
    }
}

void VortexAudioProcessorEditor::onInputClicked()
{
    if (job != nullptr || chopsRendering || ! analysed.ok || previewClipForSelection (sourceSelection) == nullptr)
        return;

    if (previewOn && previewSelection == sourceSelection)
        setPreviewOn (false);
    else
        selectPreview (sourceSelection, true);
}

//==============================================================================
// Chops mode
//==============================================================================
bool VortexAudioProcessorEditor::isChopSwapAnimating() const
{
    for (const auto& tile : chopTiles)
        if (tile != nullptr && tile->isSwapAnimating())
            return true;

    return false;
}

int VortexAudioProcessorEditor::chopPageCount() const
{
    if (fxMode)
        return 1;

    const int total = rendered.ok ? rendered.plan.sliceCount : static_cast<int> (chopEdits.size());
    return std::max (1, (total + m::padSlots - 1) / m::padSlots);
}

void VortexAudioProcessorEditor::setChopsMode (bool enabled)
{
    if (job != nullptr || chopsRendering || (chopsMode == enabled && (! enabled || ! arrangementMode) && ! fxMode)) return;
    if (previewOn || previewSelection != noSelection) stopPreviewAndClearClip();
    chopsMode = enabled;
    arrangementMode = false;
    fxMode = false;
    persistChopsState();
    if (chopsMode) syncChopsFromRender();
    else rebuildVariationTiles();
    layoutSurface();
    updateControls();
}

void VortexAudioProcessorEditor::setArrangementMode (bool enabled)
{
    if (job != nullptr || chopsRendering || (arrangementMode == enabled && ! chopsMode && ! fxMode)) return;
    if (enabled && (! rendered.ok || rendered.arrangements.size() != 4 || rendered.arrangementAudio.size() != 4)) return;
    if (previewOn || previewSelection != noSelection) stopPreviewAndClearClip();
    chopsMode = false;
    arrangementMode = enabled;
    fxMode = false;
    persistChopsState();
    rebuildVariationTiles();
    layoutSurface();
    updateControls();
}

void VortexAudioProcessorEditor::setFxMode (bool enabled)
{
    if (job != nullptr || chopsRendering || (fxMode == enabled && (! enabled || ! chopsMode))) return;
    if (previewOn || previewSelection != noSelection) stopPreviewAndClearClip();
    chopsMode = false;
    arrangementMode = false;
    fxMode = enabled;
    ++chopUiRevision;
    persistChopsState();
    if (fxMode) syncChopsFromRender();
    else rebuildVariationTiles();
    layoutSurface();
    updateControls();
}

void VortexAudioProcessorEditor::persistChopsState()
{
    auto state = processorRef.getSessionState();
    state.chopsMode = chopsMode;
    state.chopEdits = chopEdits;
    state.fxMode = fxMode;
    state.fxSlots = fxSlots;

    if (rendered.ok && rendered.plan.valid && ! chopEdits.empty()
        && static_cast<int> (chopEdits.size()) == rendered.plan.sliceCount
        && vortex::chops::validateChops (rendered.plan, chopEdits))
    {
        state.chopBars = rendered.plan.bars;
        state.chopSlicesPerBar = rendered.plan.slicesPerBar;
        state.chopTransposeSemitones = rendered.plan.pitchSemitones;
        state.chopSourceBpm = rendered.plan.sourceBpm;
        state.chopTargetBpm = rendered.plan.targetBpm;
    }
    else
    {
        state.chopBars = 0;
        state.chopSlicesPerBar = 0;
        state.chopTransposeSemitones = 0;
        state.chopSourceBpm = 0.0;
        state.chopTargetBpm = 0.0;
    }

    processorRef.setSessionState (state);
}

void VortexAudioProcessorEditor::syncChopsFromRender()
{
    if (! rendered.ok)
    {
        chopEdits.clear();
        chopPeaks.clear();
        chopsPage = 0;
        clearChopsFinalOutput();
        persistChopsState();
    }
    else
    {
        const auto session = processorRef.getSessionState();
        const auto& plan = rendered.plan;
        const bool signatureMatches = session.chopBars == plan.bars
                                   && session.chopSlicesPerBar == plan.slicesPerBar
                                   && session.chopTransposeSemitones == plan.pitchSemitones
                                   && std::abs (session.chopSourceBpm - plan.sourceBpm) < 0.01
                                   && std::abs (session.chopTargetBpm - plan.targetBpm) < 0.01;
        std::string error;

        if (! signatureMatches || ! vortex::chops::validateChops (plan, chopEdits, &error))
        {
            chopEdits = vortex::chops::defaultChops (plan);
            clearChopsFinalOutput();
        }

        rebuildChopPeaks();
        chopsPage = juce::jlimit (0, chopPageCount() - 1, chopsPage);
        persistChopsState();
    }

    ++chopUiRevision;
}

void VortexAudioProcessorEditor::rebuildChopPeaks()
{
    chopPeaks.clear();

    if (! rendered.ok || rendered.plan.sliceCount <= 0 || rendered.plan.sliceMarkers.size() < 2)
        return;

    chopPeaks.resize (static_cast<size_t> (rendered.plan.sliceCount));

    for (int slice = 0; slice < rendered.plan.sliceCount; ++slice)
        chopPeaks[static_cast<size_t> (slice)] = computeRangePeaks (rendered.loopAudio,
                                                                   rendered.plan.sliceMarkers[static_cast<size_t> (slice)],
                                                                   rendered.plan.sliceMarkers[static_cast<size_t> (slice + 1)],
                                                                   36);
}

void VortexAudioProcessorEditor::resetChopEdits()
{
    if (! rendered.ok)
        return;

    chopEdits = vortex::chops::defaultChops (rendered.plan);
    chopsPage = 0;
    rebuildChopPeaks();
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    setStatus ("Chops reset to the original order.", false);
    updateControls();
}

void VortexAudioProcessorEditor::clearChopsFinalOutput()
{
    const bool hadOutput = chopsFinalClip != nullptr || chopsOutputReady || chopsFinalFile != juce::File();

    if (chopsFinalFile.existsAsFile())
        chopsFinalFile.deleteFile();

    chopsFinalFile = juce::File();
    chopsFinalClip.reset();
    chopsFinalPeaks.clear();
    chopsOutputReady = false;

    if (hadOutput)
        ++waveRevision;

    if ((chopsMode || fxMode) && previewSelection == -1)
        stopPreviewAndClearClip();
}

bool VortexAudioProcessorEditor::writeChopsFinalFile (std::string* error)
{
    auto fail = [error] (const std::string& message)
    {
        if (error != nullptr)
            *error = message;

        return false;
    };

    if (chopsFinalClip == nullptr || chopsFinalClip->isEmpty())
        return fail ("the final chops loop is not rendered yet");

    if (! rendered.ok)
        return fail ("the rendered loop is no longer available");

    vortex::io::ExportSettings settings;
    settings.directory = renderFolder().getFullPathName().toStdString();
    settings.baseName = baseNameForFile().toStdString();
    settings.writeSlices = false;
    settings.variantSuffix = vortex::fx::anyEnabled (vortex::fx::FxChain { fxSlots }) ? "FX" : "Chops";

    vortex::io::ExportResult result;
    std::string exportError;

    if (! vortex::io::exportLoop (*chopsFinalClip, rendered.plan, rendered.analysis.key,
                                  settings, result, &exportError))
        return fail (exportError.empty() ? "could not write the final chops WAV" : exportError);

    chopsFinalFile = juce::File (juce::String (result.loopPath));
    return chopsFinalFile.existsAsFile();
}

bool VortexAudioProcessorEditor::ensureChopsFinalFile()
{
    if (chopsFinalFile.existsAsFile())
        return true;

    if (chopsFinalClip == nullptr)
        return false;

    std::string error;

    if (! writeChopsFinalFile (&error))
    {
        setStatus ("Could not write the final chops WAV: " + juce::String (error), true);
        return false;
    }

    return true;
}

void VortexAudioProcessorEditor::beginRenderChops()
{
    if (job != nullptr || chopsRendering || ! rendered.ok)
        return;

    std::string error;

    if (! vortex::chops::validateChops (rendered.plan, chopEdits, &error))
    {
        chopEdits = vortex::chops::defaultChops (rendered.plan);
        rebuildChopPeaks();
        ++chopUiRevision;
        persistChopsState();
    }

    cancelChopsJob();
    stopPreviewAndClearClip();
    clearChopsFinalOutput();
    renderNotice.clear();
    ++waveRevision;

    const auto jobId = ++nextChopsJobId;
    activeChopsJobId = jobId;
    chopsRendering = true;
    heroPercent = -1;

    setStatus ("Rendering chops " + onyx::midDot() + " building the final loop...", false);
    updateReadouts();
    updateControls();

    auto finished = [safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this), jobId]
                    (vortex::AudioClip audio, const juce::String& jobError)
    {
        if (safe != nullptr)
            safe->onChopsFinished (std::move (audio), jobError, jobId);
    };

    // MIX scales the depth of every rack slot inside the render; the master
    // filter, FX-only mode and the tail are applied in the same worker pass.
    chopsJob = std::make_unique<VortexChopsJob> (rendered.loopAudio, rendered.plan, chopEdits,
                                                 vortex::fx::FxChain { fxSlots },
                                                 makeFxMasterSettings(),
                                                 chopFadeMs,
                                                 stretcher, std::move (finished));
    chopsJob->startThread (juce::Thread::Priority::normal);
    updateControls();
}

void VortexAudioProcessorEditor::onChopsFinished (vortex::AudioClip audio, const juce::String& error, std::uint64_t jobId)
{
    if (jobId == 0 || jobId != activeChopsJobId || chopsJob == nullptr)
        return;

    activeChopsJobId = 0;
    chopsJob->signalThreadShouldExit();
    chopsJob->stopThread (2000);

    if (! chopsJob->isThreadRunning())
        chopsJob.reset();
    else
        retiredChopsJobs.push_back (std::move (chopsJob));

    chopsRendering = false;
    heroPercent = -1;

    if (error.isNotEmpty() || audio.isEmpty())
    {
        ++chopUiRevision;
        setStatus ("Chops render failed: " + (error.isNotEmpty() ? error : juce::String ("empty output")), true);
        updateReadouts();
        updateControls();
        return;
    }

    clearChopsFinalOutput();
    chopsFinalClip = std::make_shared<vortex::AudioClip> (std::move (audio));
    chopsFinalPeaks = computePeaks (*chopsFinalClip, 220);
    chopsOutputReady = true;
    ++waveRevision;

    std::string exportError;
    const bool wroteFile = writeChopsFinalFile (&exportError);

    if (! wroteFile)
        renderNotice = "Final chops WAV could not be written";
    else
        renderNotice.clear();

    ++chopUiRevision;
    updateReadouts();
    updateControls();

    if (! wroteFile)
    {
        setStatus ("Final chops loop rendered, but the WAV could not be written: " + juce::String (exportError), true);
        return;
    }

    int edited = 0;

    for (const auto& edit : chopEdits)
        if (edit.pitchSemitones != 0 || edit.repeat != 1 || edit.reverse || edit.muted)
            ++edited;

    juce::String text;
    text << "Final chops loop ready: " << juce::String (rendered.plan.bars) << " bars at "
         << juce::String (rendered.plan.targetBpm, 1) << " BPM " << onyx::midDot() << " "
         << juce::String (rendered.plan.sliceCount) << " chops";

    if (edited > 0)
        text << " " << onyx::midDot() << " " << juce::String (edited) << " edited";

    if (chopsFinalFile.existsAsFile())
        text << " " << onyx::midDot() << " " << chopsFinalFile.getFileName();

    setStatus (text, false);
}

void VortexAudioProcessorEditor::updateChopTiles()
{
    const auto state = viewState();
    const bool active = (chopsMode || fxMode) && state == ViewState::Ready;
    const bool busy = job != nullptr || chopsRendering;
    const int pageStart = fxMode ? 0 : chopsPage * m::padSlots;

    const bool padIdle = active && ! busy;
    const bool hasChopDrag = chopDragSource >= 0 || chopDragGhost.isValid();
    const bool hasFxDrag = fxAmountDragSlot >= 0 && (! fxMode || ! padIdle);

    if ((! padIdle && hasChopDrag) || hasFxDrag)
    {
        chopDragSource = -1;
        chopDragTarget = -1;
        chopDragGhost = {};

        if (hasFxDrag)
        {
            fxAmountDragSlot = -1;
            fxAmountDragPreview = -1;
        }

        repaint (24, 398, 932, 246);
    }

    for (size_t i = 0; i < chopTiles.size(); ++i)
    {
        auto& tile = *chopTiles[i];
        const int col = static_cast<int> (i) % m::padCols;
        const bool reversedRow = static_cast<int> (i) >= m::padCols;
        const int slotIndex = pageStart + col;
        const int slotCount = fxMode ? static_cast<int> (fxSlots.size())
                                     : static_cast<int> (chopEdits.size());
        bool valid = active && slotIndex < slotCount && (! reversedRow || ! fxMode);

        if (valid && fxMode && fxCollapseUnused && slotIndex >= 0
            && ! fxSlots[static_cast<size_t> (slotIndex)].enabled)
            valid = false;

        tile.setVisible (valid);

        if (! valid)
            continue;

        if (fxMode)
        {
            const auto& slot = fxSlots[static_cast<size_t> (slotIndex)];

            tile.setInteractive (! busy);
            tile.setDimmed (false);
            tile.setDragState (false, false);
            const bool previewing = fxAmountDragSlot == slotIndex;
            const int previewAmount = previewing ? fxAmountDragPreview : slot.amount;
            const bool slotActive = slot.enabled || (previewing && previewAmount != slot.amount);
            tile.setFxSlot (slotIndex + 1,
                            juce::String (vortex::fx::fxName (slot.kind)),
                            juce::String (vortex::fx::fxVariantName (slot.kind, slot.variant)),
                            previewAmount, slot.tone, slotActive, previewing);
            continue;
        }

        const auto& edit = chopEdits[static_cast<size_t> (slotIndex)];
        std::vector<float> peaks;

        if (edit.sliceIndex != vortex::chops::kEmptySlice
            && static_cast<size_t> (edit.sliceIndex) < chopPeaks.size())
        {
            peaks = chopPeaks[static_cast<size_t> (edit.sliceIndex)];

            // The lower row always previews the reversed shape, the upper row
            // previews the slot exactly as it will render.
            if (edit.reverse != reversedRow)
                std::reverse (peaks.begin(), peaks.end());
        }

        tile.setInteractive (! busy);
        tile.setDimmed (false);
        tile.setDragState (! reversedRow && chopDragSource == slotIndex,
                           ! reversedRow && chopDragTarget == slotIndex && chopDragSource != slotIndex);
        tile.setContent (slotIndex + 1, edit.sliceIndex,
                         reversedRow ? juce::String (edit.sliceIndex == vortex::chops::kEmptySlice ? "Empty"
                                                                                               : "Reversed")
                                     : describeChopEdit (edit),
                         std::move (peaks), edit.muted,
                         reversedRow ? juce::String ("REV") : juce::String());
    }
}

void VortexAudioProcessorEditor::toggleChopReverse (int localSlot)
{
    if (job != nullptr || chopsRendering || ! chopsMode || fxMode || viewState() != ViewState::Ready
        || isChopSwapAnimating())
        return;

    const int slotIndex = chopsPage * m::padSlots + localSlot;

    if (slotIndex < 0 || slotIndex >= static_cast<int> (chopEdits.size()))
        return;

    auto& edit = chopEdits[static_cast<size_t> (slotIndex)];

    if (edit.sliceIndex == vortex::chops::kEmptySlice)
    {
        setStatus ("Slot " + juce::String (slotIndex + 1).paddedLeft ('0', 2) + " is empty.", true);
        return;
    }

    pushChopUndo();
    edit.reverse = ! edit.reverse;
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    setStatus ("Chop " + juce::String (slotIndex + 1).paddedLeft ('0', 2)
                   + (edit.reverse ? " plays reversed." : " plays forward."),
               false);
    updateControls();
}

void VortexAudioProcessorEditor::paintChopsPager (juce::Graphics& g) const
{
    if ((! chopsMode && ! fxMode) || viewState() != ViewState::Ready)
        return;

    const int total = rendered.ok ? rendered.plan.sliceCount : static_cast<int> (chopEdits.size());

    if (total <= 0 && ! fxMode)
        return;

    const int pages = chopPageCount();
    const int first = chopsPage * m::padSlots + 1;
    const int last = std::min (total, chopsPage * m::padSlots + m::padSlots);
    juce::String label;

    if (fxMode)
    {
        int enabledCount = 0;

        for (const auto& slot : fxSlots)
            if (slot.enabled)
                ++enabledCount;

        label << "Effect rack " << onyx::midDot() << " " << juce::String (enabledCount)
              << " of " << juce::String (vortex::fx::kMaxSlots) << " on";
        label << " " << onyx::midDot() << " "
              << (rendered.ok && rendered.plan.valid
                      ? "CLICK: ON/OFF " + onyx::midDot() + " WHEEL: AMOUNT " + onyx::midDot() + " RIGHT-CLICK: MENU"
                      : "SLICE THE LOOP FIRST");
    }
    else if (pages > 1)
        label << "Page " << juce::String (chopsPage + 1) << " / " << juce::String (pages)
              << " " << onyx::midDot() << " "
              << juce::String (first).paddedLeft ('0', 2) << "-" << juce::String (last).paddedLeft ('0', 2);
    else
        label << juce::String (total) << " chops";

    const auto font = onyx::uiFont (10.0f, true, 0.12f);
    constexpr float maxWidth = 320.0f;
    label = onyx::ellipsize (font, label.toUpperCase(), maxWidth);
    const float textIn = juce::jlimit (0.0f, 1.0f, chromeTextT);
    const float textAlpha = 0.35f + 0.65f * textIn;
    const float textShift = (1.0f - textIn) * 2.0f;

    g.setColour (onyx::faint.withMultipliedAlpha (textAlpha));
    g.setFont (font);
    g.drawText (label, juce::Rectangle<float> (m::padX, 406.0f + textShift, 560.0f, 24.0f),
                juce::Justification::centredRight, false);
}

void VortexAudioProcessorEditor::paintChopRows (juce::Graphics& g) const
{
    if ((! chopsMode && ! fxMode) || viewState() != ViewState::Ready)
        return;

    const float textIn = juce::jlimit (0.0f, 1.0f, chromeTextT);
    const float textAlpha = 0.35f + 0.65f * textIn;
    const auto font = onyx::uiFont (9.5f, true, 0.24f);

    g.setColour (onyx::faint.withMultipliedAlpha (textAlpha));
    g.setFont (font);

    if (fxMode)
    {
        g.drawText ("EFFECT CHAIN",
                    juce::Rectangle<float> (240.0f, 404.0f, 140.0f, 24.0f),
                    juce::Justification::centredLeft, false);
        g.drawText ("EFFECTS RUN FRONT TO BACK " + onyx::midDot() + " DISABLED SLOTS PASS THE DRY LOOP",
                    juce::Rectangle<float> (static_cast<float> (m::padX), 493.0f,
                                            static_cast<float> (m::padW), 14.0f),
                    juce::Justification::centred, false);
        return;
    }

    g.drawText ("FORWARD",
                juce::Rectangle<float> (240.0f, 404.0f, 140.0f, 24.0f),
                juce::Justification::centredLeft, false);

    g.setColour (onyx::faint.withMultipliedAlpha (textAlpha));
    g.setFont (font);
    g.drawText ("REVERSED  " + onyx::midDot() + "  CLICK A CHOP TO PLAY IT BACKWARDS",
                juce::Rectangle<float> (static_cast<float> (m::padX), 493.0f,
                                        static_cast<float> (m::padW), 14.0f),
                juce::Justification::centred, false);
}

void VortexAudioProcessorEditor::setChopPage (int page)
{
    page = juce::jlimit (0, chopPageCount() - 1, page);

    if (page == chopsPage)
        return;

    chopsPage = page;
    chopDragSource = -1;
    chopDragTarget = -1;
    chopDragGhost = {};
    ++chopUiRevision;
    updateControls();
}

void VortexAudioProcessorEditor::turnChopPage (int delta)
{
    if (! chopsMode || viewState() != ViewState::Ready || job != nullptr || chopsRendering
        || isChopSwapAnimating())
        return;

    setChopPage (chopsPage + delta);
}

int VortexAudioProcessorEditor::chopSlotAtScreen (juce::Point<int> screenPos) const
{
    const int pageStart = chopsPage * m::padSlots;

    for (size_t i = 0; i < chopTiles.size(); ++i)
    {
        if (static_cast<int> (i) >= m::padCols)
            break;

        if (! chopTiles[i]->isVisible())
            continue;

        if (! chopTiles[i]->getScreenBounds().contains (screenPos))
            continue;

        const int slotIndex = pageStart + static_cast<int> (i) % m::padCols;
        return slotIndex < static_cast<int> (chopEdits.size()) ? slotIndex : -1;
    }

    return -1;
}

void VortexAudioProcessorEditor::beginChopDrag (int localSlot)
{
    if (job != nullptr || chopsRendering || ! chopsMode || fxMode || viewState() != ViewState::Ready
        || isChopSwapAnimating())
        return;

    const int slotIndex = chopsPage * m::padSlots + localSlot;

    if (slotIndex < 0 || slotIndex >= static_cast<int> (chopEdits.size()))
        return;

    chopDragSource = slotIndex;
    chopDragTarget = slotIndex;

    if (localSlot >= 0 && localSlot < static_cast<int> (chopTiles.size()))
    {
        auto& tile = *chopTiles[static_cast<size_t> (localSlot)];
        chopDragGhost = tile.createComponentSnapshot (tile.getLocalBounds(), true, 1.0f);
        chopDragCursor = getLocalPoint (nullptr, tile.localPointToGlobal (tile.getLocalBounds().getCentre()));
    }

    updateChopTiles();
}

void VortexAudioProcessorEditor::updateChopDrag (int localSlot, juce::Point<int> screenPos)
{
    juce::ignoreUnused (localSlot);

    if (chopDragSource < 0)
        return;

    const auto localCursor = getLocalPoint (nullptr, screenPos);

    if (chopDragCursor != localCursor)
    {
        chopDragCursor = localCursor;
        repaint (24, 398, 932, 246);
    }

    const int target = chopSlotAtScreen (screenPos);

    if (target == chopDragTarget)
        return;

    chopDragTarget = target;
    updateChopTiles();
}

void VortexAudioProcessorEditor::endChopDrag (int localSlot, juce::Point<int> screenPos)
{
    juce::ignoreUnused (localSlot);

    if (chopDragSource < 0)
        return;

    const int source = chopDragSource;
    const int target = chopSlotAtScreen (screenPos);
    chopDragSource = -1;
    chopDragTarget = -1;
    chopDragGhost = {};
    repaint (24, 398, 932, 246);

    if (target < 0 || target >= static_cast<int> (chopEdits.size()) || source == target)
    {
        updateChopTiles();
        return;
    }

    // Place the dragged chop in the target slot. The copy keeps the source
    // slot as it is, so a chop can be repeated in several slots.
    pushChopUndo();

    chopEdits[static_cast<size_t> (target)] = chopEdits[static_cast<size_t> (source)];

    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    setStatus ("Chop " + juce::String (source + 1).paddedLeft ('0', 2) + " placed in slot "
                   + juce::String (target + 1).paddedLeft ('0', 2) + ".",
               false);
    updateControls();

    const int pageStart = chopsPage * m::padSlots;
    const int sourceLocal = source - pageStart;
    const int targetLocal = target - pageStart;

    if (sourceLocal >= 0 && sourceLocal < static_cast<int> (chopTiles.size())
        && targetLocal >= 0 && targetLocal < static_cast<int> (chopTiles.size()))
    {
        const auto sourcePos = chopTiles[static_cast<size_t> (sourceLocal)]->getBounds().getPosition();
        const auto targetPos = chopTiles[static_cast<size_t> (targetLocal)]->getBounds().getPosition();

        // The placed chop arrives from the slot it was dragged from.
        chopTiles[static_cast<size_t> (targetLocal)]->animateSwapFrom (sourcePos - targetPos);
    }
}

void VortexAudioProcessorEditor::showChopMenu (int localSlot, juce::Point<int> screenPos)
{
    if (job != nullptr || chopsRendering || ! chopsMode || viewState() != ViewState::Ready
        || isChopSwapAnimating())
        return;

    if (fxMode)
        return;

    const int slotIndex = chopsPage * m::padSlots + localSlot;

    if (slotIndex < 0 || slotIndex >= static_cast<int> (chopEdits.size()))
        return;

    const auto edit = chopEdits[static_cast<size_t> (slotIndex)];
    const int number = slotIndex + 1;
    const bool empty = edit.sliceIndex == vortex::chops::kEmptySlice;
    const bool hasNextSlot = slotIndex + 1 < static_cast<int> (chopEdits.size());

    juce::PopupMenu pitchMenu;

    for (int semitones = vortex::chops::kMinPitchSemitones;
         semitones <= vortex::chops::kMaxPitchSemitones;
         ++semitones)
    {
        const auto label = (semitones > 0 ? "+" : "") + juce::String (semitones) + " st";
        pitchMenu.addItem (100 + (semitones + 12), label, true, edit.pitchSemitones == semitones);
    }

    juce::PopupMenu menu;
    menu.addItem (1, "Reverse", ! empty, edit.reverse);
    menu.addSubMenu ("Pitch", pitchMenu, ! empty);
    menu.addItem (4, "Repeat " + multiplySign() + "2", ! empty, edit.repeat == 2);
    menu.addItem (5, "Repeat " + multiplySign() + "3", ! empty, edit.repeat == 3);
    menu.addItem (6, "Repeat " + multiplySign() + "4", ! empty, edit.repeat == 4);
    menu.addSeparator();
    menu.addItem (2, "Mute", ! empty, edit.muted);
    menu.addItem (7, "Duplicate To Next Slot", ! empty && hasNextSlot);
    menu.addItem (8, "Clear Slot", ! empty);
    menu.addSeparator();
    menu.addItem (9, "Shuffle Pad");
    menu.addItem (3, "Reset");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    menu.showMenuAsync (juce::PopupMenu::Options()
                            .withTargetScreenArea (juce::Rectangle<int> (screenPos.x, screenPos.y, 1, 1))
                            .withParentComponent (this),
                        [safe, slotIndex, number] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (slotIndex < 0 || slotIndex >= static_cast<int> (safe->chopEdits.size()))
                                return;

                            auto updated = safe->chopEdits[static_cast<size_t> (slotIndex)];
                            const int sliceIndex = updated.sliceIndex;
                            juce::String action;

                            if (result == 1)
                            {
                                updated.reverse = ! updated.reverse;
                                action = updated.reverse ? "reversed" : "set forward";
                            }
                            else if (result == 2)
                            {
                                updated.muted = ! updated.muted;
                                action = updated.muted ? "muted" : "unmuted";
                            }
                            else if (result == 3)
                            {
                                updated = vortex::chops::ChopEdit {};
                                updated.sliceIndex = sliceIndex;
                                action = "reset";
                            }
                            else if (result >= 4 && result <= 6)
                            {
                                updated.repeat = result - 2;
                                action = "repeated " + multiplySign() + juce::String (updated.repeat);
                            }
                            else if (result >= 100 && result <= 124)
                            {
                                updated.pitchSemitones = (result - 100) - 12;
                                action = updated.pitchSemitones == 0
                                             ? juce::String ("pitch reset")
                                             : "pitched " + signedInt (updated.pitchSemitones) + " st";
                            }
                            else if (result == 7)
                            {
                                if (slotIndex + 1 >= static_cast<int> (safe->chopEdits.size()))
                                    return;

                                safe->commitChopEdit (slotIndex + 1, updated,
                                                      "Chop " + juce::String (number).paddedLeft ('0', 2)
                                                          + " duplicated to slot "
                                                          + juce::String (number + 1).paddedLeft ('0', 2) + ".");
                                return;
                            }
                            else if (result == 8)
                            {
                                updated = vortex::chops::ChopEdit {};
                                updated.sliceIndex = vortex::chops::kEmptySlice;
                                action = "cleared";
                            }
                            else if (result == 9)
                            {
                                safe->shuffleChopPad();
                                return;
                            }
                            else
                            {
                                return;
                            }

                            safe->commitChopEdit (slotIndex, updated,
                                                  "Chop " + juce::String (number).paddedLeft ('0', 2) + " " + action + ".");
                        });
}

void VortexAudioProcessorEditor::commitFxSlot (int slotIndex, const vortex::fx::FxSlot& slot, const juce::String& status)
{
    if (! fxMode || slotIndex < 0 || slotIndex >= static_cast<int> (fxSlots.size()))
        return;

    fxSlots[static_cast<size_t> (slotIndex)] = slot;
    auto state = processorRef.getSessionState();
    state.fxPresetIndex = -1;
    processorRef.setSessionState (state);
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    setStatus (status, false);
    updateControls();
}

void VortexAudioProcessorEditor::openPresetBrowser (bool fxScope)
{
    if (job != nullptr || chopsRendering)
        return;

    presetBrowser.open (fxScope ? VortexPresetBrowser::Scope::Fx : VortexPresetBrowser::Scope::Chops);
}

void VortexAudioProcessorEditor::showPresetMenu()
{
    openPresetBrowser (fxMode);
}

void VortexAudioProcessorEditor::refreshPresetBrowser()
{
    const auto state = processorRef.getSessionState();
    const auto scope = presetBrowser.getScope();
    const auto tab = presetBrowser.getTab();
    std::vector<VortexPresetBrowser::Row> rows;
    const bool showBuiltIns = tab != VortexPresetBrowser::Tab::Overwrite;
    const bool favouritesOnly = tab == VortexPresetBrowser::Tab::Favourites;

    if (scope == VortexPresetBrowser::Scope::Fx)
    {
        if (showBuiltIns)
        {
            const auto presets = vortex::fx::fxPresets();

            for (int i = 0; i < static_cast<int> (presets.size()); ++i)
            {
                const auto& preset = presets[static_cast<size_t> (i)];
                const juce::String name (preset.name.c_str());
                const bool favourite = state.favouriteFxPresets.contains (name);

                if (favouritesOnly && ! favourite)
                    continue;

                int enabled = 0;

                for (const auto& slot : preset.slots)
                    if (slot.enabled)
                        ++enabled;

                VortexPresetBrowser::Row row;
                row.name = name;
                row.description = enabled > 0 ? juce::String (enabled) + (enabled == 1 ? " effect" : " effects")
                                              : juce::String ("Dry rack");
                row.user = false;
                row.index = i;
                row.favourite = favourite;
                rows.push_back (std::move (row));
            }
        }

        for (int i = 0; i < static_cast<int> (state.userFxPresets.size()); ++i)
        {
            const auto& preset = state.userFxPresets[static_cast<size_t> (i)];
            const bool favourite = state.favouriteFxPresets.contains (preset.name);

            if (favouritesOnly && ! favourite)
                continue;

            int enabled = 0;

            for (const auto& slot : preset.slots)
                if (slot.enabled)
                    ++enabled;

            VortexPresetBrowser::Row row;
            row.name = preset.name;
            row.description = juce::String ("User rack") + " " + onyx::midDot() + " "
                              + juce::String (enabled) + (enabled == 1 ? " effect" : " effects");
            row.user = true;
            row.index = i;
            row.favourite = favourite;
            rows.push_back (std::move (row));
        }
    }
    else
    {
        if (showBuiltIns)
        {
            const auto presets = vortex::chops::chopPresets();

            for (int i = 0; i < static_cast<int> (presets.size()); ++i)
            {
                const auto& preset = presets[static_cast<size_t> (i)];
                const juce::String name (preset.name.c_str());
                const bool favourite = state.favouriteChopPresets.contains (name);

                if (favouritesOnly && ! favourite)
                    continue;

                VortexPresetBrowser::Row row;
                row.name = name;
                row.description = juce::String (preset.description.c_str());
                row.user = false;
                row.index = i;
                row.favourite = favourite;
                rows.push_back (std::move (row));
            }
        }

        for (int i = 0; i < static_cast<int> (state.userChopPresets.size()); ++i)
        {
            const auto& preset = state.userChopPresets[static_cast<size_t> (i)];
            const bool favourite = state.favouriteChopPresets.contains (preset.name);

            if (favouritesOnly && ! favourite)
                continue;

            VortexPresetBrowser::Row row;
            row.name = preset.name;
            row.description = juce::String ("User pad") + " " + onyx::midDot() + " "
                              + juce::String (static_cast<int> (preset.edits.size())) + " chops";
            row.user = true;
            row.index = i;
            row.favourite = favourite;
            rows.push_back (std::move (row));
        }
    }

    presetBrowser.setRows (std::move (rows));
}

void VortexAudioProcessorEditor::loadPresetBrowserSelection()
{
    if (job != nullptr || chopsRendering)
        return;

    const auto* row = presetBrowser.getSelectedRow();

    if (row == nullptr)
        return;

    const bool fxScope = presetBrowser.getScope() == VortexPresetBrowser::Scope::Fx;

    if (! fxScope && (! rendered.ok || ! rendered.plan.valid))
    {
        presetBrowser.setNotice ("Slice a loop first, then load a chop preset.", true);
        setStatus ("Slice a loop before loading a chop preset.", true);
        updateControls();
        return;
    }

    const bool ok = row->user
                        ? (fxScope ? applyUserFxPreset (row->index) : applyUserChopPreset (row->index))
                        : (fxScope ? applyFxPreset (row->index) : applyChopPreset (row->index));

    if (ok)
    {
        presetBrowser.close();
        updateControls();
    }
}

void VortexAudioProcessorEditor::togglePresetBrowserFavourite()
{
    const auto* row = presetBrowser.getSelectedRow();

    if (row == nullptr)
        return;

    auto state = processorRef.getSessionState();
    auto& list = presetBrowser.getScope() == VortexPresetBrowser::Scope::Fx
                     ? state.favouriteFxPresets
                     : state.favouriteChopPresets;
    juce::String message;

    if (list.contains (row->name))
    {
        list.removeString (row->name);
        message = "Removed " + row->name + " from favourites.";
    }
    else
    {
        if (list.size() >= 256)
        {
            presetBrowser.setNotice ("Favourites are full (256 names) - remove one first.", true);
            return;
        }

        list.add (row->name);
        message = "Added " + row->name + " to favourites.";
    }

    processorRef.setSessionState (state);
    presetBrowser.setNotice (message, false);
    setStatus (message, false);
    refreshPresetBrowser();
}

void VortexAudioProcessorEditor::addUserPresetFromCurrent (const juce::String& name)
{
    const auto trimmed = name.trim().substring (0, 60);

    if (trimmed.isEmpty())
    {
        presetBrowser.setNotice ("Type a preset name first.", true);
        return;
    }

    auto state = processorRef.getSessionState();
    const bool fxScope = presetBrowser.getScope() == VortexPresetBrowser::Scope::Fx;

    if (fxScope)
    {
        if (state.userFxPresets.size() >= 64)
        {
            presetBrowser.setNotice ("User FX preset storage is full (64) - delete one first.", true);
            return;
        }

        for (const auto& preset : vortex::fx::fxPresets())
            if (trimmed == juce::String (preset.name.c_str()))
            {
                presetBrowser.setNotice ("That name belongs to a built-in preset - choose another.", true);
                return;
            }

        for (const auto& preset : state.userFxPresets)
            if (preset.name == trimmed)
            {
                presetBrowser.setNotice ("A saved preset with that name already exists - use Overwrite.", true);
                return;
            }

        auto slots = fxSlots;

        if (slots.empty())
            slots = vortex::fx::defaultChain();

        if (static_cast<int> (slots.size()) > vortex::fx::kMaxSlots)
            slots.resize (static_cast<size_t> (vortex::fx::kMaxSlots));

        while (static_cast<int> (slots.size()) < vortex::fx::kMaxSlots)
            slots.push_back ({});

        vortex::fx::FxChain chain;
        chain.slots = slots;

        if (! vortex::fx::validateChain (chain))
        {
            presetBrowser.setNotice ("The current effect rack is not valid to save.", true);
            return;
        }

        state.userFxPresets.push_back ({ trimmed, std::move (slots) });
        processorRef.setSessionState (state);
        presetBrowser.setNotice ("Saved FX preset \"" + trimmed + "\".", false);
        setStatus ("Saved FX preset " + trimmed + ".", false);
        refreshPresetBrowser();
        return;
    }

    if (! rendered.ok || ! rendered.plan.valid || chopEdits.empty()
        || static_cast<int> (chopEdits.size()) != rendered.plan.sliceCount
        || ! vortex::chops::validateChops (rendered.plan, chopEdits))
    {
        presetBrowser.setNotice ("Slice a loop first so there is a chop pad to save.", true);
        return;
    }

    if (state.userChopPresets.size() >= 64)
    {
        presetBrowser.setNotice ("User chop preset storage is full (64) - delete one first.", true);
        return;
    }

    for (const auto& preset : vortex::chops::chopPresets())
        if (trimmed == juce::String (preset.name.c_str()))
        {
            presetBrowser.setNotice ("That name belongs to a built-in preset - choose another.", true);
            return;
        }

    for (const auto& preset : state.userChopPresets)
        if (preset.name == trimmed)
        {
            presetBrowser.setNotice ("A saved preset with that name already exists - use Overwrite.", true);
            return;
        }

    state.userChopPresets.push_back ({ trimmed, chopEdits });
    processorRef.setSessionState (state);
    presetBrowser.setNotice ("Saved chop preset \"" + trimmed + "\".", false);
    setStatus ("Saved chop preset " + trimmed + ".", false);
    refreshPresetBrowser();
}

void VortexAudioProcessorEditor::overwriteUserPresetFromCurrent()
{
    const auto* row = presetBrowser.getSelectedRow();

    if (row == nullptr || ! row->user)
    {
        presetBrowser.setNotice ("Select a saved user preset to overwrite.", true);
        return;
    }

    auto state = processorRef.getSessionState();
    const bool fxScope = presetBrowser.getScope() == VortexPresetBrowser::Scope::Fx;

    if (fxScope)
    {
        if (row->index < 0 || row->index >= static_cast<int> (state.userFxPresets.size()))
            return;

        auto slots = fxSlots;

        if (slots.empty())
            slots = vortex::fx::defaultChain();

        if (static_cast<int> (slots.size()) > vortex::fx::kMaxSlots)
            slots.resize (static_cast<size_t> (vortex::fx::kMaxSlots));

        while (static_cast<int> (slots.size()) < vortex::fx::kMaxSlots)
            slots.push_back ({});

        vortex::fx::FxChain chain;
        chain.slots = slots;

        if (! vortex::fx::validateChain (chain))
        {
            presetBrowser.setNotice ("The current effect rack is not valid to save.", true);
            return;
        }

        const auto presetName = state.userFxPresets[static_cast<size_t> (row->index)].name;
        state.userFxPresets[static_cast<size_t> (row->index)] = { presetName, std::move (slots) };
        processorRef.setSessionState (state);
        presetBrowser.setNotice ("Overwrote FX preset \"" + presetName + "\".", false);
        setStatus ("Overwrote FX preset " + presetName + ".", false);
        refreshPresetBrowser();
        return;
    }

    if (row->index < 0 || row->index >= static_cast<int> (state.userChopPresets.size()))
        return;

    if (! rendered.ok || ! rendered.plan.valid || chopEdits.empty()
        || static_cast<int> (chopEdits.size()) != rendered.plan.sliceCount
        || ! vortex::chops::validateChops (rendered.plan, chopEdits))
    {
        presetBrowser.setNotice ("Slice a matching loop first so there is a chop pad to save.", true);
        return;
    }

    const auto presetName = state.userChopPresets[static_cast<size_t> (row->index)].name;
    state.userChopPresets[static_cast<size_t> (row->index)] = { presetName, chopEdits };
    processorRef.setSessionState (state);
    presetBrowser.setNotice ("Overwrote chop preset \"" + presetName + "\".", false);
    setStatus ("Overwrote chop preset " + presetName + ".", false);
    refreshPresetBrowser();
}

void VortexAudioProcessorEditor::deleteSelectedUserPreset()
{
    const auto* row = presetBrowser.getSelectedRow();

    if (row == nullptr || ! row->user)
    {
        presetBrowser.setNotice ("Select a saved user preset to delete.", true);
        return;
    }

    auto state = processorRef.getSessionState();
    const bool fxScope = presetBrowser.getScope() == VortexPresetBrowser::Scope::Fx;

    if (fxScope)
    {
        if (row->index < 0 || row->index >= static_cast<int> (state.userFxPresets.size()))
            return;

        const auto presetName = state.userFxPresets[static_cast<size_t> (row->index)].name;
        state.userFxPresets.erase (state.userFxPresets.begin() + row->index);
        state.favouriteFxPresets.removeString (presetName);
        processorRef.setSessionState (state);
        presetBrowser.setNotice ("Deleted FX preset \"" + presetName + "\".", false);
        setStatus ("Deleted FX preset " + presetName + ".", false);
        refreshPresetBrowser();
        return;
    }

    if (row->index < 0 || row->index >= static_cast<int> (state.userChopPresets.size()))
        return;

    const auto presetName = state.userChopPresets[static_cast<size_t> (row->index)].name;
    state.userChopPresets.erase (state.userChopPresets.begin() + row->index);
    state.favouriteChopPresets.removeString (presetName);
    processorRef.setSessionState (state);
    presetBrowser.setNotice ("Deleted chop preset \"" + presetName + "\".", false);
    setStatus ("Deleted chop preset " + presetName + ".", false);
    refreshPresetBrowser();
}

bool VortexAudioProcessorEditor::applyFxSlots (const std::vector<vortex::fx::FxSlot>& slots,
                                               const juce::String& label,
                                               int builtInIndex)
{
    auto normalized = slots;

    if (normalized.empty())
        normalized = vortex::fx::defaultChain();

    if (static_cast<int> (normalized.size()) > vortex::fx::kMaxSlots)
        normalized.resize (static_cast<size_t> (vortex::fx::kMaxSlots));

    while (static_cast<int> (normalized.size()) < vortex::fx::kMaxSlots)
        normalized.push_back ({});

    vortex::fx::FxChain chain;
    chain.slots = normalized;

    if (! vortex::fx::validateChain (chain))
        return false;

    fxSlots = std::move (normalized);
    auto state = processorRef.getSessionState();
    state.fxPresetIndex = builtInIndex;
    processorRef.setSessionState (state);
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    setStatus (label, false);
    updateControls();
    return true;
}

bool VortexAudioProcessorEditor::applyFxPreset (int index)
{
    const auto presets = vortex::fx::fxPresets();

    if (index < 0 || index >= static_cast<int> (presets.size()))
        return false;

    if (! fxMode)
        setFxMode (true);

    const juce::String name (presets[static_cast<size_t> (index)].name.c_str());
    return applyFxSlots (vortex::fx::fxPresetSlots (index),
                         "FX preset " + name + ".", index);
}

bool VortexAudioProcessorEditor::applyUserFxPreset (int index)
{
    const auto state = processorRef.getSessionState();

    if (index < 0 || index >= static_cast<int> (state.userFxPresets.size()))
        return false;

    if (! fxMode)
        setFxMode (true);

    const auto& preset = state.userFxPresets[static_cast<size_t> (index)];

    if (! applyFxSlots (preset.slots, "User FX preset " + preset.name + ".", -1))
    {
        if (presetBrowser.isOpen())
            presetBrowser.setNotice ("That saved FX preset is not valid.", true);
        return false;
    }

    return true;
}

void VortexAudioProcessorEditor::showGenerateMenu()
{
    if (job != nullptr || chopsRendering || viewState() != ViewState::Ready || ! rendered.ok)
        return;

    juce::PopupMenu menu;
    menu.addSectionHeader ("Generate chops");
    menu.addItem (1, "Chill  -  sparse, musical, few surprises");
    menu.addItem (2, "Spontaneous  -  balanced random pad");
    menu.addItem (3, "Wild  -  octave jumps, reverses and repeats");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&generateButton),
                        [safe] (int result)
                        {
                            if (safe == nullptr || result < 1 || result > 3)
                                return;

                            safe->applyGenerateStyle (result == 1 ? vortex::chops::ChopStyle::Chill
                                                     : (result == 2 ? vortex::chops::ChopStyle::Spontaneous
                                                                    : vortex::chops::ChopStyle::Wild));
                        });
}

void VortexAudioProcessorEditor::applyGenerateStyle (vortex::chops::ChopStyle style)
{
    if (job != nullptr || chopsRendering || ! rendered.ok || ! rendered.plan.valid)
        return;

    auto state = processorRef.getSessionState();
    state.variationSeed = state.variationSeed >= 0x7FFFFFFEu ? 1u : state.variationSeed + 1u;
    processorRef.setSessionState (state);

    pushChopUndo();
    chopEdits = vortex::chops::randomChops (rendered.plan, state.variationSeed, style);
    chopsPage = 0;
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    updateChopTiles();
    updateReadouts();
    updateControls();

    const auto name = style == vortex::chops::ChopStyle::Chill ? "Chill"
                    : (style == vortex::chops::ChopStyle::Wild ? "Wild" : "Spontaneous");
    setStatus (juce::String ("Generated ") + name + " pad " + onyx::midDot() + " rendering...", false);
    beginRenderChops();
}

bool VortexAudioProcessorEditor::applyChopPreset (int index)
{
    const auto presets = vortex::chops::chopPresets();

    if (index < 0 || index >= static_cast<int> (presets.size()))
        return false;

    if (job != nullptr || chopsRendering)
        return false;

    if (! rendered.ok || ! rendered.plan.valid)
    {
        if (presetBrowser.isOpen())
            presetBrowser.setNotice ("Slice a loop first, then load a chop preset.", true);

        setStatus ("Slice a loop before loading a chop preset.", true);
        return false;
    }

    chopsMode = true;
    fxMode = false;
    arrangementMode = false;
    pushChopUndo();
    chopEdits = vortex::chops::presetChops (rendered.plan, index);
    chopsPage = 0;
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    layoutSurface();
    updateChopTiles();
    updateReadouts();
    updateControls();
    setStatus (juce::String ("Chop preset ") + juce::String (presets[static_cast<size_t> (index)].name.c_str())
                   + " " + onyx::midDot() + " rendering...",
               false);
    beginRenderChops();
    return true;
}

bool VortexAudioProcessorEditor::applyUserChopPreset (int index)
{
    if (job != nullptr || chopsRendering)
        return false;

    const auto state = processorRef.getSessionState();

    if (index < 0 || index >= static_cast<int> (state.userChopPresets.size()))
        return false;

    if (! rendered.ok || ! rendered.plan.valid)
    {
        if (presetBrowser.isOpen())
            presetBrowser.setNotice ("Slice a loop first, then load a chop preset.", true);

        setStatus ("Slice a loop before loading a chop preset.", true);
        return false;
    }

    const auto& preset = state.userChopPresets[static_cast<size_t> (index)];

    if (static_cast<int> (preset.edits.size()) != rendered.plan.sliceCount)
    {
        if (presetBrowser.isOpen())
            presetBrowser.setNotice ("That saved chop preset has " + juce::String (static_cast<int> (preset.edits.size()))
                                         + " chops, but the current loop has " + juce::String (rendered.plan.sliceCount)
                                         + " - match the bars/grid first.",
                                     true);
        return false;
    }

    std::string error;

    if (! vortex::chops::validateChops (rendered.plan, preset.edits, &error))
    {
        if (presetBrowser.isOpen())
            presetBrowser.setNotice ("That saved chop preset no longer matches the loop: "
                                         + juce::String (error.empty() ? "invalid chop data" : error),
                                     true);
        return false;
    }

    chopsMode = true;
    fxMode = false;
    arrangementMode = false;
    pushChopUndo();
    chopEdits = preset.edits;
    chopsPage = 0;
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    layoutSurface();
    updateChopTiles();
    updateReadouts();
    updateControls();
    setStatus ("User chop preset " + preset.name + " " + onyx::midDot() + " rendering...", false);
    beginRenderChops();
    return true;
}

void VortexAudioProcessorEditor::persistFxGlobalState()
{
    auto state = processorRef.getSessionState();
    state.chopLengthMode = chopLengthMode;
    state.transientSensitivity = transientSensitivity;
    state.fxBypassAll = fxBypassAll;
    state.fxCollapseUnused = fxCollapseUnused;
    state.fxOnly = fxOnly;
    state.includeFxTail = includeFxTail;
    state.masterHpHz = masterHpHz;
    state.masterLpHz = masterLpHz;
    processorRef.setSessionState (state);
}

vortex::fx::FxMasterSettings VortexAudioProcessorEditor::makeFxMasterSettings() const
{
    vortex::fx::FxMasterSettings settings;
    settings.highPassHz = masterHpHz;
    settings.lowPassHz = masterLpHz;
    settings.bypassAll = fxBypassAll;
    settings.fxOnly = fxOnly;
    settings.includeTail = includeFxTail;
    settings.mixPercent = fxMixPercent;
    return settings;
}

void VortexAudioProcessorEditor::applyChopLengthMode (int mode)
{
    if (job != nullptr || chopsRendering)
        return;

    mode = juce::jlimit (-1, 5, mode);

    if (mode == chopLengthMode)
        return;

    chopLengthMode = mode;
    persistFxGlobalState();
    clearChopsFinalOutput();

    static const char* const names[] { "1/4 Bar", "1/2 Bar", "1 Bar", "2 Bars", "4 Bars", "Transient" };
    const auto label = mode < 0 ? juce::String ("Grid") : juce::String (names[mode]);
    setStatus ("Chop length " + label + " " + onyx::midDot() + " rebuilding the loop...", false);
    updateControls();

    // Re-slice straight away so the pad always matches the chosen length.
    if (analysed.ok)
        beginSlice();
}

void VortexAudioProcessorEditor::applyFxToggle (int which, bool on)
{
    if (job != nullptr || chopsRendering)
        return;

    switch (which)
    {
        case 0: fxBypassAll = on; break;
        case 1: fxCollapseUnused = on; break;
        case 2: fxOnly = on; break;
        case 3: includeFxTail = on; break;
        default: return;
    }

    persistFxGlobalState();

    if (which != 1)
    {
        clearChopsFinalOutput();
        ++chopUiRevision;
    }

    switch (which)
    {
        case 0: setStatus (fxBypassAll ? "All effects bypassed." : "Effects active.", false); break;
        case 1: setStatus (fxCollapseUnused ? "Unused effects collapsed." : "All effect slots shown.", false); break;
        case 2: setStatus (fxOnly ? "FX only: wet signal without the dry loop." : "FX only off: dry and wet mixed.", false); break;
        case 3: setStatus (includeFxTail ? "FX tail included (2 s)." : "FX tail off.", false); break;
        default: break;
    }

    updateControls();
}

void VortexAudioProcessorEditor::toggleFxSlotEnabled (int localSlot)
{
    if (job != nullptr || chopsRendering || ! fxMode || viewState() != ViewState::Ready)
        return;

    if (localSlot < 0 || localSlot >= static_cast<int> (fxSlots.size()))
        return;

    auto slot = fxSlots[static_cast<size_t> (localSlot)];
    slot.enabled = ! slot.enabled;
    commitFxSlot (localSlot, slot,
                  "FX " + juce::String (localSlot + 1).paddedLeft ('0', 2)
                      + (slot.enabled ? juce::String (" on ") + onyx::midDot() + " "
                                      : juce::String (" off ") + onyx::midDot() + " ")
                      + vortex::fx::fxName (slot.kind) + ".");
}

void VortexAudioProcessorEditor::adjustFxSlotAmount (int localSlot, int direction)
{
    if (job != nullptr || chopsRendering || ! fxMode || viewState() != ViewState::Ready || direction == 0)
        return;

    if (localSlot < 0 || localSlot >= static_cast<int> (fxSlots.size()))
        return;

    auto slot = fxSlots[static_cast<size_t> (localSlot)];
    const int newAmount = juce::jlimit (vortex::fx::kMinAmount, vortex::fx::kMaxAmount,
                                        slot.amount + (direction > 0 ? -5 : 5));

    if (newAmount == slot.amount && slot.enabled)
        return;

    slot.amount = newAmount;
    slot.enabled = true;
    commitFxSlot (localSlot, slot,
                  "FX " + juce::String (localSlot + 1).paddedLeft ('0', 2) + " "
                      + vortex::fx::fxName (slot.kind) + " amount " + juce::String (slot.amount) + "%.");
}

void VortexAudioProcessorEditor::beginFxAmountDrag (int localSlot, juce::Point<int> screenPos)
{
    if (job != nullptr || chopsRendering || ! fxMode || viewState() != ViewState::Ready)
        return;

    if (localSlot < 0 || localSlot >= static_cast<int> (fxSlots.size()))
        return;

    fxAmountDragSlot = localSlot;
    fxAmountDragStartX = screenPos.x;
    fxAmountDragStartAmount = fxSlots[static_cast<size_t> (localSlot)].amount;
    fxAmountDragPreview = fxAmountDragStartAmount;
    updateChopTiles();
}

void VortexAudioProcessorEditor::updateFxAmountDrag (int localSlot, juce::Point<int> screenPos)
{
    if (fxAmountDragSlot < 0 || localSlot != fxAmountDragSlot)
        return;

    if (! fxMode || viewState() != ViewState::Ready)
    {
        resetFxAmountDrag();
        return;
    }

    // 2 px per percent horizontally: a normal card width sweeps almost the full
    // range, while small nudges stay precise.
    const int delta = juce::roundToInt (static_cast<float> (screenPos.x - fxAmountDragStartX) / 2.0f);
    const int next = juce::jlimit (vortex::fx::kMinAmount, vortex::fx::kMaxAmount,
                                   fxAmountDragStartAmount + delta);

    if (next == fxAmountDragPreview)
        return;

    fxAmountDragPreview = next;
    updateChopTiles();
}

void VortexAudioProcessorEditor::endFxAmountDrag (int localSlot, juce::Point<int> screenPos)
{
    if (fxAmountDragSlot < 0)
        return;

    if (fxMode && viewState() == ViewState::Ready && localSlot == fxAmountDragSlot)
        updateFxAmountDrag (localSlot, screenPos);

    const int slotIndex = fxAmountDragSlot;
    const int newAmount = fxAmountDragPreview;
    fxAmountDragSlot = -1;
    fxAmountDragPreview = -1;

    if (slotIndex < 0 || slotIndex >= static_cast<int> (fxSlots.size()) || ! fxMode)
    {
        updateChopTiles();
        return;
    }

    auto slot = fxSlots[static_cast<size_t> (slotIndex)];

    if (newAmount == slot.amount)
    {
        updateChopTiles();
        return;
    }

    slot.amount = juce::jlimit (vortex::fx::kMinAmount, vortex::fx::kMaxAmount, newAmount);
    slot.enabled = true;
    commitFxSlot (slotIndex, slot,
                  "FX " + juce::String (slotIndex + 1).paddedLeft ('0', 2) + " "
                      + vortex::fx::fxName (slot.kind) + " amount " + juce::String (slot.amount) + "%.");
}

void VortexAudioProcessorEditor::resetFxAmountDrag()
{
    if (fxAmountDragSlot < 0)
        return;

    fxAmountDragSlot = -1;
    fxAmountDragPreview = -1;

    if (fxMode)
        updateChopTiles();
}

void VortexAudioProcessorEditor::applyMasterFilter (double hpHz, double lpHz)
{
    if (job != nullptr || chopsRendering)
        return;

    auto hp = juce::jlimit (20.0, 20000.0, hpHz);
    auto lp = juce::jlimit (100.0, 20000.0, lpHz);

    if (hp >= lp)
        hp = juce::jmax (20.0, lp * 0.5);

    if (hp >= lp)
        hp = 20.0;

    masterHpHz = hp;
    masterLpHz = lp;
    masterHpKnob.setValue (juce::roundToInt (hp));
    masterLpKnob.setValue (juce::roundToInt (lp));
    // Keep the stored cutoffs on values the knobs can actually show.
    masterHpHz = static_cast<double> (masterHpKnob.getValue());
    masterLpHz = static_cast<double> (masterLpKnob.getValue());
    persistFxGlobalState();
    clearChopsFinalOutput();
    ++chopUiRevision;

    auto formatFreq = [] (double hz)
    {
        return hz >= 1000.0 ? juce::String (hz / 1000.0, 1) + " kHz"
                            : juce::String (juce::roundToInt (hz)) + " Hz";
    };
    setStatus ("Master filter " + formatFreq (masterHpHz) + " HP " + onyx::midDot() + " "
                   + formatFreq (masterLpHz) + " LP.",
               false);
    updateControls();
}

void VortexAudioProcessorEditor::showFxMenu (int localSlot, juce::Point<int> screenPos)
{
    if (job != nullptr || chopsRendering || ! fxMode || viewState() != ViewState::Ready)
        return;

    if (localSlot < 0 || localSlot >= static_cast<int> (fxSlots.size()))
        return;

    const auto slot = fxSlots[static_cast<size_t> (localSlot)];
    const int number = localSlot + 1;

    const auto kinds = vortex::fx::allFxKinds();
    juce::PopupMenu kindMenu;

    for (int i = 0; i < static_cast<int> (kinds.size()); ++i)
        kindMenu.addItem (2000 + i, vortex::fx::fxName (kinds[static_cast<size_t> (i)]), true, slot.kind == kinds[static_cast<size_t> (i)]);

    juce::PopupMenu variantMenu;

    for (int variant = 0; variant < vortex::fx::fxVariantCount (slot.kind); ++variant)
        variantMenu.addItem (3000 + variant, vortex::fx::fxVariantName (slot.kind, variant), true, slot.variant == variant);

    juce::PopupMenu amountMenu;

    for (int amount = 10; amount <= vortex::fx::kMaxAmount; amount += 10)
        amountMenu.addItem (1000 + amount, juce::String (amount), true, slot.amount == amount);

    juce::PopupMenu toneMenu;

    for (int tone = 0; tone <= vortex::fx::kMaxTone; tone += 10)
        toneMenu.addItem (7000 + tone,
                          tone == vortex::fx::kMaxTone ? juce::String ("100 (open)") : juce::String (tone),
                          true, slot.tone == tone);

    const auto presets = vortex::fx::fxPresets();
    juce::PopupMenu presetMenu;

    for (int i = 0; i < static_cast<int> (presets.size()); ++i)
        presetMenu.addItem (4000 + i, juce::String (presets[static_cast<size_t> (i)].name.c_str()));

    juce::PopupMenu menu;
    menu.addItem (1, slot.enabled ? "Turn Off" : "Turn On", true, slot.enabled);
    menu.addSubMenu ("Effect  (" + juce::String (vortex::fx::fxName (slot.kind)) + ")", kindMenu);
    menu.addSubMenu ("Mode  (" + juce::String (vortex::fx::fxVariantName (slot.kind, slot.variant)) + ")", variantMenu, vortex::fx::fxVariantCount (slot.kind) > 1);
    menu.addSubMenu ("Amount  (" + juce::String (slot.amount) + ")", amountMenu);
    menu.addSubMenu ("Tone  (" + juce::String (slot.tone) + ")", toneMenu);
    menu.addSubMenu ("FX Presets", presetMenu);
    menu.addItem (2, "Reset");
    menu.addSeparator();
    menu.addItem (3, "Clear Rack");

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);

    menu.showMenuAsync (juce::PopupMenu::Options()
                            .withTargetScreenArea (juce::Rectangle<int> (screenPos.x, screenPos.y, 1, 1))
                            .withParentComponent (this),
                        [safe, localSlot, number] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            if (localSlot < 0 || localSlot >= static_cast<int> (safe->fxSlots.size()))
                                return;

                            if (result == 3)
                            {
                                safe->fxSlots = vortex::fx::defaultChain();
                                auto state = safe->processorRef.getSessionState();
                                state.fxPresetIndex = -1;
                                safe->processorRef.setSessionState (state);
                                safe->clearChopsFinalOutput();
                                ++safe->chopUiRevision;
                                safe->persistChopsState();
                                safe->setStatus ("Effect rack cleared.", false);
                                safe->updateControls();
                                return;
                            }

                            if (result >= 4000 && result < 5000)
                            {
                                safe->applyFxPreset (result - 4000);
                                return;
                            }

                            auto updated = safe->fxSlots[static_cast<size_t> (localSlot)];
                            juce::String action;

                            if (result == 1)
                            {
                                updated.enabled = ! updated.enabled;
                                action = updated.enabled ? "on" : "off";
                            }
                            else if (result == 2)
                            {
                                updated.enabled = false;
                                updated.amount = 50;
                                updated.variant = 0;
                                updated.tone = vortex::fx::kMaxTone;
                                action = "reset";
                            }
                            else if (result >= 2000 && result < 3000)
                            {
                                const auto kindIndex = result - 2000;
                                const auto list = vortex::fx::allFxKinds();

                                if (kindIndex < 0 || kindIndex >= static_cast<int> (list.size()))
                                    return;

                                updated.kind = list[static_cast<size_t> (kindIndex)];
                                updated.variant = 0;
                                updated.enabled = true;
                                action = juce::String (vortex::fx::fxName (updated.kind)) + " on";
                            }
                            else if (result >= 3000 && result < 4000)
                            {
                                updated.variant = result - 3000;
                                updated.enabled = true;
                                action = juce::String (vortex::fx::fxVariantName (updated.kind, updated.variant));
                            }
                            else if (result >= 1000 && result < 2000)
                            {
                                updated.amount = result - 1000;
                                updated.enabled = true;
                                action = "amount " + juce::String (updated.amount);
                            }
                            else if (result >= 7000 && result < 8000)
                            {
                                updated.tone = juce::jlimit (vortex::fx::kMinTone, vortex::fx::kMaxTone,
                                                             result - 7000);
                                updated.enabled = true;
                                action = "tone " + juce::String (updated.tone);
                            }
                            else
                            {
                                return;
                            }

                            safe->commitFxSlot (localSlot, updated,
                                                "FX " + juce::String (number) + " " + action + ".");
                        });
}

void VortexAudioProcessorEditor::commitChopEdit (int slotIndex, const vortex::chops::ChopEdit& edit, const juce::String& status)
{
    if (slotIndex < 0 || slotIndex >= static_cast<int> (chopEdits.size()))
        return;

    pushChopUndo();
    chopEdits[static_cast<size_t> (slotIndex)] = edit;
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    setStatus (status, false);
    updateControls();
}

//==============================================================================
// Chop undo history and reduced motion
//==============================================================================
void VortexAudioProcessorEditor::pushChopUndo()
{
    chopUndoStack.push_back (chopEdits);

    if (chopUndoStack.size() > 50u)
        chopUndoStack.erase (chopUndoStack.begin());

    chopRedoStack.clear();
}

void VortexAudioProcessorEditor::undoChopEdit()
{
    if (chopUndoStack.empty())
    {
        setStatus ("Nothing to undo.", false);
        return;
    }

    chopRedoStack.push_back (chopEdits);
    chopEdits = chopUndoStack.back();
    chopUndoStack.pop_back();

    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    updateChopTiles();
    updateControls();
    setStatus ("Undo " + onyx::midDot() + " previous chop edit restored.", false);
}

void VortexAudioProcessorEditor::redoChopEdit()
{
    if (chopRedoStack.empty())
    {
        setStatus ("Nothing to redo.", false);
        return;
    }

    chopUndoStack.push_back (chopEdits);
    chopEdits = chopRedoStack.back();
    chopRedoStack.pop_back();

    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    updateChopTiles();
    updateControls();
    setStatus ("Redo " + onyx::midDot() + " chop edit applied again.", false);
}

void VortexAudioProcessorEditor::toggleReduceMotion()
{
    auto state = processorRef.getSessionState();
    state.reduceMotion = ! state.reduceMotion;
    processorRef.setSessionState (state);

    if (backdrop != nullptr)
        backdrop->setReduceMotion (state.reduceMotion);

    setStatus (state.reduceMotion ? "Background motion reduced (Ctrl+M to turn it back on)."
                                  : "Background motion on (Ctrl+M to reduce it).",
               false);
}

//==============================================================================
// Parameter changes (rotary knobs are drag-driven; no popup menus)
//==============================================================================
void VortexAudioProcessorEditor::applyBars (int bars)
{
    if (job != nullptr || chopsRendering)
        return;

    if (bars != 2 && bars != 4 && bars != 8 && bars != 16)
        return;

    auto state = processorRef.getSessionState();

    if (state.bars != bars)
    {
        state.bars = bars;
        processorRef.setSessionState (state);

        if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
            invalidateRender ("Bars changed - press SLICE to render the new loop.");
    }

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::applyGrid (int slicesPerBar)
{
    if (job != nullptr || chopsRendering)
        return;

    if (slicesPerBar != 2 && slicesPerBar != 4 && slicesPerBar != 8 && slicesPerBar != 16)
        return;

    auto state = processorRef.getSessionState();

    if (state.slicesPerBar != slicesPerBar)
    {
        state.slicesPerBar = slicesPerBar;
        processorRef.setSessionState (state);

        if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
            invalidateRender ("Grid changed - press SLICE to render the new loop.");
    }

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::applyTranspose (int semitones)
{
    if (job != nullptr || chopsRendering)
        return;

    semitones = juce::jlimit (-12, 12, semitones);
    auto state = processorRef.getSessionState();

    if (state.transposeSemitones != semitones)
    {
        state.transposeSemitones = semitones;
        processorRef.setSessionState (state);

        if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
            invalidateRender ("Transpose changed - press SLICE to re-render in the new key.");
    }

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::nudgeTranspose (int delta)
{
    if (job != nullptr)
        return;

    const auto state = processorRef.getSessionState();
    applyTranspose (juce::jlimit (-12, 12, state.transposeSemitones + delta));
}

void VortexAudioProcessorEditor::shuffleSeed()
{
    if (job != nullptr || chopsRendering)
        return;

    auto state = processorRef.getSessionState();
    state.variationSeed = state.variationSeed >= 0x7FFFFFFEu ? 1u : state.variationSeed + 1u;
    processorRef.setSessionState (state);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
        invalidateRender ("Seed changed - press SLICE to rebuild the variations.");

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::shuffleChopPad()
{
    if (job != nullptr || chopsRendering || ! chopsMode
        || viewState() != ViewState::Ready || ! rendered.ok || ! rendered.plan.valid)
        return;

    auto state = processorRef.getSessionState();
    state.variationSeed = state.variationSeed >= 0x7FFFFFFEu ? 1u : state.variationSeed + 1u;
    processorRef.setSessionState (state);

    pushChopUndo();
    chopEdits = vortex::chops::randomChops (rendered.plan, state.variationSeed);
    clearChopsFinalOutput();
    ++chopUiRevision;
    persistChopsState();
    updateChopTiles();
    updateReadouts();
    updateControls();
    setStatus ("Pad shuffled " + onyx::midDot() + " press PROCESS to hear it.", false);
}
