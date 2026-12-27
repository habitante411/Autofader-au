#include "PluginEditor.h"
#include "shared/MicIcons.h"
#include "shared/WindowSize.h"

namespace go
{
using namespace night;
namespace
{
    constexpr double centres[] = { 210, 95, 500, 1100, 2100, 3600, 6800, 12500, 150 };
    juce::Colour colourOf (int problem) { return hue (centres[problem]); }
    bool shownFor (int problem, bool isVoice) { return isVoice || ! (problem == nasal || problem == unclear || problem == esses); } // solo tienen sentido en una voz
    constexpr const char* icons[] = {
        "M7 9h10l2.5 11h-15zM12 9a3 3 0 1 0 0-6 3 3 0 0 0 0 6", // pesa
        "M12 10a2 2 0 1 0 0 4 2 2 0 0 0 0-4M7.6 7.6a6.2 6.2 0 0 0 0 8.8M16.4 7.6a6.2 6.2 0 0 1 0 8.8M4.6 4.6a10.5 10.5 0 0 0 0 14.8M19.4 4.6a10.5 10.5 0 0 1 0 14.8", // retumbe
        "M12 3l8 4.5v9L12 21l-8-4.5v-9zM4 7.5l8 4.5 8-4.5M12 12v9", // caja
        "M11 3c0 5.5-5.5 8.500-5.500 12.300 0 1.800 1.400 2.700 3 2.700 0.800 2 2 3 3.500 3s2.700-1 3.500-3c1.600 0 3-0.900 3-2.700 0-1.300-0.800-2.600-1.700-4M9.500 16.500h0.010M14.500 16.500h0.010", // nariz
        "M4 4.500h16v12h-8.500l-4 3.700v-3.700H4zM10 8.700a2 2 0 1 1 2.600 1.900c-0.500 0.200-0.600 0.500-0.600 1M12 13.800h0.010", // ¿qué dice?
        "M2.500 12.500l2.500-4 2.700 9 3-14 3 17 2.800-13 2.200 8 2.800-4", // picos
        "M16.800 7c-0.800-1.700-2.500-2.500-4.700-2.500-2.700 0-4.600 1.300-4.600 3.500 0 4.800 9.500 2.700 9.500 7.700 0 2.400-2.100 3.800-5 3.800-2.500 0-4.300-1-5.100-3", // S
        "M3 9h11a3 3 0 1 0-3-3M3 13h15a3 3 0 1 1-3 3M3 17h7a2 2 0 1 1-2 2", // viento
        "M20 4c-7.500 0-12.500 4-12.500 10.500V17M4 20.500l10.500-10.500M7.500 16.500h5.500c4.300-2 6.500-6 7-12.500" }; // pluma

    struct MicRow : juce::PopupMenu::CustomComponent // una línea del menú de micros: dibujo del tipo, dibujo del patrón y nombre
    {
        MicRow (const mics::MicType& m, bool isChosen) : type (mics::typeIcon (juce::String (juce::CharPointer_UTF8 (m.type)))), pattern (mics::patternIcon (juce::String (juce::CharPointer_UTF8 (m.pattern)))), name (tr (m.type)), extra (tr (m.pattern)), chosen (isChosen) {}
        void getIdealSize (int& w, int& h) override { w = 118 + (int) std::ceil (widthOf (font (14.5f), name + "  " + extra)); h = 29; }
        void paint (juce::Graphics& g) override
        {
            const bool lit = isItemHighlighted(); auto r = getLocalBounds().toFloat().reduced (5, 1); if (lit) { g.setColour (ink); g.fillRoundedRectangle (r, 8); } r.removeFromLeft (9); const auto c = lit ? dark : hue (900);
            drawIcon (g, type, r.removeFromLeft (20).withSizeKeepingCentre (20, 20), c, 1.7f); r.removeFromLeft (10); drawIcon (g, pattern, r.removeFromLeft (20).withSizeKeepingCentre (20, 20), lit ? dark : hue (4000), 1.7f); r.removeFromLeft (12); if (chosen) drawIcon (g, icon::check, r.removeFromRight (24).withSizeKeepingCentre (15, 15), lit ? dark : power, 2.8f);
            const auto f = font (14.5f); g.setFont (f); g.setColour (lit ? dark : ink); g.drawText (name, r, juce::Justification::centredLeft); r.removeFromLeft (widthOf (f, name) + 8); g.setColour (lit ? dark : label); g.drawText (extra, r, juce::Justification::centredLeft);
        }
        const juce::Path type, pattern; const juce::String name, extra; const bool chosen;
    };
    juce::PopupMenu::Options under (juce::Component& c) { return juce::PopupMenu::Options().withTargetComponent (c); }

    // Reparto de la ventana
    const juce::Rectangle<int> rail { 16, 62, 212, 664 }, outBox { 16, 738, 212, 96 }, plot { 244, 100, 980, 452 }, cardBox { 244, 648, 980, 186 }; // la ficha va debajo del analizador: nada lo tapa
}

//============================================================================== Columna de problemas
ProblemButton::ProblemButton (Processor& proc, int problem) : Button (problemName (problem)), p (proc), index (problem) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
void ProblemButton::update (bool isSelected) { const float a = p.getAmount (index); if (a == amount && isSelected == selected) return; amount = a; selected = isSelected; repaint(); }

static void tile (juce::Graphics& g, juce::Rectangle<float> box, const char* path, juce::Colour ic) { drawIcon (g, path, box.withSizeKeepingCentre (26, 26), ic, 1.9f); }
void ProblemButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (2); const bool on = amount > 0; const auto col = colourOf (index);
    if (on) { g.setColour (col.withAlpha (selected ? 0.20f : 0.11f)); g.fillRoundedRectangle (r, 16); } else if (over || selected) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (r, 16); }
    if (selected && on) { g.setColour (col.withAlpha (0.75f)); g.drawRoundedRectangle (r.reduced (0.75f), 16, 1.5f); }
    const auto box = r.withHeight (46).withSizeKeepingCentre (46, 46).withY (r.getY() + 8);
    if (on) for (int i = 4; i > 0; --i) { g.setColour (col.withAlpha (0.07f)); g.fillRoundedRectangle (box.expanded ((float) i * 2.5f), 15 + (float) i * 2.5f); }
    g.setGradientFill ({ col.brighter (0.10f), 0, box.getY(), col.darker (0.10f), 0, box.getBottom(), false }); g.fillRoundedRectangle (down ? box.reduced (1.5f) : box, 15); tile (g, box, icons[index], dark);
    if (on) { const auto dot = juce::Rectangle<float> (18, 18).withCentre (box.getTopRight().translated (-2, 2)); g.setColour (juce::Colour (0xff1c1e33)); g.fillEllipse (dot.expanded (2)); g.setColour (juce::Colours::white); g.fillEllipse (dot); drawIcon (g, icon::check, dot.reduced (3), dark, 3.4f); }
    auto t = r.withTrimmedTop (56).withTrimmedBottom (on ? 7 : 2).reduced (3, 0); drawBlock (g, t, getName(), 13, on || over ? ink : juce::Colour (0xffd7daf3), Weight::semi, juce::Justification::centred);
    if (on) { const auto bar = r.withTrimmedTop (r.getHeight() - 7).withHeight (3).withSizeKeepingCentre (56, 3); g.setColour (juce::Colour (0x24ffffff)); g.fillRoundedRectangle (bar, 1.5f); g.setColour (col); g.fillRoundedRectangle (bar.withWidth (juce::jmax (3.0f, bar.getWidth() * amount / 150)), 1.5f); }
    if (hasKeyboardFocus (true)) { g.setColour (ink.withAlpha (0.5f)); g.drawRoundedRectangle (r.reduced (0.75f), 16, 1.5f); }
}

