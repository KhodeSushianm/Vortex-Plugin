#include "Plugin/PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
class VortexKnobValueInterface final : public juce::AccessibilityRangedNumericValueInterface
{
public:
    explicit VortexKnobValueInterface (VortexKnob& control) : knob (control) {}
    bool isReadOnly() const override { return ! knob.isInteractive(); }
    double getCurrentValue() const override { return static_cast<double> (knob.getValue()); }
    void setValue (double value) override
    {
        if (! knob.isInteractive()) return;
        const int previous = knob.getValue();
        const int requested = juce::roundToInt (value);
        if (requested != previous && std::abs (requested - previous) <= 1)
        {
            knob.stepForAccessibility (requested > previous ? 1 : -1);
            return;
        }

        knob.setValue (requested);
        if (previous != knob.getValue())
        {
            if (knob.onChange != nullptr) knob.onChange (knob.getValue());
            juce::AccessibilityHandler::postAnnouncement (knob.getTitle() + ": " + juce::String (knob.getValue()),
                juce::AccessibilityHandler::AnnouncementPriority::low);
        }
    }
    AccessibleValueRange getRange() const override
    {
        const auto minimum = static_cast<double> (knob.getMinimumValue());
        const auto maximum = static_cast<double> (knob.getMaximumValue());
        return minimum < maximum ? AccessibleValueRange ({ minimum, maximum }, 1.0) : AccessibleValueRange();
    }
private:
    VortexKnob& knob;
};

std::unique_ptr<juce::AccessibilityHandler> makePressHandler (juce::Component& component,
                                                               juce::AccessibilityRole role,
                                                               std::function<void()> callback)
{
    juce::AccessibilityActions actions;
    actions.addAction (juce::AccessibilityActionType::press, std::move (callback));
    return std::make_unique<juce::AccessibilityHandler> (component, role, std::move (actions));
}

void notifyAccessibleTitleChanged (juce::Component& component)
{
    if (auto* handler = component.getAccessibilityHandler())
        handler->notifyAccessibilityEvent (juce::AccessibilityEvent::titleChanged);
}

bool showsFocusRing (juce::Component::FocusChangeType cause) noexcept
{
    return cause != juce::Component::FocusChangeType::focusChangedByMouseClick;
}

void drawGhostIcon (juce::Graphics& g, VortexGhostButton::Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    using Icon = VortexGhostButton::Icon;
    const float s = std::min (area.getWidth(), area.getHeight());
    const auto c = area.getCentre();

    if (s <= 2.0f || icon == Icon::none)
        return;

    g.setColour (colour);
    const juce::PathStrokeType stroke (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    switch (icon)
    {
        case Icon::dice:
        {
            const float d = s * 0.92f;
            const auto r = juce::Rectangle<float> (c.x - d * 0.5f, c.y - d * 0.5f, d, d);
            g.fillRoundedRectangle (r, d * 0.26f);
            g.setColour (juce::Colour::fromRGB (14, 16, 20));
            const float pr = d * 0.085f;
            const float off = d * 0.24f;
            const juce::Point<float> pips[] { { c.x - off, c.y - off }, { c.x + off, c.y - off },
                                              { c.x, c.y }, { c.x - off, c.y + off }, { c.x + off, c.y + off } };

            for (const auto& p : pips)
                g.fillEllipse (p.x - pr, p.y - pr, pr * 2.0f, pr * 2.0f);

            break;
        }
        case Icon::undo:
        case Icon::redo:
        {
            const bool redo = icon == Icon::redo;
            const float side = redo ? 1.0f : -1.0f;
            const float r = s * 0.32f;
            const float cy = c.y + s * 0.04f;
            juce::Path arc;
            arc.addCentredArc (c.x, cy, r, r, 0.0f,
                               juce::degreesToRadians (-105.0f), juce::degreesToRadians (90.0f), true);
            g.strokePath (arc, stroke);

            const juce::Point<float> tip (c.x + side * r * 0.95f, cy - r * 0.16f);
            juce::Path head;
            head.startNewSubPath (tip.x - side * s * 0.17f, tip.y - s * 0.13f);
            head.lineTo (tip.x, tip.y);
            head.lineTo (tip.x - side * s * 0.17f, tip.y + s * 0.13f);
            g.strokePath (head, stroke);
            break;
        }
        case Icon::gear:
        {
            const float r = s * 0.33f;
            const float inner = s * 0.13f;
            g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 1.6f);

            for (int i = 0; i < 8; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * static_cast<float> (i) / 8.0f;
                const float dx = std::sin (a);
                const float dy = -std::cos (a);
                g.drawLine (c.x + dx * r * 0.84f, c.y + dy * r * 0.84f,
                            c.x + dx * r * 1.42f, c.y + dy * r * 1.42f, 2.0f);
            }

            g.drawEllipse (c.x - inner, c.y - inner, inner * 2.0f, inner * 2.0f, 1.4f);
            break;
        }
        case Icon::chevronLeft:
        case Icon::chevronRight:
        case Icon::chevronDown:
        {
            juce::Path p;

            if (icon == Icon::chevronLeft)
            {
                p.startNewSubPath (c.x + s * 0.11f, c.y - s * 0.24f);
                p.lineTo (c.x - s * 0.12f, c.y);
                p.lineTo (c.x + s * 0.11f, c.y + s * 0.24f);
            }
            else if (icon == Icon::chevronRight)
            {
                p.startNewSubPath (c.x - s * 0.11f, c.y - s * 0.24f);
                p.lineTo (c.x + s * 0.12f, c.y);
                p.lineTo (c.x - s * 0.11f, c.y + s * 0.24f);
            }
            else
            {
                p.startNewSubPath (c.x - s * 0.26f, c.y - s * 0.10f);
                p.lineTo (c.x, c.y + s * 0.14f);
                p.lineTo (c.x + s * 0.26f, c.y - s * 0.10f);
            }

            g.strokePath (p, stroke);
            break;
        }
        case Icon::waveReverse:
        {
            const float bars[] { 0.26f, 0.48f, 0.86f, 0.42f, 1.0f, 0.62f, 0.74f, 0.30f };
            const float bw = s * 0.08f;
            const float gap = bw * 0.9f;
            const float arrowW = s * 0.46f;
            const float total = 8.0f * bw + 7.0f * gap + arrowW;
            float x = c.x - total * 0.5f;

            for (const float height : bars)
            {
                const float hh = s * height;
                g.fillRoundedRectangle (x, c.y - hh * 0.5f, bw, hh, bw * 0.5f);
                x += bw + gap;
            }

            juce::Path tri;
            tri.addTriangle (x + arrowW, c.y - s * 0.24f, x + arrowW, c.y + s * 0.24f, x, c.y);
            g.fillPath (tri);
            break;
        }
        case Icon::none:
        default:
            break;
    }
}

}

//==============================================================================
// Look and feel
//==============================================================================
VortexLookAndFeel::VortexLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, onyx::surface);
    setColour (juce::PopupMenu::textColourId, onyx::text);
    setColour (juce::PopupMenu::headerTextColourId, onyx::faint);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, onyx::white.withAlpha (0.09f));
    setColour (juce::PopupMenu::highlightedTextColourId, onyx::white);
}

void VortexLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    g.setColour (onyx::surface);
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (juce::Colour::fromRGB (42, 46, 53));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);
}

juce::Font VortexLookAndFeel::getPopupMenuFont()
{
    return onyx::uiFont (12.5f, false, 0.02f);
}

void VortexLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour (editor.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height), 7.0f);
}

void VortexLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (editor.isReadOnly())
        return;

    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height)).reduced (0.5f);
    const bool focused = editor.hasKeyboardFocus (true);
    const auto colour = editor.findColour (focused ? juce::TextEditor::focusedOutlineColourId
                                                   : juce::TextEditor::outlineColourId);
    g.setColour (colour);
    g.drawRoundedRectangle (bounds, 7.0f, focused ? 1.5f : 1.0f);
}

//==============================================================================
// Icon button (preview toggle + seed shuffle)
//==============================================================================
juce::Rectangle<int> VortexIconButton::layoutBounds (juce::Rectangle<int> body)
{
    return { body.getX() - paintMargin, body.getY() - paintMargin,
             body.getWidth() + paintMargin * 2, body.getHeight() + paintMargin * 2 };
}

VortexIconButton::VortexIconButton (const juce::String& name, Kind buttonKind)
    : juce::Button (name), kind (buttonKind)
{
    setWantsKeyboardFocus (true);
    setTitle (name);
    setDescription (buttonKind == Kind::Preview ? "Play or stop the selected audio preview." : "Create the next variation seed.");
    setClickingTogglesState (false);
}

void VortexIconButton::setPlaying (bool shouldShowPause)
{
    if (playing == shouldShowPause)
        return;

    playing = shouldShowPause;
    setDescription (playing ? "Stop the selected audio preview." : "Play the selected audio preview.");
    juce::AccessibilityHandler::postAnnouncement (playing ? "Preview playing" : "Preview stopped",
        juce::AccessibilityHandler::AnnouncementPriority::low);

    if (! isShowing())
        playT = playing ? 1.0f : 0.0f;

    startAnimating();
    repaint();
}

void VortexIconButton::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexIconButton::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const bool enabled = isEnabled();
    const float hoverTarget = (enabled && isMouseOver (true)) ? 1.0f : 0.0f;
    const float pressTarget = (enabled && isMouseButtonDown()) ? 1.0f : 0.0f;
    const float playTarget = (kind == Kind::Preview && playing) ? 1.0f : 0.0f;
    const float enabledTarget = enabled ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldPress = pressT;
    const float oldPlay = playT;
    const float oldEnabled = enabledT;
    const float oldGlow = glowPhase;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.075f);
    onyx::easeTowards (pressT, pressTarget, dt, 0.045f);
    onyx::easeTowards (playT, playTarget, dt, 0.07f);
    onyx::easeTowards (enabledT, enabledTarget, dt, 0.08f);

    const bool glowActive = kind == Kind::Preview && playing;
    if (glowActive)
    {
        glowPhase += dt * juce::MathConstants<float>::twoPi / 3.2f;

        if (glowPhase > juce::MathConstants<float>::twoPi)
            glowPhase -= juce::MathConstants<float>::twoPi;
    }

    if (hoverT == hoverTarget && pressT == pressTarget && playT == playTarget
        && enabledT == enabledTarget && ! glowActive)
        stopTimer();

    if (hoverT != oldHover || pressT != oldPress || playT != oldPlay
        || enabledT != oldEnabled || glowPhase != oldGlow)
        repaint();
}

void VortexIconButton::mouseEnter (const juce::MouseEvent& e)
{
    juce::Button::mouseEnter (e);
    startAnimating();
}

void VortexIconButton::mouseExit (const juce::MouseEvent& e)
{
    juce::Button::mouseExit (e);
    startAnimating();
}

void VortexIconButton::mouseDown (const juce::MouseEvent& e)
{
    juce::Button::mouseDown (e);
    startAnimating();
}

void VortexIconButton::mouseUp (const juce::MouseEvent& e)
{
    juce::Button::mouseUp (e);
    startAnimating();
}

void VortexIconButton::enablementChanged()
{
    juce::Button::enablementChanged();

    if (! isShowing())
        enabledT = isEnabled() ? 1.0f : 0.0f;

    repaint();
    startAnimating();
}

std::unique_ptr<juce::AccessibilityHandler> VortexIconButton::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button,
                             [this] { triggerClick(); });
}

void VortexIconButton::focusGained (juce::Component::FocusChangeType cause)
{
    juce::Button::focusGained (cause);
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexIconButton::focusLost (juce::Component::FocusChangeType cause)
{
    juce::Button::focusLost (cause);
    keyboardFocusVisible = false;
    repaint();
}



void VortexIconButton::paintButton (juce::Graphics& g, bool, bool)
{
    const auto body = getLocalBounds().toFloat().reduced (static_cast<float> (paintMargin));
    const bool enabled = isEnabled();
    const float hover = enabled ? hoverT : 0.0f;
    const float press = enabled ? pressT : 0.0f;
    const float play = kind == Kind::Preview ? playT : 0.0f;
    const float opacity = 0.45f + 0.55f * enabledT;
    const bool fade = opacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (opacity);

    const auto plate = body.translated (0.0f, press * 0.9f);
    const float corner = 8.0f;

    const auto top = onyx::surfaceHi.interpolatedWith (onyx::surface, hover * 0.5f);
    const auto bottom = juce::Colour::fromRGB (14, 16, 19).interpolatedWith (juce::Colour::fromRGB (21, 24, 28), hover * 0.6f);

    g.setColour (juce::Colours::black.withAlpha (0.34f));
    g.fillRoundedRectangle (plate.translated (0.0f, 2.0f).expanded (0.5f), corner);
    onyx::fillRoundedGradient (g, plate, corner, top, bottom);

    if (kind == Kind::Preview && play > 0.001f)
    {
        const float breath = 0.5f + 0.5f * std::sin (glowPhase);
        g.setColour (onyx::silver.withAlpha ((0.10f + 0.06f * breath) * play));
        g.fillRoundedRectangle (plate.expanded (2.0f + breath * 1.5f), corner + 2.0f);
    }

    auto border = onyx::line.interpolatedWith (onyx::muted, 0.55f * hover);
    if (kind == Kind::Preview && play > 0.001f)
        border = onyx::silver;

    g.setColour (border);
    g.drawRoundedRectangle (plate.reduced (0.5f), corner - 0.5f, 1.0f);

    const auto iconColour = (kind == Kind::Preview && play > 0.001f)
                                ? onyx::white
                                : onyx::silver.interpolatedWith (onyx::white, 0.6f * hover);

    if (kind == Kind::Preview)
    {
        // RevChop-style waveform glyph on the secondary right-column button.
        const float iconW = std::min (40.0f, std::max (16.0f, plate.getWidth() * 0.42f));
        const float iconH = std::min (18.0f, std::max (8.0f, plate.getHeight() * 0.46f));
        const float cx = plate.getCentreX();
        const float cy = plate.getCentreY();
        const float heights[] { 0.40f, 0.72f, 1.0f, 0.60f, 0.34f, 0.82f, 0.46f };
        constexpr int bars = 7;

        g.setColour (iconColour);

        for (int i = 0; i < bars; ++i)
        {
            const float x = cx - iconW * 0.5f + (static_cast<float> (i) + 0.5f) * iconW / static_cast<float> (bars);
            const float h = iconH * heights[i];
            const float bw = std::max (1.6f, iconW / static_cast<float> (bars) * 0.5f);
            g.fillRoundedRectangle (x - bw * 0.5f, cy - h * 0.5f, bw, h, 0.8f);
        }
    }
    else
    {
        const auto iconBox = plate.withSizeKeepingCentre (12.0f, 12.0f);
        const auto centre = iconBox.getCentre();
        const auto transform = juce::AffineTransform::rotation (hover * juce::MathConstants<float>::halfPi, centre.x, centre.y);

        g.setColour (iconColour);
        g.strokePath (onyx::scaledPath (onyx::diceIconPath(), iconBox, 12.0f),
                      juce::PathStrokeType (1.2f * iconBox.getWidth() / 12.0f,
                                            juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded),
                      transform);

        const float s = iconBox.getWidth() / 12.0f;
        const float dotRadius = 0.72f * s;
        const juce::Point<float> dotOffsets[] { { 4.6f, 4.6f }, { 7.4f, 7.4f } };

        for (const auto& offset : dotOffsets)
        {
            const auto p = juce::Point<float> (iconBox.getX() + offset.x * s, iconBox.getY() + offset.y * s)
                               .transformedBy (transform);
            g.fillEllipse (p.x - dotRadius, p.y - dotRadius, dotRadius * 2.0f, dotRadius * 2.0f);
        }
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (onyx::white.withAlpha (0.95f));
        g.drawRoundedRectangle (plate.expanded (2.0f), corner + 2.0f, 1.8f);
    }
}

//==============================================================================
// Ghost button ("Load sample")
//==============================================================================
juce::Rectangle<int> VortexGhostButton::layoutBounds (juce::Rectangle<int> body)
{
    return { body.getX() - horizontalMargin, body.getY() - topMargin,
             body.getWidth() + horizontalMargin * 2,
             body.getHeight() + topMargin + bottomMargin };
}

VortexGhostButton::VortexGhostButton (const juce::String& text)
    : juce::Button (text)
{
    setWantsKeyboardFocus (true);
    setTitle (text);
    setDescription ("Choose an audio sample, or cancel the current operation while it is running.");
    setClickingTogglesState (false);
}

void VortexGhostButton::setPill (bool shouldBePill)
{
    if (pill == shouldBePill)
        return;

    pill = shouldBePill;
    repaint();
}

void VortexGhostButton::setSegment (bool shouldBeSegment)
{
    if (segment == shouldBeSegment)
        return;

    segment = shouldBeSegment;
    repaint();
}

void VortexGhostButton::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;

    if (! isShowing())
    {
        selectedT = selected ? 1.0f : 0.0f;
        repaint();
        return;
    }

    startAnimating();
}

