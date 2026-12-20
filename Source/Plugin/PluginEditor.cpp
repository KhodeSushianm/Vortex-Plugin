#include "Plugin/PluginEditor.h"

#include "Core/Arrangement.h"
#include "Core/LoopExporter.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
//==============================================================================
// Obsidian palette
//==============================================================================
const juce::Colour kBackground    = juce::Colour::fromRGB (11, 12, 15);
const juce::Colour kBackgroundTop = juce::Colour::fromRGB (19, 21, 26);
const juce::Colour kPanel         = juce::Colour::fromRGB (20, 22, 26);
const juce::Colour kPanelHi       = juce::Colour::fromRGB (27, 30, 36);
const juce::Colour kPanelHover    = juce::Colour::fromRGB (32, 36, 43);
const juce::Colour kPanelLine     = juce::Colour::fromRGB (38, 42, 51);
const juce::Colour kWellTop       = juce::Colour::fromRGB (13, 15, 19);
const juce::Colour kWellBottom    = juce::Colour::fromRGB (18, 20, 26);
const juce::Colour kText          = juce::Colour::fromRGB (238, 240, 243);
const juce::Colour kMuted         = juce::Colour::fromRGB (139, 147, 161);
const juce::Colour kMutedDim      = juce::Colour::fromRGB (108, 116, 130);
const juce::Colour kAccent        = juce::Colour::fromRGB (226, 182, 128);
const juce::Colour kAccentDeep    = juce::Colour::fromRGB (184, 135, 76);
const juce::Colour kAccentBright  = juce::Colour::fromRGB (240, 200, 146);
const juce::Colour kAccentMid     = juce::Colour::fromRGB (215, 164, 104);
const juce::Colour kInk           = juce::Colour::fromRGB (35, 23, 8);
const juce::Colour kWarning       = juce::Colour::fromRGB (235, 155, 105);

const juce::String kMidDot = juce::String::charToString (static_cast<juce::juce_wchar> (0x00B7));
const juce::String kEmDash = juce::String::charToString (static_cast<juce::juce_wchar> (0x2014));

constexpr int kWindowWidth = 720;
constexpr int kWindowHeight = 768;

//==============================================================================
// Fixed Obsidian geometry (720 x 768)
//==============================================================================
juce::Rectangle<float> headerArea()      { return { 26.0f, 22.0f, 668.0f, 44.0f }; }
juce::Rectangle<int>   headerBoundsInt() { return { 26, 22, 668, 44 }; }
juce::Rectangle<float> sampleCardArea()  { return { 26.0f, 78.0f, 668.0f, 158.0f }; }
juce::Rectangle<int>   waveformBoundsInt(){ return { 44, 130, 632, 92 }; }
juce::Rectangle<int>   statusBounds()    { return { 26, 432, 668, 30 }; }
juce::Rectangle<int>   footerBounds()    { return { 26, 732, 668, 22 }; }
juce::Rectangle<int>   lowerBoundsInt()  { return { 26, 472, 668, 256 }; }
constexpr float kPillWidth = 126.0f;
constexpr float kPillRight = 694.0f;

//==============================================================================
// Small drawing helpers
//==============================================================================
juce::Font uiFont (float height, bool bold = false, float tracking = 0.0f)
{
    juce::Font font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));

    if (tracking != 0.0f)
        font = font.withExtraKerningFactor (tracking);

    return font;
}

float approachValue (float current, float target, float maxDelta) noexcept
{
    if (current < target)
        return std::min (target, current + maxDelta);

    if (current > target)
        return std::max (target, current - maxDelta);

    return target;
}

void fillRoundedGradient (juce::Graphics& g,
                          juce::Rectangle<float> bounds,
                          float radius,
                          juce::Colour top,
                          juce::Colour bottom)
{
    g.setGradientFill (juce::ColourGradient (top, bounds.getX(), bounds.getY(),
                                             bottom, bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, radius);
}

void drawSoftShadow (juce::Graphics& g,
                     juce::Rectangle<float> bounds,
                     float radius,
                     float strength = 1.0f,
                     float offsetY = 5.0f)
{
    g.setColour (juce::Colours::black.withAlpha (0.34f * strength));
    g.fillRoundedRectangle (bounds.translated (3.0f, offsetY).expanded (1.5f), radius + 1.5f);

    for (int i = 5; i >= 1; --i)
    {
        const auto f = static_cast<float> (i);
        g.setColour (juce::Colours::black.withAlpha (0.05f * strength));
        g.fillRoundedRectangle (bounds.translated (f * 0.55f, offsetY * 0.6f + f * 0.45f).expanded (f * 0.8f),
                                radius + f * 0.5f);
    }
}

void drawRaisedPanel (juce::Graphics& g,
                      juce::Rectangle<float> bounds,
                      float radius,
                      juce::Colour top,
                      juce::Colour bottom,
                      float shadowStrength = 1.0f,
                      float offsetY = 5.0f)
{
    drawSoftShadow (g, bounds, radius, shadowStrength, offsetY);
    fillRoundedGradient (g, bounds, radius, top, bottom);

    g.setColour (juce::Colours::white.withAlpha (0.055f));
    g.drawRoundedRectangle (bounds.reduced (0.75f), radius, 1.0f);

    g.setColour (juce::Colours::black.withAlpha (0.38f));
    g.drawRoundedRectangle (bounds.reduced (0.25f), radius, 1.0f);

    if (bounds.getWidth() > radius * 2.0f + 2.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.fillRect (bounds.getX() + radius, bounds.getY() + 1.2f, bounds.getWidth() - radius * 2.0f, 1.0f);
    }
}

void drawRecessedWell (juce::Graphics& g, juce::Rectangle<float> bounds, float radius)
{
    fillRoundedGradient (g, bounds, radius, kWellTop, kWellBottom);

    // Inner shadow along the top edge.
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (bounds, radius);
        g.reduceClipRegion (clip);

        juce::ColourGradient inner (juce::Colours::black.withAlpha (0.5f), bounds.getX(), bounds.getY(),
                                    juce::Colours::black.withAlpha (0.0f), bounds.getX(), bounds.getY() + 14.0f, false);
        g.setGradientFill (inner);
        g.fillRect (bounds.withHeight (14.0f));
    }

    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);

    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.drawRoundedRectangle (bounds.reduced (1.6f), radius - 1.0f, 1.0f);
}

juce::Path scaledPath (const juce::Path& source, juce::Rectangle<float> area)
{
    auto path = source;
    path.applyTransform (juce::AffineTransform::scale (area.getWidth() / 24.0f, area.getHeight() / 24.0f)
                             .translated (area.getX(), area.getY()));
    return path;
}

void strokeIcon (juce::Graphics& g,
                 const juce::Path& source,
                 juce::Rectangle<float> area,
                 juce::Colour colour,
                 float thickness = 1.9f)
{
    g.setColour (colour);
    g.strokePath (scaledPath (source, area),
                  juce::PathStrokeType (thickness * area.getWidth() / 24.0f,
                                        juce::PathStrokeType::curved,
                                        juce::PathStrokeType::rounded));
}

void drawVortexMark (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto c = area.getCentre();
    const auto r = std::min (area.getWidth(), area.getHeight()) * 0.5f;

    g.setColour (kAccent.withAlpha (0.55f));
    g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 1.4f);

    g.setColour (kAccent.withAlpha (0.8f));
    g.drawEllipse (c.x - r * 0.64f, c.y - r * 0.64f, r * 1.28f, r * 1.28f, 1.4f);

    g.setColour (kAccent);
    g.fillEllipse (c.x - r * 0.26f, c.y - r * 0.26f, r * 0.52f, r * 0.52f);
}

void drawMusicNote (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto w = area.getWidth();
    const auto h = area.getHeight();
    const auto headW = w * 0.58f;
    const auto headH = h * 0.42f;

    g.setColour (colour);
    g.fillEllipse (area.getX(), area.getY() + h - headH, headW, headH);

    const auto stemX = area.getX() + headW * 0.82f;
    g.fillRoundedRectangle (stemX, area.getY() + h * 0.05f, w * 0.11f, h * 0.64f, w * 0.05f);

    juce::Path flag;
    flag.startNewSubPath (stemX + w * 0.06f, area.getY() + h * 0.06f);
    flag.cubicTo (stemX + w * 0.44f, area.getY() + h * 0.15f,
                  stemX + w * 0.46f, area.getY() + h * 0.36f,
                  stemX + w * 0.32f, area.getY() + h * 0.52f);
    flag.cubicTo (stemX + w * 0.36f, area.getY() + h * 0.37f,
                  stemX + w * 0.30f, area.getY() + h * 0.27f,
                  stemX + w * 0.06f, area.getY() + h * 0.22f);
    flag.closeSubPath();
    g.fillPath (flag);
}

juce::Path sliceIconPath()
{
    juce::Path p;
    p.startNewSubPath (6.0f, 4.0f);
    p.lineTo (6.0f, 20.0f);
    p.startNewSubPath (10.0f, 4.0f);
    p.lineTo (20.0f, 12.0f);
    p.lineTo (10.0f, 20.0f);
    p.closeSubPath();
    return p;
}

juce::Path shuffleIconPath()
{
    juce::Path p;
    p.startNewSubPath (4.0f, 7.0f);
    p.lineTo (16.0f, 7.0f);
    p.startNewSubPath (13.0f, 4.0f);
    p.lineTo (16.0f, 7.0f);
    p.lineTo (13.0f, 10.0f);
    p.startNewSubPath (20.0f, 17.0f);
    p.lineTo (8.0f, 17.0f);
    p.startNewSubPath (11.0f, 14.0f);
    p.lineTo (8.0f, 17.0f);
    p.lineTo (11.0f, 20.0f);
    return p;
}

juce::Path generateIconPath()
{
    juce::Path p;

    const float cx = 12.0f, cy = 12.0f;
    const float inner = 3.4f, outer = 5.0f;
    const float dx[] { 0.0f, 0.9239f, 0.7071f, 0.3827f };
    const float dy[] { 1.0f, 0.3827f, 0.7071f, 0.9239f };

    for (int i = 0; i < 4; ++i)
    {
        p.startNewSubPath (cx + dx[i] * inner, cy - dy[i] * inner);
        p.lineTo (cx + dx[i] * outer, cy - dy[i] * outer);
        p.startNewSubPath (cx - dx[i] * inner, cy + dy[i] * inner);
        p.lineTo (cx - dx[i] * outer, cy + dy[i] * outer);
        p.startNewSubPath (cx - dx[i] * inner, cy - dy[i] * inner);
        p.lineTo (cx - dx[i] * outer, cy - dy[i] * outer);
        p.startNewSubPath (cx + dx[i] * inner, cy + dy[i] * inner);
        p.lineTo (cx + dx[i] * outer, cy + dy[i] * outer);
    }

    p.addEllipse (cx - 2.6f, cy - 2.6f, 5.2f, 5.2f);
    return p;
}

