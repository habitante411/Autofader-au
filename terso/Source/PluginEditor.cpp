#include "PluginEditor.h"

namespace
{
    juce::String u (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }
    juce::FontOptions font (float size, bool bold = false) { return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain); }
    juce::String hzText (double f) { return f >= 1000 ? juce::String (f / 1000.0, f >= 10000 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; }
    constexpr int W = 1040, H = 680;
    constexpr double fMin = 40.0, fMax = 20000.0;
    enum { userBase = 1000, saveId = 9001, deleteId = 9002 };
}

namespace ui
{
LookAndFeel::LookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, colours::panel);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::headerTextColourId, colours::dim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::silk);
    setColour (juce::PopupMenu::highlightedTextColourId, colours::bg);
    setColour (juce::ComboBox::backgroundColourId, colours::well);
    setColour (juce::ComboBox::outlineColourId, colours::line);
    setColour (juce::ComboBox::textColourId, colours::text);
    setColour (juce::ComboBox::arrowColourId, colours::muted);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panel);
    setColour (juce::TooltipWindow::textColourId, colours::text);
    setColour (juce::TooltipWindow::outlineColourId, colours::line);
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, colours::silk.withAlpha (0.35f));
    setColour (juce::TextEditor::backgroundColourId, colours::well);
    setColour (juce::TextEditor::textColourId, colours::text);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::silk);
    setColour (juce::TextEditor::outlineColourId, colours::line);
    setColour (juce::AlertWindow::backgroundColourId, colours::panel);
    setColour (juce::AlertWindow::textColourId, colours::text);
    setColour (juce::AlertWindow::outlineColourId, colours::line);
    setColour (juce::TextButton::buttonColourId, colours::well);
    setColour (juce::TextButton::buttonOnColourId, colours::silk);
    setColour (juce::TextButton::textColourOffId, colours::muted);
    setColour (juce::TextButton::textColourOnId, colours::bg);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto b = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 3.0f;
    const auto c = b.getCentre();
    const float th = juce::jmax (3.0f, r * 0.11f);
    const auto colour = s.findColour (juce::Slider::rotarySliderFillColourId);
    const float a = a0 + pos * (a1 - a0);
    const bool centred = s.getMinimum() < 0;
    const float from = centred ? a0 + (float) s.valueToProportionOfLength (0) * (a1 - a0) : a0;
    const juce::PathStrokeType stroke (th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path t; t.addCentredArc (c.x, c.y, r - th * 0.5f, r - th * 0.5f, 0, a0, a1, true);
    g.setColour (colours::line); g.strokePath (t, stroke);
    juce::Path v; v.addCentredArc (c.x, c.y, r - th * 0.5f, r - th * 0.5f, 0, juce::jmin (from, a), juce::jmax (from, a), true);
    g.setColour (colour); g.strokePath (v, stroke);

    const float in = r - th * 2.0f;
    g.setGradientFill ({ colours::knob.brighter (0.12f), c.x, c.y - in, colours::knob.darker (0.25f), c.x, c.y + in, false });
    g.fillEllipse (c.x - in, c.y - in, in * 2, in * 2);
    g.setColour (s.isMouseOverOrDragging() ? colour : colours::text);
    g.drawLine ({ c.getPointOnCircumference (in * 0.42f, a), c.getPointOnCircumference (in * 0.86f, a) }, juce::jmax (2.0f, th * 0.6f));
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (over && ! b.getToggleState() ? c.brighter (0.08f) : c); g.fillRoundedRectangle (r, 7);
    if (! b.getToggleState()) { g.setColour (colours::line); g.drawRoundedRectangle (r, 7, 1); }
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (font (13, true));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), juce::Justification::centred, 1, 0.8f);
}

//==============================================================================
Knob::Knob (TersoProcessor& p, const char* id, juce::String n, juce::String tip, juce::Colour c, bool isBig)
    : name (std::move (n)), big (isBig)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, big ? 110 : 80, big ? 24 : 18);
    slider.setColour (juce::Slider::rotarySliderFillColourId, c);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxTextColourId, colours::text);
    slider.setColour (juce::Slider::textBoxHighlightColourId, colours::silk.withAlpha (0.35f));
    slider.setColour (juce::Slider::trackColourId, colours::silk);
    slider.setColour (juce::Slider::backgroundColourId, colours::line);
    slider.setColour (juce::Slider::thumbColourId, colours::text);
    slider.setTooltip (tip);
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getState(), id, slider);
    auto* par = p.getState().getParameter (id);
    slider.setTextValueSuffix (" " + par->getLabel());
    slider.setDoubleClickReturnValue (true, par->convertFrom0to1 (par->getDefaultValue()));
    addAndMakeVisible (slider);
}