FindButton::FindButton() : Button (tr ("No lo sé, escúchala tú")) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
void FindButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (2); const bool wide = getWidth() > 140; const float a = isEnabled() ? 1.0f : 0.55f; g.setColour (juce::Colours::white.withAlpha (over ? 0.12f : 0.07f)); g.fillRoundedRectangle (r, 16);
    auto box = juce::Rectangle<float> (46, 46).withPosition (wide ? r.getX() + 12 : r.getCentreX() - 23, wide ? r.getCentreY() - 23 : r.getY() + 8); if (down) box.reduce (1.5f, 1.5f);
    juce::ColourGradient c (hue (45).withAlpha (a), box.getX(), box.getY(), hue (14000).withAlpha (a), box.getRight(), box.getBottom(), false); c.addColour (0.25, hue (130).withAlpha (a)); c.addColour (0.5, hue (700).withAlpha (a)); c.addColour (0.75, hue (3000).withAlpha (a)); g.setGradientFill (c); g.fillRoundedRectangle (box, 15); tile (g, box, icon::wand, dark);
    const auto t = wide ? r.withTrimmedLeft (68).withTrimmedRight (8) : r.withTrimmedTop (56).withTrimmedBottom (2).reduced (3, 0); drawBlock (g, t, getName(), 13, ink.withAlpha (a), Weight::semi, wide ? juce::Justification::centredLeft : juce::Justification::centred);
}