juce::Path arrowDownPath()
{
    juce::Path p;
    p.startNewSubPath (12.0f, 4.0f);
    p.lineTo (12.0f, 15.5f);
    p.startNewSubPath (8.0f, 11.5f);
    p.lineTo (12.0f, 15.5f);
    p.lineTo (16.0f, 11.5f);
    p.startNewSubPath (5.0f, 19.5f);
    p.lineTo (19.0f, 19.5f);
    return p;
}

void drawButtonIcon (juce::Graphics& g, VortexButton::Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    switch (icon)
    {
        case VortexButton::Icon::Slice:
            strokeIcon (g, sliceIconPath(), area, colour, 2.0f);
            break;

        case VortexButton::Icon::Shuffle:
            strokeIcon (g, shuffleIconPath(), area, colour, 1.8f);
            break;

        case VortexButton::Icon::Generate:
            strokeIcon (g, generateIconPath(), area, colour, 1.7f);
            break;

        case VortexButton::Icon::Play:
        {
            juce::Path p;
            p.startNewSubPath (8.0f, 5.0f);
            p.lineTo (19.0f, 12.0f);
            p.lineTo (8.0f, 19.0f);
            p.closeSubPath();
            g.setColour (colour);
            g.fillPath (scaledPath (p, area));
            break;
        }

        case VortexButton::Icon::Pause:
            g.setColour (colour);
            g.fillRoundedRectangle (area.getX() + area.getWidth() * 0.28f, area.getY() + area.getHeight() * 0.20f,
                                    area.getWidth() * 0.15f, area.getHeight() * 0.60f, 1.2f);
            g.fillRoundedRectangle (area.getX() + area.getWidth() * 0.57f, area.getY() + area.getHeight() * 0.20f,
                                    area.getWidth() * 0.15f, area.getHeight() * 0.60f, 1.2f);
            break;

        case VortexButton::Icon::None:
        default:
            break;
    }
}

void drawGripDots (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    g.setColour (colour);
    const auto r = 1.15f;

    for (int col = 0; col < 2; ++col)
    {
        for (int row = 0; row < 3; ++row)
        {
            const auto x = area.getX() + static_cast<float> (col) * 4.4f;
            const auto y = area.getY() + static_cast<float> (row) * 4.0f;
            g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);
        }
    }
}

//==============================================================================
// Data helpers
//==============================================================================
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

/** Clips whose audio thread ack never arrived during editor teardown (host not processing). */
std::vector<std::shared_ptr<const vortex::AudioClip>>& zombiePreviews()
{
    static auto* zombies = new std::vector<std::shared_ptr<const vortex::AudioClip>>();
    return *zombies;
}
} // namespace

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
                     vortex::AudioClip cachedSource,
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

    /** Asks the worker to stop; polled between engine stages. */
    void requestCancel()
    {
        signalThreadShouldExit();
    }

    void run() override
    {
        auto reportProgress = [this] (vortex::engine::EngineStage stage, float value, const std::string& message)
        {
            progress.store (value);

            if (onStatus != nullptr)
                onStatus (juce::String (vortex::engine::toString (stage)) + "  " + kMidDot + "  " + juce::String (message));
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
            result.ok = engine.renderFromAnalysis (source, analysis, request, result.plan,
                                                   result.loopAudio, result.warnings, &error,
                                                   reportProgress, &result.variations);

            if (! result.ok)
                result.error = error;
        }
        else
        {
            result = engine.loadAndAnalyze (request, reportProgress);
        }

        if (threadShouldExit())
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
    vortex::AudioClip source;
    vortex::analysis::AnalysisResult analysis;
    bool isRender = false;
    std::atomic<float>& progress;
    StatusCallback onStatus;
    Callback onFinished;
};

//==============================================================================
VortexLookAndFeel::VortexLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour::fromRGB (20, 22, 26));
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::PopupMenu::headerTextColourId, kMuted);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kAccent);
    setColour (juce::PopupMenu::highlightedTextColourId, kInk);
}

void VortexLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    g.setColour (juce::Colour::fromRGB (20, 22, 26));
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (juce::Colour::fromRGB (52, 57, 68));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);
}

juce::Font VortexLookAndFeel::getPopupMenuFont()
{
    return uiFont (13.0f, false, 0.02f);
}

//==============================================================================
VortexButton::VortexButton (const juce::String& name, Kind buttonKind, Icon buttonIcon)
    : juce::Button (name), kind (buttonKind), icon (buttonIcon)
{
    setWantsKeyboardFocus (false);
}

void VortexButton::setIcon (Icon newIcon)
{
    if (icon == newIcon)
        return;

    icon = newIcon;
    repaint();
}

void VortexButton::startAnimating()
{
    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexButton::timerCallback()
{
    const float hoverTarget = (isEnabled() && isMouseOver (true)) ? 1.0f : 0.0f;
    const float pressTarget = (isEnabled() && isMouseButtonDown()) ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldPress = pressT;

    hoverT = approachValue (hoverT, hoverTarget, 0.30f);
    pressT = approachValue (pressT, pressTarget, 0.55f);

    if (hoverT == hoverTarget && pressT == pressTarget)
        stopTimer();

    if (hoverT != oldHover || pressT != oldPress)
        repaint();
}

void VortexButton::mouseEnter (const juce::MouseEvent& e)
{
    juce::Button::mouseEnter (e);
    startAnimating();
}

void VortexButton::mouseExit (const juce::MouseEvent& e)
{
    juce::Button::mouseExit (e);
    startAnimating();
}

void VortexButton::mouseDown (const juce::MouseEvent& e)
{
    juce::Button::mouseDown (e);
    startAnimating();
}

void VortexButton::mouseUp (const juce::MouseEvent& e)
{
    juce::Button::mouseUp (e);
    startAnimating();
}

void VortexButton::enablementChanged()
{
    repaint();
    startAnimating();
}

void VortexButton::paintButton (juce::Graphics& g, bool, bool)
{
    const auto bounds = getLocalBounds().toFloat();
    const bool enabled = isEnabled();
    const float hover = enabled ? hoverT : 0.0f;
    const float press = enabled ? pressT : 0.0f;

    if (kind == Kind::Primary)
    {
        drawSoftShadow (g, bounds.reduced (1.0f), 18.0f, enabled ? (0.85f + 0.20f * hover) : 0.4f, 6.0f);

        const auto lip = bounds.translated (0.0f, 3.5f - press * 2.0f);
        g.setColour (enabled ? juce::Colour::fromRGB (112, 76, 39) : juce::Colour::fromRGB (36, 39, 46));
        g.fillRoundedRectangle (lip, 18.0f);

        const auto body = bounds.translated (0.0f, press * 2.0f);

        if (enabled)
        {
            juce::ColourGradient grad (kAccentBright, body.getX(), body.getY(), kAccentDeep, body.getX(), body.getBottom(), false);
            grad.addColour (0.46, kAccentMid);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (body, 18.0f);

            g.setColour (juce::Colours::white.withAlpha (0.50f - 0.16f * press));
            g.fillRoundedRectangle (body.getX() + 16.0f, body.getY() + 1.4f, body.getWidth() - 32.0f, 1.4f, 0.7f);

            g.setColour (juce::Colours::black.withAlpha (0.18f));
            g.fillRoundedRectangle (body.getX() + 12.0f, body.getBottom() - 2.4f, body.getWidth() - 24.0f, 1.2f, 0.6f);

            if (hover > 0.01f)
            {
                g.setColour (kAccent.withAlpha (0.22f * hover));
                g.drawRoundedRectangle (body.expanded (2.0f + 2.0f * hover), 20.0f, 1.6f);
            }
        }
        else
        {
            fillRoundedGradient (g, body, 18.0f, juce::Colour::fromRGB (52, 56, 65), juce::Colour::fromRGB (36, 39, 46));
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.drawRoundedRectangle (body.reduced (0.75f), 18.0f, 1.0f);
        }

        const auto text = getButtonText();
        const bool longText = text.length() > 8;
        const auto font = uiFont (longText ? 11.0f : 16.0f, true, longText ? 0.12f : 0.16f);
        const float iconSize = longText ? 15.0f : 18.0f;
        const float gap = longText ? 8.0f : 10.0f;
        const float textW = juce::GlyphArrangement::getStringWidth (font, text);
        const float totalW = (icon == Icon::None ? 0.0f : iconSize + gap) + textW;
        auto content = body.withSizeKeepingCentre (totalW, body.getHeight());
        const auto ink = enabled ? kInk : kMuted;

        if (icon != Icon::None)
        {
            const auto iconArea = content.removeFromLeft (iconSize).withSizeKeepingCentre (iconSize, iconSize);
            drawButtonIcon (g, icon, iconArea.translated (0.0f, 0.5f), ink);
            content.removeFromLeft (gap);
        }

        g.setColour (ink);
        g.setFont (font);
        g.drawText (text, content, juce::Justification::centredLeft, false);
        return;
    }

    if (kind == Kind::Ghost)
    {
        drawSoftShadow (g, bounds, 10.0f, enabled ? (0.55f + 0.25f * hover) : 0.25f, 3.0f);
        const auto body = bounds.translated (0.0f, press * 1.2f);

        if (enabled)
        {
            fillRoundedGradient (g, body, 10.0f,
                                 juce::Colour::fromRGB (32, 36, 43).interpolatedWith (juce::Colour::fromRGB (42, 47, 56), hover),
                                 juce::Colour::fromRGB (20, 23, 28).interpolatedWith (juce::Colour::fromRGB (25, 28, 34), hover));
        }
        else
        {
            fillRoundedGradient (g, body, 10.0f, juce::Colour::fromRGB (27, 29, 34), juce::Colour::fromRGB (20, 22, 26));
        }

        g.setColour (juce::Colours::white.withAlpha (0.07f - 0.02f * press));
        g.drawRoundedRectangle (body.reduced (0.6f), 10.0f, 1.0f);

        if (press > 0.01f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.28f * press));
            g.drawRoundedRectangle (body.reduced (1.4f), 9.0f, 1.4f);
        }

        g.setColour ((enabled ? kText : kMuted).withAlpha (enabled ? 0.95f : 0.5f));
        g.setFont (uiFont (10.0f, true, 0.12f));
        g.drawText (getButtonText(), body, juce::Justification::centred, false);
        return;
    }

    if (kind == Kind::Mini)
    {
        drawSoftShadow (g, bounds, 16.0f, enabled ? (0.80f + 0.20f * hover) : 0.3f, 5.0f);
        const auto body = bounds.translated (0.0f, press * 1.6f);

        if (enabled)
        {
            const auto top = kPanelHi.interpolatedWith (kPanelHover, hover)
                                 .interpolatedWith (juce::Colour::fromRGB (16, 18, 22), press * 0.5f);
            const auto bottom = kPanel.interpolatedWith (juce::Colour::fromRGB (24, 27, 33), hover)
                                    .interpolatedWith (juce::Colour::fromRGB (13, 15, 19), press * 0.5f);
            fillRoundedGradient (g, body, 16.0f, top, bottom);

            g.setColour (juce::Colours::white.withAlpha (0.06f - 0.03f * press));
            g.drawRoundedRectangle (body.reduced (0.65f), 16.0f, 1.0f);

            if (press > 0.01f)
            {
                g.setColour (juce::Colours::black.withAlpha (0.35f * press));
                g.drawRoundedRectangle (body.reduced (1.6f), 15.0f, 1.6f);
            }

            if (hover > 0.01f)
            {
                g.setColour (kAccent.withAlpha (0.18f * hover));
                g.drawRoundedRectangle (body.reduced (0.9f), 15.0f, 1.2f);
            }
        }
        else
        {
            fillRoundedGradient (g, body, 16.0f, juce::Colour::fromRGB (25, 27, 32), juce::Colour::fromRGB (19, 21, 25));
            g.setColour (juce::Colours::white.withAlpha (0.035f));
            g.drawRoundedRectangle (body.reduced (0.65f), 16.0f, 1.0f);
        }

        const auto text = getButtonText();
        const bool longText = text.length() > 8;
        const auto iconArea = juce::Rectangle<float> (body.getCentreX() - 8.5f, body.getY() + 11.0f, 17.0f, 17.0f);
        drawButtonIcon (g, icon, iconArea, (enabled ? kAccent : kMuted).withAlpha (enabled ? (0.85f + 0.15f * hover) : 0.4f));

        g.setColour ((enabled ? kText : kMuted).withAlpha (enabled ? 0.92f : 0.45f));
        g.setFont (uiFont (longText ? 8.0f : 9.0f, true, longText ? 0.08f : 0.14f));
        g.drawText (text, juce::Rectangle<float> (body.getX(), body.getY() + 34.0f, body.getWidth(), 15.0f),
                    juce::Justification::centred, false);
        return;
    }

    // Kind::Round - preview play/stop toggle.
    const bool armed = getToggleState();
    const auto circle = bounds.reduced (1.0f, 1.0f);
    drawSoftShadow (g, circle, circle.getWidth() * 0.5f, enabled ? (0.80f + 0.20f * hover) : 0.3f, 4.0f);
    const auto body = circle.translated (0.0f, press * 1.5f);

    if (armed && enabled)
    {
        g.setColour (kAccent.withAlpha (0.16f + 0.06f * hover));
        g.fillEllipse (body.expanded (3.0f));

        juce::ColourGradient grad (kAccentBright, body.getX(), body.getY(), kAccentDeep, body.getX(), body.getBottom(), false);
        grad.addColour (0.5, kAccentMid);
        g.setGradientFill (grad);
        g.fillEllipse (body);

        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.drawEllipse (body.reduced (1.2f), 1.0f);

        drawButtonIcon (g, icon, body.withSizeKeepingCentre (16.0f, 16.0f), kInk);
    }
    else
    {
        const auto top = kPanelHi.interpolatedWith (kPanelHover, hover);
        const auto bottom = juce::Colour::fromRGB (16, 18, 23).interpolatedWith (juce::Colour::fromRGB (22, 25, 31), hover);
        g.setGradientFill (juce::ColourGradient (top, body.getX(), body.getY(), bottom, body.getX(), body.getBottom(), false));
        g.fillEllipse (body);

        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawEllipse (body.reduced (0.75f), 1.0f);

        drawButtonIcon (g, icon, body.withSizeKeepingCentre (16.0f, 16.0f),
                        (enabled ? kAccent : kMuted).withAlpha (enabled ? 0.9f : 0.4f));
    }
}

