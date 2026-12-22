#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

/**
    Vortex Onyx theme: palette, typography and small vector helpers shared by
    the editor and its custom controls.

    Design canvas: 980 x 680. The editor scales that canvas as one surface when
    the window is resized, so every coordinate here stays in design pixels.
*/
namespace onyx
{
//==============================================================================
// Palette
//==============================================================================
inline const juce::Colour bg0          { juce::Colour::fromRGB (11, 12, 14) };
inline const juce::Colour bg1          { juce::Colour::fromRGB (16, 18, 22) };
inline const juce::Colour bg2          { juce::Colour::fromRGB (10, 11, 13) };
inline const juce::Colour surface      { juce::Colour::fromRGB (21, 23, 27) };
inline const juce::Colour surfaceHi    { juce::Colour::fromRGB (25, 28, 33) };
inline const juce::Colour surfaceLo    { juce::Colour::fromRGB (18, 20, 24) };
inline const juce::Colour line         { juce::Colour::fromRGB (36, 39, 45) };
inline const juce::Colour lineSoft     { juce::Colour::fromRGB (28, 31, 36) };
inline const juce::Colour well         { juce::Colour::fromRGB (7, 8, 10) };
inline const juce::Colour text         { juce::Colour::fromRGB (242, 244, 247) };
inline const juce::Colour muted        { juce::Colour::fromRGB (138, 144, 153) };
inline const juce::Colour faint        { juce::Colour::fromRGB (124, 131, 141) };  // >= 4.5:1 on bg0
inline const juce::Colour ghost        { juce::Colour::fromRGB (106, 112, 121) };
inline const juce::Colour silver       { juce::Colour::fromRGB (201, 207, 216) };
inline const juce::Colour white        { juce::Colour::fromRGB (246, 248, 251) };
inline const juce::Colour err          { juce::Colour::fromRGB (217, 105, 76) };

inline juce::String midDot()   { return juce::String::charToString (static_cast<juce::juce_wchar> (0x00B7)); }
inline juce::String emDash()   { return juce::String::charToString (static_cast<juce::juce_wchar> (0x2014)); }
inline juce::String ellipsis() { return juce::String::charToString (static_cast<juce::juce_wchar> (0x2026)); }

//==============================================================================
// Typography
//==============================================================================
/**
    Picks the first installed family from a short fallback chain. Without this a
    machine that lacks the preferred face silently gets JUCE's default font.
*/
inline juce::String chooseFontFamily (const juce::String& preferred, const juce::String& alternative)
{
    const auto key = preferred + "|" + alternative;
    static std::map<juce::String, juce::String> cache;

    if (const auto it = cache.find (key); it != cache.end())
        return it->second;

    const auto installed = juce::Font::findAllTypefaceNames();
    juce::String chosen = preferred;

    if (! installed.contains (preferred, true))
        chosen = installed.contains (alternative, true) ? alternative
                                                       : juce::Font::getDefaultSansSerifFontName();

    cache.emplace (key, chosen);
    return chosen;
}

/** Display typeface: technical, slightly condensed and much easier to read at small sizes. */
inline juce::Font displayFont (float height, bool bold = false, float trackingEm = 0.0f)
{
    // Font instances are cached: constructing a JUCE font does a system typeface
    // lookup, and the timer-driven repaints at 30/60 Hz hit these helpers a lot.
    static std::map<std::tuple<int, int, int>, juce::Font> cache;

    const auto key = std::make_tuple (static_cast<int> (std::lround (height * 10.0f)),
                                      bold ? 1 : 0,
                                      static_cast<int> (std::lround (trackingEm * 1000.0f)));

    auto it = cache.find (key);

    if (it != cache.end())
        return it->second;

    juce::Font font (juce::FontOptions (chooseFontFamily ("Bahnschrift", "Segoe UI"),
                                       height, bold ? juce::Font::bold : juce::Font::plain));

    if (trackingEm != 0.0f)
        font = font.withExtraKerningFactor (trackingEm);

    cache.emplace (key, font);
    return font;
}

/** Body typeface for longer sentences (empty-state copy, warnings, hints). */
inline juce::Font bodyFont (float height, bool bold = false, float trackingEm = 0.0f)
{
    static std::map<std::tuple<int, int, int>, juce::Font> cache;

    const auto key = std::make_tuple (static_cast<int> (std::lround (height * 10.0f)),
                                      bold ? 1 : 0,
                                      static_cast<int> (std::lround (trackingEm * 1000.0f)));

    auto it = cache.find (key);

    if (it != cache.end())
        return it->second;

    juce::Font font (juce::FontOptions (chooseFontFamily ("Segoe UI", "Arial"),
                                       height, bold ? juce::Font::bold : juce::Font::plain));

    if (trackingEm != 0.0f)
        font = font.withExtraKerningFactor (trackingEm);

    cache.emplace (key, font);
    return font;
}

/** The default UI font is the display face; labels, values and headings share it. */
inline juce::Font uiFont (float height, bool bold = false, float trackingEm = 0.0f)
{
    return displayFont (height, bold, trackingEm);
}

inline float textWidth (const juce::Font& font, const juce::String& value)
{
    return juce::GlyphArrangement::getStringWidth (font, value);
}

/** Truncates with an ellipsis so painted text can never spill out of its box. */
inline juce::String ellipsize (const juce::Font& font, const juce::String& value, float maxWidth)
{
    if (maxWidth <= 0.0f)
        return {};

    if (textWidth (font, value) <= maxWidth)
        return value;

    const auto dots = ellipsis();
    auto trimmed = value;

    while (trimmed.isNotEmpty() && textWidth (font, trimmed + dots) > maxWidth)
        trimmed = trimmed.dropLastCharacters (1);

    return trimmed + dots;
}

//==============================================================================
// Graphics helpers
//==============================================================================
inline float approachValue (float current, float target, float maxDelta) noexcept
{
    if (current < target)
        return std::min (target, current + maxDelta);

    if (current > target)
        return std::max (target, current - maxDelta);

    return target;
}

/** Frame-rate independent easing; timeConstant is roughly the 63% settle time. */
inline float dampValue (float current, float target, float dtSeconds, float timeConstant) noexcept
{
    if (timeConstant <= 0.0f || dtSeconds <= 0.0f)
        return target;

    const float factor = 1.0f - std::exp (-dtSeconds / timeConstant);
    return current + (target - current) * factor;
}

/** Steps a value toward its target and snaps the last fraction of a pixel. */
inline void easeTowards (float& current, float target, float dtSeconds,
                         float timeConstant, float snapDistance = 0.0008f) noexcept
{
    current = dampValue (current, target, dtSeconds, timeConstant);

    if (std::abs (current - target) <= snapDistance)
        current = target;
}

/** Advances a frame clock, clamped so a stalled message thread cannot jump. */
inline float tickSeconds (double& lastTickMs) noexcept
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = lastTickMs > 0.0
                         ? static_cast<float> ((now - lastTickMs) * 0.001)
                         : 1.0f / 60.0f;
    lastTickMs = now;
    return juce::jlimit (0.001f, 0.1f, dt);
}