//============================================================================== Gráfica
void Graph::paint (juce::Graphics& g) // en una imagen propia: en el Mac, tantos degradados directos a la ventana salen caros
{
    const auto start = juce::Time::getMillisecondCounterHiRes(); const float scale = juce::jlimit (0.5f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); const int cw = juce::roundToInt (scale * (float) getWidth()), ch = juce::roundToInt (scale * (float) getHeight());
    if (canvas.getWidth() != cw || canvas.getHeight() != ch) 
    {
        canvas = juce::Image (juce::Image::RGB, cw, ch, false, juce::SoftwareImageType()); under = canvas.createCopy(); juce::Graphics c (under); c.addTransform (juce::AffineTransform::scale (scale)); c.setOrigin (-getX(), -getY()); Backdrop::background (c, Content::W, Content::H);
    }
    { juce::Graphics c (canvas); c.drawImageAt (under, 0, 0); c.addTransform (juce::AffineTransform::scale (scale)); draw (c); }
    g.setOpacity (1); g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality); g.drawImageTransformed (canvas, juce::AffineTransform::scale (1 / scale)); done = juce::Time::getMillisecondCounterHiRes(); cost += 0.2 * (done - start - cost);
}
void Graph::draw (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat(); const float w = b.getWidth(), h = b.getHeight(), zero = h * 0.40f; const bool off = p.getState().getRawParameterValue ("bypass")->load() > 0.5f; const float live = off ? 0.3f : 1.0f;
    const auto xAt = [&] (double hz) { return xOf (hz, w); }; const auto yDb = [&] (double db) { return zero - (float) db * unit(); };
    for (int d = 20; d <= 10000; d *= 10) for (int m = 1; m < 10 && d * m < 20000; ++m) { if (d * m == 20) continue; const int f = d / 2 * m; if (f <= 20 || f >= 20000) continue; g.setColour (juce::Colours::white.withAlpha (f == 100 || f == 1000 || f == 10000 ? 0.055f : 0.025f)); g.fillRect (xAt (f), 0.0f, 1.0f, h); }
    g.setFont (font (12)); for (int d : { 12, 9, 6, 3, 0, -3, -6, -9, -12, -15, -18 }) { g.setColour (juce::Colours::white.withAlpha (d == 0 ? 0.13f : 0.035f)); g.fillRect (0.0f, yDb (d), w, 1.0f); g.setColour (dim); g.drawText ((d > 0 ? "+" : "") + juce::String (d) + (d == 0 ? " dB" : ""), juce::Rectangle<float> (w - 60, yDb (d) - 18, 52, 16), juce::Justification::centredRight); }

    if (hover >= 0) { const float a = xAt (zones[hover].lo), b2 = xAt (zones[hover].hi); const auto c = hue (zones[hover].centre()); g.setGradientFill ({ c.withAlpha (0.03f), 0, 0, c.withAlpha (0.15f), 0, h, false }); g.fillRect (a, 0.0f, b2 - a, h); }

    // Lo que suena: en gris lo grabado, en color el resultado
    const auto shape = [&] (const std::array<float, kPoints>& v, bool close) { juce::Path q; for (int i = 0; i < kPoints; ++i) { const double hz = pointHz (i), t = juce::jlimit (0.0, 1.0, (v[(size_t) i] + 4.5 * std::log2 (hz / 1000) + 92) / 82); const juce::Point<float> at { xAt (hz), h + 2 - (float) t * h * 0.86f }; if (i == 0) q.startNewSubPath (at); else q.lineTo (at); } if (close) { q.lineTo (w, h + 3); q.lineTo (0, h + 3); q.closeSubPath(); } return q; };
    g.setColour (label.withAlpha (0.2f)); g.fillPath (shape (p.before, true));
    g.setGradientFill (spectrum (0, w, 0.30f * live)); g.fillPath (shape (p.after, true)); g.setGradientFill (spectrum (0, w, 0.85f * live)); g.strokePath (shape (p.after, false), juce::PathStrokeType (1.4f, juce::PathStrokeType::curved));

    // Curva: lo que hace cada corrección en este momento, y la suma
    const auto bands = p.activeBands(); std::array<double, kPoints> sum {};
    const auto toPath = [&] (const std::array<double, kPoints>& db) { juce::Path q; for (int i = 0; i < kPoints; ++i) { const juce::Point<float> at { xAt (pointHz (i)), juce::jlimit (-5.0f, h + 5, yDb (db[(size_t) i])) }; if (i == 0) q.startNewSubPath (at); else q.lineTo (at); } return q; };
    for (int k = 0; k < kProblems; ++k)
    {
        std::array<double, kPoints> one {}, most {}; bool any = false, moves = false;
        for (int s = Processor::slotOf (k, 0); s <= Processor::slotOf (k, 1); ++s) { const auto& m = bands[(size_t) s]; if (! m.on) continue; any = true; const bool dyn = m.dyn == Dyn::dynamic; moves |= dyn; for (int i = 0; i < kPoints; ++i) { one[(size_t) i] += matiz::Engine::bandDb (m, pointHz (i), dyn ? p.movement (s) : 0); most[(size_t) i] += matiz::Engine::bandDb (m, pointHz (i), dyn ? m.range : 0); } }
        if (! any) continue; for (size_t i = 0; i < sum.size(); ++i) sum[i] += one[i];
        auto fill = toPath (one); fill.lineTo (w, zero); fill.lineTo (0, zero); fill.closeSubPath(); g.setColour (colourOf (k).withAlpha ((k == selected ? 0.30f : 0.15f) * live)); g.fillPath (fill);
        if (moves && k == selected) { juce::Path dashed; const float len[] = { 4, 5 }; juce::PathStrokeType (1.3f).createDashedStroke (dashed, toPath (most), len, 2); g.setColour (colourOf (k).withAlpha (0.8f * live)); g.fillPath (dashed); } // hasta dónde puede llegar
    }
    for (int z = 0; z < kZones; ++z)
    {
        const auto m = p.zoneNow (z); if (! m.on) continue; std::array<double, kPoints> one {}; for (int i = 0; i < kPoints; ++i) sum[(size_t) i] += one[(size_t) i] = matiz::Engine::bandDb (m, pointHz (i));
        auto fill = toPath (one); fill.lineTo (w, zero); fill.lineTo (0, zero); fill.closeSubPath(); g.setColour (hue (zones[z].centre()).withAlpha ((z == hover ? 0.24f : 0.13f) * live)); g.fillPath (fill);
    }
    const auto curve = toPath (sum); const juce::PathStrokeType::JointStyle j = juce::PathStrokeType::curved; if (! off) for (auto [size, alpha] : { std::pair { 27.0f, 0.02f }, { 22.0f, 0.03f }, { 17.0f, 0.045f }, { 12.5f, 0.07f }, { 8.5f, 0.12f } }) { g.setGradientFill (spectrum (0, w, alpha)); g.strokePath (curve, juce::PathStrokeType (size, j)); }
    g.setGradientFill (spectrum (0, w, live)); g.strokePath (curve, juce::PathStrokeType (4, j));

    // Zonas que ahora no se oyen (Solo o Mute)
    { const auto open = p.audible(); for (int z = 0; z < kZones; ++z) if (! open[(size_t) z]) { const float a = xAt (zones[z].lo), b2 = xAt (zones[z].hi); g.setColour (juce::Colour (0xc80c0d18)); g.fillRect (a, 0.0f, b2 - a, h); } }

    if (hover >= 0) // cuánto lleva la zona que se señala
    {
        const float v = p.zoneNow (hover).gain, x = xAt (zones[hover].centre()); const auto f = font (13.5f, Weight::semi); const auto text = tr (zones[hover].name) + "  " + (v > 0.05f ? "+" : "") + number (std::abs (v) < 0.05f ? 0 : v, 1) + " dB"; const float tw = widthOf (f, text) + 46; const auto tag = juce::Rectangle<float> (tw, 28).withCentre ({ juce::jlimit (tw * 0.5f + 4, w - tw * 0.5f - 60, x), 20 });
        g.setColour (juce::Colour (0xf01c1e33)); g.fillRoundedRectangle (tag, 14); g.setColour (hue (zones[hover].centre()).withAlpha (0.6f)); g.drawRoundedRectangle (tag, 14, 1); drawIcon (g, icon::updown, tag.withWidth (15).withSizeKeepingCentre (15, 15).translated (11, 0), soft, 2); g.setColour (ink); g.setFont (f); g.drawText (text, tag.withTrimmedLeft (30), juce::Justification::centredLeft);
    }

    // Dónde actúa cada una
    nodes.fill ({ -100, -100 });
    for (int pass = 0; pass < 2; ++pass) for (int k = 0; k < kProblems; ++k)
    {
        if (p.getAmount (k) <= 0 || (k == selected) != (pass == 1)) continue; const double hz = bands[(size_t) Processor::slotOf (k, 0)].freq; const double at = (kPoints - 1) * std::log (hz / 20) / std::log (1000.0); const int i = juce::jlimit (0, kPoints - 2, (int) at); const double db = sum[(size_t) i] + (at - i) * (sum[(size_t) i + 1] - sum[(size_t) i]);
        const juce::Point<float> c { xAt (hz), juce::jlimit (16.0f, h - 16, yDb (db)) }; nodes[(size_t) k] = c; const bool me = k == selected; const auto col = colourOf (k); const auto disc = [&] (float r) { return juce::Rectangle<float> (r * 2, r * 2).withCentre (c); };
        if (me) { g.setColour (col.withAlpha (0.6f)); g.drawEllipse (disc (22), 1.5f); } g.setColour (juce::Colours::white); g.fillEllipse (disc (me ? 13.0f : 10.0f)); g.setColour (col); g.fillEllipse (disc (me ? 9.5f : 7.0f)); if (! me) continue;
        const auto name = problemName (k); const auto f = font (13.5f, Weight::semi); const float tw = widthOf (f, name) + 24; const auto tag = juce::Rectangle<float> (tw, 28).withCentre ({ juce::jlimit (tw * 0.5f + 6, w - tw * 0.5f - 6, c.x), c.y > 60 ? c.y - 42 : c.y + 42 }); g.setColour (juce::Colour (0xf01c1e33)); g.fillRoundedRectangle (tag, 14); g.setColour (col.withAlpha (0.6f)); g.drawRoundedRectangle (tag, 14, 1); g.setColour (ink); g.setFont (f); g.drawText (name, tag, juce::Justification::centred);
    }
}
int Graph::nodeAt (juce::Point<float> at) const { int best = -1; float d = 22; for (int k = 0; k < kProblems; ++k) if (nodes[(size_t) k].getDistanceFrom (at) < d) { d = nodes[(size_t) k].getDistanceFrom (at); best = k; } return best; }
void Graph::setHover (int z) { if (z != hover) { hover = z; repaint(); } }
void Graph::mouseMove (const juce::MouseEvent& e) { const bool node = nodeAt (e.position) >= 0; setHover (node ? -1 : zoneOf (e.position.x)); setMouseCursor (node ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::UpDownResizeCursor); }
void Graph::mouseDown (const juce::MouseEvent& e) { picked = nodeAt (e.position); dragging = -1; from = p.zoneGain (zoneOf (e.position.x)); }
void Graph::mouseDrag (const juce::MouseEvent& e) // arrastrar en vertical mueve el volumen de la zona donde se pulsó
{
    const int z = zoneOf (e.mouseDownPosition.x); auto* const param = p.getState().getParameter (Processor::zoneId (z)); if (param == nullptr) return;
    if (dragging < 0) { if (std::abs (e.getDistanceFromDragStartY()) < 3) return; dragging = z; if (! p.zoneOn (z)) { from = 0; p.setParam (Processor::zoneOnId (z), 1); } param->beginChangeGesture(); setHover (z); }
    param->setValueNotifyingHost (param->convertTo0to1 (juce::jlimit (-12.0f, 12.0f, from - (e.position.y - e.mouseDownPosition.y) / unit() * (e.mods.isShiftDown() ? 0.25f : 1.0f)))); repaint();
}
void Graph::mouseUp (const juce::MouseEvent&)
{
    if (dragging >= 0) { if (auto* param = p.getState().getParameter (Processor::zoneId (dragging))) param->endChangeGesture(); dragging = -1; } else if (picked >= 0 && onPick != nullptr) onPick (picked); picked = -1;
}
void Graph::mouseDoubleClick (const juce::MouseEvent& e) { if (nodeAt (e.position) < 0) p.setParam (Processor::zoneId (zoneOf (e.position.x)), 0); }