//==============================================================================
VortexStatCard::VortexStatCard (juce::String captionText, bool accentValue, bool canClick)
    : caption (std::move (captionText)), accent (accentValue), clickable (canClick)
{
    if (clickable)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void VortexStatCard::setContent (const juce::String& newValue, const juce::String& newUnit)
{
    if (value == newValue && unit == newUnit)
        return;

    value = newValue;
    unit = newUnit;
    repaint();
}

void VortexStatCard::timerCallback()
{
    const float target = (clickable && isEnabled() && isMouseOver (true)) ? 1.0f : 0.0f;
    const float old = hoverT;
    hoverT = approachValue (hoverT, target, 0.28f);

    if (hoverT == target)
        stopTimer();

    if (hoverT != old)
        repaint();
}

void VortexStatCard::mouseEnter (const juce::MouseEvent&)
{
    if (clickable && isEnabled() && ! isTimerRunning())
        startTimerHz (30);
}

void VortexStatCard::mouseExit (const juce::MouseEvent&)
{
    if (clickable && ! isTimerRunning())
        startTimerHz (30);
}

void VortexStatCard::mouseDown (const juce::MouseEvent&)
{
    if (clickable && isEnabled())
        pressed = true;
}

void VortexStatCard::mouseUp (const juce::MouseEvent& e)
{
    const bool fire = pressed && clickable && isEnabled() && getLocalBounds().contains (e.getPosition());
    pressed = false;

    if (fire && onClick != nullptr)
        onClick();
}

void VortexStatCard::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = clickable ? hoverT : 0.0f;
    const float press = (pressed && clickable) ? 1.0f : 0.0f;

    drawRaisedPanel (g, bounds, 16.0f,
                     kPanelHi.interpolatedWith (kPanelHover, hover)
                         .interpolatedWith (juce::Colour::fromRGB (17, 19, 23), press * 0.5f),
                     kPanel.interpolatedWith (juce::Colour::fromRGB (14, 16, 19), press * 0.5f),
                     0.85f, 4.0f + press * 1.5f);

    if (hover > 0.01f)
    {
        g.setColour (kAccent.withAlpha (0.30f * hover));
        g.drawRoundedRectangle (bounds.reduced (0.75f), 16.0f, 1.2f);
    }

    auto area = bounds.reduced (14.0f, 10.0f);
    g.setColour (kMuted);
    g.setFont (uiFont (9.5f, true, 0.18f));
    g.drawText (caption, area.removeFromTop (12.0f), juce::Justification::centredLeft, false);

    const auto valueFont = uiFont (20.0f, true, 0.01f);
    const auto unitFont = uiFont (10.0f, true, 0.12f);
    const float valueW = juce::GlyphArrangement::getStringWidth (valueFont, value);
    const float unitW = juce::GlyphArrangement::getStringWidth (unitFont, unit);

    g.setColour (accent ? kAccent : kText);
    g.setFont (valueFont);
    g.drawText (value, juce::Rectangle<float> (area.getX(), area.getY() + 1.0f, valueW + 2.0f, area.getHeight()),
                juce::Justification::centredLeft, false);

    g.setColour (kMuted);
    g.setFont (unitFont);
    g.drawText (unit, juce::Rectangle<float> (area.getX() + valueW + 5.0f, area.getY() + 8.0f, unitW + 6.0f, 16.0f),
                juce::Justification::centredLeft, false);

    if (clickable)
    {
        const float cx = bounds.getRight() - 15.0f;
        const float cy = bounds.getY() + 16.0f;
        g.setColour (kMuted.withAlpha (0.45f + 0.45f * hover));

        juce::Path up;
        up.startNewSubPath (cx - 3.2f, cy + 1.5f);
        up.lineTo (cx + 3.2f, cy + 1.5f);
        up.lineTo (cx, cy - 2.5f);
        up.closeSubPath();
        g.fillPath (up);

        juce::Path down;
        down.startNewSubPath (cx - 3.2f, cy + 5.5f);
        down.lineTo (cx + 3.2f, cy + 5.5f);
        down.lineTo (cx, cy + 9.5f);
        down.closeSubPath();
        g.fillPath (down);
    }
}

//==============================================================================
void VortexTransposeDial::setSemitones (int newValue)
{
    newValue = juce::jlimit (-12, 12, newValue);

    if (semitones == newValue)
        return;

    semitones = newValue;
    repaint();
}

void VortexTransposeDial::timerCallback()
{
    const float target = (isEnabled() && isMouseOver (true)) ? 1.0f : 0.0f;
    const float old = hoverT;
    hoverT = approachValue (hoverT, target, 0.28f);

    if (hoverT == target)
        stopTimer();

    if (hoverT != old)
        repaint();
}