void VortexGhostButton::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexGhostButton::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const float hoverTarget = (isEnabled() && isMouseOver (true)) ? 1.0f : 0.0f;
    const float pressTarget = (isEnabled() && isMouseButtonDown()) ? 1.0f : 0.0f;
    const float selectedTarget = selected ? 1.0f : 0.0f;
    const float enabledTarget = isEnabled() ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldPress = pressT;
    const float oldSelected = selectedT;
    const float oldEnabled = enabledT;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.075f);
    onyx::easeTowards (pressT, pressTarget, dt, 0.045f);
    onyx::easeTowards (selectedT, selectedTarget, dt, 0.09f);
    onyx::easeTowards (enabledT, enabledTarget, dt, 0.08f);

    if (hoverT == hoverTarget && pressT == pressTarget && selectedT == selectedTarget
        && enabledT == enabledTarget)
        stopTimer();

    if (hoverT != oldHover || pressT != oldPress || selectedT != oldSelected || enabledT != oldEnabled)
        repaint();
}

void VortexGhostButton::mouseEnter (const juce::MouseEvent& e)
{
    juce::Button::mouseEnter (e);
    startAnimating();
}

void VortexGhostButton::mouseExit (const juce::MouseEvent& e)
{
    juce::Button::mouseExit (e);
    startAnimating();
}

void VortexGhostButton::mouseDown (const juce::MouseEvent& e)
{
    dragBegan = false;
    juce::Button::mouseDown (e);
    startAnimating();
}

void VortexGhostButton::mouseDrag (const juce::MouseEvent& e)
{
    juce::Button::mouseDrag (e);

    // A wide tile such as "DRAG TO EXPORT" starts an external drag once the
    // pointer really moved; a plain click still fires the normal action.
    if (! dragBegan && onDragStart != nullptr && e.getDistanceFromDragStart() > 3)
    {
        dragBegan = true;
        onDragStart();
    }
}

void VortexGhostButton::mouseUp (const juce::MouseEvent& e)
{
    juce::Button::mouseUp (e);
    startAnimating();
}

void VortexGhostButton::enablementChanged()
{
    juce::Button::enablementChanged();

    if (! isShowing())
        enabledT = isEnabled() ? 1.0f : 0.0f;

    repaint();
    startAnimating();
}

std::unique_ptr<juce::AccessibilityHandler> VortexGhostButton::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button, [this] { triggerClick(); });
}

void VortexGhostButton::focusGained (juce::Component::FocusChangeType cause)
{
    juce::Button::focusGained (cause);
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexGhostButton::focusLost (juce::Component::FocusChangeType cause)
{
    juce::Button::focusLost (cause);
    keyboardFocusVisible = false;
    repaint();
}



void VortexGhostButton::setFlat (bool shouldBeFlat)
{
    if (flat == shouldBeFlat)
        return;

    flat = shouldBeFlat;
    repaint();
}

void VortexGhostButton::setIcon (Icon newIcon, bool drawLabel)
{
    if (icon == newIcon && drawIconLabel == drawLabel)
        return;

    icon = newIcon;
    drawIconLabel = drawLabel;
    repaint();
}

void VortexGhostButton::paintButton (juce::Graphics& g, bool, bool)
{
    const bool enabled = isEnabled();
    const float hover = enabled ? hoverT : 0.0f;
    const float press = enabled ? pressT : 0.0f;
    const float sel = juce::jlimit (0.0f, 1.0f, selectedT);
    const float opacity = 0.45f + 0.55f * enabledT;
    const bool fade = opacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (opacity);

    const auto layout = getLocalBounds().toFloat()
                            .withTrimmedLeft (static_cast<float> (horizontalMargin))
                            .withTrimmedRight (static_cast<float> (horizontalMargin))
                            .withTrimmedTop (static_cast<float> (topMargin))
                            .withTrimmedBottom (static_cast<float> (bottomMargin));
    const auto body = layout.translated (0.0f, press * (segment ? 0.4f : 1.0f));
    const float corner = 7.0f;

    if (flat)
    {
        g.setColour (onyx::text.interpolatedWith (onyx::white, std::max (sel, 0.8f * hover)));
        g.setFont (onyx::uiFont (10.5f, true, 0.06f));
        g.drawText (onyx::ellipsize (onyx::uiFont (10.5f, true, 0.06f), getButtonText().toUpperCase(), body.getWidth()),
                    body, juce::Justification::centred, false);
    }
    else if (segment)
    {
        // RevChop-style segmented control: the active segment is a solid
        // accent chip with dark text, idle segments are flat and quiet.
        if (sel > 0.001f)
        {
            const float alpha = juce::jlimit (0.0f, 1.0f, sel);
            const auto top = onyx::silver.interpolatedWith (onyx::white, 0.18f + 0.22f * hover);
            const auto bottom = onyx::silver.interpolatedWith (onyx::muted, 0.22f);

            g.setColour (juce::Colours::black.withAlpha (0.28f * alpha));
            g.fillRoundedRectangle (body.translated (0.0f, 1.0f), corner);

            g.beginTransparencyLayer (alpha);
            onyx::fillRoundedGradient (g, body, corner, top, bottom);
            g.setColour (onyx::white.withAlpha (0.30f));
            g.fillRect (body.getX() + corner, body.getY() + 1.0f, body.getWidth() - corner * 2.0f, 1.0f);
            g.endTransparencyLayer();

            g.setColour (onyx::bg0.withAlpha (0.92f * alpha));
            g.setFont (onyx::uiFont (9.0f, true, 0.01f));
            g.drawText (getButtonText(), body, juce::Justification::centred, false);
        }
        else
        {
            if (hover > 0.001f)
            {
                g.setColour (onyx::white.withAlpha (0.055f * hover));
                g.fillRoundedRectangle (body, corner);
            }

            g.setColour (onyx::muted.interpolatedWith (onyx::white, 0.6f * hover));
            g.setFont (onyx::uiFont (9.0f, true, 0.01f));
            g.drawText (getButtonText(), body, juce::Justification::centred, false);
        }
    }
    else
    {
        const bool accentOutline = selected;
        const auto top = onyx::surfaceHi.interpolatedWith (onyx::surface, hover * 0.6f);
        const auto bottom = juce::Colour::fromRGB (15, 17, 21).interpolatedWith (juce::Colour::fromRGB (22, 25, 30), hover);

        g.setColour (juce::Colours::black.withAlpha (0.34f));
        g.fillRoundedRectangle (body.translated (0.0f, 2.0f).expanded (0.4f), corner);
        onyx::fillRoundedGradient (g, body, corner, top, bottom);

        {
            juce::Graphics::ScopedSaveState state (g);
            juce::Path clip;
            clip.addRoundedRectangle (body, corner);
            g.reduceClipRegion (clip);
            g.setColour (onyx::white.withAlpha (0.06f + 0.03f * hover));
            g.fillRect (body.withHeight (1.0f));
            g.setColour (juce::Colours::black.withAlpha (0.18f));
            g.fillRect (body.withTop (body.getBottom() - 1.0f));
        }

        g.setColour (accentOutline ? onyx::silver.withAlpha (0.92f)
                                   : onyx::line.interpolatedWith (onyx::muted, 0.55f * hover));
        g.drawRoundedRectangle (body.reduced (0.5f), corner, 1.0f);

        const auto labelColour = accentOutline ? onyx::white : onyx::text.interpolatedWith (onyx::white, 0.8f * hover);
        const auto labelFont = onyx::uiFont (10.0f, true, 0.08f);
        const auto label = getButtonText().toUpperCase();
        g.setColour (labelColour);
        g.setFont (labelFont);

        if (icon != Icon::none)
        {
            const float iconSize = std::max (8.0f, std::min (20.0f, std::min (body.getHeight() - 6.0f,
                                                                             body.getWidth() - 4.0f)));

            if (! drawIconLabel || label.isEmpty())
            {
                drawGhostIcon (g, icon, body.withSizeKeepingCentre (iconSize, iconSize), labelColour);
            }
            else
            {
                const float textW = onyx::textWidth (labelFont, label);
                const float contentW = iconSize + 6.0f + textW;
                const float startX = body.getCentreX() - contentW * 0.5f;
                drawGhostIcon (g, icon, { startX, body.getCentreY() - iconSize * 0.5f, iconSize, iconSize },
                               labelColour);
                g.setColour (labelColour);
                g.setFont (labelFont);
                g.drawText (label, juce::Rectangle<float> (startX + iconSize + 6.0f, body.getY(),
                                                           textW + 6.0f, body.getHeight()),
                            juce::Justification::centredLeft, false);
            }
        }
        else
        {
            g.drawText (label, body, juce::Justification::centred, false);
        }
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (onyx::white.withAlpha (0.95f));
        g.drawRoundedRectangle (body.reduced (1.5f), std::max (2.0f, corner - 1.5f), 1.6f);
    }
}

//==============================================================================
// Input audition pill
//==============================================================================
juce::Rectangle<int> VortexInputButton::layoutBounds (juce::Rectangle<int> body)
{
    return { body.getX() - paintMargin, body.getY() - paintMargin,
             body.getWidth() + paintMargin * 2, body.getHeight() + paintMargin * 2 };
}

VortexInputButton::VortexInputButton()
{
    setWantsKeyboardFocus (true);
    setTitle ("Audition input sample");
    setDescription ("Play or stop the original imported sample.");
    setTooltip ("Audition the original input sample (click or press Enter/Space).");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void VortexInputButton::setPlaying (bool shouldShowPause)
{
    if (playing == shouldShowPause)
        return;

    playing = shouldShowPause;
    setDescription (playing ? "Stop the original imported sample." : "Play the original imported sample.");
    juce::AccessibilityHandler::postAnnouncement (playing ? "Input sample playing" : "Input sample stopped",
        juce::AccessibilityHandler::AnnouncementPriority::low);

    if (! isShowing())
        playingT = playing ? 1.0f : 0.0f;

    startAnimating();
    repaint();
}

void VortexInputButton::visibilityChanged()
{
    if (isVisible() && isShowing())
    {
        appearT = 0.0f;
        startAnimating();
    }
}

void VortexInputButton::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexInputButton::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const float hoverTarget = (isMouseOver (true) || hovered) ? 1.0f : 0.0f;
    const float pressTarget = (pressed || isMouseButtonDown()) ? 1.0f : 0.0f;
    const float playTarget = playing ? 1.0f : 0.0f;
    const float appearTarget = isVisible() ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldPress = pressT;
    const float oldPlay = playingT;
    const float oldAppear = appearT;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.075f);
    onyx::easeTowards (pressT, pressTarget, dt, 0.045f);
    onyx::easeTowards (playingT, playTarget, dt, 0.08f);
    onyx::easeTowards (appearT, appearTarget, dt, 0.075f);

    if (hoverT == hoverTarget && pressT == pressTarget && playingT == playTarget
        && appearT == appearTarget)
        stopTimer();

    if (hoverT != oldHover || pressT != oldPress || playingT != oldPlay || appearT != oldAppear)
        repaint();
}

void VortexInputButton::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;
    startAnimating();
}

void VortexInputButton::mouseExit (const juce::MouseEvent&)
{
    hovered = false;
    pressed = false;
    startAnimating();
}

void VortexInputButton::mouseDown (const juce::MouseEvent& e)
{
    if (e.getNumberOfClicks() == 1)
    {
        pressed = true;
        startAnimating();
    }
}

void VortexInputButton::mouseUp (const juce::MouseEvent& e)
{
    const bool fire = pressed && getLocalBounds().contains (e.getPosition());
    pressed = false;
    startAnimating();

    if (fire && onClick != nullptr)
        onClick();
}

bool VortexInputButton::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
    {
        if (onClick != nullptr) onClick();
        return true;
    }
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> VortexInputButton::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button, [this] { if (onClick != nullptr) onClick(); });
}