inline float smoothStep (float t) noexcept
{
    t = juce::jlimit (0.0f, 1.0f, t);
    return t * t * (3.0f - 2.0f * t);
}

/** Group opacity without touching the caller's colour state. */
class ScopedOpacity
{
public:
    ScopedOpacity (juce::Graphics& graphics, float opacity) : g (graphics)
    {
        g.beginTransparencyLayer (opacity);
    }

    ~ScopedOpacity()
    {
        g.endTransparencyLayer();
    }

    ScopedOpacity (const ScopedOpacity&) = delete;
    ScopedOpacity& operator= (const ScopedOpacity&) = delete;

private:
    juce::Graphics& g;
};

inline juce::Colour desaturate (juce::Colour colour, float amount, float brightness = 1.0f) noexcept
{
    const float grey = colour.getBrightness();
    const float r = colour.getFloatRed() * (1.0f - amount) + grey * amount;
    const float g = colour.getFloatGreen() * (1.0f - amount) + grey * amount;
    const float b = colour.getFloatBlue() * (1.0f - amount) + grey * amount;

    return juce::Colour::fromFloatRGBA (juce::jlimit (0.0f, 1.0f, r * brightness),
                                        juce::jlimit (0.0f, 1.0f, g * brightness),
                                        juce::jlimit (0.0f, 1.0f, b * brightness),
                                        colour.getFloatAlpha());
}