void Knob::paint (juce::Graphics& g)
{
    g.setColour (big ? colours::text : colours::muted);
    g.setFont (font (big ? 17.0f : 13.0f, true));
    g.drawText (name, getLocalBounds().removeFromTop (big ? 22 : 18), juce::Justification::centred);
}

void Knob::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (big ? 24 : 20)); }

//==============================================================================
Segmented::Segmented (TersoProcessor& p, const char* id, juce::StringArray l, juce::String tip) : labels (std::move (l))
{
    setTooltip (tip);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    att = std::make_unique<juce::ParameterAttachment> (*p.getState().getParameter (id), [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr);
    att->sendInitialUpdate();
}

void Segmented::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (colours::well); g.fillRoundedRectangle (b, 7);
    g.setColour (colours::line); g.drawRoundedRectangle (b, 7, 1);
    const float w = b.getWidth() / (float) labels.size();
    g.setFont (font (13, true));
    for (int i = 0; i < labels.size(); ++i)
    {
        const auto r = b.withX (b.getX() + w * (float) i).withWidth (w).reduced (2.5f);
        if (i == selected) { g.setColour (colours::silk); g.fillRoundedRectangle (r, 5); }
        g.setColour (i == selected ? colours::bg : colours::muted);
        g.drawText (labels[i], r, juce::Justification::centred);
    }
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    att->setValueAsCompleteGesture ((float) juce::jlimit (0, labels.size() - 1, e.x * labels.size() / juce::jmax (1, getWidth())));
}

//==============================================================================
Graph::Graph (TersoProcessor& p) : processor (p)
{
    peak.fill (-120); level.fill (-120);
}

void Graph::resized()
{
    auto b = getLocalBounds().toFloat();
    trailArea = b.removeFromBottom (74).reduced (1, 0).withTrimmedBottom (1);
    b.removeFromBottom (20);
    plot = b.reduced (1, 0).withTrimmedTop (1);
    trail = juce::Image (juce::Image::ARGB, terso::Engine::kMaxBands, 74, true);
}

float Graph::xFor (double hz) const { return plot.getX() + plot.getWidth() * (float) (std::log (hz / fMin) / std::log (fMax / fMin)); }
double Graph::hzFor (float x) const { return fMin * std::pow (fMax / fMin, (double) juce::jlimit (0.0f, 1.0f, (x - plot.getX()) / plot.getWidth())); }
float Graph::yForWeight (float db) const { return plot.getY() + plot.getHeight() * (0.60f - 0.26f * db / 12.0f); }
juce::Point<float> Graph::nodePos (const terso::Settings& s, int i) const
{
    const auto& n = s.nodes[(size_t) i]; return { xFor (n.freq), yForWeight (n.weightDb) };
}

void Graph::tick()
{
    const auto& e = processor.getEngine();
    const int n = e.getNumBands();
    for (int b = 0; b < n; ++b)
    {
        const auto i = (size_t) b;
        const float c = e.uiCut[i].load (std::memory_order_relaxed), l = e.uiLevel[i].load (std::memory_order_relaxed);
        cut[i] += (c > cut[i] ? 0.7f : 0.35f) * (c - cut[i]);
        level[i] += (l > level[i] ? 0.6f : 0.18f) * (l - level[i]);
        peak[i] = juce::jmax (peak[i] - 0.25f, l);
    }
    // Huella: cada fila es un instante; lo fijo deja una raya vertical.
    if (++trailTick % 2 == 0 && trail.isValid())
    {
        trail.moveImageSection (0, 1, 0, 0, trail.getWidth(), trail.getHeight() - 1);
        const juce::Image::BitmapData d (trail, 0, 0, trail.getWidth(), 1, juce::Image::BitmapData::writeOnly);
        for (int b = 0; b < trail.getWidth(); ++b)
            d.setPixelColour (b, 0, b < n ? colours::cut.withAlpha (juce::jlimit (0.0f, 1.0f, std::pow (cut[(size_t) b] / 7.0f, 0.8f))) : juce::Colours::transparentBlack);
    }
    repaint();
}