//============================================================================== Mandos de zona
ZoneControl::ZoneControl (Processor& proc, int zone) : p (proc), z (zone), colour (hue (zones[zone].centre())), active (tr ("Activa"), {}), solo ("Solo", "S"), mute ("Mute", "M")
{
    const auto name = tr (zones[z].name); setTitle (name); gain.colour = colour; gain.setTitle (name); gain.setTooltip (tr ("Sube o baja esta zona. Doble clic: vuelve a 0")); active.on = colour; solo.on = juce::Colour (0xffffd84d); mute.on = juce::Colour (0xff62c6ff);
    active.setTooltip (tr ("Activa o anula el ajuste de esta zona")); solo.setTooltip (tr ("Solo: escucha únicamente esta zona")); mute.setTooltip (tr ("Mute: deja de oír esta zona mientras escuchas"));
    for (auto* c : std::initializer_list<juce::Component*> { &gain, &active, &solo, &mute }) addAndMakeVisible (c); for (auto* k : { &active, &solo, &mute }) k->setTitle (name + ": " + k->getName());
    att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getState(), Processor::zoneId (z), gain); gain.setTextValueSuffix (" dB"); gain.setDoubleClickReturnValue (true, 0); gain.onDragStart = [this] { p.setParam (Processor::zoneOnId (z), 1); };
    active.onClick = [this] { p.setParam (Processor::zoneOnId (z), p.zoneOn (z) ? 0.0f : 1.0f); update(); }; solo.onClick = [this] { p.solo[(size_t) z] = ! p.solo[(size_t) z]; if (p.solo[(size_t) z]) p.mute[(size_t) z] = false; }; mute.onClick = [this] { p.mute[(size_t) z] = ! p.mute[(size_t) z]; if (p.mute[(size_t) z]) p.solo[(size_t) z] = false; };
    update();
}
void ZoneControl::update()
{
    const bool on = p.zoneOn (z), open = p.audible()[(size_t) z]; const float v = p.zoneGain (z); active.setToggleState (on, juce::dontSendNotification); solo.setToggleState (p.solo[(size_t) z], juce::dontSendNotification); mute.setToggleState (p.mute[(size_t) z], juce::dontSendNotification);
    if (gain.lit != on) { gain.lit = on; gain.repaint(); shown = -99; } if (v != shown || open != heardNow) { shown = v; heardNow = open; repaint(); }
}
void ZoneControl::resized()
{
    gain.setBounds (0, 17, getWidth(), 22); const int w = 27, gap = juce::jmin (6, (getWidth() - 3 * w) / 2); int x = (getWidth() - 3 * w - 2 * gap) / 2; for (auto* k : { &active, &solo, &mute }) { k->setBounds (x, 42, w, 22); x += w + gap; }
}
void ZoneControl::paint (juce::Graphics& g)
{
    const float a = heardNow ? 1.0f : 0.4f; auto r = getLocalBounds().withHeight (18).reduced (1, 0); const auto v = std::abs (shown) < 0.05f ? juce::String ("0") : (shown > 0 ? "+" : "") + number (shown, 1); const auto f = font (12.5f, Weight::semi);
    g.setFont (f); g.setColour ((p.zoneOn (z) ? ink : dim).withMultipliedAlpha (a)); const int vw = (int) std::ceil (widthOf (f, v)) + 2; g.drawText (v, r.removeFromRight (vw), juce::Justification::centredRight); g.setColour (hue (zones[z].centre(), 0.38f, 0.92f).withMultipliedAlpha (a)); g.drawFittedText (tr (zones[z].name), r.withTrimmedRight (4), juce::Justification::centredLeft, 1, 0.7f);
}
void ZoneControl::Key::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto r = getLocalBounds().toFloat(); const bool lit = getToggleState(), power = letter.isEmpty(); const auto c = lit ? power ? on : dark : over ? ink : faint; g.setColour (lit ? power ? on.withAlpha (0.2f) : on : juce::Colours::white.withAlpha (over ? 0.12f : 0.06f)); g.fillRoundedRectangle (r, 7);
    if (power) drawIcon (g, icon::power, r.withSizeKeepingCentre (13, 13), c, 2.6f); else { g.setColour (c); g.setFont (font (12, Weight::semi)); g.drawText (letter, r, juce::Justification::centred); }
}

