#include "Night.h"
#include <BinaryData.h>

namespace go::night
{
juce::Font font (float size, Weight w) // Inter va dentro del plugin; lo que no tiene (chino, japonés, coreano) lo pone el sistema
{
    static const juce::Typeface::Ptr faces[] = { juce::Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize), juce::Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize), juce::Typeface::createSystemTypefaceFor (BinaryData::InterDisplayBold_ttf, BinaryData::InterDisplayBold_ttfSize) };
    return juce::Font (juce::FontOptions (faces[(int) w]).withPointHeight (size * 0.98f));
}
void drawIcon (juce::Graphics& g, const char* path, juce::Rectangle<float> box, juce::Colour c, float stroke)
{
    drawIcon (g, juce::Drawable::parseSVGPath (path), box, c, stroke);
}
void drawIcon (juce::Graphics& g, const juce::Path& path, juce::Rectangle<float> box, juce::Colour c, float stroke)
{
    const float s = box.getWidth() / 24; auto p = path; p.applyTransform (juce::AffineTransform::scale (s).translated (box.getX(), box.getY()));
    g.setColour (c); g.strokePath (p, juce::PathStrokeType (stroke * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    for (int i = 6; i > 0; --i) { g.setColour (juce::Colours::black.withAlpha (0.055f)); g.fillRoundedRectangle (r.expanded ((float) i * 2.2f).translated (0, 5), radius + (float) i * 2.2f); }
    g.setColour (panel); g.fillRoundedRectangle (r, radius); g.setColour (edge); g.drawRoundedRectangle (r.reduced (0.5f), radius, 1);
    juce::Graphics::ScopedSaveState keep (g); g.reduceClipRegion (r.withHeight (radius).toNearestInt()); g.setColour (juce::Colours::white.withAlpha (0.07f)); g.drawRoundedRectangle (r.reduced (1).withTrimmedBottom (-4), radius, 1); // filo de luz arriba
}
static juce::TextLayout layout (const juce::String& t, float size, float width, juce::Colour c, Weight w, juce::Justification j)
{
    juce::AttributedString a; a.setJustification (j); a.setWordWrap (juce::AttributedString::byWord); a.setLineSpacing (2.5f); a.append (t, font (size, w), c); juce::TextLayout l; l.createLayout (a, width); return l;
}
float heightOf (const juce::String& t, float size, float width, Weight w) { return t.isEmpty() ? 0 : layout (t, size, width, ink, w, juce::Justification::topLeft).getHeight(); }
float drawBlock (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, float size, juce::Colour c, Weight w, juce::Justification j)
{
    const auto words = juce::StringArray::fromTokens (t, " ", {}); const auto cut = [&] (float s) { for (const auto& x : words) if (x.length() < 16 && widthOf (font (s, w), x) > r.getWidth() && widthOf (font (size - 3, w), x) <= r.getWidth()) return true; return false; }; // antes encoger que partir una palabra
    for (float s = size;; s -= 0.5f)
    {
        if (s > size - 3 && cut (s)) continue;
        const auto l = layout (t, s, r.getWidth(), c, w, j);
        if (l.getHeight() > r.getHeight() && s > size - 3) continue; l.draw (g, r); return l.getHeight();
    }
}

//==============================================================================
Look::Look()
{
    const juce::Colour solid { 0xff1f2138 }; const std::pair<int, juce::Colour> c[] = {
        { juce::PopupMenu::backgroundColourId, solid }, { juce::PopupMenu::textColourId, ink }, { juce::PopupMenu::headerTextColourId, label }, { juce::PopupMenu::highlightedBackgroundColourId, ink }, { juce::PopupMenu::highlightedTextColourId, dark },
        { juce::TooltipWindow::backgroundColourId, solid }, { juce::TooltipWindow::textColourId, ink }, { juce::TooltipWindow::outlineColourId, juce::Colour (0xff383b5a) } };
    for (auto& [id, col] : c) setColour (id, col);
    setDefaultSansSerifTypeface (font (15).getTypefacePtr());
}
void Look::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int w, int h, const juce::PopupMenu::Options&) { g.fillAll (findColour (juce::PopupMenu::backgroundColourId)); g.setColour (juce::Colour (0xff383b5a)); g.drawRect (0, 0, w, h); }

void Pill::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat(); const float a = isEnabled() ? 1.0f : 0.4f; g.setColour ((fill == pill || fill == pillStrong ? fill.withMultipliedAlpha (down ? 2.6f : over ? 1.9f : 1.0f) : down ? fill.darker (0.12f) : over ? fill.brighter (0.12f) : fill).withMultipliedAlpha (a)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    if (hasKeyboardFocus (true)) { g.setColour (ink.withAlpha (0.5f)); g.drawRoundedRectangle (r.reduced (0.75f), r.getHeight() * 0.5f, 1.5f); }
    const auto ink2 = text.withMultipliedAlpha (a); const auto t = getButtonText(); if (t.isEmpty()) { if (icon != nullptr) drawIcon (g, icon, r.withSizeKeepingCentre (17, 17), ink2, 2); return; }
    r.reduce (juce::jmin (14.0f, r.getWidth() * 0.12f), 0); if (chevron) { drawIcon (g, icon::down, r.removeFromRight (15).withSizeKeepingCentre (15, 15), ink2, 2); r.removeFromRight (7); }
    const auto f = font (14); if (! art[0].isEmpty()) for (const auto& a2 : art) { drawIcon (g, a2, r.removeFromLeft (19).withSizeKeepingCentre (19, 19), ink2, 1.7f); r.removeFromLeft (7); } else if (icon != nullptr) { const float free = chevron ? 0 : juce::jmax (0.0f, (r.getWidth() - 23 - widthOf (f, t)) * 0.5f); r.removeFromLeft (free); drawIcon (g, icon, r.removeFromLeft (16).withSizeKeepingCentre (16, 16), ink2, 2); r.removeFromLeft (7); }
    g.setColour (ink2); g.setFont (f); g.drawFittedText (t, r.toNearestInt(), chevron || icon != nullptr ? juce::Justification::centredLeft : juce::Justification::centred, 1, 0.75f);
}

//==============================================================================
Segments::Segments (const juce::StringArray& names)
{
    for (const auto& n : names) { auto* o = options.add (new Option (n)); const int i = options.size() - 1; o->setMouseCursor (juce::MouseCursor::PointingHandCursor); o->onClick = [this, i] { choose (i); if (onPick != nullptr) onPick (i); }; addAndMakeVisible (o); }
}
void Segments::Option::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto r = getLocalBounds().toFloat(); const bool on = getToggleState(); if (on) { g.setColour (juce::Colours::white); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); }
    g.setColour (on ? dark : over ? ink : faint); g.setFont (font (14)); g.drawFittedText (getName(), getLocalBounds().reduced (8, 0), juce::Justification::centred, 1, 0.75f);
}
void Segments::paint (juce::Graphics& g) { const auto r = getLocalBounds().toFloat(); g.setColour (well.withAlpha (0.8f)); g.fillRoundedRectangle (r, r.getHeight() * 0.5f); g.setColour (edge); g.drawRoundedRectangle (r.reduced (0.5f), r.getHeight() * 0.5f, 1); }
int Segments::idealWidth() const { float w = 6; for (auto* o : options) w += widthOf (font (14), o->getName()) + 32; return (int) std::ceil (w); }
void Segments::resized() // cada opción, según lo que ocupa su texto
{
    const auto r = getLocalBounds().reduced (3); float total = 0; for (auto* o : options) total += widthOf (font (14), o->getName()) + 32; float x = (float) r.getX();
    for (auto* o : options) { const float w = (float) r.getWidth() * (widthOf (font (14), o->getName()) + 32) / total; o->setBounds (juce::Rectangle<float> (x, (float) r.getY(), w, (float) r.getHeight()).toNearestInt()); x += w; }
}
void Segments::choose (int i) { for (int k = 0; k < options.size(); ++k) options[k]->setToggleState (k == i, juce::dontSendNotification); }