void VortexInputButton::focusGained (juce::Component::FocusChangeType cause)
{
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexInputButton::focusLost (juce::Component::FocusChangeType)
{
    keyboardFocusVisible = false;
    repaint();
}


void VortexInputButton::paint (juce::Graphics& g)
{
    const float appear = juce::jlimit (0.0f, 1.0f, appearT);
    const bool appearFade = appear < 0.999f;

    if (appearFade)
        g.beginTransparencyLayer (std::max (0.001f, appear));

    const auto layout = getLocalBounds().toFloat().reduced (static_cast<float> (paintMargin));
    const float hover = hoverT;
    const float press = pressT;
    const float play = juce::jlimit (0.0f, 1.0f, playingT);
    const auto body = layout.translated (0.0f, press * 0.8f + (1.0f - appear) * 2.5f);

    // Soft shadow so the pill lifts off the waveform.
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (body.translated (0.0f, 2.0f).expanded (0.4f), body.getHeight() * 0.5f);

    const auto top = juce::Colour::fromRGB (25, 28, 34).interpolatedWith (juce::Colour::fromRGB (36, 40, 48), hover);
    const auto bottom = juce::Colour::fromRGB (11, 13, 16).interpolatedWith (juce::Colour::fromRGB (17, 19, 24), hover);
    onyx::fillRoundedGradient (g, body, body.getHeight() * 0.5f, top, bottom);

    const auto idleBorder = juce::Colour::fromRGB (46, 51, 60).interpolatedWith (juce::Colour::fromRGB (86, 94, 107), hover);
    const auto border = idleBorder.interpolatedWith (onyx::white.withAlpha (0.46f), play);

    if (play > 0.001f)
    {
        g.setColour (onyx::white.withAlpha (0.06f * play));
        g.fillRoundedRectangle (body.expanded (2.5f), body.getHeight() * 0.5f + 2.5f);
    }

    g.setColour (border);
    g.drawRoundedRectangle (body.reduced (0.5f), body.getHeight() * 0.5f, 1.0f);

    const float cy = body.getCentreY();
    const float iconX = body.getX() + 11.5f;
    const float iconW = 8.0f;
    const float iconH = 9.0f;
    const auto iconColour = onyx::silver.interpolatedWith (onyx::white, std::max (hover * 0.5f, play));

    if (play < 0.999f)
    {
        const float scale = 0.88f + 0.12f * (1.0f - play);
        juce::Path triangle;
        const float halfH = iconH * 0.5f * scale;
        const float halfW = (iconW - 1.0f) * 0.5f * scale;
        triangle.startNewSubPath (iconX + 1.2f, cy - halfH);
        triangle.lineTo (iconX + 1.2f + halfW * 2.0f, cy);
        triangle.lineTo (iconX + 1.2f, cy + halfH);
        triangle.closeSubPath();
        g.setColour (iconColour.withAlpha ((1.0f - play) * (0.75f + 0.25f * hover)));
        g.fillPath (triangle);
    }

    if (play > 0.001f)
    {
        const float barW = 2.1f * (0.88f + 0.12f * play);
        g.setColour (onyx::white.withAlpha (play));
        g.fillRoundedRectangle (iconX + 1.0f, cy - iconH * 0.5f * play, barW, iconH * play, 0.7f);
        g.fillRoundedRectangle (iconX + 4.9f, cy - iconH * 0.5f * play, barW, iconH * play, 0.7f);
    }

    const auto textColour = onyx::silver.interpolatedWith (onyx::text, 0.5f + 0.5f * hover)
                                .interpolatedWith (onyx::white, play);
    g.setColour (textColour);
    g.setFont (onyx::uiFont (10.0f, true, 0.10f));
    g.drawText (play > 0.5f ? "PLAYING" : "INPUT",
                juce::Rectangle<float> (body.getX() + 27.0f, body.getY(), body.getWidth() - 31.0f, body.getHeight()),
                juce::Justification::centredLeft, false);

    if (appearFade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawRoundedRectangle (layout.reduced (1.5f), std::max (2.0f, layout.getHeight() * 0.5f - 1.5f), 2.0f);
    }
}

//==============================================================================
// Knob
//==============================================================================
std::vector<int> VortexKnob::range (int first, int last)
{
    std::vector<int> result;

    if (last < first)
        std::swap (first, last);

    for (int value = first; value <= last; ++value)
        result.push_back (value);

    return result;
}

VortexKnob::VortexKnob (juce::String labelText, juce::String suffixText, std::vector<int> valuesToUse)
    : label (std::move (labelText)),
      suffix (std::move (suffixText)),
      values (std::move (valuesToUse))
{
    jassert (! values.empty());
    setWantsKeyboardFocus (true);
    setTitle (label);
    setDescription ("Adjust " + label + ". Use arrow keys to change the value, Home and End for limits, and R to reset.");
    setTooltip (label + ": drag or scroll to adjust, double-click to reset.");
}

void VortexKnob::setValue (int newValue)
{
    if (values.empty())
        return;

    int bestIndex = 0;
    int bestDistance = std::abs (values[0] - newValue);

    for (int i = 1; i < static_cast<int> (values.size()); ++i)
    {
        const int distance = std::abs (values[static_cast<size_t> (i)] - newValue);

        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestIndex = i;
        }
    }

    if (bestIndex == index)
        return;

    index = bestIndex;
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);

    if (! isShowing())
    {
        animatedIndex = static_cast<float> (index);
        repaint();
        return;
    }

    startAnimating();
}

int VortexKnob::getValue() const noexcept
{
    return values.empty() ? 0 : values[static_cast<size_t> (index)];
}

void VortexKnob::setInteractive (bool shouldBeInteractive)
{
    setEnabled (shouldBeInteractive);
    if (interactive == shouldBeInteractive)
        return;

    interactive = shouldBeInteractive;

    if (! interactive)
    {
        dragging = false;
        pressed = false;
    }

    setMouseCursor (interactive ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);

    if (! isShowing())
    {
        enabledT = interactive ? 1.0f : 0.0f;
        hoverT = 0.0f;
        pressT = 0.0f;
    }

    startAnimating();
    repaint();
}

void VortexKnob::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexKnob::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const float hoverTarget = (interactive && isMouseOver (true)) ? 1.0f : 0.0f;
    const float pressTarget = (interactive && (pressed || dragging)) ? 1.0f : 0.0f;
    const float enabledTarget = interactive ? 1.0f : 0.0f;
    const float oldIndex = animatedIndex;
    const float oldHover = hoverT;
    const float oldPress = pressT;
    const float oldEnabled = enabledT;

    if (! dragging)
        onyx::easeTowards (animatedIndex, static_cast<float> (index), dt, 0.065f, 0.0005f);

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.075f);
    onyx::easeTowards (pressT, pressTarget, dt, 0.045f);
    onyx::easeTowards (enabledT, enabledTarget, dt, 0.08f);

    const bool indexSettled = dragging || animatedIndex == static_cast<float> (index);

    if (indexSettled && hoverT == hoverTarget && pressT == pressTarget && enabledT == enabledTarget)
        stopTimer();

    if (animatedIndex != oldIndex || hoverT != oldHover || pressT != oldPress || enabledT != oldEnabled)
        repaint();
}

void VortexKnob::mouseEnter (const juce::MouseEvent&)
{
    startAnimating();
}

void VortexKnob::mouseExit (const juce::MouseEvent&)
{
    startAnimating();
}

void VortexKnob::mouseDown (const juce::MouseEvent& e)
{
    if (! interactive)
        return;

    if (e.getNumberOfClicks() > 1)
    {
        dragging = false;
        pressed = false;
        return;
    }

    pressed = true;
    dragging = true;
    dragStartY = e.position.y;
    dragStartX = e.position.x;
    dragStartIndex = animatedIndex;
    startAnimating();
}

void VortexKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! interactive || ! dragging || values.size() < 2)
        return;

    constexpr float pixelsForFullRange = 210.0f;
    const float lastIndex = static_cast<float> (values.size() - 1);
    const float travel = horizontal ? (e.position.x - dragStartX) : (dragStartY - e.position.y);
    const float delta = travel / pixelsForFullRange * lastIndex;
    const float position = juce::jlimit (0.0f, lastIndex, dragStartIndex + delta);

    animatedIndex = position;

    const int newIndex = juce::jlimit (0, static_cast<int> (values.size()) - 1,
                                       juce::roundToInt (position));

    if (newIndex != index)
    {
        index = newIndex;
        repaint();

        if (onChange != nullptr)
            onChange (values[static_cast<size_t> (index)]);
    }
    else
    {
        repaint();
    }

    startAnimating();
}

void VortexKnob::mouseUp (const juce::MouseEvent&)
{
    if (! interactive)
        return;

    dragging = false;
    pressed = false;
    startAnimating();
}

void VortexKnob::mouseDoubleClick (const juce::MouseEvent&)
{
    dragging = false;
    pressed = false;

    if (interactive && onReset != nullptr)
        onReset();

    startAnimating();
}

void VortexKnob::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (! interactive || wheel.deltaY == 0.0f)
        return;

    dragging = false;
    step (wheel.deltaY > 0.0f ? 1 : -1);
}

void VortexKnob::step (int direction)
{
    if (values.empty())
        return;

    const int next = juce::jlimit (0, static_cast<int> (values.size()) - 1, index + direction);

    if (next == index)
        return;

    index = next;
    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    startAnimating();
    repaint();

    if (onChange != nullptr)
        onChange (values[static_cast<size_t> (index)]);

    juce::AccessibilityHandler::postAnnouncement (label + ": " + juce::String (getValue()),
        juce::AccessibilityHandler::AnnouncementPriority::low);
}

void VortexKnob::stepForAccessibility (int direction)
{
    if (interactive)
        step (direction);
}

bool VortexKnob::keyPressed (const juce::KeyPress& key)
{
    if (! interactive) return false;
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::downKey) { step (-1); return true; }
    if (key == juce::KeyPress::rightKey || key == juce::KeyPress::upKey) { step (1); return true; }
    if (key == juce::KeyPress::homeKey || key == juce::KeyPress::endKey)
    {
        const int old = getValue();
        setValue (key == juce::KeyPress::homeKey ? getMinimumValue() : getMaximumValue());
        if (old != getValue())
        {
            if (onChange != nullptr) onChange (getValue());
            juce::AccessibilityHandler::postAnnouncement (label + ": " + juce::String (getValue()),
                juce::AccessibilityHandler::AnnouncementPriority::low);
        }
        return true;
    }
    if (key.getTextCharacter() == 'r' || key.getTextCharacter() == 'R')
    {
        const int old = getValue();
        if (onReset != nullptr) onReset();
        if (old != getValue())
            juce::AccessibilityHandler::postAnnouncement (label + ": " + juce::String (getValue()),
                juce::AccessibilityHandler::AnnouncementPriority::low);
        return true;
    }
    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
        return true;
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> VortexKnob::createAccessibilityHandler()
{
    juce::AccessibilityHandler::Interfaces interfaces (std::make_unique<VortexKnobValueInterface> (*this));
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider,
                                                         juce::AccessibilityActions(), std::move (interfaces));
}

void VortexKnob::focusGained (juce::Component::FocusChangeType cause)
{
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexKnob::focusLost (juce::Component::FocusChangeType)
{
    keyboardFocusVisible = false;
    repaint();
}


void VortexKnob::setDialDiameter (int diameter)
{
    diameter = juce::jlimit (16, 140, diameter);

    if (dialDiameter == diameter)
        return;

    dialDiameter = diameter;
    repaint();
}

void VortexKnob::setHorizontal (bool shouldBeHorizontal)
{
    if (horizontal == shouldBeHorizontal)
        return;

    horizontal = shouldBeHorizontal;
    repaint();
}

void VortexKnob::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float width = bounds.getWidth();
    const float height = bounds.getHeight();
    const float hover = interactive ? hoverT : 0.0f;
    const float press = interactive ? pressT : 0.0f;
    const float opacity = 0.45f + 0.55f * enabledT;
    const bool fade = opacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (opacity);

    const int value = getValue();
    const bool signedValue = ! values.empty() && values.front() < 0;

    if (horizontal)
    {
        // RevChop-style footer slider: label and value on top, filled track,
        // white thumb and tick labels below.
        const auto labelFont = onyx::uiFont (10.5f, true, 0.16f);
        const auto valueFont = onyx::uiFont (10.5f, true, 0.04f);
        const float trackY = height * 0.46f;
        const float trackX = 7.0f;
        const float trackW = std::max (10.0f, width - 14.0f);

        const auto valueText = juce::String (signedValue && value > 0 ? "+" : "") + juce::String (value);
        const auto suffixUp = suffix.toUpperCase();
        const auto valueFull = suffixUp.isEmpty() ? valueText : valueText + " " + suffixUp;

        g.setColour (onyx::text.interpolatedWith (onyx::white, hover * 0.5f));
        g.setFont (labelFont);
        g.drawText (label.toUpperCase(), juce::Rectangle<float> (0.0f, 0.0f, width * 0.5f, 16.0f),
                    juce::Justification::centredLeft, false);

        g.setColour (onyx::silver.interpolatedWith (onyx::white, 0.25f + 0.25f * hover));
        g.setFont (valueFont);
        g.drawText (valueFull, juce::Rectangle<float> (width * 0.5f, 0.0f, width * 0.5f, 16.0f),
                    juce::Justification::centredRight, false);

        const float t = values.size() > 1
                            ? juce::jlimit (0.0f, 1.0f, animatedIndex / static_cast<float> (values.size() - 1))
                            : 0.0f;
        const float thumbX = trackX + trackW * t;

        g.setColour (juce::Colour::fromRGB (40, 44, 51));
        g.fillRoundedRectangle (trackX, trackY - 2.0f, trackW, 4.0f, 2.0f);

        if (t > 0.001f)
        {
            g.setColour (onyx::silver);
            g.fillRoundedRectangle (trackX, trackY - 2.0f, std::max (4.0f, trackW * t), 4.0f, 2.0f);
        }

        const float thumbR = 6.0f - press * 0.5f;
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (thumbX - thumbR - 1.5f, trackY - thumbR - 0.5f, (thumbR + 1.5f) * 2.0f, (thumbR + 1.5f) * 2.0f);
        g.setColour (onyx::white);
        g.fillEllipse (thumbX - thumbR, trackY - thumbR, thumbR * 2.0f, thumbR * 2.0f);
        g.setColour (onyx::muted.withAlpha (0.5f));
        g.drawEllipse (thumbX - thumbR, trackY - thumbR, thumbR * 2.0f, thumbR * 2.0f, 0.8f);

        {
            const auto tickFont = onyx::uiFont (8.0f, true, 0.02f);
            g.setFont (tickFont);

            for (int i = 0; i < 5; ++i)
            {
                const float frac = static_cast<float> (i) / 4.0f;
                const float x = trackX + trackW * frac;

                g.setColour (onyx::faint.withAlpha (0.85f));
                g.fillRect (x - 0.5f, trackY + 8.0f, 1.0f, 3.0f);

                const int tickValue = values.empty() ? 0
                    : juce::roundToInt (static_cast<float> (values.front())
                        + static_cast<float> (values.back() - values.front()) * frac);
                const auto tickText = juce::String (signedValue && tickValue > 0 ? "+" : "") + juce::String (tickValue);

                g.setColour (onyx::faint.withAlpha (0.80f));
                // The end labels sit inside the track so they are never clipped
                // by the left or right edge of the knob bounds.
                const float labelX = i == 0 ? trackX : (i == 4 ? trackX + trackW - 44.0f : x - 22.0f);
                g.drawText (tickText, juce::Rectangle<float> (labelX, trackY + 13.0f, 44.0f, 11.0f),
                            (i == 0 ? juce::Justification::centredLeft
                                    : (i == 4 ? juce::Justification::centredRight : juce::Justification::centred)), false);
            }
        }

        if (fade)
            g.endTransparencyLayer();

        if (hasKeyboardFocus (true) && keyboardFocusVisible)
        {
            g.setColour (onyx::white.withAlpha (0.95f));
            g.drawRoundedRectangle (bounds.reduced (1.0f), 8.0f, 1.6f);
        }

        return;
    }

    // RevChop-style rotary knob: dark metal dial, accent arc, label and value
    // pill below the dial.
    const float dialSize = juce::jlimit (24.0f, 110.0f,
                                         juce::jmin (static_cast<float> (dialDiameter), width - 4.0f, height - 34.0f));
    const float cx = width * 0.5f;
    const float cy = 2.0f + dialSize * 0.5f + press * 0.5f;
    const float radius = dialSize * 0.5f;
    constexpr float startDeg = -135.0f;
    constexpr float sweepDeg = 270.0f;
    const float t = values.size() > 1
                        ? juce::jlimit (0.0f, 1.0f, animatedIndex / static_cast<float> (values.size() - 1))
                        : 0.0f;

    if (hover > 0.001f)
    {
        const juce::ColourGradient halo (onyx::silver.withAlpha (0.06f * hover), cx, cy,
                                         onyx::silver.withAlpha (0.0f), cx + radius * 1.35f, cy, true);
        g.setGradientFill (halo);
        g.fillEllipse (cx - radius * 1.35f, cy - radius * 1.35f, radius * 2.7f, radius * 2.7f);
    }

    for (int i = 4; i >= 1; --i)
    {
        const float spread = 1.0f + static_cast<float> (i) * (dialSize / 58.0f) * 0.9f;
        g.setColour (juce::Colours::black.withAlpha (0.085f));
        g.fillEllipse (cx - radius - spread, cy - radius - spread + 1.6f + static_cast<float> (i),
                       (radius + spread) * 2.0f, (radius + spread) * 2.0f);
    }

    // Value arc around the dial: recessed track plus accent progress.
    {
        const float arcR = radius + 2.5f;
        juce::Path track;
        track.addCentredArc (cx, cy, arcR, arcR, 0.0f,
                             juce::degreesToRadians (startDeg), juce::degreesToRadians (startDeg + sweepDeg), true);
        g.setColour (onyx::line.withAlpha (0.95f));
        g.strokePath (track, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

        if (t > 0.001f)
        {
            juce::Path fill;
            fill.addCentredArc (cx, cy, arcR, arcR, 0.0f,
                                juce::degreesToRadians (startDeg),
                                juce::degreesToRadians (startDeg + sweepDeg * t), true);
            g.setColour (onyx::silver.interpolatedWith (onyx::white, 0.45f + 0.35f * hover));
            g.strokePath (fill, juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }
    }

    // Outer bezel.
    {
        juce::ColourGradient bezel (juce::Colour::fromRGB (58, 63, 72), cx - radius * 0.4f, cy - radius * 0.5f,
                                    juce::Colour::fromRGB (8, 9, 11), cx + radius * 0.7f, cy + radius * 0.8f, false);
        bezel.addColour (0.55f, juce::Colour::fromRGB (24, 27, 32));
        g.setGradientFill (bezel);
        g.fillEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    }

    // Brushed metal cap.
    const float capR = radius - 2.6f - press * 0.4f;
    {
        const float fx = cx - capR * 0.38f;
        const float fy = cy - capR * 0.45f;
        const auto c0 = juce::Colour::fromRGB (92, 99, 111).interpolatedWith (juce::Colour::fromRGB (112, 120, 134), hover);
        const auto c1 = juce::Colour::fromRGB (58, 63, 73);
        const auto c2 = juce::Colour::fromRGB (30, 33, 39);
        const auto c3 = juce::Colour::fromRGB (12, 14, 17);
        juce::ColourGradient cap (c0, fx, fy, c3, cx + capR * 0.95f, cy + capR * 0.95f, false);
        cap.addColour (0.34f, c1);
        cap.addColour (0.70f, c2);
        g.setGradientFill (cap);
        g.fillEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
    }

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
        g.reduceClipRegion (clip);

        for (int i = 0; i < 28; ++i)
        {
            const float y = cy - capR + (static_cast<float> (i) + 0.5f) * (capR * 2.0f / 28.0f);
            g.setColour (onyx::white.withAlpha (i % 2 == 0 ? 0.035f : 0.018f));
            g.fillRect (cx - capR, y, capR * 2.0f, 0.7f);
        }

        const juce::ColourGradient lower (juce::Colours::black.withAlpha (0.0f), cx, cy,
                                          juce::Colours::black.withAlpha (0.42f), cx, cy + capR, false);
        g.setGradientFill (lower);
        g.fillRect (cx - capR, cy, capR * 2.0f, capR);
    }

    // Pointer.
    {
        const float rotation = juce::degreesToRadians (startDeg + sweepDeg * t);
        const float dx = std::sin (rotation);
        const float dy = -std::cos (rotation);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawLine (cx + dx * capR * 0.22f + 0.5f, cy + dy * capR * 0.22f + 1.0f,
                    cx + dx * capR * 0.80f + 0.5f, cy + dy * capR * 0.80f + 1.0f, 2.6f);
        g.setColour (onyx::white);
        g.drawLine (cx + dx * capR * 0.22f, cy + dy * capR * 0.22f,
                    cx + dx * capR * 0.80f, cy + dy * capR * 0.80f, 1.9f);
    }

    g.setColour (onyx::white.withAlpha (0.16f + 0.08f * hover));
    g.drawEllipse (cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 0.9f);

    // Label and value pill below the dial.
    const float labelY = 2.0f + dialSize + 5.0f;
    g.setColour (onyx::text.interpolatedWith (onyx::white, 0.5f * hover));
    g.setFont (onyx::uiFont (10.0f, true, 0.16f));
    g.drawText (label.toUpperCase(), juce::Rectangle<float> (0.0f, labelY, width, 13.0f),
                juce::Justification::centred, false);

    const auto valueText = juce::String (signedValue && value > 0 ? "+" : "") + juce::String (value);
    const auto suffixUp = suffix.toUpperCase();
    const auto valueFull = suffixUp.isEmpty() ? valueText : valueText + " " + suffixUp;
    const auto valueFont = onyx::uiFont (9.0f, true, 0.04f);
    const float valueW = std::min (width - 6.0f, onyx::textWidth (valueFont, valueFull) + 14.0f);
    const juce::Rectangle<float> pill (cx - valueW * 0.5f, labelY + 14.0f, valueW, 15.0f);
    g.setColour (onyx::bg0.withAlpha (0.65f));
    g.fillRoundedRectangle (pill, 7.5f);
    g.setColour (onyx::line.interpolatedWith (onyx::muted, hover * 0.6f));
    g.drawRoundedRectangle (pill.reduced (0.5f), 7.0f, 1.0f);
    g.setColour (onyx::silver.interpolatedWith (onyx::white, 0.35f + 0.25f * hover));
    g.setFont (valueFont);
    g.drawText (valueFull, pill, juce::Justification::centred, false);

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (onyx::white.withAlpha (0.95f));
        g.drawRoundedRectangle (bounds.reduced (1.5f), 10.0f, 1.6f);
    }
}