//============================================================================== Explicación
void Card::set (int i, const Story& s, const juce::String& t, const juce::String& m)
{
    if (i == problem && t == idle && m == micText && s.badge == story.badge && s.measured == story.measured && s.action == story.action && s.cause == story.cause && s.tip == story.tip) return;
    problem = i; story = s; idle = t; micText = m; setTitle (i < 0 ? t : problemName (i)); setDescription (s.measured + " " + s.cause + " " + s.action + " " + s.tip); repaint();
}
void Card::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced ((float) margin); drawPanel (g, b);
    if (problem < 0)
    {
        const auto r = b.reduced (40, 20); const float a = heightOf (idle, 16, r.getWidth(), Weight::semi), c = micText.isEmpty() ? 0 : heightOf (micText, 13.5f, r.getWidth()) + 14, y = r.getCentreY() - (a + c) * 0.5f;
        drawBlock (g, { r.getX(), y, r.getWidth(), a + 1 }, idle, 16, ink, Weight::semi, juce::Justification::centredTop); if (c > 0) drawBlock (g, { r.getX(), y + a + 14, r.getWidth(), c }, micText, 13.5f, label, Weight::medium, juce::Justification::centredTop); return;
    }
    const auto col = colourOf (problem), words = hue (centres[problem], 0.42f); auto r = b.reduced (22, 13); r.removeFromLeft (142); // el mando va a la izquierda
    g.setColour (juce::Colour (0x16ffffff)); g.fillRect (r.getX() - 4, b.getY() + 20, 1.0f, b.getHeight() - 40); r.removeFromLeft (16);
    auto head = r.removeFromTop (32); g.setColour (col); g.fillEllipse (juce::Rectangle<float> (13, 13).withCentre ({ head.getX() + 7, head.getCentreY() })); head.removeFromLeft (24);
    const auto f = font (19, Weight::title); const auto title = problemName (problem); g.setColour (ink); g.setFont (f); g.drawText (title, head, juce::Justification::centredLeft); head.removeFromLeft (widthOf (f, title) + 14);
    if (story.badge.isNotEmpty()) { const auto bf = font (12.5f, Weight::semi); const auto tag = head.withSizeKeepingCentre (head.getWidth(), 24).withWidth (widthOf (bf, story.badge) + 22); g.setColour (col.withAlpha (0.18f)); g.fillRoundedRectangle (tag, 12); g.setColour (words); g.setFont (bf); g.drawText (story.badge, tag, juce::Justification::centred); }
    r.removeFromTop (9); const juce::Colour body { 0xffdfe2f7 }; const auto halves = [] (juce::Rectangle<float> q, float part) { auto l = q.removeFromLeft (q.getWidth() * part - 12); q.removeFromLeft (24); return std::pair { l, q }; };
    // Los cuatro textos, al mismo tamaño: el mayor con el que caben todos
    const bool full = story.cause.isNotEmpty() || story.tip.isNotEmpty(); const float part = full ? 0.5f : 0.6f, lw = halves (r, part).first.getWidth(), rw = halves (r, part).second.getWidth(); float size = 14.5f, top = 0;
    for (; size > 10; size -= 0.5f) { top = 17 + juce::jmax (heightOf (story.measured, size, lw), heightOf (full ? story.cause : story.action, size, rw)); if (top + (full ? 23 + juce::jmax (heightOf (story.action, size, lw), heightOf (story.tip, size, rw)) : 0) <= r.getHeight()) break; }
    const auto cell = [&] (juce::Rectangle<float> q, const char* name, const juce::String& text) { if (text.isEmpty()) return; g.setColour (words); g.setFont (font (12.5f, Weight::semi)); g.drawText (tr (name), q.removeFromTop (17), juce::Justification::centredLeft); drawBlock (g, q.withTrimmedBottom (-4), text, size, body); };
    const auto [a, c] = halves (r.removeFromTop (full ? top : r.getHeight()), part); cell (a, "Qué he medido", story.measured); if (! full) { cell (c, "Qué hago", story.action); return; }
    r.removeFromTop (6); const auto [d, e] = halves (r, part); cell (c, "Por qué suele pasar", story.cause); cell (d, "Qué hago", story.action); cell (e, "La próxima vez que grabes", story.tip);
}

//============================================================================== Fondo
void Backdrop::background (juce::Graphics& g, int width, int height)
{
    g.fillAll (juce::Colour (0xff0c0d18)); { juce::Graphics::ScopedSaveState keep (g); g.addTransform (juce::AffineTransform::scale (1, 0.56f)); const float cx = (float) width * 0.6f, cy = (float) height * 0.3f / 0.56f; g.setGradientFill ({ juce::Colour (0xff1e2040), cx, cy, juce::Colour (0xff0c0d18), cx + 760, cy, true }); g.fillRect (0, 0, width, (int) ((float) height / 0.56f) + 1); }
}
void Backdrop::paint (juce::Graphics& g)
{
    background (g, getWidth(), getHeight());
    const auto f = font (27, Weight::title); const juce::Rectangle<float> logo (28, 12, 200, 38); g.setFont (f); g.setGradientFill (spectrum (logo.getX() - 10, logo.getX() + widthOf (f, "Matiz Go"))); g.drawText ("Matiz Go", logo, juce::Justification::centredLeft);
    drawPanel (g, rail.toFloat(), 18); drawPanel (g, outBox.toFloat(), 18); g.setColour (ink); g.setFont (font (16, Weight::semi)); g.drawFittedText (tr ("¿Qué le notas?"), rail.withHeight (44).translated (0, 2), juce::Justification::centred, 1, 0.8f);
    // Frecuencias y zonas con nombre
    const auto xAt = [] (double hz) { return (float) plot.getX() + Graph::xOf (hz, (float) plot.getWidth()); }; g.setFont (font (12)); g.setColour (dim); for (int hz : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 }) g.drawText (hz >= 1000 ? juce::String (hz / 1000) + " k" : juce::String (hz), juce::Rectangle<float> (50, 16).withCentre ({ xAt (hz), (float) plot.getBottom() + 11 }), juce::Justification::centred);
}