inline void fillRoundedGradient (juce::Graphics& g,
                                 juce::Rectangle<float> bounds,
                                 float radius,
                                 juce::Colour top,
                                 juce::Colour bottom)
{
    g.setGradientFill (juce::ColourGradient (top, bounds.getX(), bounds.getY(),
                                             bottom, bounds.getX(), bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, radius);
}

inline void drawDashedRoundedRect (juce::Graphics& g,
                                   juce::Rectangle<float> bounds,
                                   float radius,
                                   juce::Colour colour,
                                   float thickness = 1.0f,
                                   float dashLength = 4.0f,
                                   float gapLength = 3.0f)
{
    juce::Path source;
    source.addRoundedRectangle (bounds.reduced (thickness * 0.5f), radius);

    const float dashes[] { dashLength, gapLength };
    juce::Path dashed;
    juce::PathStrokeType (thickness).createDashedStroke (dashed, source, dashes, 2);

    g.setColour (colour);
    g.fillPath (dashed);
}

/** Mirrored peak waveform polygon (used by the display, main row and tiles). */
inline juce::Path waveAreaPath (const std::vector<float>& peaks,
                                juce::Rectangle<float> area,
                                float amplitudeScale = 0.94f)
{
    juce::Path path;
    const auto count = static_cast<int> (peaks.size());

    if (count <= 0 || area.isEmpty())
        return path;

    const float midY = area.getCentreY();
    const float halfHeight = area.getHeight() * 0.5f * amplitudeScale;

    auto pointX = [&] (int i)
    {
        if (count == 1)
            return area.getCentreX();

        return area.getX() + area.getWidth() * static_cast<float> (i) / static_cast<float> (count - 1);
    };

    auto pointY = [&] (int i)
    {
        const float p = juce::jlimit (0.0f, 1.0f, peaks[static_cast<size_t> (i)]);
        return midY - p * halfHeight;
    };

    path.startNewSubPath (area.getX(), midY);

    for (int i = 0; i < count; ++i)
        path.lineTo (pointX (i), pointY (i));

    path.lineTo (area.getRight(), midY);

    for (int i = count - 1; i >= 0; --i)
        path.lineTo (pointX (i), midY + (midY - pointY (i)));

    path.closeSubPath();
    return path;
}

/** Fills a mirrored wave with the Onyx white/silver gradient. */
inline void fillWaveGradient (juce::Graphics& g,
                              const std::vector<float>& peaks,
                              juce::Rectangle<float> area,
                              float opacity = 1.0f,
                              float amplitudeScale = 0.94f)
{
    if (peaks.empty())
        return;

    const auto path = waveAreaPath (peaks, area, amplitudeScale);

    juce::ColourGradient gradient (white.withAlpha (0.92f), area.getX(), area.getY(),
                                   muted.withAlpha (0.55f), area.getX(), area.getBottom(), false);
    gradient.addColour (0.55, silver.withAlpha (0.75f));

    if (opacity < 0.999f)
    {
        gradient = juce::ColourGradient (white.withAlpha (0.92f * opacity), area.getX(), area.getY(),
                                         muted.withAlpha (0.55f * opacity), area.getX(), area.getBottom(), false);
        gradient.addColour (0.55, silver.withAlpha (0.75f * opacity));
    }

    g.setGradientFill (gradient);
    g.fillPath (path);
}

/** Scales a 24x24 (or NxN) icon path into `area`. */
inline juce::Path scaledPath (const juce::Path& source, juce::Rectangle<float> area, float sourceSize = 24.0f)
{
    auto path = source;
    path.applyTransform (juce::AffineTransform::scale (area.getWidth() / sourceSize, area.getHeight() / sourceSize)
                             .translated (area.getX(), area.getY()));
    return path;
}

inline void strokeIcon (juce::Graphics& g,
                        const juce::Path& source,
                        juce::Rectangle<float> area,
                        juce::Colour colour,
                        float thicknessInSourceUnits,
                        float sourceSize = 24.0f)
{
    g.setColour (colour);
    g.strokePath (scaledPath (source, area, sourceSize),
                  juce::PathStrokeType (thicknessInSourceUnits * area.getWidth() / sourceSize,
                                        juce::PathStrokeType::curved,
                                        juce::PathStrokeType::rounded));
}

//==============================================================================
// Icons (paths are authored in their native viewBox sizes)
//==============================================================================
inline juce::Path vortexMarkPath()
{
    juce::Path p;
    p.addEllipse (12.0f - 9.2f, 12.0f - 9.2f, 18.4f, 18.4f);
    p.addEllipse (12.0f - 5.6f, 12.0f - 5.6f, 11.2f, 11.2f);
    p.startNewSubPath (12.0f, 2.8f);
    p.lineTo (12.0f, 21.2f);
    p.startNewSubPath (2.8f, 12.0f);
    p.lineTo (21.2f, 12.0f);
    return p;
}

inline juce::Path vortexMarkArcPath()
{
    juce::Path p;
    // "M4.4 7.2 a9.2 9.2 0 0 1 3-3" on the outer circle.
    p.addCentredArc (12.0f, 12.0f, 9.2f, 9.2f, 0.0f,
                     juce::degreesToRadians (210.5f), juce::degreesToRadians (237.7f), true);
    return p;
}

inline juce::Path scissorsIconPath()
{
    juce::Path p;
    p.addEllipse (6.0f - 2.6f, 6.4f - 2.6f, 5.2f, 5.2f);
    p.addEllipse (6.0f - 2.6f, 15.6f - 2.6f, 5.2f, 5.2f);
    p.startNewSubPath (8.2f, 8.0f);
    p.lineTo (19.0f, 18.4f);
    p.startNewSubPath (8.2f, 14.0f);
    p.lineTo (19.0f, 3.6f);
    return p;
}

inline juce::Path arrowDownIconPath()
{
    // 14 x 14 viewBox, stroke 1.6.
    juce::Path p;
    p.startNewSubPath (7.0f, 2.0f);
    p.lineTo (7.0f, 11.0f);
    p.startNewSubPath (3.4f, 7.8f);
    p.lineTo (7.0f, 11.4f);
    p.lineTo (10.6f, 7.8f);
    return p;
}

inline juce::Path diceIconPath()
{
    // 12 x 12 viewBox, stroke 1.2.
    juce::Path p;
    p.addRoundedRectangle (2.0f, 2.0f, 8.0f, 8.0f, 2.0f);
    return p;
}

/** Small eighth note used inside the file badge. */
inline void drawNoteGlyph (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    const float w = area.getWidth();
    const float h = area.getHeight();
    const float headW = w * 0.62f;
    const float headH = h * 0.44f;

    g.setColour (colour);
    g.fillEllipse (area.getX(), area.getY() + h - headH, headW, headH);

    const float stemX = area.getX() + headW * 0.80f;
    g.fillRoundedRectangle (stemX, area.getY() + h * 0.04f, std::max (1.0f, w * 0.12f), h * 0.66f, 0.6f);

    juce::Path flag;
    flag.startNewSubPath (stemX + w * 0.08f, area.getY() + h * 0.05f);
    flag.cubicTo (stemX + w * 0.46f, area.getY() + h * 0.14f,
                  stemX + w * 0.48f, area.getY() + h * 0.36f,
                  stemX + w * 0.32f, area.getY() + h * 0.54f);
    flag.cubicTo (stemX + w * 0.36f, area.getY() + h * 0.38f,
                  stemX + w * 0.30f, area.getY() + h * 0.27f,
                  stemX + w * 0.08f, area.getY() + h * 0.22f);
    flag.closeSubPath();
    g.fillPath (flag);
}

/** Word-wrapped, horizontally centred text. Returns the height used. */
inline float drawWrappedCentredText (juce::Graphics& g,
                                     const juce::String& value,
                                     const juce::Font& font,
                                     juce::Colour colour,
                                     float centreX,
                                     float topY,
                                     float maxWidth,
                                     float lineHeight,
                                     int maxLines = 3)
{
    const auto words = juce::StringArray::fromTokens (value, " ", "");
    juce::StringArray lines;
    juce::String current;

    for (const auto& word : words)
    {
        const auto candidate = current.isEmpty() ? word : current + " " + word;

        if (current.isNotEmpty() && textWidth (font, candidate) > maxWidth)
        {
            lines.add (current);
            current = word;
        }
        else
        {
            current = candidate;
        }
    }

    if (current.isNotEmpty())
        lines.add (current);

    while (lines.size() > maxLines)
        lines.remove (lines.size() - 1);

    g.setColour (colour);
    g.setFont (font);

    float y = topY;

    for (const auto& wrappedLine : lines)
    {
        g.drawText (wrappedLine, juce::Rectangle<float> (centreX - maxWidth * 0.5f, y, maxWidth, lineHeight),
                    juce::Justification::centred, false);
        y += lineHeight;
    }

    return static_cast<float> (lines.size()) * lineHeight;
}

} // namespace onyx