void VortexTransposeDial::mouseEnter (const juce::MouseEvent&)
{
    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexTransposeDial::mouseExit (const juce::MouseEvent&)
{
    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexTransposeDial::mouseDown (const juce::MouseEvent& e)
{
    pressed = isEnabled() && e.getNumberOfClicks() == 1;
}

void VortexTransposeDial::mouseUp (const juce::MouseEvent& e)
{
    const bool fire = pressed && isEnabled() && getLocalBounds().contains (e.getPosition());
    pressed = false;

    if (fire && onClick != nullptr)
        onClick();
}

void VortexTransposeDial::mouseDoubleClick (const juce::MouseEvent&)
{
    pressed = false;

    if (isEnabled() && onReset != nullptr)
        onReset();
}

void VortexTransposeDial::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (! isEnabled() || onNudge == nullptr || wheel.deltaY == 0.0f)
        return;

    onNudge (wheel.deltaY > 0.0f ? 1 : -1);
}

void VortexTransposeDial::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = isEnabled() ? hoverT : 0.0f;
    const float press = (pressed && isEnabled()) ? 1.0f : 0.0f;

    drawRaisedPanel (g, bounds, 16.0f,
                     kPanelHi.interpolatedWith (kPanelHover, hover)
                         .interpolatedWith (juce::Colour::fromRGB (17, 19, 23), press * 0.5f),
                     kPanel.interpolatedWith (juce::Colour::fromRGB (14, 16, 19), press * 0.5f),
                     0.85f, 4.0f + press * 1.5f);

    if (hover > 0.01f)
    {
        g.setColour (kAccent.withAlpha (0.30f * hover));
        g.drawRoundedRectangle (bounds.reduced (0.75f), 16.0f, 1.2f);
    }

    const float cx = bounds.getX() + 32.0f;
    const float cy = bounds.getCentreY();
    const float dialRadius = 19.5f;

    // Soft drop shadow + outer knob body.
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillEllipse (cx - dialRadius + 2.0f, cy - dialRadius + 3.0f, dialRadius * 2.0f, dialRadius * 2.0f);

    g.setGradientFill (juce::ColourGradient (juce::Colour::fromRGB (38, 42, 50), cx, cy - dialRadius,
                                             juce::Colour::fromRGB (15, 17, 21), cx, cy + dialRadius, false));
    g.fillEllipse (cx - dialRadius, cy - dialRadius, dialRadius * 2.0f, dialRadius * 2.0f);

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawEllipse (cx - dialRadius + 0.6f, cy - dialRadius + 0.6f, dialRadius * 2.0f - 1.2f, dialRadius * 2.0f - 1.2f, 1.0f);

    const float degToRad = juce::MathConstants<float>::pi / 180.0f;
    const float arcRadius = 14.5f;
    const float limitAngle = 135.0f * degToRad;
    const float dialAngle = (static_cast<float> (semitones) / 12.0f) * limitAngle;
    const auto accentColour = isEnabled() ? kAccent : kMuted;

    // Full track.
    {
        juce::Path track;
        track.addCentredArc (cx, cy, arcRadius, arcRadius, 0.0f, -limitAngle, limitAngle, true);
        g.setColour (juce::Colour::fromRGB (38, 42, 51));
        g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Amber arc from 0 to the current transposition.
    if (semitones != 0)
    {
        juce::Path fillArc;
        fillArc.addCentredArc (cx, cy, arcRadius, arcRadius, 0.0f,
                               std::min (0.0f, dialAngle), std::max (0.0f, dialAngle), true);
        g.setColour (accentColour);
        g.strokePath (fillArc, juce::PathStrokeType (3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Inner knob.
    g.setGradientFill (juce::ColourGradient (juce::Colour::fromRGB (46, 51, 61), cx - 3.0f, cy - 4.0f,
                                             juce::Colour::fromRGB (16, 18, 22), cx + 2.0f, cy + 5.0f, false));
    g.fillEllipse (cx - 8.5f, cy - 8.5f, 17.0f, 17.0f);
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawEllipse (cx - 8.5f, cy - 8.5f, 17.0f, 17.0f, 1.0f);

    // Needle.
    {
        juce::Path needle;
        needle.startNewSubPath (cx, cy - 4.5f);
        needle.lineTo (cx, cy - 13.0f);
        needle.applyTransform (juce::AffineTransform::rotation (dialAngle, cx, cy));
        g.setColour (accentColour);
        g.strokePath (needle, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    const float textX = bounds.getX() + 61.0f;
    const float textW = bounds.getRight() - textX - 6.0f;

    g.setColour (kMuted);
    g.setFont (uiFont (9.5f, true, 0.15f));
    g.drawText ("TRANSPOSE", juce::Rectangle<float> (textX, bounds.getY() + 14.0f, textW, 12.0f),
                juce::Justification::centredLeft, false);

    const auto valueText = (semitones > 0 ? "+" : "") + juce::String (semitones) + " st";
    g.setColour (isEnabled() ? (semitones == 0 ? kText : kAccent) : kMuted);
    g.setFont (uiFont (14.0f, true, 0.02f));
    g.drawText (valueText, juce::Rectangle<float> (textX, bounds.getY() + 27.0f, textW, 18.0f),
                juce::Justification::centredLeft, false);
}

//==============================================================================
void VortexWaveform::setPeaks (std::vector<float> newPeaks)
{
    peaks = std::move (newPeaks);
    repaint();
}

void VortexWaveform::setBarCount (int newBarCount)
{
    newBarCount = juce::jlimit (0, 16, newBarCount);

    if (bars == newBarCount)
        return;

    bars = newBarCount;
    repaint();
}

void VortexWaveform::setPlayhead (float phase)
{
    if (phase == playhead)
        return;

    if (phase >= 0.0f && playhead >= 0.0f && std::abs (phase - playhead) < 0.0018f)
        return;

    playhead = phase;
    repaint();
}

void VortexWaveform::setDropHighlight (bool shouldHighlight)
{
    if (dropHighlight == shouldHighlight)
        return;

    dropHighlight = shouldHighlight;
    repaint();
}

void VortexWaveform::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    drawRecessedWell (g, bounds, 14.0f);

    if (dropHighlight)
    {
        g.setColour (kAccent.withAlpha (0.55f));
        g.drawRoundedRectangle (bounds.reduced (0.75f), 14.0f, 1.4f);
    }

    if (peaks.empty())
    {
        g.setColour (kPanelLine.withAlpha (0.55f));
        g.fillRect (bounds.getX() + 30.0f, bounds.getCentreY(), bounds.getWidth() - 60.0f, 1.0f);

        g.setColour (kMuted.withAlpha (0.8f));
        g.setFont (uiFont (11.0f, false, 0.08f));
        g.drawText ("Drop a melodic sample here, or press LOAD SAMPLE",
                    bounds.reduced (12.0f), juce::Justification::centred, false);
        return;
    }

    const auto inner = bounds.reduced (9.0f, 8.0f);

    if (bars > 0)
    {
        const float gap = 3.0f;
        const float totalGap = gap * static_cast<float> (bars - 1);
        const float regionW = (inner.getWidth() - totalGap) / static_cast<float> (bars);

        for (int i = 0; i < bars; ++i)
        {
            const auto region = juce::Rectangle<float> (inner.getX() + static_cast<float> (i) * (regionW + gap),
                                                        inner.getY(), regionW, inner.getHeight());
            juce::ColourGradient grad (kAccent.withAlpha (0.13f), region.getX(), region.getY(),
                                       kAccent.withAlpha (0.025f), region.getX(), region.getBottom(), false);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (region, 5.0f);

            g.setColour (kAccent.withAlpha (0.32f));
            g.fillRect (region.getX(), region.getY() + 2.0f, 1.0f, region.getHeight() - 4.0f);

            g.setColour (kAccent.withAlpha (0.15f));
            g.fillRect (region.getRight() - 1.0f, region.getY() + 2.0f, 1.0f, region.getHeight() - 4.0f);
        }
    }

    const int count = static_cast<int> (peaks.size());
    const float midY = inner.getCentreY();
    const float maxH = inner.getHeight() * 0.92f;
    const float slot = inner.getWidth() / static_cast<float> (std::max (1, count));
    const float barW = std::max (1.5f, std::min (3.2f, slot * 0.62f));

    // Soft amber glow pass.
    for (int i = 0; i < count; ++i)
    {
        const float p = juce::jlimit (0.0f, 1.0f, peaks[static_cast<size_t> (i)]);
        const float h = std::max (2.5f, p * maxH);
        const float x = inner.getX() + (static_cast<float> (i) + 0.5f) * slot;
        g.setColour (kAccent.withAlpha (0.13f));
        g.fillRoundedRectangle (x - barW * 0.5f - 1.6f, midY - h * 0.5f - 1.6f, barW + 3.2f, h + 3.2f, 2.8f);
    }

    // Crisp waveform bars.
    for (int i = 0; i < count; ++i)
    {
        const float p = juce::jlimit (0.0f, 1.0f, peaks[static_cast<size_t> (i)]);
        const float h = std::max (2.5f, p * maxH);
        const float x = inner.getX() + (static_cast<float> (i) + 0.5f) * slot;
        g.setColour (kAccent.withAlpha (0.88f));
        g.fillRoundedRectangle (x - barW * 0.5f, midY - h * 0.5f, barW, h, barW * 0.46f);
    }

    if (playhead >= 0.0f && playhead <= 1.0f)
    {
        const float x = inner.getX() + inner.getWidth() * playhead;
        g.setColour (kAccentBright.withAlpha (0.22f));
        g.fillRect (x - 3.0f, inner.getY() - 4.0f, 6.0f, inner.getHeight() + 8.0f);

        g.setColour (kAccentBright.withAlpha (0.95f));
        g.fillRect (x - 0.8f, inner.getY() - 4.0f, 1.6f, inner.getHeight() + 8.0f);

        juce::Path marker;
        marker.startNewSubPath (x - 4.5f, inner.getY() - 5.0f);
        marker.lineTo (x + 4.5f, inner.getY() - 5.0f);
        marker.lineTo (x, inner.getY() + 0.5f);
        marker.closeSubPath();
        g.setColour (kAccentBright);
        g.fillPath (marker);
    }
}

//==============================================================================
VortexStyleChip::VortexStyleChip (const juce::String& label)
    : juce::Button (label)
{
    setClickingTogglesState (false);
    setWantsKeyboardFocus (false);
}

void VortexStyleChip::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexStyleChip::mouseEnter (const juce::MouseEvent& e)
{
    juce::Button::mouseEnter (e);

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexStyleChip::mouseExit (const juce::MouseEvent& e)
{
    juce::Button::mouseExit (e);

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexStyleChip::timerCallback()
{
    const float onTarget = selected ? 1.0f : 0.0f;
    const float hoverTarget = (isEnabled() && isMouseOver (true)) ? 1.0f : 0.0f;
    const float oldOn = onT;
    const float oldHover = hoverT;

    onT = approachValue (onT, onTarget, 0.22f);
    hoverT = approachValue (hoverT, hoverTarget, 0.30f);

    if (onT == onTarget && hoverT == hoverTarget)
        stopTimer();

    if (onT != oldOn || hoverT != oldHover)
        repaint();
}

void VortexStyleChip::paintButton (juce::Graphics& g, bool, bool)
{
    const auto bounds = getLocalBounds().toFloat();
    const float on = onT;
    const float hover = isEnabled() ? hoverT : 0.0f;

    if (on < 0.98f)
        drawSoftShadow (g, bounds, 11.0f, (1.0f - on) * (0.55f + 0.25f * hover), 3.0f);

    const auto top = kPanelHi.interpolatedWith (juce::Colour::fromRGB (15, 17, 21), on)
                        .interpolatedWith (kPanelHover, hover * 0.35f * (1.0f - on));
    const auto bottom = kPanel.interpolatedWith (juce::Colour::fromRGB (12, 14, 18), on);
    fillRoundedGradient (g, bounds, 11.0f, top, bottom);

    if (on > 0.01f)
    {
        g.setColour (juce::Colours::black.withAlpha (0.42f * on));
        g.drawRoundedRectangle (bounds.reduced (0.8f), 11.0f, 1.3f);
    }

    g.setColour (juce::Colours::white.withAlpha (0.04f * (1.0f - on)));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 11.0f, 1.0f);

    g.setColour (kAccent.withAlpha (0.38f * on));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 11.0f, 1.0f);

    auto textColour = kMuted.interpolatedWith (kAccent, on);

    if (isEnabled() && hover > 0.01f)
        textColour = textColour.interpolatedWith (kText, 0.25f * hover);

    if (! isEnabled())
        textColour = textColour.withAlpha (0.42f);

    g.setColour (textColour);
    g.setFont (uiFont (10.0f, true, 0.06f));
    g.drawText (getButtonText(), getLocalBounds().toFloat().reduced (3.0f), juce::Justification::centred, false);
}

//==============================================================================
void VortexDragTile::setReady (bool shouldBeReady)
{
    if (ready == shouldBeReady)
        return;

    ready = shouldBeReady;
    repaint();
}

void VortexDragTile::setPreviewing (bool shouldPreview)
{
    if (previewing == shouldPreview)
        return;

    previewing = shouldPreview;
    repaint();
}

void VortexDragTile::timerCallback()
{
    const float target = (hovered && isEnabled()) ? 1.0f : 0.0f;
    const float old = hoverT;
    hoverT = approachValue (hoverT, target, 0.26f);

    if (hoverT == target)
        stopTimer();

    if (hoverT != old)
        repaint();
}

void VortexDragTile::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexDragTile::mouseExit (const juce::MouseEvent&)
{
    hovered = false;

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexDragTile::mouseDown (const juce::MouseEvent&)
{
    pressed = true;
    dragStarted = false;
}

void VortexDragTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStarted || ! ready || ! pressed)
        return;

    if (e.getDistanceFromDragStart() < 3)
        return;

    dragStarted = true;

    if (onDragStart != nullptr)
        onDragStart();

    pressed = false;
    dragStarted = false;
}

void VortexDragTile::mouseUp (const juce::MouseEvent& e)
{
    const bool wasPressed = pressed;
    pressed = false;

    if (! dragStarted && wasPressed && getLocalBounds().contains (e.getPosition()) && onClick != nullptr)
        onClick();

    dragStarted = false;
}

void VortexDragTile::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = hoverT;
    const float press = (pressed && ready) ? 1.0f : 0.0f;
    const float glow = previewing ? 1.0f : 0.0f;
    const float sink = press * 1.5f;

    drawSoftShadow (g, bounds, 20.0f, 0.9f + 0.22f * hover, 6.0f - sink);

    g.setGradientFill (juce::ColourGradient (kPanelHi.interpolatedWith (kPanelHover, hover),
                                             bounds.getX(), bounds.getY(),
                                             kPanel.interpolatedWith (kBackground, 0.2f),
                                             bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 20.0f);

    g.setColour (ready ? kAccent.withAlpha (0.26f + 0.12f * hover + 0.26f * glow)
                       : kPanelLine.withAlpha (0.9f));
    g.drawRoundedRectangle (bounds.reduced (0.75f), 20.0f, 1.2f);

    g.setColour (ready ? kAccent.withAlpha (0.13f) : kMuted.withAlpha (0.08f));
    g.drawRoundedRectangle (bounds.reduced (9.0f), 14.0f, 1.0f);

    const float arrowSize = 42.0f;
    const auto arrow = juce::Rectangle<float> (bounds.getCentreX() - arrowSize * 0.5f,
                                               bounds.getY() + 46.0f - hover * 2.0f + sink,
                                               arrowSize, arrowSize);

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (arrow.translated (0.0f, 5.0f).expanded (0.5f), 15.0f);

    if (previewing)
    {
        g.setColour (kAccent.withAlpha (0.15f));
        g.fillRoundedRectangle (arrow.expanded (4.0f), 18.0f);
    }

    if (ready)
    {
        juce::ColourGradient grad (kAccentBright, arrow.getX(), arrow.getY(), kAccentDeep, arrow.getX(), arrow.getBottom(), false);
        grad.addColour (0.5f, kAccentMid);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (arrow, 14.0f);

        g.setColour (juce::Colours::white.withAlpha (0.5f));
        g.fillRoundedRectangle (arrow.getX() + 12.0f, arrow.getY() + 1.2f, arrow.getWidth() - 24.0f, 1.2f, 0.6f);

        strokeIcon (g, arrowDownPath(), arrow.reduced (11.0f), kInk, 2.5f);
    }
    else
    {
        fillRoundedGradient (g, arrow, 14.0f, juce::Colour::fromRGB (36, 40, 47), juce::Colour::fromRGB (22, 24, 30));
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawRoundedRectangle (arrow.reduced (0.6f), 14.0f, 1.0f);

        strokeIcon (g, arrowDownPath(), arrow.reduced (11.0f), kMuted.withAlpha (0.6f), 2.5f);
    }

    g.setColour (ready ? kText : kMuted);
    g.setFont (uiFont (12.5f, true, 0.13f));
    g.drawText (ready ? "DRAG TO FL STUDIO" : "SLICE FIRST",
                juce::Rectangle<float> (bounds.getX(), bounds.getY() + 105.0f + sink, bounds.getWidth(), 18.0f),
                juce::Justification::centred, false);

    g.setColour (kMuted.interpolatedWith (kText, 0.25f * hover));
    g.setFont (uiFont (10.5f, false, 0.05f));
    g.drawText (ready ? "Drop on Playlist / Channel Rack" : "Slice to render the loop first",
                juce::Rectangle<float> (bounds.getX() + 12.0f, bounds.getY() + 126.0f + sink, bounds.getWidth() - 24.0f, 16.0f),
                juce::Justification::centred, true);

    const auto tagText = ready ? ("MAIN LOOP " + kMidDot + " WAV 24-BIT") : juce::String ("AWAITING RENDER");
    const auto tagFont = uiFont (8.5f, true, 0.12f);
    const float tagW = juce::GlyphArrangement::getStringWidth (tagFont, tagText) + 22.0f;
    const auto tag = juce::Rectangle<float> (bounds.getCentreX() - tagW * 0.5f,
                                             bounds.getY() + 180.0f + sink, tagW, 22.0f);

    g.setColour (kAccent.withAlpha (ready ? 0.10f : 0.05f));
    g.fillRoundedRectangle (tag, 11.0f);
    g.setColour (kAccent.withAlpha (ready ? 0.22f + 0.15f * glow : 0.12f));
    g.drawRoundedRectangle (tag.reduced (0.5f), 11.0f, 1.0f);
    g.setColour (kAccent.withAlpha (ready ? 0.9f : 0.45f));
    g.setFont (tagFont);
    g.drawText (tagText, tag, juce::Justification::centred, false);
}

//==============================================================================
void VortexVariationTile::setContent (const juce::String& newTitle,
                                      const juce::String& newSubtitle,
                                      std::vector<float> newPeaks)
{
    title = newTitle;
    subtitle = newSubtitle;
    peaks = std::move (newPeaks);
    playhead = -1.0f;
    repaint();
}

void VortexVariationTile::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexVariationTile::setPlayhead (float phase)
{
    if (phase == playhead)
        return;

    if (phase >= 0.0f && playhead >= 0.0f && std::abs (phase - playhead) < 0.0018f)
        return;

    playhead = phase;
    repaint();
}

void VortexVariationTile::timerCallback()
{
    const float hoverTarget = (hovered && isEnabled()) ? 1.0f : 0.0f;
    const float selTarget = selected ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldSel = selectedT;

    hoverT = approachValue (hoverT, hoverTarget, 0.28f);
    selectedT = approachValue (selectedT, selTarget, 0.22f);

    if (hoverT == hoverTarget && selectedT == selTarget)
        stopTimer();

    if (hoverT != oldHover || selectedT != oldSel)
        repaint();
}

void VortexVariationTile::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexVariationTile::mouseExit (const juce::MouseEvent&)
{
    hovered = false;

    if (! isTimerRunning())
        startTimerHz (30);
}

void VortexVariationTile::mouseDown (const juce::MouseEvent&)
{
    pressed = true;
    dragStarted = false;
}

void VortexVariationTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStarted || ! pressed)
        return;

    if (e.getDistanceFromDragStart() < 3)
        return;

    dragStarted = true;

    if (onDragStart != nullptr)
        onDragStart();

    pressed = false;
    dragStarted = false;
}

void VortexVariationTile::mouseUp (const juce::MouseEvent& e)
{
    const bool wasPressed = pressed;
    pressed = false;

    if (! dragStarted && wasPressed && getLocalBounds().contains (e.getPosition()) && onClick != nullptr)
        onClick();

    dragStarted = false;
}

void VortexVariationTile::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = isEnabled() ? hoverT : 0.0f;
    const float sel = selectedT;
    const float press = (pressed && isEnabled()) ? 1.0f : 0.0f;
    const float sink = press * 1.2f;

    drawSoftShadow (g, bounds, 14.0f, 0.8f + 0.22f * hover, 4.0f - sink);

    if (sel > 0.01f)
    {
        g.setColour (kAccent.withAlpha (0.16f * sel));
        g.fillRoundedRectangle (bounds.expanded (2.0f), 16.0f);
    }

    const auto body = bounds.translated (0.0f, sink);
    g.setGradientFill (juce::ColourGradient (kPanelHi.interpolatedWith (kPanelHover, hover + sel * 0.2f),
                                             body.getX(), body.getY(),
                                             kPanel, body.getX(), body.getBottom(), false));
    g.fillRoundedRectangle (body, 14.0f);

    g.setColour (kPanelLine.withAlpha (0.9f));
    g.drawRoundedRectangle (body.reduced (0.6f), 14.0f, 1.0f);

    if (sel > 0.01f)
    {
        g.setColour (kAccent.withAlpha (0.44f * sel));
        g.drawRoundedRectangle (body.reduced (0.75f), 14.0f, 1.2f);
    }
    else if (hover > 0.01f)
    {
        g.setColour (kAccent.withAlpha (0.22f * hover));
        g.drawRoundedRectangle (body.reduced (0.75f), 14.0f, 1.2f);
    }

    // Title (top-left) and grip (top-right).
    g.setColour (kText.withAlpha (0.92f));
    g.setFont (uiFont (10.5f, true, 0.08f));
    g.drawText (title, juce::Rectangle<float> (body.getX() + 11.0f, body.getY() + 7.0f, body.getWidth() - 36.0f, 15.0f),
                juce::Justification::centredLeft, true);

    drawGripDots (g, juce::Rectangle<float> (body.getRight() - 21.0f, body.getY() + 9.0f, 10.0f, 12.0f),
                  kAccent.withAlpha (sel > 0.5f ? 0.85f : (0.42f + 0.25f * hover)));

    // Compact waveform.
    const auto waveArea = juce::Rectangle<float> (body.getX() + 11.0f, body.getY() + 27.0f,
                                                  body.getWidth() - 22.0f, body.getHeight() - 48.0f);
    const float midY = waveArea.getCentreY();
    const float amplitude = waveArea.getHeight() * 0.46f;

    if (peaks.empty())
    {
        g.setColour (kPanelLine.withAlpha (0.7f));
        g.fillRect (waveArea.getX(), midY, waveArea.getWidth(), 1.0f);
    }
    else
    {
        const int count = static_cast<int> (peaks.size());
        const float slot = waveArea.getWidth() / static_cast<float> (count);
        const float barW = std::max (1.0f, std::min (2.0f, slot * 0.56f));
        const auto waveColour = kMuted.interpolatedWith (kAccent, sel).withAlpha (0.42f + 0.42f * sel + 0.14f * hover);
        g.setColour (waveColour);

        for (int i = 0; i < count; ++i)
        {
            const float p = juce::jlimit (0.0f, 1.0f, peaks[static_cast<size_t> (i)]);
            const float h = std::max (1.4f, p * amplitude);
            const float x = waveArea.getX() + (static_cast<float> (i) + 0.5f) * slot;
            g.fillRoundedRectangle (x - barW * 0.5f, midY - h, barW, h * 2.0f, barW * 0.46f);
        }
    }

    if (playhead >= 0.0f && playhead <= 1.0f)
    {
        const float x = waveArea.getX() + waveArea.getWidth() * playhead;
        g.setColour (kAccentBright.withAlpha (0.22f));
        g.fillRect (x - 2.5f, waveArea.getY() - 2.0f, 5.0f, waveArea.getHeight() + 4.0f);
        g.setColour (kAccentBright.withAlpha (0.95f));
        g.fillRect (x - 0.8f, waveArea.getY() - 2.0f, 1.6f, waveArea.getHeight() + 4.0f);
    }

    g.setColour (kMuted.withAlpha (sel > 0.5f ? 0.95f : 0.8f));
    g.setFont (uiFont (8.5f, true, 0.10f));
    g.drawText (subtitle.toUpperCase(),
                juce::Rectangle<float> (body.getX() + 11.0f, body.getBottom() - 20.0f, body.getWidth() - 22.0f, 14.0f),
                juce::Justification::centredLeft, true);
}

//==============================================================================
// Editor
//==============================================================================
VortexAudioProcessorEditor::VortexAudioProcessorEditor (VortexAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      engine (decoder, stretcher)
{
    setOpaque (true);
    setResizable (false, false);
    setSize (kWindowWidth, kWindowHeight);
    setLookAndFeel (&lookAndFeel);

    // ---- Sample card ----
    loadButton.onClick = [this] { chooseSample(); };
    addAndMakeVisible (loadButton);
    waveform.setBounds (waveformBoundsInt());
    addAndMakeVisible (waveform);

    // ---- Readout cards ----
    tempoCard.setContent (juce::String (120.0, 1), "bpm");
    barsCard.onClick = [this] { showBarsMenu(); };
    gridCard.onClick = [this] { showGridMenu(); };
    addAndMakeVisible (tempoCard);
    addAndMakeVisible (keyCard);
    addAndMakeVisible (barsCard);
    addAndMakeVisible (gridCard);

    // ---- Action row ----
    sliceButton.onClick = [this] { beginSlice(); };
    transposeDial.onClick = [this] { showTransposeMenu(); };
    transposeDial.onNudge = [this] (int delta) { nudgeTranspose (delta); };
    transposeDial.onReset = [this] { applyTranspose (0); };
    shuffleButton.onClick = [this] { shuffleSeed(); };
    generateButton.onClick = [this] { beginSlice(); };
    addAndMakeVisible (sliceButton);
    addAndMakeVisible (transposeDial);
    addAndMakeVisible (shuffleButton);
    addAndMakeVisible (generateButton);

    // ---- Style chips ----
    const char* styleNames[] { "All styles", "Straight", "Drop", "Stutter", "Roll", "Reverse", "Half Time" };

    for (int i = 0; i < 7; ++i)
    {
        auto chip = std::make_unique<VortexStyleChip> (styleNames[i]);
        chip->onClick = [this, i] { applyStyle (i); };
        addAndMakeVisible (*chip);
        styleChips.push_back (std::move (chip));
    }

    // ---- Header preview toggle ----
    previewButton.onClick = [this]
    {
        if (previewOn)
        {
            setPreviewOn (false);
            return;
        }

        int selection = previewSelection;

        if (previewClipForSelection (selection) == nullptr)
        {
            if (mainPreviewClip != nullptr)
            {
                selection = -1;
            }
            else
            {
                selection = -1;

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

        if (previewClipForSelection (selection) != nullptr)
            selectPreview (selection, true);
    };
    addAndMakeVisible (previewButton);

    // ---- Lower grid ----
    dragTile.onDragStart = [this] { startExportDrag(); };
    dragTile.onClick = [this] { onTileClicked (-1); };
    addAndMakeVisible (dragTile);

    // Restore the session (sample path, bar count, grid, style, transpose).
    const auto state = processorRef.getSessionState();

    for (int i = 0; i < static_cast<int> (styleChips.size()); ++i)
        styleChips[static_cast<size_t> (i)]->setSelected (i == state.variationStyle);

    transposeDial.setSemitones (state.transposeSemitones);

    resized();
    updateReadouts();
    updateWaveformRegions();
    updateControls();
    setStatus ("Ready - load a melodic sample or drop one on the window.");

    startTimerHz (30);

    if (state.samplePath.isNotEmpty())
    {
        const juce::File saved (state.samplePath);

        if (saved.existsAsFile())
            beginLoad (saved);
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
            retired->signalThreadShouldExit();
            retired->stopThread (-1);
        }
    }

    retiredJobs.clear();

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

void VortexAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto width = static_cast<float> (getWidth());
    const auto height = static_cast<float> (getHeight());

    // Charcoal vertical wash with a restrained warm glow at the top.
    g.setGradientFill (juce::ColourGradient (juce::Colour::fromRGB (17, 19, 24), 0.0f, 0.0f,
                                             kBackground, 0.0f, height, false));
    g.fillAll();

    for (int i = 7; i >= 1; --i)
    {
        const auto fi = static_cast<float> (i);
        const auto rx = 120.0f + 42.0f * fi;
        const auto ry = 50.0f + 22.0f * fi;
        g.setColour (kAccent.withAlpha (0.012f + 0.003f * (8.0f - fi)));
        g.fillEllipse (width * 0.5f - rx, 18.0f - ry, rx * 2.0f, ry * 2.0f);
    }

    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.fillRect (0.0f, 0.0f, width, 1.0f);

    // ---- Header ----
    {
        const auto mark = juce::Rectangle<float> (26.0f, 22.0f, 44.0f, 44.0f);
        drawRaisedPanel (g, mark, 13.0f, juce::Colour::fromRGB (35, 38, 45),
                         juce::Colour::fromRGB (17, 19, 24), 0.9f, 4.0f);
        drawVortexMark (g, mark.reduced (8.0f, 8.0f));

        g.setColour (kText);
        g.setFont (uiFont (23.0f, true, 0.30f));
        g.drawText ("VORTEX", juce::Rectangle<float> (84.0f, 20.0f, 300.0f, 28.0f),
                    juce::Justification::centredLeft, false);

        g.setColour (kMuted);
        g.setFont (uiFont (9.0f, true, 0.17f));
        g.drawText ("MELODIC SAMPLER  " + kMidDot + "  LOOP INSTRUMENT",
                    juce::Rectangle<float> (85.0f, 48.0f, 380.0f, 14.0f),
                    juce::Justification::centredLeft, false);

        const auto pill = juce::Rectangle<float> (kPillRight - kPillWidth, 32.0f, kPillWidth, 26.0f);
        g.setColour (juce::Colour::fromRGB (21, 23, 28));
        g.fillRoundedRectangle (pill, 13.0f);
        g.setColour (kAccent.withAlpha (0.22f));
        g.drawRoundedRectangle (pill.reduced (0.5f), 13.0f, 1.0f);
        g.setColour (kAccent);
        g.fillEllipse (pill.getX() + 12.0f, pill.getCentreY() - 3.0f, 6.0f, 6.0f);

        const auto pillText = job != nullptr ? juce::String ("VST3 ") + kMidDot + " WORKING"
                            : previewOn     ? juce::String ("VST3 ") + kMidDot + " PLAYING"
                                            : juce::String ("VST3 ") + kMidDot + " READY";

        g.setColour (kAccent);
        g.setFont (uiFont (9.0f, true, 0.16f));
        g.drawText (pillText, pill.withTrimmedLeft (23.0f).withTrimmedRight (10.0f),
                    juce::Justification::centredLeft, false);
    }

    // ---- Sample card ----
    {
        const auto card = sampleCardArea();
        drawRaisedPanel (g, card, 20.0f, juce::Colour::fromRGB (24, 27, 32),
                         juce::Colour::fromRGB (18, 20, 24), 1.0f, 7.0f);

        const auto dot = juce::Rectangle<float> (44.0f, 92.0f, 30.0f, 30.0f);
        fillRoundedGradient (g, dot, 9.0f, juce::Colour::fromRGB (33, 36, 44), juce::Colour::fromRGB (21, 23, 28));
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawRoundedRectangle (dot.reduced (0.6f), 9.0f, 1.0f);
        g.setColour (juce::Colour::fromRGB (41, 45, 55));
        g.drawRoundedRectangle (dot.reduced (1.4f), 8.0f, 1.0f);
        drawMusicNote (g, juce::Rectangle<float> (52.0f, 99.0f, 14.0f, 16.0f), kAccent);

        juce::String fileName = "No sample loaded";
        juce::String fileInfo = juce::String ("Drop a melodic sample ") + kMidDot + " WAV, AIFF, FLAC, MP3 or OGG";

        if (analysed.ok)
        {
            fileName = juce::File (juce::String (analysed.sourceName)).getFileName();

            const auto& a = analysed.analysis;
            juce::String info;
            info << juce::String (a.durationSeconds, 1) << " s  " << kMidDot << "  "
                 << juce::String (a.sampleRate / 1000.0, 1) << " kHz  " << kMidDot << "  "
                 << (analysed.source.numChannels() > 1 ? "stereo" : "mono");

            if (a.key.valid)
                info << "  " << kMidDot << "  " << juce::String (a.key.name())
                     << (a.key.minor ? " minor" : " major");

            fileInfo = info;
        }

        g.setColour (analysed.ok ? kText : kMuted);
        g.setFont (uiFont (13.5f, true, 0.02f));
        g.drawText (fileName, juce::Rectangle<float> (84.0f, 88.0f, 466.0f, 18.0f),
                    juce::Justification::centredLeft, true);

        g.setColour (kMuted);
        g.setFont (uiFont (10.0f, false, 0.04f));
        g.drawText (fileInfo, juce::Rectangle<float> (84.0f, 107.0f, 470.0f, 15.0f),
                    juce::Justification::centredLeft, true);
    }

    // ---- Status strip (thin progress line + single-line status) ----
    {
        const auto strip = statusBounds().toFloat();
        const auto track = juce::Rectangle<float> (strip.getX(), strip.getY() + 1.0f, strip.getWidth(), 3.0f);
        g.setColour (juce::Colour::fromRGB (27, 30, 36));
        g.fillRoundedRectangle (track, 1.5f);

        const float progress = job != nullptr ? jobProgress.load()
                                              : (rendered.ok ? 1.0f : (analysed.ok ? 0.35f : 0.0f));

        if (progress > 0.001f)
        {
            const float clamped = juce::jlimit (0.0f, 1.0f, progress);
            const auto fill = track.withWidth (std::max (3.0f, track.getWidth() * clamped));
            g.setGradientFill (juce::ColourGradient (kAccentDeep, fill.getX(), 0.0f,
                                                     kAccent, fill.getRight(), 0.0f, false));
            g.fillRoundedRectangle (fill, 1.5f);
        }

        g.setColour (statusWarning ? kWarning : kMuted);
        g.setFont (uiFont (10.5f, false, 0.035f));
        g.drawText (statusText, juce::Rectangle<float> (strip.getX(), strip.getY() + 8.0f,
                                                        strip.getWidth(), 19.0f),
                    juce::Justification::centredLeft, true);
    }

    // ---- Footer ----
    {
        g.setColour (juce::Colour::fromRGB (108, 116, 130));
        g.setFont (uiFont (9.0f, true, 0.11f));
        g.drawText (juce::String ("RENDERED LOCALLY  ") + kMidDot + "  48 KHZ / 24-BIT WAV + ACID",
                    juce::Rectangle<float> (26.0f, 732.0f, 420.0f, 22.0f),
                    juce::Justification::centredLeft, false);

        const auto state = processorRef.getSessionState();
        const auto hexSeed = juce::String::toHexString (static_cast<juce::int64> (state.variationSeed))
                                 .toUpperCase().paddedLeft ('0', 4);
        const auto word = job != nullptr ? juce::String ("WORKING")
                        : previewOn     ? juce::String ("PLAYING")
                        : rendered.ok   ? juce::String ("READY")
                        : analysed.ok   ? juce::String ("ANALYSED")
                                        : juce::String ("IDLE");
        const auto footerText = juce::String ("SEED ") + hexSeed + "  " + kMidDot + "  " + word;

        g.setColour (kMuted.withAlpha (0.9f));
        g.drawText (footerText, juce::Rectangle<float> (434.0f, 732.0f, 260.0f, 22.0f),
                    juce::Justification::centredRight, false);
    }
}

void VortexAudioProcessorEditor::resized()
{
    waveform.setBounds (waveformBoundsInt());
    loadButton.setBounds (566, 88, 112, 32);

    // Readout cards.
    constexpr int statY = 248;
    constexpr int statH = 62;
    constexpr int statGap = 12;
    const auto statW = (668 - 3 * statGap) / 4;

    tempoCard.setBounds (26, statY, statW, statH);
    keyCard.setBounds (26 + (statW + statGap), statY, statW, statH);
    barsCard.setBounds (26 + 2 * (statW + statGap), statY, statW, statH);
    gridCard.setBounds (26 + 3 * (statW + statGap), statY, statW, statH);

    // Action row.
    sliceButton.setBounds (26, 322, 230, 58);
    transposeDial.setBounds (268, 322, 148, 58);
    shuffleButton.setBounds (428, 322, 118, 58);
    generateButton.setBounds (558, 322, 136, 58);

    // Style chips.
    {
        constexpr int styleGap = 7;
        constexpr int styleY = 392;
        constexpr int styleH = 30;
        const int count = static_cast<int> (styleChips.size());

        if (count > 0)
        {
            const int chipW = (668 - styleGap * (count - 1)) / count;

            for (int i = 0; i < count; ++i)
                styleChips[static_cast<size_t> (i)]->setBounds (26 + i * (chipW + styleGap), styleY, chipW, styleH);
        }
    }

    // Lower grid: main drag tile + 2 x 3 variation tiles.
    const auto lower = lowerBoundsInt();
    const int mainW = static_cast<int> (std::lround (lower.getWidth() * 1.05 / 3.0));
    dragTile.setBounds (lower.getX(), lower.getY(), mainW, lower.getHeight());

    const int varX = lower.getX() + mainW + 12;
    const int varW = lower.getRight() - varX;
    constexpr int varGap = 10;
    const int tileW = (varW - varGap) / 2;
    const int tileH = (lower.getHeight() - 2 * varGap) / 3;

    for (size_t i = 0; i < variationTiles.size(); ++i)
    {
        const int col = static_cast<int> (i % 2);
        const int row = static_cast<int> (i / 2);
        variationTiles[i]->setBounds (varX + col * (tileW + varGap),
                                      lower.getY() + row * (tileH + varGap),
                                      tileW, tileH);
    }
}

//==============================================================================
void VortexAudioProcessorEditor::timerCallback()
{
    reapRetiredJobs();
    reapRetiredPreviews();
    updateReadouts();

    if (job != nullptr)
    {
        refreshStatusFromJob();

        const float p = jobProgress.load();

        if (std::abs (p - lastProgressPainted) > 0.002f)
        {
            lastProgressPainted = p;
            repaint (statusBounds());
        }
    }
    else
    {
        const float p = rendered.ok ? 1.0f : (analysed.ok ? 0.35f : 0.0f);

        if (std::abs (p - lastProgressPainted) > 0.002f)
        {
            lastProgressPainted = p;
            repaint (statusBounds());
        }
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

void VortexAudioProcessorEditor::beginLoad (const juce::File& file)
{
    cancelJob();
    stopPreviewAndClearClip();

    const auto jobId = ++nextJobId;
    activeJobId = jobId;

    auto state = processorRef.getSessionState();
    state.samplePath = file.getFullPathName();
    processorRef.setSessionState (state);

    analysed = {};
    rendered = {};
    lastExportedFile = juce::File();
    mainPreviewClip.reset();
    clearExportedVariations();
    dragTile.setReady (false);
    jobProgress.store (0.0f);
    lastProgressPainted = -1.0f;

    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = "Decoding " + file.getFileName();
    }

    setStatus ("Reading " + file.getFileName() + "...", false);
    updateWaveformRegions();
    updateReadouts();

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
                                             vortex::AudioClip {},
                                             vortex::analysis::AnalysisResult {},
                                             jobProgress,
                                             std::move (statusCallback),
                                             std::move (finished));

    job->startThread (juce::Thread::Priority::normal);
    updateControls();
}

void VortexAudioProcessorEditor::beginSlice()
{
    if (job != nullptr || ! analysed.ok)
        return;

    stopPreviewAndClearClip();

    const auto jobId = ++nextJobId;
    activeJobId = jobId;

    rendered = {};
    lastExportedFile = juce::File();
    mainPreviewClip.reset();
    clearExportedVariations();
    dragTile.setReady (false);
    jobProgress.store (0.0f);
    lastProgressPainted = -1.0f;

    {
        const juce::ScopedLock lock (jobStatusLock);
        jobStatus = "Planning the slices";
    }

    setStatus ("Slicing " + juce::File (juce::String (analysed.sourceName)).getFileName() + "...", false);
    updateWaveformRegions();
    updateReadouts();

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
    lastProgressPainted = -1.0f;

    if (! result.ok)
    {
        setStatus ("Failed: " + juce::String (result.error), true);
        dragTile.setReady (false);
        updateControls();
        return;
    }

    if (wasRender)
    {
        rendered = std::move (result);
        exportRenderedLoop();
    }
    else
    {
        analysed = std::move (result);
        const auto name = juce::File (juce::String (analysed.sourceName)).getFileName();

        updateWaveformRegions();
        updateReadouts();

        if (! analysed.warnings.empty())
            setStatus ("Analysed " + name + " " + kMidDot + " Note: " + juce::String (analysed.warnings.front())
                           + " " + kMidDot + " press SLICE.",
                       false);
        else
            setStatus ("Analysed " + name + " " + kMidDot + " tempo, key and transients found " + kMidDot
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
    lastProgressPainted = -1.0f;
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

void VortexAudioProcessorEditor::invalidateRender (const juce::String& reason)
{
    stopPreviewAndClearClip();
    rendered = {};
    lastExportedFile = juce::File();
    mainPreviewClip.reset();
    clearExportedVariations();
    dragTile.setReady (false);
    dragTile.setPreviewing (false);
    updateWaveformRegions();
    updateReadouts();

    if (analysed.ok && reason.isNotEmpty())
        setStatus (reason, false);

    updateControls();
}

double VortexAudioProcessorEditor::effectiveTargetBpm() const
{
    const auto hostBpm = processorRef.getHostBpm();
    return (hostBpm >= 20.0 && hostBpm <= 300.0) ? hostBpm : 120.0;
}

void VortexAudioProcessorEditor::setStatus (const juce::String& text, bool isWarning)
{
    auto line = text.replace ("\n", juce::String (" ") + kMidDot + " ").trim();

    if (line.isEmpty())
        return;

    if (line == statusText && isWarning == statusWarning)
        return;

    statusText = line;
    statusWarning = isWarning;
    repaint (statusBounds());
}

void VortexAudioProcessorEditor::refreshStatusFromJob()
{
    if (job == nullptr)
        return;

    juce::String text;

    {
        const juce::ScopedLock lock (jobStatusLock);
        text = jobStatus;
    }

    if (text.isNotEmpty())
        setStatus (text + "...", false);
}

void VortexAudioProcessorEditor::updateReadouts()
{
    const auto state = processorRef.getSessionState();
    const auto bpm = processorRef.hasHostTempo() ? processorRef.getHostBpm() : effectiveTargetBpm();
    tempoCard.setContent (juce::String (bpm, 1), "bpm");

    juce::String keyValue = kEmDash;
    juce::String keyUnit = "key";

    if (rendered.ok && rendered.plan.targetKeyRoot >= 0 && rendered.plan.targetKeyRoot <= 11)
    {
        keyValue = juce::String (vortex::analysis::keyName (rendered.plan.targetKeyRoot,
                                                            rendered.analysis.key.minor));
        keyUnit = rendered.analysis.key.minor ? "minor" : "major";
    }
    else if (analysed.ok && analysed.analysis.key.valid)
    {
        keyValue = juce::String (analysed.analysis.key.name());
        keyUnit = analysed.analysis.key.minor ? "minor" : "major";
    }

    keyCard.setContent (keyValue, keyUnit);
    barsCard.setContent (juce::String (state.bars), "4 / 4");
    gridCard.setContent (juce::String (state.slicesPerBar), "per bar");
    transposeDial.setSemitones (state.transposeSemitones);
}

void VortexAudioProcessorEditor::updateWaveformRegions()
{
    if (rendered.ok)
    {
        waveform.setPeaks (computePeaks (rendered.loopAudio, 108));
        waveform.setBarCount (rendered.plan.bars);
    }
    else if (analysed.ok)
    {
        waveform.setPeaks (computePeaks (analysed.source, 108));
        waveform.setBarCount (0);
    }
    else
    {
        waveform.setPeaks ({});
        waveform.setBarCount (0);
    }

    waveform.setPlayhead (-1.0f);
}

void VortexAudioProcessorEditor::updateControls()
{
    const bool busy = job != nullptr;
    const bool haveSample = analysed.ok;

    loadButton.setEnabled (! busy);
    barsCard.setEnabled (! busy);
    gridCard.setEnabled (! busy);
    shuffleButton.setEnabled (! busy);
    transposeDial.setEnabled (! busy);

    sliceButton.setEnabled (! busy && haveSample);
    sliceButton.setButtonText (busy ? "WORKING" : "SLICE");

    generateButton.setEnabled (! busy && haveSample);
    generateButton.setButtonText (busy ? "WORKING" : "GENERATE");

    for (auto& chip : styleChips)
        chip->setEnabled (! busy);

    dragTile.setReady (rendered.ok && lastExportedFile.existsAsFile());

    updatePreviewVisuals();
    repaint();
}

void VortexAudioProcessorEditor::exportRenderedLoop()
{
    stopPreviewAndClearClip();
    mainPreviewClip.reset();
    clearExportedVariations();

    vortex::io::ExportSettings settings;
    settings.directory = renderFolder().getFullPathName().toStdString();
    settings.baseName = baseNameForFile().toStdString();
    settings.writeSlices = false;

    vortex::io::ExportResult exportResult;
    std::string error;

    if (! vortex::io::exportLoop (rendered.loopAudio, rendered.plan, rendered.analysis.key,
                                  settings, exportResult, &error))
    {
        setStatus ("Loop rendered, but the WAV could not be written: " + juce::String (error), true);
        dragTile.setReady (false);
        updateWaveformRegions();
        updateReadouts();
        updateControls();
        return;
    }

    lastExportedFile = juce::File (juce::String (exportResult.loopPath));
    dragTile.setReady (true);

    if (! rendered.loopAudio.isEmpty())
        mainPreviewClip = std::make_shared<vortex::AudioClip> (rendered.loopAudio);

    const auto& plan = rendered.plan;

    for (const auto& variation : rendered.variations)
    {
        auto variationSettings = settings;
        variationSettings.variantSuffix = vortex::arrangement::variationStyleKey (variation.spec.style);

        vortex::io::ExportResult variationResult;
        std::string variationError;

        if (! vortex::io::exportLoop (variation.audio, plan, rendered.analysis.key,
                                      variationSettings, variationResult, &variationError))
            continue;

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

    rebuildVariationTiles();
    updateWaveformRegions();
    updateReadouts();
    updateControls();

    juce::String text;
    text << "Loop ready: " << juce::String (plan.bars) << " bars at "
         << juce::String (plan.targetBpm, 1) << " BPM " << kMidDot << " "
         << juce::String (plan.sliceCount) << " slices";

    if (plan.tiled)
        text << " " << kMidDot << " source tiled";

    if (plan.pitchSemitones != 0)
        text << " " << kMidDot << " transpose " << (plan.pitchSemitones > 0 ? "+" : "")
             << juce::String (plan.pitchSemitones) << " st";

    if (! exportedVariations.empty())
        text << " " << kMidDot << " " << juce::String (static_cast<int> (exportedVariations.size()))
             << " variations ready - click a tile to audition, drag to FL Studio";

    const bool hasWarning = ! rendered.warnings.empty();

    if (hasWarning)
        text << " " << kMidDot << " Note: " << juce::String (rendered.warnings.front());

    setStatus (text, hasWarning);
}

void VortexAudioProcessorEditor::clearExportedVariations()
{
    exportedVariations.clear();
    variationTiles.clear();
}

void VortexAudioProcessorEditor::rebuildVariationTiles()
{
    variationTiles.clear();

    for (size_t i = 0; i < exportedVariations.size(); ++i)
    {
        auto tile = std::make_unique<VortexVariationTile>();
        tile->setContent (exportedVariations[i].title, exportedVariations[i].subtitle, exportedVariations[i].peaks);
        tile->onDragStart = [this, i] { startVariationDrag (static_cast<int> (i)); };
        tile->onClick = [this, i] { onTileClicked (static_cast<int> (i)); };
        addAndMakeVisible (*tile);
        variationTiles.push_back (std::move (tile));
    }

    resized();
    updatePreviewVisuals();
}

//==============================================================================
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
    request.manualSourceBpm = state.manualSourceBpm;

    request.variationSeed = state.variationSeed;
    request.variationStyles.clear();

    if (state.variationStyle >= 1 && state.variationStyle <= 6)
        request.variationStyles.push_back (static_cast<vortex::arrangement::VariationStyle> (state.variationStyle - 1));

    return request;
}

juce::File VortexAudioProcessorEditor::renderFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Vortex")
        .getChildFile ("Renders");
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

juce::String VortexAudioProcessorEditor::destinationText() const
{
    const auto state = processorRef.getSessionState();
    const auto bpm = effectiveTargetBpm();

    return juce::String (state.bars) + " bars " + kMidDot + " "
         + juce::String (state.slicesPerBar) + " slices/bar " + kMidDot + " target "
         + juce::String (bpm, 1) + " BPM";
}

//==============================================================================
void VortexAudioProcessorEditor::startVariationDrag (int index)
{
    if (index < 0 || static_cast<size_t> (index) >= exportedVariations.size())
        return;

    const auto& file = exportedVariations[static_cast<size_t> (index)].file;

    if (! file.existsAsFile())
        return;

    auto* source = index < static_cast<int> (variationTiles.size())
                       ? variationTiles[static_cast<size_t> (index)].get()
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
    if (! lastExportedFile.existsAsFile())
    {
        if (! rendered.ok)
            return;

        exportRenderedLoop();
    }

    if (! lastExportedFile.existsAsFile())
        return;

    performExternalDragDropOfFiles ({ lastExportedFile.getFullPathName() }, false, &dragTile,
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
    waveform.setDropHighlight (true);
    repaint();
}

void VortexAudioProcessorEditor::fileDragExit (const juce::StringArray&)
{
    dropHighlight = false;
    waveform.setDropHighlight (false);
    repaint();
}

void VortexAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHighlight = false;
    waveform.setDropHighlight (false);
    repaint();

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
    if (selection < 0)
        return mainPreviewClip;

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
        previewSelection = -1;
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
    previewSelection = -1;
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
    previewButton.setToggleState (previewOn, juce::dontSendNotification);
    previewButton.setIcon (previewOn ? VortexButton::Icon::Pause : VortexButton::Icon::Play);

    bool hasAnyPreview = mainPreviewClip != nullptr;

    for (const auto& variation : exportedVariations)
        hasAnyPreview = hasAnyPreview || variation.previewClip != nullptr;

    previewButton.setEnabled (hasAnyPreview);
    dragTile.setPreviewing (previewOn && previewSelection == -1);

    for (size_t i = 0; i < variationTiles.size(); ++i)
        variationTiles[i]->setSelected (previewOn && previewSelection == static_cast<int> (i));

    if (! previewOn)
        updatePlayheads (-1.0f);

    repaint (headerBoundsInt());
}

void VortexAudioProcessorEditor::updatePlayheads (float phase)
{
    waveform.setPlayhead (previewOn && previewSelection == -1 ? phase : -1.0f);

    for (size_t i = 0; i < variationTiles.size(); ++i)
    {
        const bool selected = previewOn && previewSelection == static_cast<int> (i);
        variationTiles[i]->setPlayhead (selected ? phase : -1.0f);
    }
}

//==============================================================================
// Click-to-change menus
//==============================================================================
void VortexAudioProcessorEditor::showBarsMenu()
{
    if (job != nullptr)
        return;

    const auto state = processorRef.getSessionState();
    const int options[] { 2, 4, 8, 16 };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Loop length");

    for (const int bars : options)
        menu.addItem (bars, juce::String (bars) + " bars", true, state.bars == bars);

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&barsCard).withMinimumWidth (150),
                        [safe] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->applyBars (result);
                        });
}

void VortexAudioProcessorEditor::showGridMenu()
{
    if (job != nullptr)
        return;

    const auto state = processorRef.getSessionState();
    const int options[] { 2, 4, 8, 16 };

    juce::PopupMenu menu;
    menu.addSectionHeader ("Slices per bar");

    for (const int slices : options)
        menu.addItem (slices, juce::String (slices) + " slices / bar", true, state.slicesPerBar == slices);

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gridCard).withMinimumWidth (170),
                        [safe] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->applyGrid (result);
                        });
}