//============================================================================== Ventana
Content::Content (Processor& proc) : p (proc), source ({ tr ("Voz"), tr ("Instrumento") }), listen ({ tr ("Antes"), tr ("Después"), tr ("Solo lo que cambia") }), graph (proc)
{
    setLookAndFeel (&look);
    for (auto* c : std::initializer_list<juce::Component*> { &backdrop, &graph, &card, &preset, &previous, &next, &source, &mic, &size, &language, &power, &findOut, &again, &listen, &amount, &remove, &output }) addAndMakeVisible (c);
    for (int i = 0; i < kProblems; ++i)
    {
        auto& b = problems[(size_t) i]; b = std::make_unique<ProblemButton> (p, i); addAndMakeVisible (*b);
        // Tocar uno apagado lo enciende; uno encendido, enseña su explicación; otra vez, lo apaga
        b->onClick = [this, i] { if (p.getAmount (i) <= 0 || selected == i) p.toggle ((Problem) i); select (i); };
    }
    for (int z = 0; z < kZones; ++z) { strip[(size_t) z] = std::make_unique<ZoneControl> (p, z); addAndMakeVisible (*strip[(size_t) z]); }
    addChildComponent (hearAll); hearAll.setButtonText (tr ("Oír todo")); hearAll.fill = juce::Colour (0xffffd84d); hearAll.text = dark; hearAll.onClick = [this] { p.hearAll(); refresh(); };
    graph.onPick = [this] (int k) { select (k); };
    preset.chevron = mic.chevron = true; preset.fill = pillStrong; preset.text = juce::Colours::white; preset.onClick = [this] { showPresets(); }; mic.onClick = [this] { showMics(); }; language.onClick = [this] { showLanguages(); }; size.onClick = [this] { showSizes(); };
    previous.onClick = [this] { choosePreset (juce::jmax (0, p.getCurrentProgram() - 1)); }; next.onClick = [this] { choosePreset (juce::jmin (p.getNumPrograms() - 1, p.getCurrentProgram() + 1)); };
    const auto name = [] (juce::Button& b, const juce::String& t) { b.setTooltip (t); b.setTitle (t); }; name (previous, tr ("Preset anterior")); name (next, tr ("Preset siguiente")); name (language, tr ("Idioma")); name (size, tr ("Tamaño de la ventana")); name (power, tr ("Enciende o apaga Matiz Go"));
    power.onClick = [this] { p.setParam ("bypass", p.getState().getRawParameterValue ("bypass")->load() > 0.5f ? 0.0f : 1.0f); refresh(); };
    source.onPick = [this] (int i) { p.setSource (i == 0); if (i == 1 && selected >= 0 && ! shownFor (selected, false)) selected = -1; resized(); refresh(); };
    findOut.onClick = [this] { selected = -1; p.findOut(); refresh(); };
    again.setButtonText (tr ("Escuchar otra vez")); again.setTooltip (tr ("Olvida lo que ha oído y vuelve a ajustarse a lo que suene ahora")); again.onClick = [this] { p.listenAgain(); refresh(); };
    remove.setButtonText (tr ("Quitar")); remove.onClick = [this] { if (selected >= 0 && p.getAmount (selected) > 0) p.toggle ((Problem) selected); refresh(); };
    listen.onPick = [this] (int i) { using M = Processor::Monitor; p.monitor = i == 0 ? M::before : i == 1 ? M::after : M::change; refresh(); };
    amount.setTooltip (tr ("100 % es lo que te recomiendo")); amount.setTitle (tr ("Cantidad")); amount.mark = 100; output.setTitle (tr ("Volumen de salida")); output.setTooltip (tr ("Volumen de salida"));
    outputAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getState(), "output", output); output.setTextValueSuffix (" dB"); output.setDoubleClickReturnValue (true, 0);
    for (int i = 0; i < kProblems && selected < 0; ++i) if (p.getAmount (i) > 0) selected = i;
    setSize (W, H); refresh();
}
Content::~Content() { setLookAndFeel (nullptr); }

void Content::resized()
{
    backdrop.setBounds (getLocalBounds()); graph.setBounds (plot);
    int x = plot.getX(); const auto put = [&] (juce::Component& c, int w, int gap = 8) { c.setBounds (x, 14, w, 34); x += w + gap; }; put (preset, 268); put (previous, 34); put (next, 34, 16); put (source, juce::jmin (230, source.idealWidth()));
    int right = W - 16; const auto putRight = [&] (juce::Component& c, int w, int gap = 8) { right -= w; c.setBounds (right, 14, w, 34); right -= gap; }; putRight (power, 34); putRight (language, 52); putRight (size, 74); putRight (mic, juce::jmin (260, right - x - 8));
    // Columna: de dos en dos; el último hueco es «escúchala tú»
    const bool v = p.isVoice(); int n = 0; for (int i = 0; i < kProblems; ++i) n += shownFor (i, v); const auto keys = rail.withTrimmedTop (46).withHeight (530).reduced (8, 0); const int w = keys.getWidth() / 2, h = keys.getHeight() / 5; int k = 0;
    const auto place = [&] (int slot, bool full) { return juce::Rectangle<int> (keys.getX() + (full ? 0 : w * (slot % 2)), keys.getY() + h * (slot / 2), full ? w * 2 : w, h); };
    for (int i = 0; i < kProblems; ++i) { auto& b = *problems[(size_t) i]; b.setVisible (shownFor (i, v)); if (b.isVisible()) b.setBounds (place (k++, false)); }
    findOut.setBounds (n % 2 == 0 ? place (n, true).withHeight (76) : place (n, false)); again.setBounds (rail.getX() + 12, rail.getBottom() - 42, rail.getWidth() - 24, 32);
    const int lw = juce::jmin (640, listen.idealWidth()); listen.setBounds (plot.getX(), 58, lw, 34); const int aw = (int) widthOf (font (14), hearAll.getButtonText()) + 32; hearAll.setBounds (W - 16 - aw, 60, aw, 30);
    for (int z = 0; z < kZones; ++z) { const auto at = [] (double hz) { return plot.getX() + juce::roundToInt (Graph::xOf (hz, (float) plot.getWidth())); }; strip[(size_t) z]->setBounds (at (zones[z].lo) + 4, plot.getBottom() + 22, at (zones[z].hi) - at (zones[z].lo) - 8, 66); } output.setBounds (outBox.reduced (14, 0).withY (outBox.getY() + 34).withHeight (26)); placeCard();
}
void Content::placeCard()
{
    card.setBounds (cardBox.expanded (Card::margin)); amount.setBounds (cardBox.getX() + 26, cardBox.getY() + 14, 122, 122); remove.setBounds (cardBox.getRight() - 122, cardBox.getY() + 12, 104, 32);
}