void Graph::paint (juce::Graphics& g)
{
    const auto s = processor.currentSettings();
    const int n = processor.getEngine().getNumBands();

    g.setColour (colours::well); g.fillRoundedRectangle (plot, 9); g.fillRoundedRectangle (trailArea, 6);

    // Rejilla
    g.setFont (font (12));
    for (double f : { 50., 100., 200., 500., 1000., 2000., 5000., 10000. })
    {
        const float x = xFor (f);
        g.setColour (colours::line.withAlpha (0.55f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (colours::dim);
        g.drawText (f >= 1000 ? juce::String ((int) f / 1000) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (x - 20, plot.getBottom() + 2, 40, 16), juce::Justification::centred);
    }
    const float topPad = 14, cutH = plot.getHeight() * 0.80f;
    const auto yCut = [&] (float db) { return plot.getY() + topPad + cutH * juce::jmin (db, cutRange) / cutRange; };
    for (float db : { 0.f, 3.f, 6.f, 12.f })
    {
        const float y = yCut (db);
        g.setColour (colours::line.withAlpha (db == 0 ? 1.0f : 0.5f)); g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
    }

    g.saveState();
    { juce::Path clip; clip.addRoundedRectangle (plot, 9); g.reduceClipRegion (clip); }

    if (n > 1)
    {
        // Espectro de entrada (con +3 dB/oct para que se lea plano)
        const auto yLev = [&] (int b, float v)
        {
            const float t = v + 3.0f * (float) std::log2 (terso::Engine::bandHz (b) / 1000.0);
            return juce::jmap (juce::jlimit (-96.0f, -6.0f, t), -96.0f, -6.0f, plot.getBottom(), plot.getY() + plot.getHeight() * 0.12f);
        };
        juce::Path sp, pk;
        for (int b = 0; b < n; ++b)
        {
            const float x = xFor (terso::Engine::bandHz (b)), y = yLev (b, level[(size_t) b]), yp = yLev (b, peak[(size_t) b]);
            if (b == 0) { sp.startNewSubPath (x, plot.getBottom()); sp.lineTo (x, y); pk.startNewSubPath (x, yp); }
            else { sp.lineTo (x, y); pk.lineTo (x, yp); }
        }
        sp.lineTo (xFor (terso::Engine::bandHz (n - 1)), plot.getBottom()); sp.closeSubPath();
        g.setGradientFill ({ colours::silk.withAlpha (0.36f), 0, plot.getY() + plot.getHeight() * 0.2f, colours::silk.withAlpha (0.03f), 0, plot.getBottom(), false });
        g.fillPath (sp);
        g.setColour (colours::silk.withAlpha (0.28f)); g.strokePath (pk, juce::PathStrokeType (1.0f));

        // Recorte
        juce::Path c, area;
        for (int b = 0; b < n; ++b)
        {
            const float x = xFor (terso::Engine::bandHz (b)), y = yCut (cut[(size_t) b]);
            if (b == 0) c.startNewSubPath (x, y); else c.lineTo (x, y);
        }
        area = c; area.lineTo (plot.getRight(), yCut (0)); area.lineTo (plot.getX(), yCut (0)); area.closeSubPath();
        const auto col = s.bypass ? colours::dim : colours::cut;
        g.setGradientFill ({ col.withAlpha (0.10f), 0, yCut (0), col.withAlpha (0.55f), 0, yCut (10), false }); g.fillPath (area);
        g.setColour (col); g.strokePath (c, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    }

    // Zona y peso
    const float xl = xFor (s.lowHz), xh = xFor (s.highHz);
    g.setColour (colours::bg.withAlpha (0.62f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), plot.getY(), xl, plot.getBottom()));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xh, plot.getY(), plot.getRight(), plot.getBottom()));
    for (int side = 0; side < 2; ++side)
    {
        const float x = side == 0 ? xl : xh;
        const bool hot = hover == (side == 0 ? Hit::low : Hit::high) || dragHit == (side == 0 ? Hit::low : Hit::high);
        g.setColour (hot ? colours::text : colours::muted); g.fillRect (x - (hot ? 1.0f : 0.5f), plot.getY(), hot ? 2.0f : 1.0f, plot.getHeight());
        g.fillRoundedRectangle (juce::Rectangle<float> (8, 30).withCentre ({ x, plot.getBottom() - 34 }), 4);
    }
    bool any = false; for (const auto& nd : s.nodes) any = any || nd.on;
    if (any)
    {
        juce::Path w;
        for (float x = plot.getX(); x <= plot.getRight(); x += 4)
        {
            double db = 0; const double f = hzFor (x);
            for (const auto& nd : s.nodes) if (nd.on) { const double d = std::log2 (f / nd.freq) / (nd.octaves * 0.5); db += nd.weightDb * std::exp (-0.6931 * d * d); }
            const float y = yForWeight ((float) juce::jlimit (-14.0, 14.0, db));
            if (x == plot.getX()) w.startNewSubPath (x, y); else w.lineTo (x, y);
        }
        g.setColour (colours::text.withAlpha (0.75f)); g.strokePath (w, juce::PathStrokeType (1.5f));
    }
    g.restoreState();

    g.setFont (font (12)); g.setColour (colours::muted);
    for (int db : { 3, 6, 12 })
        g.drawText ("-" + juce::String (db) + " dB", juce::Rectangle<float> (plot.getX() + 6, yCut ((float) db) - 16, 50, 16), juce::Justification::centredLeft);

    for (int i = 0; i < terso::kNodes; ++i)
        if (s.nodes[(size_t) i].on)
        {
            const auto p = nodePos (s, i);
            const bool hot = (hover == Hit::node && hoverNode == i) || dragNode == i;
            const float r = hot ? 11.0f : 9.0f;
            g.setColour (listening && dragNode == i ? colours::sib : colours::text); g.fillEllipse (p.x - r, p.y - r, 2 * r, 2 * r);
            g.setColour (colours::bg); g.setFont (font (13, true));
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (2 * r, 2 * r).withCentre (p), juce::Justification::centred);
        }

    // Huella
    g.saveState();
    { juce::Path clip; clip.addRoundedRectangle (trailArea, 6); g.reduceClipRegion (clip); }
    const float x0 = xFor (terso::Engine::bandHz (0)), x1 = xFor (terso::Engine::bandHz (terso::Engine::kMaxBands));
    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
    g.drawImage (trail, { x0, trailArea.getY(), x1 - x0, trailArea.getHeight() });
    g.restoreState();
    g.setColour (colours::dim); g.setFont (font (12));
    g.drawText (u ("Huella: una raya vertical es una resonancia fija"), trailArea.reduced (8, 3), juce::Justification::bottomLeft);

    // Lectura junto al cursor
    juce::String t;
    const int hn = dragNode >= 0 ? dragNode : (hover == Hit::node ? hoverNode : -1);
    if (hn >= 0)
    {
        const auto& nd = s.nodes[(size_t) hn];
        t = hzText (nd.freq) + "   peso " + (nd.weightDb > 0 ? "+" : "") + juce::String (nd.weightDb, 1) + " dB   ancho " + juce::String (nd.octaves, 2) + " oct"
            + (nd.weightDb <= -11.9f ? "   protegida" : "") + (listening ? "   escuchando" : "");
    }
    else if (dragHit == Hit::low || hover == Hit::low) t = "Zona desde " + hzText (s.lowHz);
    else if (dragHit == Hit::high || hover == Hit::high) t = "Zona hasta " + hzText (s.highHz);
    else if (plot.contains (mouse) && n > 1)
    {
        const double f = hzFor (mouse.x); const int b = juce::jlimit (0, n - 1, (int) std::lround (24 * std::log2 (f / 40.0)));
        t = hzText (f) + "   recorte " + juce::String (cut[(size_t) b], 1) + " dB";
        if (! any) t << u ("   doble clic: añadir un nodo");
    }
    if (t.isNotEmpty())
    {
        const float w = (float) juce::GlyphArrangement::getStringWidthInt (font (13), t) + 20;
        const auto r = juce::Rectangle<float> (plot.getRight() - w - 8, plot.getBottom() - 30, w, 22);
        g.setColour (colours::panel.withAlpha (0.94f)); g.fillRoundedRectangle (r, 6);
        g.setColour (colours::text); g.setFont (font (13)); g.drawText (t, r, juce::Justification::centred);
    }
}