//==============================================================================
// Hero button
//==============================================================================
juce::Rectangle<int> VortexHeroButton::layoutBounds (juce::Rectangle<int> body)
{
    return { body.getX() - paintMargin, body.getY() - paintMargin,
             body.getWidth() + paintMargin * 2, body.getHeight() + paintMargin * 2 };
}

VortexHeroButton::VortexHeroButton()
{
    setWantsKeyboardFocus (true);
    setTitle ("Slice");
    setDescription ("Render the loop after a sample has been analysed.");
    setTooltip ("Slice the analysed sample into a loop and six variations.");
}

void VortexHeroButton::setContent (const juce::String& labelText, const juce::String& subText)
{
    if (label == labelText && sub == subText)
        return;

    const bool wasShowing = isShowing();
    label = labelText;
    sub = subText;
    setTitle (labelText);
    setDescription (subText + ". Press Enter or Space to render when enabled.");
    notifyAccessibleTitleChanged (*this);

    if (wasShowing)
    {
        contentT = 0.0f;
        startAnimating();
    }

    repaint();
}

void VortexHeroButton::setLook (Look newLook)
{
    setEnabled (newLook == Look::Active || newLook == Look::Pulse);

    if (look != newLook)
    {
        if (newLook == Look::Rendering)
        {
            progressShown = 0.0f;
            spinRadians = 0.0f;
        }

        look = newLook;
        pressed = false;

        setMouseCursor ((look == Look::Active || look == Look::Pulse) ? juce::MouseCursor::PointingHandCursor
                                                                      : juce::MouseCursor::NormalCursor);

        if (! isShowing())
        {
            progressShown = progress;
            enabledT = isEnabled() ? 1.0f : 0.0f;
        }

        startAnimating();
        repaint();
    }

    switch (look)
    {
        case Look::Disabled:  setTooltip ("Load a melodic sample to enable slicing."); break;
        case Look::Rendering: setTooltip ("Rendering the loop and six variations..."); break;
        case Look::Pulse:     setTooltip ("Settings changed - press to re-slice."); break;
        case Look::Active:    setTooltip ("Slice the analysed sample into a loop and six variations."); break;
    }
}

void VortexHeroButton::setProgress (float newProgress)
{
    newProgress = juce::jlimit (0.0f, 1.0f, newProgress);

    if (std::abs (progress - newProgress) < 0.0004f)
        return;

    progress = newProgress;

    if (! isShowing())
        progressShown = progress;

    startAnimating();
    repaint();
}

void VortexHeroButton::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexHeroButton::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const bool active = look == Look::Active || look == Look::Pulse;
    const float hoverTarget = (active && isMouseOver (true)) ? 1.0f : 0.0f;
    const float pressTarget = (active && isMouseButtonDown()) ? 1.0f : 0.0f;
    const float enabledTarget = isEnabled() ? 1.0f : 0.0f;
    const float contentTarget = 1.0f;
    const float oldHover = hoverT;
    const float oldPress = pressT;
    const float oldSpin = spinRadians;
    const float oldPulse = pulsePhase;
    const float oldProgress = progressShown;
    const float oldEnabled = enabledT;
    const float oldContent = contentT;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.085f);
    onyx::easeTowards (pressT, pressTarget, dt, 0.05f);
    onyx::easeTowards (progressShown, progress, dt, 0.08f, 0.0004f);
    onyx::easeTowards (enabledT, enabledTarget, dt, 0.09f);
    onyx::easeTowards (contentT, contentTarget, dt, 0.07f);

    if (look == Look::Rendering)
    {
        spinRadians += dt * juce::MathConstants<float>::twoPi / 4.2f;

        if (spinRadians > juce::MathConstants<float>::twoPi)
            spinRadians -= juce::MathConstants<float>::twoPi;
    }

    if (look == Look::Pulse)
    {
        pulsePhase += dt * juce::MathConstants<float>::twoPi / 4.8f;

        if (pulsePhase > juce::MathConstants<float>::twoPi)
            pulsePhase -= juce::MathConstants<float>::twoPi;
    }

    const bool continuous = look == Look::Rendering || look == Look::Pulse;

    if (hoverT == hoverTarget && pressT == pressTarget && progressShown == progress
        && enabledT == enabledTarget && contentT == contentTarget && ! continuous)
        stopTimer();

    if (hoverT != oldHover || pressT != oldPress || spinRadians != oldSpin
        || pulsePhase != oldPulse || progressShown != oldProgress
        || enabledT != oldEnabled || contentT != oldContent)
        repaint();
}

void VortexHeroButton::mouseEnter (const juce::MouseEvent&)
{
    startAnimating();
}

void VortexHeroButton::mouseExit (const juce::MouseEvent&)
{
    pressed = false;
    startAnimating();
}

void VortexHeroButton::mouseDown (const juce::MouseEvent& e)
{
    if ((look == Look::Active || look == Look::Pulse) && e.getNumberOfClicks() == 1)
    {
        pressed = true;
        startAnimating();
    }
}

void VortexHeroButton::mouseUp (const juce::MouseEvent& e)
{
    const bool wasPressed = pressed;
    pressed = false;
    startAnimating();

    if (wasPressed && (look == Look::Active || look == Look::Pulse)
        && getLocalBounds().contains (e.getPosition()) && onClick != nullptr)
        onClick();
}

bool VortexHeroButton::hitTest (int x, int y)
{
    const auto body = getLocalBounds().toFloat().reduced (static_cast<float> (paintMargin));
    const auto button = body.withHeight (std::max (28.0f, body.getHeight() - 20.0f));
    return button.expanded (2.0f).contains (static_cast<float> (x), static_cast<float> (y));
}

bool VortexHeroButton::keyPressed (const juce::KeyPress& key)
{
    if (key != juce::KeyPress::spaceKey && key != juce::KeyPress::returnKey) return false;
    if ((look == Look::Active || look == Look::Pulse) && onClick != nullptr) onClick();
    return true;
}

std::unique_ptr<juce::AccessibilityHandler> VortexHeroButton::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button, [this]
    {
        if ((look == Look::Active || look == Look::Pulse) && onClick != nullptr) onClick();
    });
}