void Content::refresh()
{
    const bool v = p.isVoice(); source.choose (v ? 0 : 1); if (problems[nasal]->isVisible() != v) resized();
    // Tras «escúchala tú», enseña lo primero que ha encontrado
    if (p.takeNews()) { selected = -1; float worst = -1; for (int i = 0; i < kProblems; ++i) if (p.getAmount (i) > 0 && p.getFix (i).severity > worst) { worst = p.getFix (i).severity; selected = i; } }
    for (int i = 0; i < kProblems; ++i) problems[(size_t) i]->update (i == selected);
    const auto set = [] (juce::Button& b, const juce::String& t) { if (b.getButtonText() != t) b.setButtonText (t); };
    set (preset, p.matchesProgram() ? p.getProgramName (p.getCurrentProgram()) : tr ("Presets")); set (language, juce::String (lang::info ((int) lang::current()).code).toUpperCase()); set (size, juce::String (sizeNow != nullptr ? sizeNow() : 100) + " %");
    const auto* m = findMic (p.mic); set (mic, m == nullptr ? tr ("Micro") : tr (m->type)); if (p.mic != micDrawn) { micDrawn = p.mic; mic.art[0] = m == nullptr ? juce::Path() : mics::typeIcon (juce::String (juce::CharPointer_UTF8 (m->type))); mic.art[1] = m == nullptr ? juce::Path() : mics::patternIcon (juce::String (juce::CharPointer_UTF8 (m->pattern))); const auto what = tr ("Adapta las correcciones y los consejos a tu micro."); mic.setTooltip (m == nullptr ? what : micName (*m) + ". " + what); mic.setTitle (m == nullptr ? tr ("Micro") : micName (*m)); mic.repaint(); } findOut.setEnabled (! p.isSearching());
    const bool off = p.getState().getRawParameterValue ("bypass")->load() > 0.5f; if (const auto c = off ? pillStrong : night::power; power.fill != c) { power.fill = c; power.text = off ? faint : juce::Colour (0xff0c1a10); power.repaint(); }
    const auto mon = p.monitor.load(); listen.choose (mon == Processor::Monitor::before ? 0 : mon == Processor::Monitor::after ? 1 : 2);
    if (selected != attached)
    {
        attached = selected; amountAtt.reset(); amount.setVisible (selected >= 0); remove.setVisible (selected >= 0);
        if (selected >= 0) { amountAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getState(), Processor::amountId (selected), amount); amount.setTextValueSuffix (" %"); amount.setDoubleClickReturnValue (true, 100); amount.colour = colourOf (selected); amount.repaint(); }
    }
    if (selected >= 0) remove.setEnabled (p.getAmount (selected) > 0);
    const bool omni = m != nullptr && juce::String (m->pattern).startsWith ("omni");
    card.set (selected, selected < 0 ? Story() : explain ((Problem) selected, p.getFix (selected), p.getAmount (selected), p.isPending (selected) && p.getAmount (selected) > 0, v, omni, p.shareOf (selected), p.effectOf (selected).why), p.isSearching() ? tr ("Dale al play para que la oiga") : p.foundNothing() ? tr ("No encuentro ningún problema claro. Si algo te molesta, tócalo tú.") : tr ("Toca lo que notes y te explico qué pasa y cómo lo arreglo."), m == nullptr ? juce::String() : micName (*m) + ". " + (micNote (*m) + " " + tr ("Adapta las correcciones y los consejos a tu micro.")).trim());
    for (auto& z : strip) z->update(); const bool partial = p.partial(); if (hearAll.isVisible() != partial) { hearAll.setVisible (partial); drawn = -1e30; }
    graph.selected = selected;
    // Repinta solo lo que ha cambiado
    double now = selected * 7 + (off ? 3 : 0) + p.matchDb.load(); for (size_t i = 0; i < p.after.size(); ++i) now += (double) (i + 1) * (std::round (p.after[i] * 10) * 1.37 + std::round (p.before[i] * 10)); for (int k = 0; k < kProblems * 2; ++k) now += (k + 1) * 3.1 * p.movement (k); for (int k = 0; k < kProblems; ++k) now += (k + 1) * 0.73 * p.getAmount (k) + (k + 5) * (double) p.getFix (k).hz + (k + 3) * (double) p.getFix (k).db + (k + 2) * 0.41 * p.effectOf (k).weight;
    { const auto open = p.audible(); for (int z = 0; z < kZones; ++z) now += (z + 1) * (0.317 * p.zoneNow (z).gain + (open[(size_t) z] ? 0.0117 : 0)); }
    if (now != drawn && graph.rested()) { drawn = now; graph.repaint(); repaint (noteBox()); }
    if (const double h = p.heard(); h != heardDrawn) { heardDrawn = h; repaint (rail.withTop (again.getY() - 40)); }
    if (const double o = output.getValue() * 100 + p.peakOut.load(); o != outDrawn) { outDrawn = o; repaint (outBox); }
}

void Content::paintOverChildren (juce::Graphics& g) // lo que cambia solo: cuánto ha oído, el nivel y el aviso
{
    if (g.clipRegionIntersects (rail))
    {
        const double heard = p.heard(); const juce::Rectangle<float> bar ((float) rail.getX() + 16, (float) again.getY() - 13, (float) rail.getWidth() - 32, 5); g.setColour (juce::Colour (0x18ffffff)); g.fillRoundedRectangle (bar, 2.5f);
        if (heard > 0.01) { juce::Graphics::ScopedSaveState keep (g); g.reduceClipRegion (bar.withWidth (juce::jmax (5.0f, bar.getWidth() * (float) heard)).getSmallestIntegerContainer()); g.setGradientFill (spectrum (bar.getX(), bar.getRight())); g.fillRoundedRectangle (bar, 2.5f); }
        g.setColour (label); g.setFont (font (12)); g.drawFittedText (heard >= 1 ? tr ("Ya la he oído") : heard > 0.01 ? tr ("Escuchando: {1} %", juce::String (juce::roundToInt (heard * 100))) : tr ("Dale al play para que la oiga"), bar.toNearestInt().withHeight (18).translated (0, -20), juce::Justification::centred, 1, 0.75f);
    }
    if (g.clipRegionIntersects (outBox))
    {
        const auto r = outBox.reduced (16, 0).toFloat(); g.setColour (label); g.setFont (font (12.5f)); g.drawFittedText (tr ("Volumen de salida"), r.withY (r.getY() + 11).withHeight (18).withTrimmedRight (66).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        const auto o = output.getValue(); g.setColour (ink); g.setFont (font (13, Weight::semi)); g.drawText ((o > 0.05 ? "+" : "") + number (std::abs (o) < 0.05 ? 0 : (float) o, 1) + " dB", r.withY (r.getY() + 11).withHeight (18), juce::Justification::centredRight);
        const float db = juce::Decibels::gainToDecibels (p.peakOut.load(), -99.0f); const juce::Rectangle<float> bar (r.getX(), r.getBottom() - 25, r.getWidth() - 44, 8); g.setColour (juce::Colour (0x18ffffff)); g.fillRoundedRectangle (bar, 4);
        if (db > -60) { juce::Graphics::ScopedSaveState keep (g); g.reduceClipRegion (bar.withWidth (juce::jmax (6.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60) / 60))).getSmallestIntegerContainer()); g.setGradientFill (spectrum (bar.getX(), bar.getRight())); g.fillRoundedRectangle (bar, 4); g.setColour (alarm); if (db > -0.1f) g.fillRoundedRectangle (bar, 4); }
        g.setColour (db > -0.1f ? alarm : label); g.setFont (font (12)); if (db > -90) g.drawText (number (db, 1), r.withY (bar.getCentreY() - 9).withHeight (18), juce::Justification::centredRight);
    }
    if (g.clipRegionIntersects (noteBox()))
    {
        if (hearAll.isVisible()) { g.setColour (juce::Colour (0xffffd84d)); g.setFont (font (12.5f)); g.drawFittedText (tr ("Ahora solo oyes una parte. El bounce «Offline» sale completo."), noteBox().withRight (hearAll.getX() - 10), juce::Justification::centredLeft, 1, 0.75f); }
        else { const float m = p.matchDb.load(); g.setColour (label); g.setFont (font (12.5f)); g.drawFittedText (tr ("Mismo volumen: «Antes» se ajusta {1} dB para que no te engañe el oído", (m >= 0.05f ? "+" : "") + number (std::abs (m) < 0.05f ? 0 : m, 1)), noteBox(), juce::Justification::centredLeft, 1, 0.75f); }
    }
    if (g.clipRegionIntersects (cardBox))
    {
        if (selected >= 0) { const auto a = amount.getBounds(); g.setFont (font (13, Weight::semi)); g.setColour (soft); g.drawFittedText (tr ("Cantidad"), a.withY (a.getBottom() + 2).withHeight (18), juce::Justification::centred, 1, 0.75f); }
    }
}