std::pair<Graph::Hit, int> Graph::hitTest2 (juce::Point<float> p) const
{
    const auto s = processor.currentSettings();
    for (int i = terso::kNodes; --i >= 0;)
        if (s.nodes[(size_t) i].on && nodePos (s, i).getDistanceFrom (p) < 14) return { Hit::node, i };
    if (plot.contains (p))
    {
        if (std::abs (p.x - xFor (s.lowHz)) < 7) return { Hit::low, -1 };
        if (std::abs (p.x - xFor (s.highHz)) < 7) return { Hit::high, -1 };
    }
    return { Hit::none, -1 };
}

void Graph::mouseMove (const juce::MouseEvent& e)
{
    mouse = e.position; std::tie (hover, hoverNode) = hitTest2 (e.position);
    setMouseCursor (hover == Hit::node ? juce::MouseCursor::PointingHandCursor : hover == Hit::none ? juce::MouseCursor::NormalCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void Graph::mouseExit (const juce::MouseEvent&) { mouse = { -1, -1 }; hover = Hit::none; hoverNode = -1; }

void Graph::beginDrag (Hit h, int n)
{
    dragHit = h; dragNode = n;
    if (h == Hit::low) param (ParamIDs::lowHz)->beginChangeGesture();
    if (h == Hit::high) param (ParamIDs::highHz)->beginChangeGesture();
    if (h == Hit::node) { param (ParamIDs::node (n, "Hz"))->beginChangeGesture(); param (ParamIDs::node (n, "Db"))->beginChangeGesture(); }
}

void Graph::endDrag()
{
    if (dragHit == Hit::low) param (ParamIDs::lowHz)->endChangeGesture();
    if (dragHit == Hit::high) param (ParamIDs::highHz)->endChangeGesture();
    if (dragHit == Hit::node) { param (ParamIDs::node (dragNode, "Hz"))->endChangeGesture(); param (ParamIDs::node (dragNode, "Db"))->endChangeGesture(); }
    dragHit = Hit::none; dragNode = -1;
    listening = false; processor.soloNode.store (-1);
}

void Graph::mouseDown (const juce::MouseEvent& e)
{
    if (dragHit != Hit::none) endDrag();
    const auto [h, n] = hitTest2 (e.position);
    if (h == Hit::node && e.mods.isPopupMenu()) { processor.setParam (ParamIDs::node (n, "On"), 0); hover = Hit::none; hoverNode = -1; return; }
    if (h == Hit::none || e.mods.isPopupMenu()) return;
    beginDrag (h, n);
    if (h == Hit::node && e.mods.isAltDown()) { listening = true; processor.soloNode.store (n); }
}

void Graph::mouseDrag (const juce::MouseEvent& e)
{
    mouse = e.position;
    const auto set = [this] (const juce::String& id, float v) { auto* p = param (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    const auto hz = (float) hzFor (e.position.x);
    if (dragHit == Hit::low) set (ParamIDs::lowHz, juce::jmin (hz, processor.getParam (ParamIDs::highHz) / 1.5f));
    if (dragHit == Hit::high) set (ParamIDs::highHz, juce::jmax (hz, processor.getParam (ParamIDs::lowHz) * 1.5f));
    if (dragHit == Hit::node && e.getDistanceFromDragStart() > 2)
    {
        set (ParamIDs::node (dragNode, "Hz"), hz);
        const float db = (0.60f - (e.position.y - plot.getY()) / plot.getHeight()) / 0.26f * 12.0f;
        set (ParamIDs::node (dragNode, "Db"), juce::jlimit (-12.0f, 12.0f, db));
    }
}

void Graph::mouseUp (const juce::MouseEvent&) { endDrag(); }

void Graph::mouseDoubleClick (const juce::MouseEvent& e)
{
    endDrag();
    const auto [h, n] = hitTest2 (e.position);
    if (h == Hit::node) { processor.setParam (ParamIDs::node (n, "On"), 0); return; }
    if (h != Hit::none || ! plot.contains (e.position)) return;
    for (int i = 0; i < terso::kNodes; ++i)
        if (processor.getParam (ParamIDs::node (i, "On")) < 0.5f)
        {
            const float db = (0.60f - (e.position.y - plot.getY()) / plot.getHeight()) / 0.26f * 12.0f;
            processor.setParam (ParamIDs::node (i, "Hz"), (float) hzFor (e.position.x));
            processor.setParam (ParamIDs::node (i, "Db"), juce::jlimit (-12.0f, 12.0f, db));
            processor.setParam (ParamIDs::node (i, "Oct"), 1.0f);
            processor.setParam (ParamIDs::node (i, "On"), 1.0f);
            return;
        }
}

void Graph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto [h, n] = hitTest2 (e.position);
    if (h == Hit::node) processor.setParam (ParamIDs::node (n, "Oct"), juce::jlimit (0.2f, 4.0f, processor.getParam (ParamIDs::node (n, "Oct")) * std::exp (w.deltaY * 0.8f)));
}
} // namespace ui

//==============================================================================
using namespace ui;

TersoEditor::TersoEditor (TersoProcessor& p)
    : AudioProcessorEditor (&p), processor (p), graph (p),
      amount  (p, ParamIDs::amount, "Cantidad", u ("Cuánto se recorta lo que sobresale. Empieza en 30 y sube hasta que moleste menos."), colours::cut, true),
      sens    (p, ParamIDs::sensitivity, "Sensibilidad", u ("Cuánto tiene que sobresalir algo para tratarlo como resonancia. Más alto: detecta más."), colours::silk),
      detail  (p, ParamIDs::detail, "Detalle", u ("Bajo: recortes anchos y suaves. Alto: recortes finos, para silbidos y zumbidos."), colours::silk),
      attack  (p, ParamIDs::attack, "Ataque", u ("Lo que tarda en actuar. Más lento deja pasar más los golpes y los comienzos de nota."), colours::silk),
      release (p, ParamIDs::release, u ("Recuperación"), u ("Lo que tarda en soltar cuando la resonancia desaparece."), colours::silk),
      maxCut  (p, ParamIDs::maxCut, "Tope", u ("Ningún recorte pasará de aquí."), colours::silk),
      maxTilt (p, ParamIDs::maxTilt, u ("Inclinación"), u ("Reparte el tope: a la izquierda permite más recorte en graves y menos en agudos; a la derecha, al revés."), colours::silk),
      sib     (p, ParamIDs::sibilance, "Eses", u ("De-esser: baja las eses fuertes sin tocar el resto. A 0 está apagado."), colours::sib),
      link    (p, ParamIDs::link, u ("Enlace estéreo"), u ("100 %: los dos canales reciben el mismo recorte. 0 %: cada uno el suyo."), colours::silk),
      mix     (p, ParamIDs::mix, "Mezcla", u ("Mezcla entre la señal original y la procesada."), colours::silk),
      output  (p, ParamIDs::output, "Salida", u ("Nivel final. El botón Igualar lo ajusta a lo que se ha perdido."), colours::silk),
      character (p, ParamIDs::character, { "Natural", "Firme" }, u ("Natural: no depende del nivel. Firme: además aprieta más en las notas que se disparan.")),
      mode      (p, ParamIDs::mode, { "Estudio", "Directo" }, u ("Estudio: anticipa y es más preciso. Directo: latencia 0, para grabar escuchándote.")),
      stereo    (p, ParamIDs::stereo, { "I/D", "M/S" }, u ("Trabajar en izquierda/derecha o en medio/lados."))
{
    setLookAndFeel (&lnf);
    content.draw = [this] (juce::Graphics& g)
    {
        g.fillAll (colours::bg);
        g.setColour (colours::text); g.setFont (font (25, true));
        g.drawText ("Terso", titleArea, juce::Justification::centredLeft);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (juce::Rectangle<float> (16, 432, 176, 232), 10);
        g.fillRoundedRectangle (juce::Rectangle<float> (204, 432, 820, 128), 10);
        g.fillRoundedRectangle (juce::Rectangle<float> (204, 572, 820, 92), 10);

        auto m = meterArea;
        g.setFont (font (13)); g.setColour (colours::muted);
        g.drawText (u ("Recorte máximo"), m.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (shownCut > 0.05f ? colours::cut : colours::dim); g.setFont (font (22, true));
        g.drawText (shownCut > 0.05f ? "-" + juce::String (shownCut, 1) + " dB" : juce::String ("0 dB"), m, juce::Justification::centredLeft);
    };
    addAndMakeVisible (content);
    graph.setTooltip ({});
    for (juce::Component* c : std::initializer_list<juce::Component*> { &graph, &amount, &sens, &detail, &attack, &release, &maxCut, &maxTilt, &sib,
                                                                        &link, &mix, &output, &character, &mode, &stereo, &presets, &ab, &copyAb, &compare, &listen, &side, &match })
        content.addAndMakeVisible (c);

    presets.onChange = [this] { presetChosen (presets.getSelectedId()); };
    presets.setTextWhenNothingSelected ("Presets");

    ab.setTooltip (u ("Alterna entre dos juegos de ajustes."));
    ab.onClick = [this] { processor.switchSlot(); };
    copyAb.setTooltip (u ("Copia los ajustes actuales al otro juego."));
    copyAb.onClick = [this] { processor.copyToOtherSlot(); };

    compare.setButtonText ("Bypass"); compare.setClickingTogglesState (true);
    compare.setTooltip (u ("Escucha la señal original, sin saltos ni cambio de latencia."));
    compare.setColour (juce::TextButton::buttonOnColourId, colours::text);
    compareAtt = std::make_unique<ButtonAtt> (processor.getState(), ParamIDs::bypass, compare);

    listen.setButtonText (u ("Escuchar lo que quita")); listen.setClickingTogglesState (true);
    listen.setTooltip (u ("Si aquí se reconoce bien la música o la voz, te estás pasando."));
    listen.setColour (juce::TextButton::buttonOnColourId, colours::cut);
    listenAtt = std::make_unique<ButtonAtt> (processor.getState(), ParamIDs::delta, listen);

    side.setClickingTogglesState (true);
    side.setTooltip (u ("Busca las resonancias en la pista elegida en Cadena lateral de Logic y las recorta en esta."));
    sideAtt = std::make_unique<ButtonAtt> (processor.getState(), ParamIDs::sidechain, side);

    match.setTooltip (u ("Sube la salida justo lo que se ha perdido en los últimos segundos. Se queda fija: no se mueve sola."));
    match.onClick = [this] { processor.setParam (ParamIDs::output, juce::jlimit (-12.0f, 12.0f, -processor.getEngine().lossDb.load())); };

    seenPreset = processor.getPresetVersion();
    rebuildPresets();
    if (seenPreset > 0) presets.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) W / H);
    setResizeLimits (W * 3 / 4, H * 3 / 4, W * 2, H * 2);
    setSize (W, H);
    timerCallback();
    startTimerHz (30);
}

TersoEditor::~TersoEditor() { stopTimer(); processor.soloNode.store (-1); setLookAndFeel (nullptr); }

void TersoEditor::paint (juce::Graphics& g) { g.fillAll (colours::bg); }

void TersoEditor::resized()
{
    content.setBounds (0, 0, W, H);
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / W, (float) getHeight() / H));

    titleArea = { 18, 12, 90, 32 };
    presets.setBounds (112, 13, 290, 30);
    ab.setBounds (414, 13, 56, 30);
    copyAb.setBounds (476, 13, 88, 30);
    mode.setBounds (664, 13, 170, 30);
    compare.setBounds (846, 13, 178, 30);
    graph.setBounds (16, 56, W - 32, 364);

    amount.setBounds (24, 446, 160, 206);
    Knob* row[] = { &sens, &detail, &attack, &release, &maxCut, &maxTilt, &sib, &mix };
    int x = 210; for (auto* k : row) { k->setBounds (x, 440, 101, 114); x += 101; }

    meterArea = { 220, 594, 112, 48 };
    character.setBounds (336, 603, 138, 30);
    listen.setBounds (484, 603, 164, 30);
    side.setBounds (658, 603, 116, 30);
    stereo.setBounds (790, 582, 108, 28);
    match.setBounds (908, 582, 106, 28);
    link.setBounds (784, 616, 120, 42); output.setBounds (904, 616, 116, 42);
    for (auto* k : { &link, &output })
    {
        k->slider.setSliderStyle (juce::Slider::LinearHorizontal);
        k->slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 18);
    }
}