void VortexAudioProcessorEditor::showTransposeMenu()
{
    if (job != nullptr)
        return;

    const auto state = processorRef.getSessionState();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Transpose");

    for (int semitones = -12; semitones <= 12; ++semitones)
    {
        juce::String label;

        if (semitones == 0)
            label = "No transpose";
        else
            label = (semitones > 0 ? "+" : "") + juce::String (semitones) + " semitones";

        menu.addItem (semitones + 13, label, true, state.transposeSemitones == semitones);
    }

    auto safe = juce::Component::SafePointer<VortexAudioProcessorEditor> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&transposeDial).withMinimumWidth (180),
                        [safe] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                safe->applyTranspose (result - 13);
                        });
}

void VortexAudioProcessorEditor::applyBars (int bars)
{
    if (job != nullptr)
        return;

    if (bars != 2 && bars != 4 && bars != 8 && bars != 16)
        return;

    auto state = processorRef.getSessionState();

    if (state.bars == bars)
        return;

    state.bars = bars;
    processorRef.setSessionState (state);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
        invalidateRender ("Bars changed - press SLICE to render the new loop.");

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::applyGrid (int slicesPerBar)
{
    if (job != nullptr)
        return;

    if (slicesPerBar != 2 && slicesPerBar != 4 && slicesPerBar != 8 && slicesPerBar != 16)
        return;

    auto state = processorRef.getSessionState();

    if (state.slicesPerBar == slicesPerBar)
        return;

    state.slicesPerBar = slicesPerBar;
    processorRef.setSessionState (state);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
        invalidateRender ("Grid changed - press SLICE to render the new loop.");

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::applyStyle (int style)
{
    if (job != nullptr)
        return;

    style = juce::jlimit (0, 6, style);
    auto state = processorRef.getSessionState();

    for (int i = 0; i < static_cast<int> (styleChips.size()); ++i)
        styleChips[static_cast<size_t> (i)]->setSelected (i == style);

    if (state.variationStyle == style)
        return;

    state.variationStyle = style;
    processorRef.setSessionState (state);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
        invalidateRender ("Style changed - press SLICE or GENERATE to rebuild the variations.");

    updateReadouts();
    updateControls();
}

void VortexAudioProcessorEditor::applyTranspose (int semitones)
{
    if (job != nullptr)
        return;

    semitones = juce::jlimit (-12, 12, semitones);
    auto state = processorRef.getSessionState();

    if (state.transposeSemitones == semitones)
        return;

    state.transposeSemitones = semitones;
    processorRef.setSessionState (state);
    transposeDial.setSemitones (semitones);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
        invalidateRender ("Transpose changed - press SLICE or GENERATE to re-render in the new key.");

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
    if (job != nullptr)
        return;

    auto state = processorRef.getSessionState();
    state.variationSeed = state.variationSeed >= 0x7FFFFFFEu ? 1u : state.variationSeed + 1u;
    processorRef.setSessionState (state);

    if (rendered.ok || lastExportedFile.existsAsFile() || ! exportedVariations.empty())
        invalidateRender ("Seed changed - press SLICE or GENERATE to rebuild the variations.");

    updateReadouts();
    updateControls();
}



