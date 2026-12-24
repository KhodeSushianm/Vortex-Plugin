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

    const auto circle = body.reduced (0.5f).translated (0.0f, press * 1.1f);

    if (kind == Kind::Preview && play > 0.001f)
    {
        const float breath = 0.5f + 0.5f * std::sin (glowPhase);
        g.setColour (onyx::white.withAlpha ((0.055f + 0.035f * breath + 0.02f * hover) * play));
        g.fillEllipse (circle.expanded (3.5f + 1.5f * breath + 1.0f * hover));
        g.setColour (onyx::white.withAlpha ((0.03f + 0.015f * breath) * play));
        g.fillEllipse (circle.expanded (6.5f + 1.0f * breath));
    }

    // Soft drop shadow under the cap.
    g.setColour (juce::Colours::black.withAlpha (0.42f));
    g.fillEllipse (circle.translated (0.0f, 2.2f).expanded (0.6f));

    const auto top = juce::Colour::fromRGB (28, 31, 37).interpolatedWith (juce::Colour::fromRGB (37, 41, 48), hover);
    const auto bottom = juce::Colour::fromRGB (16, 18, 22).interpolatedWith (juce::Colour::fromRGB (21, 23, 28), hover);

    onyx::fillRoundedGradient (g, circle, circle.getWidth() * 0.5f, top, bottom);

    // Subtle top glass highlight.
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (circle);
        g.reduceClipRegion (clip);
        const juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.10f + 0.05f * hover), circle.getX(), circle.getY(),
                                          juce::Colours::white.withAlpha (0.0f), circle.getX(), circle.getCentreY(), false);
        g.setGradientFill (sheen);
        g.fillRect (circle.withHeight (circle.getHeight() * 0.55f));
    }

    auto border = onyx::line.interpolatedWith (juce::Colour::fromRGB (70, 77, 88), hover);

    if (kind == Kind::Preview && play > 0.001f)
        border = border.interpolatedWith (onyx::white.withAlpha (0.52f + 0.16f * (0.5f + 0.5f * std::sin (glowPhase))), play);

    g.setColour (border);
    g.drawEllipse (circle.reduced (0.5f), 1.0f);

    const auto iconColour = onyx::text.withAlpha (enabled ? (0.90f + 0.10f * hover) : 0.90f);

    if (kind == Kind::Preview)
    {
        const auto iconBox = circle.withSizeKeepingCentre (12.0f, 12.0f);

        if (play < 0.999f)
        {
            const float scale = 0.86f + 0.14f * (1.0f - play);
            const auto triangleBox = iconBox.withSizeKeepingCentre (iconBox.getWidth() * scale,
                                                                   iconBox.getHeight() * scale);
            juce::Path triangle;
            triangle.startNewSubPath (triangleBox.getX() + 2.0f, triangleBox.getY() + 0.6f);
            triangle.lineTo (triangleBox.getRight() - 0.4f, triangleBox.getCentreY());
            triangle.lineTo (triangleBox.getX() + 2.0f, triangleBox.getBottom() - 0.6f);
            triangle.closeSubPath();
            g.setColour (iconColour.withAlpha (iconColour.getFloatAlpha() * (1.0f - play)));
            g.fillPath (triangle);
        }

        if (play > 0.001f)
        {
            const float barW = iconBox.getWidth() * 0.21f * (0.86f + 0.14f * play);
            const float gapCenter = iconBox.getCentreX();
            g.setColour (iconColour.withAlpha (iconColour.getFloatAlpha() * play));
            g.fillRoundedRectangle (gapCenter - 3.0f - barW * 0.5f, iconBox.getY(), barW, iconBox.getHeight(), 0.7f);
            g.fillRoundedRectangle (gapCenter + 3.0f - barW * 0.5f, iconBox.getY(), barW, iconBox.getHeight(), 0.7f);
        }
    }
    else
    {
        const auto iconBox = circle.withSizeKeepingCentre (11.0f, 11.0f);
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
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawEllipse (circle.expanded (2.25f), 2.0f);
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
    const auto body = layout.translated (0.0f, press * (segment ? 0.5f : 1.0f));
    const float corner = (pill || segment) ? body.getHeight() * 0.5f : 8.0f;

    if (segment)
    {
        // Segment inside a shared track: calm, flat and part of the panel
        // rather than a floating button with its own shadow.
        if (sel > 0.001f)
        {
            g.setColour (juce::Colours::black.withAlpha (0.30f));
            g.fillRoundedRectangle (body.translated (0.0f, 1.2f).expanded (0.5f), corner);

            const auto segTop = juce::Colour::fromRGB (31, 35, 42)
                                    .interpolatedWith (juce::Colour::fromRGB (38, 43, 51), hover);
            const auto segBottom = juce::Colour::fromRGB (20, 22, 27)
                                       .interpolatedWith (juce::Colour::fromRGB (25, 28, 34), hover);
            onyx::fillRoundedGradient (g, body, corner, segTop, segBottom);

            {
                juce::Graphics::ScopedSaveState state (g);
                juce::Path clip;
                clip.addRoundedRectangle (body, corner);
                g.reduceClipRegion (clip);
                g.setColour (juce::Colours::white.withAlpha (0.09f + 0.04f * hover));
                g.fillRect (body.withHeight (1.0f));
            }

            g.setColour (onyx::white.withAlpha (0.26f + 0.12f * hover));
            g.drawRoundedRectangle (body.reduced (0.5f), corner, 1.0f);
        }
        else if (hover > 0.001f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.045f * hover));
            g.fillRoundedRectangle (body, corner);
        }

        g.setColour (onyx::muted.interpolatedWith (onyx::white, std::max (sel, 0.55f * hover)));
        g.setFont (onyx::uiFont (10.5f, true, 0.10f));
        g.drawText (getButtonText().toUpperCase(), body, juce::Justification::centred, false);

        if (fade)
            g.endTransparencyLayer();

        if (hasKeyboardFocus (true) && keyboardFocusVisible)
        {
            g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
            g.drawRoundedRectangle (body.reduced (1.5f), std::max (2.0f, corner - 1.5f), 1.6f);
        }

        return;
    }

    const auto top = juce::Colour::fromRGB (28, 31, 37)
                         .interpolatedWith (juce::Colour::fromRGB (36, 40, 48), hover)
                         .interpolatedWith (juce::Colour::fromRGB (40, 45, 53), sel * 0.9f);
    const auto bottom = juce::Colour::fromRGB (18, 20, 24)
                            .interpolatedWith (juce::Colour::fromRGB (22, 25, 30), hover)
                            .interpolatedWith (juce::Colour::fromRGB (25, 28, 34), sel * 0.9f);

    g.setColour (juce::Colours::black.withAlpha (0.32f));
    g.fillRoundedRectangle (body.translated (0.0f, 2.0f).expanded (0.5f), corner);

    onyx::fillRoundedGradient (g, body, corner, top, bottom);

    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (body, corner);
        g.reduceClipRegion (clip);
        g.setColour (juce::Colours::white.withAlpha (0.07f + 0.03f * hover + 0.04f * sel));
        g.fillRect (body.withHeight (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.16f));
        g.fillRect (body.withTop (body.getBottom() - 1.0f));
    }

    const auto border = juce::Colour::fromRGB (42, 46, 54)
                            .interpolatedWith (juce::Colour::fromRGB (64, 70, 82), hover)
                            .interpolatedWith (onyx::white.withAlpha (0.62f), sel);
    g.setColour (border);
    g.drawRoundedRectangle (body.reduced (0.5f), corner, 1.0f);

    g.setColour (onyx::text.interpolatedWith (onyx::white, sel));
    g.setFont (onyx::uiFont (11.0f, true, 0.08f));
    g.drawText (getButtonText().toUpperCase(), body, juce::Justification::centred, false);

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawRoundedRectangle (layout.reduced (1.5f), std::max (2.0f, (pill ? layout.getHeight() * 0.5f : 8.0f) - 1.5f), 2.0f);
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
    dragStartIndex = animatedIndex;
    startAnimating();
}

void VortexKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! interactive || ! dragging || values.size() < 2)
        return;

    constexpr float pixelsForFullRange = 210.0f;
    const float lastIndex = static_cast<float> (values.size() - 1);
    const float delta = (dragStartY - e.position.y) / pixelsForFullRange * lastIndex;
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


void VortexKnob::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float width = bounds.getWidth();
    const float hover = interactive ? hoverT : 0.0f;
    const float press = interactive ? pressT : 0.0f;
    const float opacity = 0.45f + 0.55f * enabledT;
    const bool fade = opacity < 0.999f;

    if (fade)
        g.beginTransparencyLayer (opacity);

    // Label.
    g.setColour (onyx::faint.interpolatedWith (onyx::muted, 0.55f + 0.45f * hover));
    g.setFont (onyx::uiFont (10.5f, true, 0.14f));
    g.drawText (label.toUpperCase(), juce::Rectangle<float> (bounds.getX(), 0.0f, width, 14.0f),
                juce::Justification::centred, false);

    // 3D dial.
    constexpr float dialSize = 58.0f;
    const juce::Rectangle<float> dial ((width - dialSize) * 0.5f, 16.0f, dialSize, dialSize);
    const float cx = dial.getCentreX();
    const float cy = dial.getCentreY() + press * 0.5f;
    constexpr float ringRadius = 26.2f;
    constexpr float ringWidth = 3.2f;
    constexpr float startDeg = -135.0f;
    constexpr float sweepDeg = 270.0f;
    const float t = values.size() > 1
                        ? juce::jlimit (0.0f, 1.0f, animatedIndex / static_cast<float> (values.size() - 1))
                        : 0.0f;

    // Soft hover halo.
    if (hover > 0.001f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.028f * hover));
        g.fillEllipse (dial.expanded (3.0f));
    }

    // Layered drop shadow.
    for (int i = 4; i >= 1; --i)
    {
        const float spread = 1.2f + static_cast<float> (i) * 0.9f;
        g.setColour (juce::Colours::black.withAlpha (0.085f));
        g.fillEllipse (dial.translated (0.0f, 2.0f + static_cast<float> (i) * 1.25f).expanded (spread));
    }

    // Outer bezel (machined dark metal).
    {
        juce::ColourGradient bezel (juce::Colour::fromRGB (67, 74, 86), cx - 12.0f, cy - 14.0f,
                                    juce::Colour::fromRGB (10, 11, 14), cx + 22.0f, cy + 24.0f, true);
        bezel.addColour (0.55, juce::Colour::fromRGB (26, 29, 35));
        g.setGradientFill (bezel);
        g.fillEllipse (dial.reduced (0.6f));
    }

    {
        constexpr float bezelRadius = 28.2f;
        g.setColour (juce::Colour::fromRGB (76, 83, 96).withAlpha (0.55f + 0.20f * hover));
        g.drawEllipse (cx - bezelRadius, cy - bezelRadius, bezelRadius * 2.0f, bezelRadius * 2.0f, 0.9f);
        g.setColour (juce::Colours::white.withAlpha (0.07f + 0.04f * hover));
        juce::Path topArc;
        topArc.addCentredArc (cx, cy, 27.0f, 27.0f, 0.0f,
                              juce::degreesToRadians (-118.0f), juce::degreesToRadians (-48.0f), true);
        g.strokePath (topArc, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Fine detent ticks on the bezel.
    {
        constexpr int tickCount = 40;
        for (int i = 0; i <= tickCount; ++i)
        {
            const float angle = juce::degreesToRadians (startDeg + sweepDeg * static_cast<float> (i)
                                                          / static_cast<float> (tickCount));
            const float dx = std::sin (angle);
            const float dy = -std::cos (angle);
            const bool major = (i % 5) == 0;
            const float inner = major ? 22.9f : 23.5f;
            const float outer = 24.5f;
            g.setColour (juce::Colours::white.withAlpha ((major ? 0.16f : 0.08f) * (0.75f + 0.35f * hover)));
            g.drawLine (cx + dx * inner, cy + dy * inner, cx + dx * outer, cy + dy * outer, major ? 1.0f : 0.7f);
        }
    }

    // Value arc: recessed track + silver progress with a small end dot.
    {
        juce::Path track;
        track.addCentredArc (cx, cy, ringRadius, ringRadius, 0.0f,
                             juce::degreesToRadians (startDeg), juce::degreesToRadians (startDeg + sweepDeg), true);
        g.setColour (juce::Colour::fromRGB (32, 35, 41));
        g.strokePath (track, juce::PathStrokeType (ringWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.strokePath (track, juce::PathStrokeType (ringWidth + 1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }

    if (t > 0.002f)
    {
        const float endAngle = startDeg + sweepDeg * t;
        juce::Path fill;
        fill.addCentredArc (cx, cy, ringRadius, ringRadius, 0.0f,
                            juce::degreesToRadians (startDeg), juce::degreesToRadians (endAngle), true);

        // Soft glow under the filled arc.
        g.setColour (onyx::white.withAlpha (0.08f));
        g.strokePath (fill, juce::PathStrokeType (ringWidth + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

        g.setColour (onyx::silver.interpolatedWith (onyx::white, 0.35f + 0.35f * hover));
        g.strokePath (fill, juce::PathStrokeType (ringWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

        const float rad = juce::degreesToRadians (endAngle);
        const float dotRadius = 2.0f;
        g.setColour (onyx::white);
        g.fillEllipse (cx + std::sin (rad) * ringRadius - dotRadius,
                       cy - std::cos (rad) * ringRadius - dotRadius,
                       dotRadius * 2.0f, dotRadius * 2.0f);
    }

    // Raised cap.
    const float capRadius = 21.0f - press * 0.35f;
    const juce::Rectangle<float> cap (cx - capRadius, cy - capRadius, capRadius * 2.0f, capRadius * 2.0f);
    {
        const float fx = cx - capRadius * 0.42f;
        const float fy = cy - capRadius * 0.48f;
        const auto c0 = juce::Colour::fromRGB (76, 84, 98).interpolatedWith (juce::Colour::fromRGB (92, 101, 117), hover);
        const auto c1 = juce::Colour::fromRGB (44, 49, 58).interpolatedWith (juce::Colour::fromRGB (54, 60, 71), hover);
        const auto c2 = juce::Colour::fromRGB (24, 27, 33);
        const auto c3 = juce::Colour::fromRGB (12, 14, 17);

        juce::ColourGradient capGradient (c0, fx, fy, c3, fx + capRadius * 1.85f, fy + capRadius * 1.45f, true);
        capGradient.addColour (0.38, c1);
        capGradient.addColour (0.78, c2);
        g.setGradientFill (capGradient);
        g.fillEllipse (cap);
    }

    // Cap details, clipped to the cap.
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (cap);
        g.reduceClipRegion (clip);

        // Lower inner shade.
        const juce::ColourGradient bottomShade (juce::Colours::black.withAlpha (0.0f), cx, cy + 3.0f,
                                                juce::Colours::black.withAlpha (0.42f), cx, cap.getBottom(), false);
        g.setGradientFill (bottomShade);
        g.fillRect (cap.withTop (cy + 3.0f));

        // Top glass highlight.
        const juce::ColourGradient topLight (juce::Colours::white.withAlpha (0.17f + 0.05f * hover), cx, cap.getY(),
                                             juce::Colours::white.withAlpha (0.0f), cx, cap.getY() + capRadius * 0.95f, false);
        g.setGradientFill (topLight);
        g.fillRect (cap.withHeight (capRadius * 0.95f));

        // Knurled edge grooves.
        constexpr int grooves = 44;
        for (int i = 0; i < grooves; ++i)
        {
            const float angle = juce::MathConstants<float>::twoPi * static_cast<float> (i) / static_cast<float> (grooves);
            const float dx = std::sin (angle);
            const float dy = -std::cos (angle);
            const float alpha = 0.055f + 0.045f * std::max (0.0f, dx * 0.5f + dy * 0.5f);
            g.setColour (juce::Colours::white.withAlpha (alpha));
            g.drawLine (cx + dx * capRadius * 0.84f, cy + dy * capRadius * 0.84f,
                        cx + dx * capRadius * 0.985f, cy + dy * capRadius * 0.985f, 0.9f);
        }

        // Inner machined ring.
        g.setColour (juce::Colours::white.withAlpha (0.10f + 0.04f * hover));
        g.drawEllipse (cx - capRadius * 0.78f, cy - capRadius * 0.78f,
                       capRadius * 1.56f, capRadius * 1.56f, 0.9f);
        g.setColour (juce::Colours::black.withAlpha (0.34f));
        g.drawEllipse (cx - capRadius * 0.72f, cy - capRadius * 0.72f,
                       capRadius * 1.44f, capRadius * 1.44f, 0.9f);
    }

    // Cap rim highlight.
    {
        g.setColour (onyx::white.withAlpha (0.18f + 0.10f * hover));
        juce::Path rim;
        rim.addCentredArc (cx, cy, capRadius - 0.8f, capRadius - 0.8f, 0.0f,
                           juce::degreesToRadians (-112.0f), juce::degreesToRadians (-42.0f), true);
        g.strokePath (rim, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawEllipse (cap.reduced (0.5f), 1.0f);
    }

    // Centre medallion.
    {
        const float medallionR = 4.2f;
        juce::ColourGradient medallion (juce::Colour::fromRGB (45, 50, 60), cx - 1.5f, cy - 1.8f,
                                        juce::Colour::fromRGB (12, 14, 17), cx + 3.0f, cy + 3.2f, true);
        g.setGradientFill (medallion);
        g.fillEllipse (cx - medallionR, cy - medallionR, medallionR * 2.0f, medallionR * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawEllipse (cx - medallionR, cy - medallionR, medallionR * 2.0f, medallionR * 2.0f, 0.8f);
    }

    // Pointer (with a soft dark shadow for depth).
    {
        const float rotation = juce::degreesToRadians (startDeg + sweepDeg * t);
        const float dx = std::sin (rotation);
        const float dy = -std::cos (rotation);

        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawLine (cx + dx * 6.8f + 0.5f, cy + dy * 6.8f + 1.0f,
                    cx + dx * 17.0f + 0.5f, cy + dy * 17.0f + 1.0f, 3.4f);

        g.setColour (onyx::white.withAlpha (0.16f));
        g.drawLine (cx + dx * 6.4f, cy + dy * 6.4f, cx + dx * 17.2f, cy + dy * 17.2f, 4.6f);

        g.setColour (onyx::white);
        g.drawLine (cx + dx * 6.6f, cy + dy * 6.6f, cx + dx * 17.0f, cy + dy * 17.0f, 2.4f);

        g.fillEllipse (cx + dx * 6.6f - 1.5f, cy + dy * 6.6f - 1.5f, 3.0f, 3.0f);
    }

    // Value text.
    const int value = getValue();
    const bool signedValue = ! values.empty() && values.front() < 0;
    const auto valueText = juce::String (signedValue && value > 0 ? "+" : "") + juce::String (value);
    const auto valueFont = onyx::uiFont (16.0f, true, 0.01f);
    const auto suffixFont = onyx::uiFont (10.5f, true, 0.08f);
    const float valueWidth = onyx::textWidth (valueFont, valueText);
    const float suffixWidth = suffix.isEmpty() ? 0.0f : onyx::textWidth (suffixFont, suffix.toUpperCase());
    const float totalWidth = valueWidth + (suffix.isEmpty() ? 0.0f : 4.0f + suffixWidth);
    const float startX = (width - totalWidth) * 0.5f;

    g.setColour (onyx::text);
    g.setFont (valueFont);
    g.drawText (valueText, juce::Rectangle<float> (startX, 76.0f, valueWidth + 2.0f, 20.0f),
                juce::Justification::centredLeft, false);

    if (suffix.isNotEmpty())
    {
        g.setColour (onyx::muted);
        g.setFont (suffixFont);
        g.drawText (suffix.toUpperCase(), juce::Rectangle<float> (startX + valueWidth + 4.0f, 81.0f, suffixWidth + 3.0f, 14.0f),
                    juce::Justification::centredLeft, false);
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), 12.0f, 2.0f);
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
    const auto centre = getLocalBounds().toFloat().getCentre();
    const float bodySize = std::max (1.0f, static_cast<float> (getWidth()) - 2.0f * paintMargin);
    const float radius = bodySize * 0.5f * (85.0f / 104.0f);
    const float dx = static_cast<float> (x) - centre.x;
    const float dy = static_cast<float> (y) - centre.y;
    return dx * dx + dy * dy <= radius * radius;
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
    const auto centre = body.getCentre();
    const float ringRadius = std::min (body.getWidth(), body.getHeight()) * 0.5f - 1.25f;
    constexpr float ringWidth = 2.5f;
    const bool disabled = look == Look::Disabled;
    const bool rendering = look == Look::Rendering;
    const bool pulse = look == Look::Pulse;
    const bool active = look == Look::Active || pulse;
    const float pulseValue = pulse ? (0.5f + 0.5f * std::sin (pulsePhase)) : 0.0f;

    // ---- Progress ring ----
    {
        const float ringOpacity = disabled ? 0.30f : 1.0f;

        {
            juce::Path track;
            track.addEllipse (centre.x - ringRadius, centre.y - ringRadius, ringRadius * 2.0f, ringRadius * 2.0f);
            g.setColour (juce::Colours::white.withAlpha (0.055f * ringOpacity));
            g.strokePath (track, juce::PathStrokeType (ringWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }

        g.setColour (juce::Colours::white.withAlpha (0.045f * ringOpacity));
        g.drawEllipse (body.reduced (0.5f), 1.0f);

        if (! disabled)
        {
            const float p = rendering ? juce::jlimit (0.0f, 1.0f, progressShown) : 1.0f;
            const float start = rendering ? spinRadians : 0.0f;
            const float sweep = p * juce::MathConstants<float>::twoPi;

            if (sweep >= juce::MathConstants<float>::twoPi - 0.001f)
            {
                juce::Path full;
                full.addEllipse (centre.x - ringRadius, centre.y - ringRadius, ringRadius * 2.0f, ringRadius * 2.0f);
                g.setColour (onyx::white.withAlpha (0.9f));
                g.strokePath (full, juce::PathStrokeType (ringWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            }
            else if (sweep > 0.001f)
            {
                juce::Path arc;
                arc.addCentredArc (centre.x, centre.y, ringRadius, ringRadius, 0.0f, start, start + sweep, true);
                g.setColour (onyx::white.withAlpha (0.9f));
                g.strokePath (arc, juce::PathStrokeType (ringWidth, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            }
        }
    }

    // ---- Silver disc ----
    const float discScale = std::min (body.getWidth(), body.getHeight()) / 208.0f;
    const float discRadius = 83.0f * discScale * (pressed ? 0.994f : 1.0f);
    const float discCy = centre.y + pressT * 1.0f;
    const float hover = active ? hoverT : 0.0f;
    const juce::Rectangle<float> disc (centre.x - discRadius, discCy - discRadius, discRadius * 2.0f, discRadius * 2.0f);

    const float discOpacity = 0.35f + 0.65f * enabledT;
    const bool discFade = discOpacity < 0.999f;

    if (discFade)
        g.beginTransparencyLayer (discOpacity);

    // Soft drop shadow.
    {
        const float baseAlpha = pressed ? 0.045f : 0.058f;
        const float baseOffset = pressed ? 8.0f : 12.0f;
        const float spread = pressed ? 1.2f : 1.6f;

        for (int i = 6; i >= 1; --i)
        {
            const float fi = static_cast<float> (i);
            g.setColour (juce::Colours::black.withAlpha (baseAlpha));
            g.fillEllipse (disc.translated (0.0f, baseOffset + fi * 0.7f).expanded (fi * spread));
        }
    }

    // Stale pulse halo.
    if (pulse && pulseValue > 0.001f)
    {
        g.setColour (onyx::white.withAlpha (0.055f * pulseValue));
        g.fillEllipse (disc.expanded (7.0f + 5.0f * pulseValue));
    }

    // Disc face: radial gradient centred at 36% / 28%.
    {
        auto c0 = juce::Colour::fromRGB (255, 255, 255);
        auto c1 = juce::Colour::fromRGB (238, 241, 245);
        auto c2 = juce::Colour::fromRGB (211, 217, 225);
        auto c3 = juce::Colour::fromRGB (168, 176, 187);

        if (disabled)
        {
            c0 = onyx::desaturate (c0, 1.0f);
            c1 = onyx::desaturate (c1, 1.0f);
            c2 = onyx::desaturate (c2, 1.0f);
            c3 = onyx::desaturate (c3, 1.0f);
        }
        else if (rendering)
        {
            c0 = onyx::desaturate (c0, 0.6f, 0.82f);
            c1 = onyx::desaturate (c1, 0.6f, 0.82f);
            c2 = onyx::desaturate (c2, 0.6f, 0.82f);
            c3 = onyx::desaturate (c3, 0.6f, 0.82f);
        }
        else if (hover > 0.001f)
        {
            const float lift = 0.03f * hover;
            c0 = c0.interpolatedWith (juce::Colours::white, lift);
            c1 = c1.interpolatedWith (juce::Colours::white, lift);
            c2 = c2.interpolatedWith (juce::Colours::white, lift);
            c3 = c3.interpolatedWith (juce::Colours::white, lift);
        }

        const float fx = disc.getX() + 0.36f * disc.getWidth();
        const float fy = disc.getY() + 0.28f * disc.getHeight();
        juce::ColourGradient face (c0, fx, fy, c3, fx + 160.0f, fy, true);
        face.addColour (0.26, c1);
        face.addColour (0.62, c2);
        g.setGradientFill (face);
        g.fillEllipse (disc);
    }

    // Inset shading, clipped to the disc.
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (disc);
        g.reduceClipRegion (clip);

        // Lower inner shade (rgba(96,104,116,.4)).
        {
            const juce::Colour shade = juce::Colour::fromRGB (96, 104, 116);
            const juce::ColourGradient bottomShade (shade.withAlpha (0.0f), centre.x, disc.getY() + disc.getHeight() * 0.50f,
                                                    shade.withAlpha (pressed ? 0.5f : 0.40f), centre.x, disc.getBottom(), false);
            g.setGradientFill (bottomShade);
            g.fillRect (disc);
        }

        // Top glass highlight.
        {
            const juce::ColourGradient topLight (juce::Colours::white.withAlpha (pressed ? 0.55f : 0.88f), centre.x, disc.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), centre.x, disc.getY() + 6.0f, false);
            g.setGradientFill (topLight);
            g.fillRect (disc.withHeight (6.0f));
        }

        // Pressed: deeper inner top shadow.
        if (pressed)
        {
            const juce::ColourGradient innerTop (juce::Colours::black.withAlpha (0.30f * pressT), centre.x, disc.getY(),
                                                 juce::Colours::black.withAlpha (0.0f), centre.x, disc.getY() + 12.0f, false);
            g.setGradientFill (innerTop);
            g.fillRect (disc.withHeight (12.0f));
        }
    }

    // Rim hairline.
    g.setColour (onyx::white.withAlpha (pulse ? 0.22f + 0.20f * pulseValue : 0.22f));
    g.drawEllipse (disc.reduced (0.5f), 1.0f);

    // Face content: scissors, label, sub-label.
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (disc.reduced (2.0f));
        g.reduceClipRegion (clip);

        const float top = discCy - 34.0f * discScale;
        const auto iconBox = juce::Rectangle<float> (centre.x - 12.0f * discScale, top,
                                                     24.0f * discScale, 24.0f * discScale);
        const auto ink = juce::Colour::fromRGB (16, 18, 22);

        g.setColour (ink.withAlpha (0.86f));
        g.strokePath (onyx::scaledPath (onyx::scissorsIconPath(), iconBox, 22.0f),
                      juce::PathStrokeType (1.5f * iconBox.getWidth() / 24.0f,
                                            juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded));

        const float content = juce::jlimit (0.0f, 1.0f, contentT);
        const float contentY = (1.0f - content) * 4.0f * discScale;
        g.setColour (ink.withAlpha (content));
        const auto labelFont = onyx::textWidth (onyx::uiFont (16.5f, true, 0.24f), label) <= 148.0f
                                   ? onyx::uiFont (16.5f, true, 0.24f)
                                   : onyx::uiFont (13.5f, true, 0.10f);
        g.setFont (labelFont);
        g.drawText (onyx::ellipsize (labelFont, label, 148.0f),
                    juce::Rectangle<float> (centre.x - 76.0f, top + 29.0f * discScale + contentY, 152.0f, 19.0f * discScale),
                    juce::Justification::centred, false);

        g.setColour (juce::Colour::fromRGB (62, 70, 82).withAlpha (content));
        g.setFont (onyx::uiFont (9.5f, true, 0.14f));
        g.drawText (sub.toUpperCase(), juce::Rectangle<float> (centre.x - 76.0f, top + 52.0f * discScale + contentY, 152.0f, 13.0f * discScale),
                    juce::Justification::centred, false);
    }

    if (discFade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        const float focusRadius = ringRadius + 3.25f;
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawEllipse (centre.x - focusRadius, centre.y - focusRadius,
                       focusRadius * 2.0f, focusRadius * 2.0f, 2.0f);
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

    // 4px paint margin keeps the hover lift, drop halo and swap flash inside
    // the component bounds while the visual tile keeps its 188 x 91 cell.
    const auto body = bounds.reduced (4.0f).translated (0.0f, -1.5f * hover + 0.8f * press);
    const float content = juce::jlimit (0.0f, 1.0f, contentT);

    if (dropTarget || hover > 0.001f || flash > 0.001f)
    {
        if (dropTarget)
        {
            g.setColour (onyx::white.withAlpha (0.035f * drag));
            g.fillRoundedRectangle (body.expanded (3.5f), 15.5f);
            g.setColour (onyx::white.withAlpha (0.045f * drag));
            g.fillRoundedRectangle (body.expanded (1.8f), 13.8f);
        }

        if (flash > 0.001f)
        {
            g.setColour (onyx::white.withAlpha (0.16f * flash));
            g.fillRoundedRectangle (body.expanded (1.0f + 2.5f * flash), 13.0f + 2.5f * flash);
        }

        g.setColour (onyx::white.withAlpha (dropTarget ? 0.18f * drag
                                                       : std::max (0.04f * hover, 0.55f * flash)));
        g.drawRoundedRectangle (body.expanded (0.75f), 12.75f, dropTarget ? 1.3f : 1.0f);
    }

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
        g.setColour (juce::Colours::white.withAlpha (0.055f + 0.02f * hover));
        g.fillRect (body.withHeight (1.0f));
        g.setColour (juce::Colours::black.withAlpha (0.14f));
        g.fillRect (body.withTop (body.getBottom() - 1.0f));
    }

    const auto baseBorder = juce::Colour::fromRGB (34, 38, 45).interpolatedWith (juce::Colour::fromRGB (54, 60, 70), hover);
    const auto border = baseBorder.interpolatedWith (onyx::white.withAlpha (0.88f), dropTarget ? drag : 0.0f);
    g.setColour (border);
    g.drawRoundedRectangle (body.reduced (0.5f), 12.0f, dropTarget ? 1.4f : 1.0f);

    if (fxCard)
    {
        const float innerX = body.getX() + 11.0f;
        const float innerW = body.getWidth() - 22.0f;
        const bool on = fxEnabled;
        const bool previewing = fxDragging;

        if (previewing)
        {
            g.setColour (onyx::white.withAlpha (0.55f));
            g.drawRoundedRectangle (body.reduced (1.0f), 11.5f, 1.3f);
        }

        // Power badge: filled LED when the slot is on, outline when off.
        const juce::Rectangle<float> badge (innerX, body.getY() + 6.0f, 10.0f, 10.0f);

        if (on)
        {
            g.setColour (onyx::white.withAlpha (0.94f));
            g.fillRoundedRectangle (badge, 3.0f);
            g.setColour (juce::Colour::fromRGB (15, 17, 20));
            g.fillEllipse (badge.getCentreX() - 2.0f, badge.getCentreY() - 2.0f, 4.0f, 4.0f);
        }
        else
        {
            g.setColour (juce::Colour::fromRGB (62, 68, 78));
            g.drawRoundedRectangle (badge, 3.0f, 1.0f);
            g.fillEllipse (badge.getCentreX() - 1.5f, badge.getCentreY() - 1.5f, 3.0f, 3.0f);
        }

        // Effect name + slot number.
        const float numW = 14.0f;
        const float nameX = innerX + 14.0f;
        const float nameW = std::max (0.0f, innerW - 14.0f - numW);
        const auto nameFont = onyx::uiFont (9.5f, true, 0.05f);
        g.setColour (on ? onyx::text : onyx::muted);
        g.setFont (nameFont);
        g.drawText (onyx::ellipsize (nameFont, fxEffect.toUpperCase(), nameW),
                    juce::Rectangle<float> (nameX, body.getY() + 5.0f, nameW, 12.0f),
                    juce::Justification::centredLeft, false);
        g.setColour (onyx::faint.withAlpha (on ? 0.9f : 0.55f));
        g.setFont (onyx::uiFont (8.0f, true, 0.08f));
        g.drawText (juce::String (number).paddedLeft ('0', 2),
                    juce::Rectangle<float> (innerX + innerW - numW, body.getY() + 6.0f, numW, 11.0f),
                    juce::Justification::centredRight, false);

        // Mode pill on the left, amount (or OFF) on the right.
        const auto valueFont = onyx::uiFont (9.5f, true, 0.02f);
        const auto valueText = on ? juce::String (fxAmount) + "%" : juce::String ("OFF");
        const float valueW = std::min (innerW, onyx::textWidth (valueFont, valueText) + 2.0f);
        const float pillMaxW = std::max (0.0f, innerW - valueW - 4.0f);
        const auto pillFont = onyx::uiFont (7.5f, true, 0.08f);
        const auto modeText = onyx::ellipsize (pillFont, fxMode.toUpperCase(), std::max (0.0f, pillMaxW - 10.0f));
        const float pillW = std::min (pillMaxW, onyx::textWidth (pillFont, modeText) + 10.0f);
        const juce::Rectangle<float> pill (innerX, body.getY() + 22.0f, pillW, 13.0f);

        if (pillW > 6.0f)
        {
            g.setColour (juce::Colour::fromRGB (30, 34, 41).withAlpha (on ? 0.95f : 0.55f));
            g.fillRoundedRectangle (pill, 6.5f);
            g.setColour (on ? juce::Colour::fromRGB (62, 68, 78) : juce::Colour::fromRGB (40, 44, 51));
            g.drawRoundedRectangle (pill.reduced (0.5f), 6.0f, 1.0f);
            g.setColour (on ? onyx::silver : onyx::ghost);
            g.setFont (pillFont);
            g.drawText (modeText, pill, juce::Justification::centred, false);
        }

        g.setColour (on ? onyx::text : onyx::muted);
        g.setFont (valueFont);
        g.drawText (valueText,
                    juce::Rectangle<float> (innerX + innerW - valueW, body.getY() + 21.0f, valueW, 14.0f),
                    juce::Justification::centredRight, false);

        // Amount meter with quarter ticks and the post-effect tone marker.
        const juce::Rectangle<float> meter (innerX, body.getBottom() - 13.0f, innerW, 4.0f);
        g.setColour (juce::Colour::fromRGB (9, 10, 12).withAlpha (0.90f));
        g.fillRoundedRectangle (meter, 2.0f);
        g.setColour (juce::Colour::fromRGB (36, 40, 47));
        g.drawRoundedRectangle (meter.reduced (0.5f), 1.5f, 1.0f);
        g.setColour (juce::Colour::fromRGB (44, 49, 57).withAlpha (on ? 0.85f : 0.45f));

        for (const float fraction : { 0.25f, 0.5f, 0.75f })
            g.fillRect (meter.getX() + meter.getWidth() * fraction, meter.getY() + 1.0f,
                        1.0f, meter.getHeight() - 2.0f);

        if (on && fxAmount > 0)
        {
            const float fillW = std::max (2.0f, meter.getWidth() * (static_cast<float> (fxAmount) / 100.0f));
            const juce::Rectangle<float> fill (meter.getX(), meter.getY(), fillW, meter.getHeight());
            g.setColour (onyx::silver.withAlpha (0.94f));
            g.fillRoundedRectangle (fill, 2.0f);
            g.setColour (onyx::white.withAlpha (0.90f));
            g.fillRoundedRectangle (fill.withWidth (std::min (fillW, 4.0f)), 2.0f);
        }

        if (fxTone < 100)
        {
            const float toneX = meter.getX() + meter.getWidth() * (static_cast<float> (fxTone) / 100.0f);
            g.setColour ((on ? onyx::silver : onyx::ghost).withAlpha (0.92f));
            g.fillRoundedRectangle (juce::jlimit (meter.getX(), meter.getRight() - 2.0f, toneX - 1.0f),
                                    meter.getY() - 3.0f, 2.0f, 8.0f, 1.0f);
        }

        if (fade)
            g.endTransparencyLayer();

        if (hasKeyboardFocus (true) && keyboardFocusVisible)
        {
            g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
            g.drawRoundedRectangle (bounds.reduced (4.0f).reduced (1.5f), 12.0f, 2.0f);
        }

        return;
    }

    const float innerX = body.getX() + 11.0f;
    const float innerW = body.getWidth() - 22.0f;
    const auto numberText = juce::String (number).paddedLeft ('0', 2);

    g.setColour (muted ? onyx::muted : onyx::text);
    g.setFont (onyx::uiFont (13.0f, true, 0.08f));
    g.drawText (numberText, juce::Rectangle<float> (innerX, body.getY() + 6.0f, 30.0f, 17.0f),
                juce::Justification::centredLeft, false);

    g.setColour (onyx::faint);
    g.setFont (onyx::uiFont (8.5f, true, 0.10f));
    g.drawText (tailText.isNotEmpty() ? tailText
                                      : (sourceSlice < 0 ? juce::String ("EMPTY")
                                                         : "S" + juce::String (sourceSlice + 1).paddedLeft ('0', 2)),
                juce::Rectangle<float> (innerX + 30.0f, body.getY() + 8.0f, 62.0f, 14.0f),
                juce::Justification::centredLeft, false);

    // Drag grip: 2 x 3 dots, top-right.
    {
        const float gx = body.getRight() - 11.0f - 6.0f;
        const float gy = body.getY() + 10.0f;
        g.setColour (onyx::faint.withAlpha (0.45f));

        for (int col = 0; col < 2; ++col)
            for (int row = 0; row < 3; ++row)
                g.fillEllipse (gx + static_cast<float> (col) * 4.0f, gy + static_cast<float> (row) * 4.0f, 2.0f, 2.0f);
    }

    const auto detailFont = onyx::uiFont (8.5f, false, 0.07f);
    g.setColour ((muted ? onyx::err.withAlpha (0.85f) : onyx::muted).withAlpha (content));
    g.setFont (detailFont);
    g.drawText (onyx::ellipsize (detailFont, detail.toUpperCase(), innerW),
                juce::Rectangle<float> (innerX, body.getY() + 23.0f + (1.0f - content) * 2.0f, innerW, 12.0f),
                juce::Justification::centredLeft, false);

    const juce::Rectangle<float> waveArea (innerX, body.getBottom() - 8.0f - 25.0f, innerW, 25.0f);

    if (peaks.empty())
    {
        g.setColour (juce::Colour::fromRGB (36, 39, 45).withAlpha (0.7f * content));
        g.fillRect (waveArea.getX(), waveArea.getCentreY(), waveArea.getWidth(), 1.0f);
    }
    else
    {
        onyx::fillWaveGradient (g, peaks, waveArea, (muted ? 0.22f : 1.0f) * content, 0.94f);
    }

    if (muted)
    {
        g.setColour (onyx::err.withAlpha (0.60f));
        g.drawLine (waveArea.getX(), waveArea.getCentreY(), waveArea.getRight(), waveArea.getCentreY(), 1.0f);
    }

    if (dropTarget)
    {
        g.setColour (juce::Colours::black.withAlpha (0.52f * drag));
        g.fillRoundedRectangle (body, 12.0f);

        const auto pill = body.withSizeKeepingCentre (juce::jmin (body.getWidth() - 24.0f, 96.0f), 24.0f);
        g.setColour (onyx::white.withAlpha (0.12f * drag));
        g.fillRoundedRectangle (pill, 12.0f);
        g.setColour (onyx::white.withAlpha (0.86f * drag));
        g.drawRoundedRectangle (pill.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (onyx::white.withAlpha (0.92f * drag));
        g.setFont (onyx::uiFont (8.5f, true, 0.12f));
        g.drawText ("PLACE HERE", pill, juce::Justification::centred, false);
    }

    if (fade)
        g.endTransparencyLayer();

    if (hasKeyboardFocus (true) && keyboardFocusVisible)
    {
        g.setColour (juce::Colour::fromRGB (238, 242, 248).withAlpha (0.95f));
        g.drawRoundedRectangle (bounds.reduced (4.0f).reduced (1.5f), 12.0f, 2.0f);
    }
}