void TersoEditor::timerCallback()
{
    graph.tick();
    const float c = processor.getEngine().uiMaxCut.load();
    shownCut += (c > shownCut ? 0.6f : 0.15f) * (c - shownCut);
    content.repaint (meterArea);

    const auto set = [] (juce::TextButton& b, const juce::String& t) { if (b.getButtonText() != t) b.setButtonText (t); };
    set (ab, processor.getSlot() == 0 ? "A | b" : "a | B");
    set (copyAb, processor.getSlot() == 0 ? "Copiar a B" : "Copiar a A");
    const bool sc = processor.getParam (ParamIDs::sidechain) > 0.5f;
    set (side, sc && ! processor.getEngine().scActive.load() ? u ("Lateral: sin señal") : "Cadena lateral");
    const float loss = processor.getEngine().lossDb.load();
    set (match, "Igualar +" + juce::String (juce::jmax (0.0f, -loss), 1));

    if (processor.getPresetVersion() != seenPreset)
    {
        seenPreset = processor.getPresetVersion(); userSelected = -1;
        rebuildPresets(); presets.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    }
}

//==============================================================================
void TersoEditor::rebuildPresets()
{
    presets.clear (juce::dontSendNotification);
    const int mics = TersoProcessor::micPresetsStart;
    presets.addSectionHeading (u ("Por micrófono"));
    for (int i = mics; i < processor.getNumPrograms(); ++i) presets.addItem (processor.getProgramName (i), i + 1);
    presets.addSeparator();
    presets.addSectionHeading (u ("Por fuente"));
    for (int i = 0; i < mics; ++i) presets.addItem (processor.getProgramName (i), i + 1);
    userFiles = TersoProcessor::getUserPresets();
    if (! userFiles.isEmpty())
    {
        presets.addSeparator(); presets.addSectionHeading ("Mis presets");
        for (int i = 0; i < userFiles.size(); ++i) presets.addItem (userFiles[i].getFileNameWithoutExtension(), userBase + i);
    }
    presets.addSeparator();
    presets.addItem (u ("Guardar ajustes actuales…"), saveId);
    if (juce::isPositiveAndBelow (userSelected, userFiles.size()))
        presets.addItem (u ("Mover a la papelera «") + userFiles[userSelected].getFileNameWithoutExtension() + u ("»"), deleteId);
}