void VortexHeroButton::focusGained (juce::Component::FocusChangeType cause)
{
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexHeroButton::focusLost (juce::Component::FocusChangeType)
{
    keyboardFocusVisible = false;
    repaint();
}


void VortexHeroButton::paint (juce::Graphics& g)
{
    const auto body = getLocalBounds().toFloat().reduced (static_cast<float> (paintMargin));
    const bool disabled = look == Look::Disabled;
    const bool rendering = look == Look::Rendering;
    const bool pulse = look == Look::Pulse;
    const bool active = look == Look::Active || pulse;
    const float hover = active ? juce::jlimit (0.0f, 1.0f, hoverT) : 0.0f;
    const float press = active ? juce::jlimit (0.0f, 1.0f, pressT) : 0.0f;
    const float opacity = (disabled ? 0.42f : 1.0f) * (0.35f + 0.65f * enabledT);
    const bool fade = opacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (opacity);

    const auto button = body.withHeight (std::max (28.0f, body.getHeight() - 20.0f))
                            .translated (0.0f, press * 1.0f);
    constexpr float corner = 9.0f;

    // RevChop PROCESS button: dark metal plate with an accent outline and a
    // waveform glyph, caption below.
    g.setColour (juce::Colours::black.withAlpha (0.36f));
    g.fillRoundedRectangle (button.translated (0.0f, 2.2f).expanded (0.6f), corner);

    {
        const auto top = onyx::surfaceHi.interpolatedWith (onyx::surface, 0.35f * hover);
        const auto bottom = juce::Colour::fromRGB (13, 15, 18).interpolatedWith (juce::Colour::fromRGB (20, 23, 27), hover * 0.6f);
        onyx::fillRoundedGradient (g, button, corner, top, bottom);
    }

    if (active)
    {
        const float glow = pulse ? (0.45f + 0.35f * std::sin (pulsePhase)) : 1.0f;
        g.setColour (onyx::silver.withAlpha (0.06f * glow));
        g.fillRoundedRectangle (button.expanded (3.0f), corner + 3.0f);
    }

    g.setColour (active ? onyx::silver.interpolatedWith (onyx::white, 0.25f + 0.35f * hover)
                        : onyx::line);
    g.drawRoundedRectangle (button.reduced (0.5f), corner, active ? 1.3f : 1.0f);

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (button, corner);
        g.reduceClipRegion (clip);
        g.setColour (onyx::white.withAlpha (0.05f + 0.04f * hover));
        g.fillRect (button.withHeight (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        g.fillRect (button.withTop (button.getBottom() - 1.0f));
    }

    // Waveform icon.
    {
        constexpr int bars = 9;
        const float iconW = std::min (56.0f, button.getWidth() * 0.46f);
        const float iconH = std::min (24.0f, button.getHeight() * 0.44f);
        const float startX = button.getCentreX() - iconW * 0.5f;
        const float cy = button.getCentreY();
        const auto iconColour = active ? onyx::silver.interpolatedWith (onyx::white, 0.55f + 0.30f * hover)
                                       : onyx::faint;
        const float heights[] { 0.42f, 0.78f, 0.56f, 1.0f, 0.70f, 0.90f, 0.50f, 0.74f, 0.38f };

        g.setColour (iconColour);

        for (int i = 0; i < bars; ++i)
        {
            const float x = startX + (static_cast<float> (i) + 0.5f) * iconW / static_cast<float> (bars);
            const float halfH = iconH * 0.5f * heights[i];
            const float barW = std::max (1.8f, iconW / static_cast<float> (bars) * 0.55f);
            g.fillRoundedRectangle (x - barW * 0.5f, cy - halfH, barW, halfH * 2.0f, 0.9f);
        }
    }

    // Rendering progress bar along the bottom edge.
    if (rendering)
    {
        const float p = juce::jlimit (0.0f, 1.0f, progressShown);
        const auto barArea = button.reduced (10.0f, 0.0f).withHeight (3.0f).withY (button.getBottom() - 8.0f);
        g.setColour (onyx::line.withAlpha (0.9f));
        g.fillRoundedRectangle (barArea, 1.5f);
        g.setColour (onyx::silver);
        g.fillRoundedRectangle (barArea.withWidth (std::max (3.0f, barArea.getWidth() * p)), 1.5f);
    }

    // Caption below the button (PROCESS / RE-SLICE ...).
    {
        const auto captionFont = onyx::uiFont (9.5f, true, 0.18f);
        juce::String caption = label.isNotEmpty() ? label : juce::String ("PROCESS");
        caption = caption.replace (" ", "");
        g.setColour (active ? onyx::text.interpolatedWith (onyx::white, 0.3f * hover) : onyx::faint);
        g.setFont (captionFont);
        g.drawText (caption.toUpperCase(),
                    juce::Rectangle<float> (body.getX(), button.getBottom() + 4.0f, body.getWidth(), 15.0f),
                    juce::Justification::centred, false);
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (onyx::white.withAlpha (0.95f));
        g.drawRoundedRectangle (button.expanded (2.0f), corner + 2.0f, 1.6f);
    }
}

//==============================================================================
// Display waveform well
//==============================================================================
void VortexWaveView::visibilityChanged()
{
    if (isVisible() && isShowing())
        startAnimating();
    else if (isTimerRunning())
        stopTimer();
}

void VortexWaveView::parentHierarchyChanged()
{
    visibilityChanged();
}

void VortexWaveView::snapAnimations()
{
    peaks = targetPeaks;
    emptyAlpha = showEmpty ? 1.0f : 0.0f;
    waveOpacity = targetWaveOpacity;
    dropT = dropHighlight ? 1.0f : 0.0f;
    gridT = (regions || gridlines) ? 1.0f : 0.0f;

    const bool validPlayhead = targetPlayhead >= 0.0f && targetPlayhead <= 1.0f;
    playheadShown = validPlayhead ? targetPlayhead : -1.0f;
    playheadAlpha = validPlayhead ? 1.0f : 0.0f;

    if (isTimerRunning())
        stopTimer();

    repaint();
}

void VortexWaveView::startAnimating()
{
    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexWaveView::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);

    if (peaks.size() != targetPeaks.size())
        peaks = targetPeaks;

    for (size_t i = 0; i < peaks.size() && i < targetPeaks.size(); ++i)
        onyx::easeTowards (peaks[i], targetPeaks[i], dt, 0.09f, 0.0005f);

    const float oldEmpty = emptyAlpha;
    const float oldOpacity = waveOpacity;
    const float oldDrop = dropT;
    const float oldGrid = gridT;
    const float oldPlayheadX = playheadShown;
    const float oldPlayheadAlpha = playheadAlpha;

    onyx::easeTowards (emptyAlpha, showEmpty ? 1.0f : 0.0f, dt, 0.085f);
    onyx::easeTowards (waveOpacity, targetWaveOpacity, dt, 0.075f);
    onyx::easeTowards (dropT, dropHighlight ? 1.0f : 0.0f, dt, 0.06f);
    onyx::easeTowards (gridT, (regions || gridlines) ? 1.0f : 0.0f, dt, 0.07f);

    const bool validPlayhead = targetPlayhead >= 0.0f && targetPlayhead <= 1.0f;
    onyx::easeTowards (playheadAlpha, validPlayhead ? 1.0f : 0.0f, dt, 0.07f);

    if (validPlayhead)
    {
        if (playheadShown < 0.0f)
            playheadShown = targetPlayhead;

        onyx::easeTowards (playheadShown, targetPlayhead, dt, 0.035f, 0.0004f);
    }

    if (showEmpty)
    {
        emptyPhase += dt * juce::MathConstants<float>::twoPi / 3.6f;

        if (emptyPhase > juce::MathConstants<float>::twoPi)
            emptyPhase -= juce::MathConstants<float>::twoPi;
    }

    const bool stillSettling = peaks != targetPeaks || emptyAlpha != (showEmpty ? 1.0f : 0.0f)
                            || waveOpacity != targetWaveOpacity || dropT != (dropHighlight ? 1.0f : 0.0f)
                            || gridT != ((regions || gridlines) ? 1.0f : 0.0f)
                            || playheadAlpha != (validPlayhead ? 1.0f : 0.0f)
                            || (validPlayhead && playheadShown != targetPlayhead);

    if (! stillSettling && ! showEmpty)
        stopTimer();

    if (stillSettling || showEmpty || emptyAlpha != oldEmpty || waveOpacity != oldOpacity
        || dropT != oldDrop || gridT != oldGrid || playheadShown != oldPlayheadX
        || playheadAlpha != oldPlayheadAlpha)
        repaint();
}

void VortexWaveView::setPeaks (std::vector<float> newPeaks)
{
    if (targetPeaks == newPeaks)
        return;

    targetPeaks = std::move (newPeaks);

    if (peaks.size() != targetPeaks.size())
        peaks = targetPeaks;

    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    startAnimating();
}

void VortexWaveView::setStructure (int barCount, int totalSlices, int slicesPerBarCount, bool showRegions, bool showGridlines)
{
    barCount = juce::jlimit (0, 64, barCount);
    totalSlices = juce::jlimit (0, 512, totalSlices);
    slicesPerBarCount = juce::jlimit (0, 64, slicesPerBarCount);

    if (bars == barCount && slices == totalSlices && slicesPerBar == slicesPerBarCount
        && regions == showRegions && gridlines == showGridlines)
        return;

    bars = barCount;
    slices = totalSlices;
    slicesPerBar = slicesPerBarCount;
    regions = showRegions;
    gridlines = showGridlines;

    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    startAnimating();
}

void VortexWaveView::setShowEmpty (bool shouldShowEmpty)
{
    if (showEmpty == shouldShowEmpty)
        return;

    showEmpty = shouldShowEmpty;

    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    startAnimating();
}

void VortexWaveView::setWaveOpacity (float opacity)
{
    opacity = juce::jlimit (0.0f, 1.0f, opacity);

    if (std::abs (targetWaveOpacity - opacity) < 0.001f)
        return;

    targetWaveOpacity = opacity;

    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    startAnimating();
}

void VortexWaveView::setPlayhead (float phase)
{
    const bool valid = phase >= 0.0f && phase <= 1.0f;

    if (valid && targetPlayhead >= 0.0f && std::abs (phase - targetPlayhead) < 0.0010f)
        return;

    if (! valid && (targetPlayhead < 0.0f || targetPlayhead > 1.0f))
        return;

    targetPlayhead = valid ? phase : -1.0f;

    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    startAnimating();
}

void VortexWaveView::setDropHighlight (bool shouldHighlight)
{
    if (dropHighlight == shouldHighlight)
        return;

    dropHighlight = shouldHighlight;

    if (! isShowing())
    {
        snapAnimations();
        return;
    }

    startAnimating();
}

void VortexWaveView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    constexpr float radius = 10.0f;
    juce::Path clip;
    clip.addRoundedRectangle (bounds, radius);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (clip);

        g.setColour (juce::Colour::fromRGB (6, 7, 8));
        g.fillRect (bounds);

        // Inset top shadow.
        {
            const juce::ColourGradient shadow (juce::Colours::black.withAlpha (0.62f), bounds.getX(), bounds.getY(),
                                               juce::Colours::black.withAlpha (0.0f), bounds.getX(), bounds.getY() + 26.0f, false);
            g.setGradientFill (shadow);
            g.fillRect (bounds.withHeight (26.0f));
        }

        const float empty = juce::jlimit (0.0f, 1.0f, emptyAlpha);

        if (empty > 0.001f)
        {
            onyx::ScopedOpacity opacity (g, empty);
            const float breath = 0.5f + 0.5f * std::sin (emptyPhase);
            const auto drop = bounds.reduced (8.0f);
            onyx::drawDashedRoundedRect (g, drop, 8.0f,
                                         juce::Colour::fromRGB (36, 40, 47).interpolatedWith (juce::Colour::fromRGB (54, 60, 70), breath * 0.8f),
                                         1.0f, 4.0f, 3.0f);

            g.setColour (onyx::muted.interpolatedWith (onyx::silver, 0.18f * breath));
            g.setFont (onyx::uiFont (13.0f, true, 0.10f));
            g.drawText ("DROP A MELODIC SAMPLE",
                        juce::Rectangle<float> (drop.getX(), bounds.getCentreY() - 18.0f - 1.5f * (1.0f - empty), drop.getWidth(), 16.0f),
                        juce::Justification::centred, false);

            g.setColour (onyx::ghost.interpolatedWith (onyx::muted, 0.25f * breath));
            g.setFont (onyx::uiFont (11.0f, false, 0.10f));
            g.drawText ("OR PRESS LOAD SAMPLE",
                        juce::Rectangle<float> (drop.getX(), bounds.getCentreY() + 4.0f, drop.getWidth(), 14.0f),
                        juce::Justification::centred, false);
        }

        const float waveAlpha = juce::jlimit (0.0f, 1.0f, waveOpacity * (1.0f - empty));

        if (waveAlpha > 0.001f && ! peaks.empty())
        {
            onyx::ScopedOpacity opacity (g, waveAlpha);
            const float grid = juce::jlimit (0.0f, 1.0f, gridT);

            // Bar regions behind the waveform. Alternating bars are shaded so
            // every region has the same weight instead of accumulating layers.
            if (regions && bars > 1)
            {
                for (int bar = 0; bar < bars; ++bar)
                {
                    const float x0 = bounds.getX() + bounds.getWidth() * static_cast<float> (bar) / static_cast<float> (bars);
                    const float x1 = bounds.getX() + bounds.getWidth() * static_cast<float> (bar + 1) / static_cast<float> (bars);
                    const float regionAlpha = ((bar >> 1) + bar) % 2 == 0 ? 0.024f : 0.010f;

                    g.setColour (juce::Colours::white.withAlpha (regionAlpha * grid));
                    g.fillRect (x0, bounds.getY(), x1 - x0, bounds.getHeight());

                    if (bar > 0)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.11f * grid));
                        g.fillRect (x0, bounds.getY(), 1.0f, bounds.getHeight());
                    }
                }
            }

            // Thin slice gridlines inside the bars.
            if (gridlines && slices > 1)
            {
                g.setColour (juce::Colours::white.withAlpha (0.018f * grid));

                for (int s = 1; s < slices; ++s)
                {
                    if (slicesPerBar > 0 && s % slicesPerBar == 0)
                        continue;

                    const float x = bounds.getX() + bounds.getWidth() * static_cast<float> (s) / static_cast<float> (slices);
                    g.fillRect (x, bounds.getY(), 1.0f, bounds.getHeight());
                }
            }

            // Midline.
            g.setColour (juce::Colours::white.withAlpha (0.04f));
            g.fillRect (bounds.getX(), bounds.getCentreY(), bounds.getWidth(), 1.0f);

            // Waveform.
            onyx::fillWaveGradient (g, peaks, bounds, 1.0f, 0.94f);

            // Synced playhead, gently eased and faded in/out.
            if (playheadAlpha > 0.001f && playheadShown >= 0.0f && playheadShown <= 1.0f)
            {
                const float x = bounds.getX() + bounds.getWidth() * playheadShown;
                const float pa = juce::jlimit (0.0f, 1.0f, playheadAlpha);
                g.setColour (onyx::white.withAlpha (0.07f * pa));
                g.fillRect (x - 6.0f, bounds.getY(), 12.0f, bounds.getHeight());
                g.setColour (onyx::white.withAlpha (0.12f * pa));
                g.fillRect (x - 3.0f, bounds.getY(), 6.0f, bounds.getHeight());
                g.setColour (onyx::white.withAlpha (0.92f * pa));
                g.fillRect (x - 0.5f, bounds.getY(), 1.0f, bounds.getHeight());
            }
        }
    }

    // Inset frame.
    g.setColour (juce::Colour::fromRGB (23, 26, 31));
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);

    if (dropT > 0.001f)
    {
        const float dt01 = juce::jlimit (0.0f, 1.0f, dropT);
        g.setColour (onyx::silver.withAlpha (0.85f * dt01));
        g.drawRoundedRectangle (bounds.reduced (0.75f), radius, 1.0f + 0.5f * dt01);
        g.setColour (onyx::white.withAlpha (0.08f * dt01));
        g.drawRoundedRectangle (bounds.reduced (3.0f), std::max (1.0f, radius - 2.0f), 1.0f);
    }
}

std::unique_ptr<juce::AccessibilityHandler> VortexWaveView::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::image);
}


//==============================================================================
// Main loop row
//==============================================================================
VortexMainRow::VortexMainRow()
{
    setWantsKeyboardFocus (true);
    setTitle ("Main loop");
    setDescription ("Audition the rendered main loop with Enter or Space. Press E to reveal the rendered WAV in your file manager.");
    setTooltip ("Main loop: click to audition or pause, drag into FL Studio, press E to reveal the WAV.");
    setMouseCursor (juce::MouseCursor::NormalCursor);
}

void VortexMainRow::setPeaks (std::vector<float> newPeaks)
{
    if (peaks == newPeaks)
        return;

    peaks = std::move (newPeaks);

    if (isShowing())
    {
        contentT = 0.0f;
        startAnimating();
    }
    else
    {
        contentT = 1.0f;
    }

    repaint();
}

void VortexMainRow::setTexts (const juce::String& newTitle, const juce::String& newSubtitle)
{
    const auto upperSub = newSubtitle.toUpperCase();

    if (title == newTitle && subtitle == upperSub)
        return;

    title = newTitle;
    subtitle = upperSub;
    setTitle (newTitle);
    setDescription (newSubtitle + ". Enter or Space auditions; E reveals the WAV in your file manager.");
    setTooltip (newTitle + ": click to audition or pause, drag into FL Studio, press E to reveal the WAV.");
    notifyAccessibleTitleChanged (*this);
    repaint();
}

void VortexMainRow::setPlayhead (float phase)
{
    if (phase == playhead)
        return;

    if (phase >= 0.0f && playhead >= 0.0f && std::abs (phase - playhead) < 0.0015f)
        return;

    playhead = phase;

    if (! isShowing())
    {
        const bool valid = phase >= 0.0f && phase <= 1.0f;
        playheadShown = valid ? phase : -1.0f;
        playheadAlpha = valid ? 1.0f : 0.0f;
        repaint();
        return;
    }

    startAnimating();
}

void VortexMainRow::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;
    startAnimating();
}

void VortexMainRow::setAppearance (float newOpacity, bool dashedBorder, bool shouldBeInteractive)
{
    setEnabled (shouldBeInteractive);
    newOpacity = juce::jlimit (0.0f, 1.0f, newOpacity);

    if (std::abs (rowOpacity - newOpacity) < 0.001f && dashed == dashedBorder && interactive == shouldBeInteractive)
        return;

    const bool interactiveChanged = interactive != shouldBeInteractive;
    rowOpacity = newOpacity;
    dashed = dashedBorder;
    interactive = shouldBeInteractive;

    if (! interactive)
    {
        hovered = false;
        pressed = false;
        dragStarted = false;
    }

    if (interactiveChanged)
        setMouseCursor (interactive ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);

    startAnimating();
    repaint();
}

void VortexMainRow::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexMainRow::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const float hoverTarget = (interactive && hovered) ? 1.0f : 0.0f;
    const float selectedTarget = selected ? 1.0f : 0.0f;
    const bool validPlayhead = playhead >= 0.0f && playhead <= 1.0f;
    const float playheadAlphaTarget = validPlayhead ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldSelected = selectedT;
    const float oldOpacity = rowOpacityShown;
    const float oldPlayheadX = playheadShown;
    const float oldPlayheadAlpha = playheadAlpha;
    const float oldContent = contentT;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.085f);
    onyx::easeTowards (selectedT, selectedTarget, dt, 0.10f);
    onyx::easeTowards (rowOpacityShown, rowOpacity, dt, 0.10f);
    onyx::easeTowards (playheadAlpha, playheadAlphaTarget, dt, 0.07f);
    onyx::easeTowards (contentT, 1.0f, dt, 0.075f);

    if (validPlayhead)
    {
        if (playheadShown < 0.0f)
            playheadShown = playhead;

        onyx::easeTowards (playheadShown, playhead, dt, 0.035f, 0.0004f);
    }

    if (hoverT == hoverTarget && selectedT == selectedTarget
        && rowOpacityShown == rowOpacity && playheadAlpha == playheadAlphaTarget
        && contentT == 1.0f && (! validPlayhead || playheadShown == playhead))
        stopTimer();

    if (hoverT != oldHover || selectedT != oldSelected || rowOpacityShown != oldOpacity
        || playheadShown != oldPlayheadX || playheadAlpha != oldPlayheadAlpha || contentT != oldContent)
        repaint();
}