//==============================================================================
Knob::Knob() { setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag); setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
void Knob::paint (juce::Graphics& g)
{
    constexpr float a0 = -2.36f, a1 = 2.36f; const auto c = getLocalBounds().toFloat().getCentre(); const float r = (float) juce::jmin (getWidth(), getHeight()) * 0.5f - 9; const auto at = [&] (double v) { return a0 + (a1 - a0) * (float) valueToProportionOfLength (v); }; const float a = at (getValue());
    const auto arc = [&] (float to, juce::Colour col) { juce::Path p; p.addCentredArc (c.x, c.y, r, r, 0, a0, to, true); g.setColour (col); g.strokePath (p, juce::PathStrokeType (8, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); };
    arc (a1, juce::Colour (0x18ffffff)); if (a > a0 + 0.02f) arc (a, colour);
    if (mark >= 0) { const float m = at (mark); g.setColour (label); g.drawLine ({ c.getPointOnCircumference (r + 6, m), c.getPointOnCircumference (r + 9, m) }, 2); }
    const auto dot = c.getPointOnCircumference (r, a); g.setColour (colour); g.fillEllipse (juce::Rectangle<float> (19, 19).withCentre (dot)); g.setColour (juce::Colours::white); g.fillEllipse (juce::Rectangle<float> (13, 13).withCentre (dot));
    g.setColour (ink); g.setFont (font (24, Weight::title)); g.drawText (juce::String (juce::roundToInt (getValue())), juce::Rectangle<float> (80, 28).withCentre (c.translated (0, -4)), juce::Justification::centred);
    g.setColour (label); g.setFont (font (12)); g.drawText (getTextValueSuffix().trim(), juce::Rectangle<float> (60, 16).withCentre (c.translated (0, 17)), juce::Justification::centred);
}
Bar::Bar() { setSliderStyle (juce::Slider::LinearHorizontal); setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0); setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); }
void Bar::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); const float cy = r.getCentreY(), pos = getPositionOfValue (getValue()), rest = getPositionOfValue (juce::jlimit (getMinimum(), getMaximum(), 0.0)), x0 = getPositionOfValue (getMinimum()), x1 = getPositionOfValue (getMaximum());
    g.setColour (colour != soft ? colour.withAlpha (lit ? 0.38f : 0.12f) : juce::Colour (0x18ffffff)); g.fillRoundedRectangle (x0 - 3, cy - 3, x1 - x0 + 6, 6, 3); if (getMinimum() < 0) { g.setColour (juce::Colour (0x40ffffff)); g.fillRect (rest - 0.75f, cy - 6, 1.5f, 12.0f); } // el cero
    g.setColour (lit ? colour : dim); g.fillRoundedRectangle (juce::jmin (pos, rest), cy - 3, std::abs (pos - rest), 6, 3); if (colour != soft) { g.setColour (lit ? colour : dim); g.fillEllipse (juce::Rectangle<float> (16, 16).withCentre ({ pos, cy })); }
    g.setColour (lit ? juce::Colours::white : label); g.fillEllipse (juce::Rectangle<float> (colour != soft ? 10.0f : 15.0f, colour != soft ? 10.0f : 15.0f).withCentre ({ pos, cy }));
}
} // namespace go::night