//============================================================================== Menús
void Content::choosePreset (int i)
{
    p.setCurrentProgram (i); p.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true)); selected = -1; float most = 0; for (int k = 0; k < kProblems; ++k) if (p.getAmount (k) > most) { most = p.getAmount (k); selected = k; } refresh();
}
void Content::showPresets()
{
    juce::PopupMenu m; m.setLookAndFeel (&look); m.addSectionHeader (tr ("Presets")); for (int i = 0; i < p.getNumPrograms(); ++i) m.addItem (i + 1, p.getProgramName (i), true, i == p.getCurrentProgram());
    m.showMenuAsync (under (preset), [safe = SafePointer<Content> (this)] (int r) { if (safe != nullptr && r > 0) safe->choosePreset (r - 1); });
}
juce::PopupMenu Content::micMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&look); m.addSectionHeader (tr ("Adapta las correcciones y los consejos a tu micro.")); m.addItem (1, tr ("No sé cuál es"), true, findMic (p.mic) == nullptr); m.addSeparator(); int i = 2; for (const auto& t : mics::all()) m.addCustomItem (i++, std::make_unique<MicRow> (t, p.mic == micCode (t)), nullptr, micName (t));
    return m;
}
void Content::showMics()
{
    auto m = micMenu();
    m.showMenuAsync (under (mic), [safe = SafePointer<Content> (this)] (int r) { if (safe == nullptr || r <= 0) return; safe->p.setMic (r == 1 ? juce::String() : micCode (mics::all()[(size_t) r - 2])); safe->refresh(); });
}
void Content::showLanguages()
{
    juce::PopupMenu m; m.setLookAndFeel (&look); m.addSectionHeader (tr ("Idioma")); for (int i = 0; i < 10; ++i) m.addItem (i + 1, lang::nativeName (i), true, i == (int) lang::current());
    m.showMenuAsync (under (language), [safe = SafePointer<Content> (this)] (int r) { if (safe != nullptr && r > 0) { lang::choose (r - 1); if (safe->onLanguage != nullptr) safe->onLanguage(); } });
}
void Content::showSizes()
{
    juce::PopupMenu m; m.setLookAndFeel (&look); m.addSectionHeader (tr ("Tamaño de la ventana")); for (int s : winsize::steps) m.addItem (s, juce::String (s) + " %", true, sizeNow != nullptr && s == sizeNow());
    m.showMenuAsync (under (size), [safe = SafePointer<Content> (this)] (int r) { if (safe != nullptr && r > 0 && safe->onSize != nullptr) { safe->onSize (r); if (safe != nullptr) safe->refresh(); } });
}

//============================================================================== Marco: escala el contenido
Editor::Editor (Processor& proc) : AudioProcessorEditor (proc), p (proc)
{
    addTexts(); const auto start = winsize::initial (Content::W, Content::H, p.viewW, "MatizGo");
    limits.setFixedAspectRatio ((double) Content::W / Content::H); limits.setSizeLimits (Content::W / 2, Content::H / 2, Content::W * 2, Content::H * 2); setConstrainer (&limits); setResizable (true, true);
    rebuild(); setSize (start.x, start.y); openedW = getWidth(); startTimerHz (24);
}
Editor::~Editor() { stopTimer(); if (getWidth() != openedW) winsize::remember ("MatizGo", juce::roundToInt (100.0 * getWidth() / Content::W)); } // también si se cambió arrastrando la esquina
void Editor::rebuild()
{
    content = std::make_unique<Content> (p); addAndMakeVisible (*content); content->toBack(); shownLanguage = (int) lang::current();
    content->sizeNow = [this] { return juce::roundToInt (100.0 * getWidth() / Content::W); };
    content->onSize = [this] (int percent) { const int fit = juce::jmin (percent, winsize::fits (Content::W, Content::H, this)); const auto s = winsize::at (Content::W, Content::H, fit); setSize (s.x, s.y); winsize::remember ("MatizGo", fit); };
    content->onLanguage = [safe = SafePointer<Editor> (this)] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->rebuild(); safe->p.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withParameterInfoChanged (true).withProgramChanged (true)); } }); };
    resized(); content->refresh();
}
void Editor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff0c0d18)); }
void Editor::resized()
{
    if (content == nullptr || getWidth() <= 0) return;
    content->setTransform (juce::AffineTransform::scale ((float) getWidth() / Content::W, (float) getHeight() / Content::H)); if (openedW > 0) p.viewW = getWidth(); content->refresh();
}
void Editor::timerCallback() { if (shownLanguage != (int) lang::current()) rebuild(); else refresh(); } // otra ventana puede haber cambiado el idioma
} // namespace go