void VortexMainRow::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;
    startAnimating();
}

void VortexMainRow::mouseExit (const juce::MouseEvent&)
{
    hovered = false;
    startAnimating();
}

void VortexMainRow::mouseDown (const juce::MouseEvent& e)
{
    if (interactive && e.getNumberOfClicks() == 1)
    {
        pressed = true;
        dragStarted = false;
        startAnimating();
    }
}

void VortexMainRow::mouseDrag (const juce::MouseEvent& e)
{
    if (! interactive || ! pressed || dragStarted)
        return;

    if (e.getDistanceFromDragStart() < 3)
        return;

    dragStarted = true;
    pressed = false;
    repaint();

    if (onDragStart != nullptr)
        onDragStart();

    // An external drag can swallow mouse exit/up events; reconcile the hover
    // and pressed visuals with the real pointer position when it returns.
    dragStarted = false;
    pressed = false;
    hovered = interactive && isMouseOver (true);
    startAnimating();
    repaint();
}

void VortexMainRow::mouseUp (const juce::MouseEvent& e)
{
    const bool fire = pressed && ! dragStarted && interactive && getLocalBounds().contains (e.getPosition());
    pressed = false;
    dragStarted = false;

    if (fire && onClick != nullptr)
        onClick();
}

bool VortexMainRow::keyPressed (const juce::KeyPress& key)
{
    if (! interactive) return false;
    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
    {
        if (onClick != nullptr) onClick();
        return true;
    }
    if (key.getTextCharacter() == 'e' || key.getTextCharacter() == 'E')
    {
        if (onKeyboardExport != nullptr) onKeyboardExport();
        return true;
    }
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> VortexMainRow::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button, [this]
    {
        if (interactive && onClick != nullptr) onClick();
    });
}

void VortexMainRow::focusGained (juce::Component::FocusChangeType cause)
{
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexMainRow::focusLost (juce::Component::FocusChangeType)
{
    keyboardFocusVisible = false;
    repaint();
}


void VortexMainRow::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = interactive ? hoverT : 0.0f;
    const float sel = selectedT;
    const float rowFade = juce::jlimit (0.0f, 1.0f, rowOpacityShown);
    const bool fade = rowFade < 0.999f;

    if (fade)
        g.beginTransparencyLayer (rowFade);

    // The component leaves a 4px paint margin around the visual row so the
    // hover lift and selected halo never get clipped by the component bounds.
    const auto body = bounds.reduced (4.0f).translated (0.0f, -1.5f * hover);

    // Selected halo + ring.
    if (sel > 0.001f)
    {
        g.setColour (onyx::white.withAlpha (0.020f * sel));
        g.fillRoundedRectangle (body.expanded (3.5f), 15.5f);
        g.setColour (onyx::white.withAlpha (0.028f * sel));
        g.fillRoundedRectangle (body.expanded (1.8f), 13.8f);
        g.setColour (onyx::white.withAlpha (0.12f * sel));
        g.drawRoundedRectangle (body.expanded (0.75f), 12.75f, 1.0f);
    }

    // Body.
    {
        const juce::ColourGradient bodyGradient (juce::Colour::fromRGB (24, 27, 33), body.getX(), body.getY(),
                                                 juce::Colour::fromRGB (17, 19, 23), body.getX(), body.getBottom(), false);
        g.setGradientFill (bodyGradient);
        g.fillRoundedRectangle (body, 12.0f);

        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (body, 12.0f);
        g.reduceClipRegion (clip);
        g.setColour (juce::Colours::white.withAlpha (0.06f + 0.025f * hover + 0.04f * sel));
        g.fillRect (body.withHeight (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.15f));
        g.fillRect (body.withTop (body.getBottom() - 1.0f));
    }

    // Border (dashed while it is waiting for a render).
    const auto hoverBorder = juce::Colour::fromRGB (58, 63, 72);
    const auto baseBorder = juce::Colour::fromRGB (34, 38, 44).interpolatedWith (hoverBorder, hover);
    const auto borderColour = baseBorder.interpolatedWith (onyx::white.withAlpha (0.60f), sel);

    if (dashed)
        onyx::drawDashedRoundedRect (g, body.reduced (0.5f), 12.0f, borderColour, 1.0f, 4.0f, 3.0f);
    else
    {
        g.setColour (borderColour);
        g.drawRoundedRectangle (body.reduced (0.5f), 12.0f, 1.0f);
    }

    const float cy = body.getCentreY();

    // Arrow disc.
    const juce::Rectangle<float> iconCircle (body.getX() + 13.0f, cy - 15.0f, 30.0f, 30.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (iconCircle.translated (0.0f, 5.0f).expanded (0.5f));
    {
        const juce::ColourGradient discGradient (juce::Colour::fromRGB (242, 244, 247), iconCircle.getX(), iconCircle.getY(),
                                                 juce::Colour::fromRGB (195, 201, 210), iconCircle.getX(), iconCircle.getBottom(), false);
        g.setGradientFill (discGradient);
        g.fillEllipse (iconCircle);
    }
    {
        const auto arrowBox = iconCircle.withSizeKeepingCentre (13.0f, 13.0f);
        g.setColour (juce::Colour::fromRGB (16, 18, 22));
        g.strokePath (onyx::scaledPath (onyx::arrowDownIconPath(), arrowBox, 14.0f),
                      juce::PathStrokeType (1.6f * arrowBox.getWidth() / 14.0f,
                                            juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded));
    }

    // Tag on the right (measured first so long titles can never run under it).
    const auto tagFont = onyx::uiFont (10.0f, true, 0.10f);
    const juce::String tagText = "WAV 24-BIT";
    const float tagTextW = onyx::textWidth (tagFont, tagText);
    const juce::Rectangle<float> tag (body.getRight() - 13.0f - (tagTextW + 18.0f), cy - 10.0f, tagTextW + 18.0f, 20.0f);

    // Title + sub-label, fitted to the space left of the tag while always
    // reserving room for the mini waveform strip beside them.
    const float textX = iconCircle.getRight() + 12.0f;
    const auto titleFont = onyx::uiFont (12.5f, true, 0.10f);
    const auto subFont = onyx::uiFont (9.5f, false, 0.08f);
    constexpr float minWaveW = 104.0f;
    const float maxTextW = std::max (0.0f, tag.getX() - 12.0f - textX - 12.0f - minWaveW);
    const float textW = std::min (maxTextW,
                                  std::max (onyx::textWidth (titleFont, title), onyx::textWidth (subFont, subtitle)));

    g.setColour (onyx::text);
    g.setFont (titleFont);
    g.drawText (onyx::ellipsize (titleFont, title, textW),
                juce::Rectangle<float> (textX, cy - 16.0f, textW, 16.0f),
                juce::Justification::centredLeft, false);

    g.setColour (onyx::muted);
    g.setFont (subFont);
    g.drawText (onyx::ellipsize (subFont, subtitle, textW),
                juce::Rectangle<float> (textX, cy + 2.0f, textW, 13.0f),
                juce::Justification::centredLeft, false);

    g.setColour (juce::Colour::fromRGB (42, 46, 53));
    g.drawRoundedRectangle (tag.reduced (0.5f), 9.0f, 1.0f);
    g.setColour (onyx::faint);
    g.setFont (tagFont);
    g.drawText (tagText, tag, juce::Justification::centred, false);

    // Mini waveform between the text and the tag.
    const float waveX = textX + textW + 12.0f;
    const juce::Rectangle<float> waveArea (waveX, cy - 11.0f, std::max (0.0f, tag.getX() - 12.0f - waveX), 22.0f);

    if (waveArea.getWidth() > 8.0f)
    {
        if (peaks.empty())
        {
            g.setColour (juce::Colour::fromRGB (36, 39, 45).withAlpha (0.7f));
            g.fillRect (waveArea.getX(), cy, waveArea.getWidth(), 1.0f);
        }
        else
        {
            onyx::fillWaveGradient (g, peaks, waveArea, 0.55f * juce::jlimit (0.0f, 1.0f, contentT), 0.90f);
        }

        if (! peaks.empty() && playheadAlpha > 0.001f && playheadShown >= 0.0f && playheadShown <= 1.0f)
        {
            const float x = waveArea.getX() + waveArea.getWidth() * playheadShown;
            const float pa = juce::jlimit (0.0f, 1.0f, playheadAlpha);
            g.setColour (onyx::white.withAlpha (0.12f * pa));
            g.fillRect (x - 3.0f, waveArea.getY(), 6.0f, waveArea.getHeight());
            g.setColour (onyx::white.withAlpha (0.92f * pa));
            g.fillRect (x - 0.5f, waveArea.getY(), 1.0f, waveArea.getHeight());
        }
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawRoundedRectangle (bounds.reduced (4.0f).reduced (1.5f), 12.0f, 2.0f);
    }
}

//==============================================================================
// Variation tile
//==============================================================================
VortexResultTile::VortexResultTile()
{
    setWantsKeyboardFocus (true);
    setTitle ("Loop variation");
    setDescription ("Audition this variation with Enter or Space. Press E to reveal this variation WAV in your file manager.");
    setTooltip ("Variation: click to audition or pause, drag into FL Studio, press E to reveal the WAV.");
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void VortexResultTile::setContent (const juce::String& newTitle,
                                   const juce::String& newSubtitle,
                                   std::vector<float> newPeaks)
{
    const bool peaksChanged = peaks != newPeaks;
    title = newTitle;
    subtitle = newSubtitle;
    peaks = std::move (newPeaks);
    playhead = -1.0f;
    setTitle (newTitle);
    setDescription (newSubtitle + ". Enter or Space auditions; E reveals the WAV in your file manager.");
    setTooltip (newTitle + ": click to audition or pause, drag into FL Studio, press E to reveal the WAV.");
    notifyAccessibleTitleChanged (*this);

    if (isShowing())
    {
        if (peaksChanged)
            contentT = 0.0f;

        startAnimating();
    }
    else
    {
        contentT = 1.0f;
        playheadShown = -1.0f;
        playheadAlpha = 0.0f;
    }

    repaint();
}

void VortexResultTile::setSelected (bool shouldBeSelected)
{
    if (selected == shouldBeSelected)
        return;

    selected = shouldBeSelected;
    startAnimating();
}

void VortexResultTile::setPlayhead (float phase)
{
    if (phase == playhead)
        return;

    if (phase >= 0.0f && playhead >= 0.0f && std::abs (phase - playhead) < 0.0015f)
        return;

    playhead = phase;

    if (! isShowing())
    {
        const bool valid = phase >= 0.0f && phase <= 1.0f;
        playheadShown = valid ? phase : -1.0f;
        playheadAlpha = valid ? 1.0f : 0.0f;
        repaint();
        return;
    }

    startAnimating();
}

void VortexResultTile::setDimmed (bool shouldDim)
{
    if (dimmed == shouldDim)
        return;

    dimmed = shouldDim;
    startAnimating();
    repaint();
}

void VortexResultTile::setInteractive (bool shouldBeInteractive)
{
    setEnabled (shouldBeInteractive);
    if (interactive == shouldBeInteractive)
        return;

    interactive = shouldBeInteractive;

    if (! interactive)
    {
        hovered = false;
        pressed = false;
        dragStarted = false;
    }

    setMouseCursor (interactive ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    startAnimating();
    repaint();
}

void VortexResultTile::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexResultTile::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const float hoverTarget = (interactive && hovered) ? 1.0f : 0.0f;
    const float selectedTarget = selected ? 1.0f : 0.0f;
    const float dimTarget = dimmed ? 1.0f : 0.0f;
    const bool validPlayhead = playhead >= 0.0f && playhead <= 1.0f;
    const float playheadAlphaTarget = validPlayhead ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldSelected = selectedT;
    const float oldDim = dimT;
    const float oldPlayheadX = playheadShown;
    const float oldPlayheadAlpha = playheadAlpha;
    const float oldContent = contentT;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.085f);
    onyx::easeTowards (selectedT, selectedTarget, dt, 0.10f);
    onyx::easeTowards (dimT, dimTarget, dt, 0.10f);
    onyx::easeTowards (playheadAlpha, playheadAlphaTarget, dt, 0.07f);
    onyx::easeTowards (contentT, 1.0f, dt, 0.075f);

    if (validPlayhead)
    {
        if (playheadShown < 0.0f)
            playheadShown = playhead;

        onyx::easeTowards (playheadShown, playhead, dt, 0.035f, 0.0004f);
    }

    if (hoverT == hoverTarget && selectedT == selectedTarget && dimT == dimTarget
        && playheadAlpha == playheadAlphaTarget && contentT == 1.0f
        && (! validPlayhead || playheadShown == playhead))
        stopTimer();

    if (hoverT != oldHover || selectedT != oldSelected || dimT != oldDim
        || playheadShown != oldPlayheadX || playheadAlpha != oldPlayheadAlpha || contentT != oldContent)
        repaint();
}

void VortexResultTile::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;
    startAnimating();
}

void VortexResultTile::mouseExit (const juce::MouseEvent&)
{
    hovered = false;
    startAnimating();
}

void VortexResultTile::mouseDown (const juce::MouseEvent& e)
{
    if (interactive && e.getNumberOfClicks() == 1)
    {
        pressed = true;
        dragStarted = false;
        startAnimating();
    }
}

void VortexResultTile::mouseDrag (const juce::MouseEvent& e)
{
    if (! interactive || ! pressed || dragStarted)
        return;

    if (e.getDistanceFromDragStart() < 3)
        return;

    dragStarted = true;
    pressed = false;
    repaint();

    if (onDragStart != nullptr)
        onDragStart();

    // An external drag can swallow mouse exit/up events; reconcile the hover
    // and pressed visuals with the real pointer position when it returns.
    dragStarted = false;
    pressed = false;
    hovered = interactive && isMouseOver (true);
    startAnimating();
    repaint();
}

void VortexResultTile::mouseUp (const juce::MouseEvent& e)
{
    const bool fire = pressed && ! dragStarted && interactive && getLocalBounds().contains (e.getPosition());
    pressed = false;
    dragStarted = false;

    if (fire && onClick != nullptr)
        onClick();
}

bool VortexResultTile::keyPressed (const juce::KeyPress& key)
{
    if (! interactive) return false;
    if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
    {
        if (onClick != nullptr) onClick();
        return true;
    }
    if (key.getTextCharacter() == 'e' || key.getTextCharacter() == 'E')
    {
        if (onKeyboardExport != nullptr) onKeyboardExport();
        return true;
    }
    return false;
}

std::unique_ptr<juce::AccessibilityHandler> VortexResultTile::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button, [this]
    {
        if (interactive && onClick != nullptr) onClick();
    });
}