void TersoEditor::presetChosen (int id)
{
    if (id <= 0) return;
    if (id <= processor.getNumPrograms()) { processor.setCurrentProgram (id - 1); return; }
    if (id >= userBase && id < userBase + userFiles.size())
    {
        userSelected = id - userBase;
        processor.loadUserPreset (userFiles[userSelected]);
        rebuildPresets(); presets.setSelectedId (id, juce::dontSendNotification);
        return;
    }
    if (id == deleteId && juce::isPositiveAndBelow (userSelected, userFiles.size())) { userFiles[userSelected].moveToTrash(); userSelected = -1; }
    rebuildPresets();
    if (userSelected >= 0) presets.setSelectedId (userBase + userSelected, juce::dontSendNotification);
    else presets.setText ("Presets", juce::dontSendNotification);
    if (id == saveId) askPresetName();
}

void TersoEditor::askPresetName()
{
    auto* w = new juce::AlertWindow ("Guardar preset", "Nombre:", juce::MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel (&lnf);
    w->addTextEditor ("name", {}, {});
    w->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TersoEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int r)
    {
        const auto name = w->getTextEditorContents ("name").trim();
        w->setLookAndFeel (nullptr);
        if (safe == nullptr || r != 1 || ! safe->processor.saveUserPreset (name)) return;
        safe->userFiles = TersoProcessor::getUserPresets(); safe->userSelected = -1;
        for (int i = 0; i < safe->userFiles.size(); ++i)
            if (safe->userFiles[i].getFileNameWithoutExtension() == juce::File::createLegalFileName (name)) safe->userSelected = i;
        safe->rebuildPresets();
        safe->presets.setSelectedId (userBase + safe->userSelected, juce::dontSendNotification);
    }), true);
}