void VortexResultTile::focusGained (juce::Component::FocusChangeType cause)
{
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexResultTile::focusLost (juce::Component::FocusChangeType)
{
    keyboardFocusVisible = false;
    repaint();
}


void VortexResultTile::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = interactive ? hoverT : 0.0f;
    const float sel = selectedT;
    const float dim = juce::jlimit (0.0f, 1.0f, dimT);
    const float tileOpacity = 1.0f - 0.58f * dim;
    const bool fade = tileOpacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (tileOpacity);

    // Leave a 4px paint margin so the hover lift and selected halo are not
    // clipped by the tile component bounds.
    const auto body = bounds.reduced (4.0f).translated (0.0f, -2.0f * hover);

    // Selected halo + ring.
    if (sel > 0.001f)
    {
        g.setColour (onyx::white.withAlpha (0.018f * sel));
        g.fillRoundedRectangle (body.expanded (3.5f), 15.5f);
        g.setColour (onyx::white.withAlpha (0.026f * sel));
        g.fillRoundedRectangle (body.expanded (1.8f), 13.8f);
        g.setColour (onyx::white.withAlpha (0.14f * sel));
        g.drawRoundedRectangle (body.expanded (0.5f), 12.5f, 1.0f);
    }

    // Body (165deg charcoal gradient).
    {
        const juce::ColourGradient bodyGradient (juce::Colour::fromRGB (23, 26, 32), body.getX(), body.getY(),
                                                 juce::Colour::fromRGB (16, 18, 22),
                                                 body.getX() + body.getWidth() * 0.26f, body.getBottom(), false);
        g.setGradientFill (bodyGradient);
        g.fillRoundedRectangle (body, 12.0f);

        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (body, 12.0f);
        g.reduceClipRegion (clip);
        g.setColour (juce::Colours::white.withAlpha (0.055f + 0.02f * hover + 0.04f * sel));
        g.fillRect (body.withHeight (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.14f));
        g.fillRect (body.withTop (body.getBottom() - 1.0f));
    }

    // Border.
    const auto baseBorder = juce::Colour::fromRGB (34, 38, 45).interpolatedWith (juce::Colour::fromRGB (54, 60, 70), hover);
    g.setColour (baseBorder.interpolatedWith (onyx::white.withAlpha (0.78f), sel));
    g.drawRoundedRectangle (body.reduced (0.5f), 12.0f, 1.0f);

    // Title + subtitle.
    const float innerX = body.getX() + 11.0f;
    const float innerW = body.getWidth() - 22.0f;

    g.setColour (onyx::text);
    g.setFont (onyx::uiFont (12.0f, true, 0.04f));
    g.drawText (title, juce::Rectangle<float> (innerX, body.getY() + 8.0f, innerW - 18.0f, 16.0f),
                juce::Justification::centredLeft, true);

    g.setColour (onyx::muted);
    g.setFont (onyx::uiFont (10.0f, false, 0.08f));
    g.drawText (subtitle.toUpperCase(), juce::Rectangle<float> (innerX, body.getY() + 24.0f, innerW - 18.0f, 12.0f),
                juce::Justification::centredLeft, true);

    // Drag grip: 2 x 3 dots, top-right.
    {
        const float gx = body.getRight() - 11.0f - 6.0f;
        const float gy = body.getY() + 11.0f;
        g.setColour (onyx::faint.withAlpha (0.45f));

        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 3; ++row)
                g.fillEllipse (gx + static_cast<float> (col) * 4.0f, gy + static_cast<float> (row) * 4.0f, 2.0f, 2.0f);
    }

    // Waveform strip (bottom, 26px high).
    const juce::Rectangle<float> waveArea (innerX, body.getBottom() - 8.0f - 26.0f, innerW, 26.0f);
    const float content = juce::jlimit (0.0f, 1.0f, contentT);

    if (peaks.empty())
    {
        g.setColour (juce::Colour::fromRGB (36, 39, 45).withAlpha (0.7f * content));
        g.fillRect (waveArea.getX(), waveArea.getCentreY(), waveArea.getWidth(), 1.0f);
    }
    else
    {
        onyx::fillWaveGradient (g, peaks, waveArea, content, 0.94f);
    }

    // Playhead for the tile being auditioned.
    if (playheadAlpha > 0.001f && playheadShown >= 0.0f && playheadShown <= 1.0f)
    {
        const float x = waveArea.getX() + waveArea.getWidth() * playheadShown;
        const float pa = juce::jlimit (0.0f, 1.0f, playheadAlpha);
        g.setColour (onyx::white.withAlpha (0.12f * pa));
        g.fillRect (x - 3.0f, waveArea.getY(), 6.0f, waveArea.getHeight());
        g.setColour (onyx::white.withAlpha (0.92f * pa));
        g.fillRect (x - 0.5f, waveArea.getY(), 1.0f, waveArea.getHeight());
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawRoundedRectangle (bounds.reduced (4.0f).reduced (1.5f), 12.0f, 2.0f);
    }
}


//==============================================================================
// Chop tile
//==============================================================================
VortexChopTile::VortexChopTile()
{
    setWantsKeyboardFocus (true);
    setTitle ("Chop");
    setDescription ("Drag onto a slot to place this chop there. Right-click, or press Enter, for Reverse, Pitch, Repeat, Mute, Duplicate, Clear or Reset.");
    setTooltip ("Chop: drag onto a slot to place it there, right-click for Reverse, Pitch, Repeat, Mute, Duplicate, Clear or Reset.");
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void VortexChopTile::setContent (int newNumber,
                                 int newSourceSlice,
                                 const juce::String& newDetail,
                                 std::vector<float> newPeaks,
                                 bool newMuted,
                                 juce::String newTail)
{
    const auto newTitle = "Chop " + juce::String (newNumber).paddedLeft ('0', 2);

    if (! fxCard && number == newNumber && sourceSlice == newSourceSlice && detail == newDetail
        && peaks == newPeaks && muted == newMuted && tailText == newTail)
        return;

    number = newNumber;
    sourceSlice = newSourceSlice;
    tailText = std::move (newTail);
    detail = newDetail;
    fxCard = false;
    peaks = std::move (newPeaks);
    muted = newMuted;
    setMouseCursor (interactive ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);

    setTitle (newTitle);
    setDescription (newTitle + ": " + detail + ". Drag onto a slot to place it there; right-click for Reverse, Pitch, Repeat, Mute, Duplicate, Clear or Reset.");
    setTooltip (newTitle + ": drag onto a slot to place it there, right-click for Reverse, Pitch, Repeat, Mute, Duplicate, Clear or Reset.");
    notifyAccessibleTitleChanged (*this);

    if (isShowing())
    {
        contentT = 0.0f;
        startAnimating();
    }
    else
    {
        contentT = 1.0f;
    }

    repaint();
}

void VortexChopTile::setFxSlot (int newNumber,
                                const juce::String& effectName,
                                const juce::String& modeName,
                                int newAmount,
                                int newTone,
                                bool active,
                                bool previewing)
{
    newAmount = juce::jlimit (0, 100, newAmount);
    newTone = juce::jlimit (0, 100, newTone);
    const auto newTitle = "FX " + juce::String (newNumber).paddedLeft ('0', 2);

    if (fxCard && number == newNumber && fxEffect == effectName && fxMode == modeName
        && fxAmount == newAmount && fxTone == newTone && fxEnabled == active
        && fxDragging == previewing)
        return;

    number = newNumber;
    fxCard = true;
    fxEffect = effectName;
    fxMode = modeName;
    fxAmount = newAmount;
    fxTone = newTone;
    fxEnabled = active;
    fxDragging = previewing;
    peaks.clear();
    muted = false;
    sourceSlice = vortex::chops::kEmptySlice;
    tailText.clear();
    detail.clear();

    const auto amountText = juce::String (newAmount) + "%";
    const auto stateText = active ? juce::String ("On") : juce::String ("Off");
    const auto dot = onyx::midDot();
    setTitle (newTitle + " " + effectName);
    setDescription (newTitle + ": " + effectName + " " + modeName + ", amount " + amountText
                    + ", tone " + juce::String (newTone) + "%, " + stateText
                    + ". Click to toggle, drag or roll the wheel to change amount, right-click for all controls.");
    setTooltip (newTitle + " " + dot + " " + effectName + " " + dot + " " + modeName + " " + dot + " "
                + amountText + " " + dot + " Tone " + juce::String (newTone) + "% "
                + dot + " " + stateText
                + ". Click to toggle, drag or roll the wheel to change amount, right-click for all controls.");
    notifyAccessibleTitleChanged (*this);

    if (interactive)
        setMouseCursor (juce::MouseCursor::PointingHandCursor);

    if (isShowing() && contentT < 1.0f)
        startAnimating();
    else
        contentT = 1.0f;

    repaint();
}

void VortexChopTile::setDragState (bool isDragSource, bool isDropTarget)
{
    if (dragSource == isDragSource && dropTarget == isDropTarget)
        return;

    dragSource = isDragSource;
    dropTarget = isDropTarget;
    startAnimating();
    repaint();
}

void VortexChopTile::setInteractive (bool shouldBeInteractive)
{
    setEnabled (shouldBeInteractive);
    if (interactive == shouldBeInteractive)
        return;

    interactive = shouldBeInteractive;

    if (! interactive)
    {
        hovered = false;
        pressed = false;
        dragging = false;
    }

    setMouseCursor (interactive ? (fxCard ? juce::MouseCursor::PointingHandCursor
                                           : juce::MouseCursor::DraggingHandCursor)
                                : juce::MouseCursor::NormalCursor);
    startAnimating();
    repaint();
}

void VortexChopTile::setDimmed (bool shouldDim)
{
    if (dimmed == shouldDim)
        return;

    dimmed = shouldDim;
    startAnimating();
    repaint();
}

void VortexChopTile::setHomeBounds (juce::Rectangle<int> newHomeBounds)
{
    homeBounds = newHomeBounds;
    swapT = 1.0f;
    swapOffsetFrom = {};
    setBounds (homeBounds);
}

void VortexChopTile::animateSwapFrom (juce::Point<int> offset, float durationSeconds)
{
    swapOffsetFrom = offset.toFloat();
    swapDuration = std::max (0.05f, durationSeconds);
    swapT = 0.0f;
    flashT = 1.0f;
    setBounds (homeBounds.translated (offset.x, offset.y));
    startAnimating();
}

void VortexChopTile::startAnimating()
{
    if (! isTimerRunning())
    {
        lastTickMs = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }
}

void VortexChopTile::timerCallback()
{
    const float dt = onyx::tickSeconds (lastTickMs);
    const float hoverTarget = (interactive && hovered) ? 1.0f : 0.0f;
    const float pressTarget = (interactive && pressed) ? 1.0f : 0.0f;
    const float dimTarget = dimmed ? 1.0f : 0.0f;
    const float dragTarget = (dragSource || dropTarget) ? 1.0f : 0.0f;
    const float oldHover = hoverT;
    const float oldPress = pressT;
    const float oldDim = dimT;
    const float oldDrag = dragT;
    const float oldSwap = swapT;
    const float oldFlash = flashT;
    const float oldContent = contentT;

    onyx::easeTowards (hoverT, hoverTarget, dt, 0.085f);
    onyx::easeTowards (pressT, pressTarget, dt, 0.045f);
    onyx::easeTowards (dimT, dimTarget, dt, 0.10f);
    onyx::easeTowards (dragT, dragTarget, dt, 0.07f);
    onyx::easeTowards (contentT, 1.0f, dt, 0.075f);

    if (swapT < 1.0f)
    {
        swapT = std::min (1.0f, swapT + dt / swapDuration);
        const float remaining = 1.0f - onyx::smoothStep (swapT);
        const auto offset = swapOffsetFrom * remaining;
        const auto target = swapT >= 1.0f
                                ? homeBounds
                                : homeBounds.translated (juce::roundToInt (offset.x),
                                                         juce::roundToInt (offset.y));

        if (getBounds() != target)
            setBounds (target);

        if (swapT >= 1.0f)
            swapOffsetFrom = {};
    }

    if (flashT > 0.0f)
        onyx::easeTowards (flashT, 0.0f, dt, 0.18f, 0.002f);

    if (hoverT == hoverTarget && pressT == pressTarget && dimT == dimTarget
        && dragT == dragTarget && swapT >= 1.0f && flashT == 0.0f && contentT == 1.0f)
        stopTimer();

    if (hoverT != oldHover || pressT != oldPress || dimT != oldDim || dragT != oldDrag
        || swapT != oldSwap || flashT != oldFlash || contentT != oldContent)
        repaint();
}

void VortexChopTile::mouseEnter (const juce::MouseEvent&)
{
    hovered = true;
    startAnimating();
}

void VortexChopTile::mouseExit (const juce::MouseEvent&)
{
    hovered = false;
    startAnimating();
}

void VortexChopTile::mouseDown (const juce::MouseEvent& e)
{
    if (! interactive)
        return;

    if (e.mods.isPopupMenu())
    {
        pressed = false;
        dragging = false;
        if (onContextMenu != nullptr)
            onContextMenu (e.getScreenPosition());
        return;
    }

    if (e.mods.isLeftButtonDown() && e.getNumberOfClicks() == 1)
    {
        grabKeyboardFocus();
        keyboardFocusVisible = false;
        pressed = true;
        dragging = false;
        startAnimating();
    }
}

void VortexChopTile::mouseDrag (const juce::MouseEvent& e)
{
    if (! interactive || ! pressed)
        return;

    if (! dragging)
    {
        if (e.getDistanceFromDragStart() < 4)
            return;

        dragging = true;
        pressed = false;

        if (onDragStart != nullptr)
            onDragStart (e.getScreenPosition());
    }

    if (onDragMove != nullptr)
        onDragMove (e.getScreenPosition());
}

void VortexChopTile::mouseUp (const juce::MouseEvent& e)
{
    if (! interactive)
        return;

    if (dragging)
    {
        dragging = false;
        pressed = false;
        if (onDragEnd != nullptr)
            onDragEnd (e.getScreenPosition());
    }
    else
    {
        const bool wasPressed = pressed;
        pressed = false;

        if (wasPressed && e.mods.isLeftButtonDown() && onClick != nullptr)
            onClick();
    }

    startAnimating();
}

void VortexChopTile::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& details)
{
    if (! interactive || onScroll == nullptr)
        return;

    if (details.deltaY < 0.0f)
        onScroll (1);
    else if (details.deltaY > 0.0f)
        onScroll (-1);
}

bool VortexChopTile::keyPressed (const juce::KeyPress& key)
{
    if (! interactive)
        return false;

    if (key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey)
    {
        if (onContextMenu != nullptr)
            onContextMenu (localPointToGlobal (getLocalBounds().getCentre()));

        return true;
    }

    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        if (onScroll != nullptr)
            onScroll (key == juce::KeyPress::rightKey ? 1 : -1);

        return true;
    }

    return false;
}

std::unique_ptr<juce::AccessibilityHandler> VortexChopTile::createAccessibilityHandler()
{
    return makePressHandler (*this, juce::AccessibilityRole::button, [this]
    {
        if (interactive && onContextMenu != nullptr)
            onContextMenu (localPointToGlobal (getLocalBounds().getCentre()));
    });
}

void VortexChopTile::focusGained (juce::Component::FocusChangeType cause)
{
    keyboardFocusVisible = showsFocusRing (cause);
    repaint();
}

void VortexChopTile::focusLost (juce::Component::FocusChangeType)
{
    keyboardFocusVisible = false;
    repaint();
}

void VortexChopTile::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float hover = interactive ? hoverT : 0.0f;
    const float press = interactive ? pressT : 0.0f;
    const float dim = juce::jlimit (0.0f, 1.0f, dimT);
    const float drag = juce::jlimit (0.0f, 1.0f, dragT);
    const float flash = juce::jlimit (0.0f, 1.0f, flashT);
    const float opacity = (1.0f - 0.58f * dim) * (dragSource ? 1.0f - 0.42f * drag : 1.0f);
    const bool fade = opacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (opacity);

    // 4px paint margin keeps hover lift, drop halo and swap flash inside the
    // component bounds.
    const auto body = bounds.reduced (4.0f).translated (0.0f, -1.5f * hover + 0.8f * press);
    const float content = juce::jlimit (0.0f, 1.0f, contentT);

    if (dropTarget || hover > 0.001f || flash > 0.001f)
    {
        if (dropTarget)
        {
            g.setColour (onyx::white.withAlpha (0.035f * drag));
            g.fillRoundedRectangle (body.expanded (3.0f), 12.0f);
        }

        if (flash > 0.001f)
        {
            g.setColour (onyx::white.withAlpha (0.16f * flash));
            g.fillRoundedRectangle (body.expanded (1.0f + 2.0f * flash), 10.0f + 2.0f * flash);
        }

        g.setColour (onyx::white.withAlpha (dropTarget ? 0.20f * drag : std::max (0.05f * hover, 0.55f * flash)));
        g.drawRoundedRectangle (body.expanded (0.75f), 9.0f, dropTarget ? 1.3f : 1.0f);
    }

    // Tile plate.
    {
        juce::ColourGradient bodyGradient (juce::Colour::fromRGB (23, 25, 30), body.getX(), body.getY(),
                                           juce::Colour::fromRGB (11, 12, 15), body.getX(), body.getBottom(), false);
        g.setGradientFill (bodyGradient);
        g.fillRoundedRectangle (body, 8.0f);

        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (body, 8.0f);
        g.reduceClipRegion (clip);
        g.setColour (onyx::white.withAlpha (0.05f + 0.025f * hover));
        g.fillRect (body.withHeight (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        g.fillRect (body.withTop (body.getBottom() - 1.0f));
    }

    const auto border = onyx::line.interpolatedWith (onyx::muted, 0.55f * hover)
                            .interpolatedWith (onyx::white.withAlpha (0.88f), dropTarget ? drag : 0.0f);
    g.setColour (border);
    g.drawRoundedRectangle (body.reduced (0.5f), 8.0f, dropTarget ? 1.4f : 1.0f);

    if (fxCard)
    {
        // ---- RevChop-style effect card ----
        const float innerX = body.getX() + 7.0f;
        const float innerW = std::max (10.0f, body.getWidth() - 14.0f);
        const bool on = fxEnabled;
        const bool previewing = fxDragging;
        const auto accent = onyx::silver.interpolatedWith (onyx::white, previewing ? 0.55f : 0.15f + 0.25f * hover);

        if (previewing)
        {
            g.setColour (onyx::silver.withAlpha (0.75f));
            g.drawRoundedRectangle (body.reduced (1.0f), 7.5f, 1.3f);
        }

        // Header: power icon, effect name, drag dots.
        {
            const float px = innerX + 5.0f;
            const float py = body.getY() + 11.0f;
            juce::Path ring;
            ring.addCentredArc (px, py, 4.2f, 4.2f, 0.0f, juce::degreesToRadians (-62.0f), juce::degreesToRadians (242.0f), true);
            g.setColour (on ? accent : onyx::ghost);
            g.strokePath (ring, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (on ? accent : onyx::ghost);
            g.drawLine (px, py - 6.4f, px, py - 1.6f, 1.4f);

            const float nameX = innerX + 13.0f;
            const float nameW = std::max (0.0f, innerW - 13.0f - 10.0f);
            const auto nameFont = onyx::uiFont (8.4f, true, 0.04f);
            g.setColour (on ? onyx::text : onyx::muted);
            g.setFont (nameFont);
            g.drawText (onyx::ellipsize (nameFont, fxEffect.toUpperCase(), nameW),
                        juce::Rectangle<float> (nameX, body.getY() + 4.0f, nameW, 14.0f),
                        juce::Justification::centredLeft, false);

            g.setColour (onyx::faint.withAlpha (0.55f));

            for (int col = 0; col < 2; ++col)
                for (int row = 0; row < 3; ++row)
                    g.fillEllipse (innerX + innerW - 7.0f + static_cast<float> (col) * 3.4f,
                                   body.getY() + 7.0f + static_cast<float> (row) * 3.4f, 1.7f, 1.7f);
        }

        // Display well with a stylised effect curve.
        {
            const juce::Rectangle<float> well (innerX, body.getY() + 24.0f, innerW, 92.0f);
            g.setColour (onyx::well);
            g.fillRoundedRectangle (well, 6.0f);
            g.setColour (onyx::lineSoft);
            g.drawRoundedRectangle (well.reduced (0.5f), 5.5f, 1.0f);

            juce::Graphics::ScopedSaveState state (g);
            juce::Path clip;
            clip.addRoundedRectangle (well, 6.0f);
            g.reduceClipRegion (clip);

            const float cy = well.getCentreY();
            juce::Path wave;
            const float phase = static_cast<float> (number) * 0.9f + static_cast<float> (fxAmount) * 0.03f;
            constexpr int steps = 36;

            for (int i = 0; i <= steps; ++i)
            {
                const float u = static_cast<float> (i) / static_cast<float> (steps);
                const float x = well.getX() + 8.0f + (well.getWidth() - 16.0f) * u;
                const float env = 0.35f + 0.65f * std::sin (u * 3.14159265f);
                const float shape = std::sin ((u * 6.0f + phase) * 3.14159265f)
                                    + 0.35f * std::sin ((u * 14.0f + phase * 0.5f) * 3.14159265f);
                const float y = cy - juce::jlimit (-1.0f, 1.0f, shape * env) * well.getHeight() * 0.28f;

                if (i == 0)
                    wave.startNewSubPath (x, y);
                else
                    wave.lineTo (x, y);
            }

            g.setColour ((on ? accent : onyx::ghost).withAlpha (previewing ? 1.0f : 0.86f));
            g.strokePath (wave, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour (onyx::line.withAlpha (0.7f));
            g.fillRect (well.getX() + 8.0f, cy - 0.5f, well.getWidth() - 16.0f, 1.0f);
        }

        // MIX label and value.
        const auto valueFont = onyx::uiFont (8.4f, true, 0.04f);
        const auto valueText = on ? juce::String (fxAmount) + "%" : juce::String ("OFF");
        g.setColour (onyx::faint);
        g.setFont (onyx::uiFont (7.8f, true, 0.14f));
        g.drawText ("MIX", juce::Rectangle<float> (innerX, body.getY() + 121.0f, innerW * 0.5f, 11.0f),
                    juce::Justification::centredLeft, false);
        g.setColour (on ? onyx::text : onyx::muted);
        g.setFont (valueFont);
        g.drawText (valueText, juce::Rectangle<float> (innerX, body.getY() + 121.0f, innerW, 11.0f),
                    juce::Justification::centredRight, false);

        // Amount pill.
        {
            const juce::Rectangle<float> pill (innerX, body.getY() + 135.0f, innerW, 18.0f);
            g.setColour (onyx::bg0.withAlpha (0.9f));
            g.fillRoundedRectangle (pill, 5.0f);
            g.setColour (on ? onyx::silver.withAlpha (0.88f) : onyx::line);
            g.drawRoundedRectangle (pill.reduced (0.5f), 4.5f, 1.0f);

            if (on && fxAmount > 0)
            {
                g.setColour (onyx::silver.withAlpha (0.18f));
                g.fillRoundedRectangle (pill.reduced (1.5f).withWidth (std::max (3.0f, (pill.getWidth() - 3.0f) * static_cast<float> (fxAmount) / 100.0f)), 4.0f);
            }

            g.setColour (on ? onyx::silver : onyx::ghost);
            g.setFont (onyx::uiFont (8.6f, true, 0.04f));
            g.drawText (valueText, pill, juce::Justification::centred, false);

            const float cy2 = pill.getCentreY();
            juce::Path left, right;
            left.startNewSubPath (pill.getX() + 8.0f, cy2 - 2.6f);
            left.lineTo (pill.getX() + 5.4f, cy2);
            left.lineTo (pill.getX() + 8.0f, cy2 + 2.6f);
            right.startNewSubPath (pill.getRight() - 8.0f, cy2 - 2.6f);
            right.lineTo (pill.getRight() - 5.4f, cy2);
            right.lineTo (pill.getRight() - 8.0f, cy2 + 2.6f);
            g.setColour ((on ? onyx::silver : onyx::ghost).withAlpha (0.8f));
            g.strokePath (left, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.strokePath (right, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Mode pill.
        {
            const juce::Rectangle<float> pill (innerX, body.getY() + 158.0f, innerW, 18.0f);
            g.setColour (onyx::bg0.withAlpha (0.9f));
            g.fillRoundedRectangle (pill, 5.0f);
            g.setColour (on ? onyx::silver.withAlpha (0.80f) : onyx::line);
            g.drawRoundedRectangle (pill.reduced (0.5f), 4.5f, 1.0f);

            const auto modeText = onyx::ellipsize (onyx::uiFont (8.2f, true, 0.05f),
                                                   fxMode.toUpperCase(), std::max (4.0f, pill.getWidth() - 24.0f));
            g.setColour (on ? onyx::silver : onyx::ghost);
            g.setFont (onyx::uiFont (8.2f, true, 0.05f));
            g.drawText (modeText, pill, juce::Justification::centred, false);

            const float cy2 = pill.getCentreY();
            juce::Path left, right;
            left.startNewSubPath (pill.getX() + 8.0f, cy2 - 2.6f);
            left.lineTo (pill.getX() + 5.4f, cy2);
            left.lineTo (pill.getX() + 8.0f, cy2 + 2.6f);
            right.startNewSubPath (pill.getRight() - 8.0f, cy2 - 2.6f);
            right.lineTo (pill.getRight() - 5.4f, cy2);
            right.lineTo (pill.getRight() - 8.0f, cy2 + 2.6f);
            g.setColour ((on ? onyx::silver : onyx::ghost).withAlpha (0.8f));
            g.strokePath (left, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.strokePath (right, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // Two small parameter knobs (amount + tone) at the bottom of the card.
        {
            const float knobY = body.getBottom() - 62.0f;
            constexpr float r = 14.0f;
            const float centres[2] = { innerX + innerW * 0.28f, innerX + innerW * 0.72f };
            const float values01[2] = { on ? static_cast<float> (fxAmount) / 100.0f : 0.0f,
                                        static_cast<float> (fxTone) / 100.0f };
            const char* const captions[2] = { "MIX", "TONE" };

            for (int k = 0; k < 2; ++k)
            {
                const float kx = centres[k];
                const float ky = knobY;
                constexpr float start = -135.0f;
                constexpr float sweep = 270.0f;

                juce::Path track;
                track.addCentredArc (kx, ky, r + 2.0f, r + 2.0f, 0.0f,
                                     juce::degreesToRadians (start), juce::degreesToRadians (start + sweep), true);
                g.setColour (onyx::line.withAlpha (0.95f));
                g.strokePath (track, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

                if (values01[k] > 0.001f)
                {
                    juce::Path fill;
                    fill.addCentredArc (kx, ky, r + 2.0f, r + 2.0f, 0.0f,
                                        juce::degreesToRadians (start),
                                        juce::degreesToRadians (start + sweep * values01[k]), true);
                    g.setColour (on ? accent : onyx::ghost);
                    g.strokePath (fill, juce::PathStrokeType (1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
                }

                juce::ColourGradient cap (juce::Colour::fromRGB (84, 91, 103).withAlpha (on ? 1.0f : 0.55f), kx - r * 0.4f, ky - r * 0.5f,
                                          juce::Colour::fromRGB (12, 14, 17), kx + r * 0.7f, ky + r * 0.8f, false);
                cap.addColour (0.55f, juce::Colour::fromRGB (30, 33, 39));
                g.setGradientFill (cap);
                g.fillEllipse (kx - r, ky - r, r * 2.0f, r * 2.0f);
                g.setColour (onyx::white.withAlpha (on ? 0.16f : 0.08f));
                g.drawEllipse (kx - r, ky - r, r * 2.0f, r * 2.0f, 0.8f);

                const float rotation = juce::degreesToRadians (start + sweep * values01[k]);
                const float dx = std::sin (rotation);
                const float dy = -std::cos (rotation);
                g.setColour (on ? onyx::white : onyx::muted);
                g.drawLine (kx + dx * r * 0.25f, ky + dy * r * 0.25f,
                            kx + dx * r * 0.78f, ky + dy * r * 0.78f, 1.6f);

                g.setColour (on ? onyx::text : onyx::muted);
                g.setFont (onyx::uiFont (7.6f, true, 0.12f));
                g.drawText (captions[k], juce::Rectangle<float> (kx - 26.0f, knobY + r + 6.0f, 52.0f, 11.0f),
                            juce::Justification::centred, false);
            }
        }

        if (fade)
            g.endTransparencyLayer();

        if (hasKeyboardFocus (true) && keyboardFocusVisible)
        {
            g.setColour (onyx::white.withAlpha (0.95f));
            g.drawRoundedRectangle (body.reduced (1.5f), 7.0f, 1.8f);
        }

        return;
    }

    // ---- Chop tile: RevChop-style tall card with big number and waveform ----
    const bool reversed = tailText == "REV";
    const auto numberText = juce::String (number);
    g.setColour ((muted ? onyx::muted : onyx::text).withAlpha (content));
    g.setFont (onyx::uiFont (14.0f, true, 0.06f));
    g.drawText (numberText, juce::Rectangle<float> (body.getX(), body.getY() + 7.0f, body.getWidth(), 18.0f),
                juce::Justification::centred, false);

    const float innerX = body.getX() + 7.0f;
    const float innerW = std::max (8.0f, body.getWidth() - 14.0f);
    const juce::Rectangle<float> waveArea (innerX, body.getY() + 30.0f, innerW,
                                           std::max (20.0f, body.getHeight() - 42.0f));

    if (peaks.empty())
    {
        const auto emptyArea = waveArea.withSizeKeepingCentre (waveArea.getWidth(),
                                                               std::min (waveArea.getHeight(), 56.0f));
        onyx::drawDashedRoundedRect (g, emptyArea, 6.0f, onyx::line.withAlpha (0.9f), 1.0f, 3.0f, 3.0f);

        if (muted || sourceSlice < 0)
        {
            g.setColour (onyx::ghost.withAlpha (0.85f * content));
            g.setFont (onyx::uiFont (7.6f, true, 0.14f));
            g.drawText (muted ? "MUTED" : "EMPTY", waveArea, juce::Justification::centred, false);
        }
    }
    else
    {
        const auto waveColourTop = reversed ? onyx::white : onyx::silver;
        const auto waveColourBottom = reversed ? onyx::silver : onyx::muted;
        const float waveOpacity = (muted ? 0.22f : 1.0f) * content;
        const auto path = onyx::waveAreaPath (peaks, waveArea, 0.96f);

        if (! path.isEmpty())
        {
            juce::ColourGradient gradient (waveColourTop.withAlpha (0.95f * waveOpacity), waveArea.getX(), waveArea.getY(),
                                           waveColourBottom.withAlpha (0.72f * waveOpacity), waveArea.getX(), waveArea.getBottom(), false);
            g.setGradientFill (gradient);
            g.fillPath (path);
        }
    }

    if (muted)
    {
        g.setColour (onyx::err.withAlpha (0.65f));
        g.drawLine (waveArea.getX(), waveArea.getCentreY(), waveArea.getRight(), waveArea.getCentreY(), 1.0f);
    }

    if (dropTarget)
    {
        g.setColour (juce::Colours::black.withAlpha (0.52f * drag));
        g.fillRoundedRectangle (body, 8.0f);

        const auto pill = body.withSizeKeepingCentre (juce::jmin (body.getWidth() - 8.0f, 58.0f), 18.0f);
        g.setColour (onyx::white.withAlpha (0.12f * drag));
        g.fillRoundedRectangle (pill, 9.0f);
        g.setColour (onyx::white.withAlpha (0.86f * drag));
        g.drawRoundedRectangle (pill.reduced (0.5f), 8.5f, 1.0f);
        g.setColour (onyx::white.withAlpha (0.92f * drag));
        g.setFont (onyx::uiFont (7.0f, true, 0.08f));
        g.drawText ("PLACE", pill, juce::Justification::centred, false);
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (onyx::white.withAlpha (0.95f));
        g.drawRoundedRectangle (body.reduced (1.5f), 7.0f, 1.8f);
    }
}
