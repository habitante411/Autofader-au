#include "PluginEditor.h"
using namespace matiz;

namespace
{
    juce::String signedDb (float v, int dec = 1) { return (v > 0 ? "+" : "") + juce::String (v, dec) + " dB"; }
    const char* const shapeNames[] = { "Campana", "Estante de graves", "Estante de agudos", "Corte de graves", "Corte de agudos", "Muesca", "Paso banda", "Estante inclinado", "Inclinación", "Pasa todo (solo fase)" };
    const char* const placeNames[] = { "Estéreo", "Izquierda", "Derecha", "Medio", "Lados" };
    const char* const placeTags[] = { "", "I|canal", "D|canal", "M", "S" };
}

namespace ui
{
//============================================================================== Formas
ShapePicker::ShapePicker() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
void ShapePicker::attach (juce::AudioProcessorValueTreeState& state, const juce::String& id) { att = std::make_unique<juce::ParameterAttachment> (*state.getParameter (id), [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr); att->sendInitialUpdate(); }
int ShapePicker::cellAt (juce::Point<int> q) const { return juce::jlimit (0, 4, q.x * 5 / juce::jmax (1, getWidth())) + 5 * juce::jlimit (0, 1, q.y * 2 / juce::jmax (1, getHeight())); }
juce::String ShapePicker::getTooltip() { return tr (shapeNames[cellAt (getMouseXYRelative())]); }
void ShapePicker::mouseDown (const juce::MouseEvent& e) { const int i = cellAt (e.getPosition()); if (att != nullptr) att->setValueAsCompleteGesture ((float) i); if (onEdit != nullptr) onEdit (i); }
void ShapePicker::paint (juce::Graphics& g)
{
    const float w = (float) getWidth() / 5, h = (float) getHeight() / 2;
    for (int i = 0; i < kNumShapes; ++i)
    {
        const auto r = juce::Rectangle<float> (w * (float) (i % 5), h * (float) (i / 5), w, h).reduced (2.5f); if (i == selected) { g.setColour (accent.withAlpha (0.16f)); g.fillRoundedRectangle (r.expanded (2), 9); }
        look::drawKey (g, r, 7, i == selected ? accent : colours::theme.keyTop, i == selected ? accent.darker (0.12f) : colours::theme.key);
        const auto c = r.reduced (8, 12); juce::Path path;
        if ((Shape) i == Shape::allPass) { path.addEllipse (juce::Rectangle<float> (c.getHeight(), c.getHeight()).withCentre (c.getCentre())); path.startNewSubPath (c.getCentreX(), c.getY() - 2); path.lineTo (c.getCentreX(), c.getBottom() + 2); }
        else
        {
            SectionList l; buildSections (l, (Shape) i, 1, (Shape) i == Shape::flatTilt ? 7 : 9, i == 0 || i == 5 || i == 6 ? 1.4 : 0.71, i == 3 || i == 4 ? 18 : 12); const bool drop = i == 5 || i == 6 || i == 3 || i == 4;
            for (int k = 0; k <= 30; ++k)
            {
                const double db = 20 * std::log10 (std::abs (analogResponse (l, std::exp2 ((k - 15) / 5.0))) + 1e-6); const float y = drop ? juce::jmap ((float) juce::jmax (-20.0, db), -20.0f, 2.0f, c.getBottom(), c.getY()) : juce::jmap ((float) juce::jlimit (-11.0, 11.0, db), -11.0f, 11.0f, c.getBottom(), c.getY());
                const float x = c.getX() + c.getWidth() * (float) k / 30; if (k == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
            }
        }
        g.setColour (i == selected ? colours::bg : colours::muted); g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

//============================================================================== Umbral
void ThresholdMeter::setBand (MatizProcessor* proc, int b)
{
    att.reset(); p = proc; band = b; if (p == nullptr) return;
    att = std::make_unique<juce::ParameterAttachment> (*p->getState().getParameter (ParamIDs::band (b, fThresh)), [this] (float v) { value = v; repaint(); }, nullptr); att->sendInitialUpdate();
}
void ThresholdMeter::paint (juce::Graphics& g)
{
    if (p == nullptr) return;
    const float now = p->getEngine().uiLevel[(size_t) band].load(); shown += (now > shown ? 0.6f : 0.2f) * (now - shown);
    auto b = getLocalBounds().toFloat(); g.setFont (font (12, true)); g.setColour (colours::muted); const auto head = b.removeFromTop (18);
    g.drawText (tr ("Umbral"), head, juce::Justification::centredLeft); g.setColour (colours::text); g.drawText (juce::String (value, 1) + " dB", head, juce::Justification::centredRight);
    b = b.removeFromTop (22).reduced (0, 2); look::drawWell (g, b, 6); const auto in = b.reduced (3);
    const auto xOf = [&] (float db) { return b.getX() + b.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 80) / 100); };
    const float xl = xOf (shown), xt = xOf (value); g.setColour (accent.withAlpha (0.35f)); if (xl > in.getX() + 2) g.fillRoundedRectangle (in.withRight (juce::jmin (xl, in.getRight())), 3);
    const bool under = p->getBand (band, fBelow) > 0.5f; g.setColour (accent);
    if (! under && xl > xt) g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xt, in.getY(), juce::jmin (xl, in.getRight()), in.getBottom())); if (under && xl < xt) g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmax (xl, in.getX()), in.getY(), xt, in.getBottom()));
    g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (xt - 3, b.getY() - 2, 6, b.getHeight() + 4, 3); g.setColour (juce::Colours::white); g.fillRoundedRectangle (xt - 2, b.getY() - 1, 4, b.getHeight() + 2, 2);
}
void ThresholdMeter::mouseDown (const juce::MouseEvent& e) { if (att == nullptr) return; att->beginGesture(); mouseDrag (e); }
void ThresholdMeter::mouseDrag (const juce::MouseEvent& e) { if (att != nullptr) att->setValueAsPartOfGesture (juce::jlimit (-80.0f, 20.0f, -80 + 100 * (float) e.x / (float) juce::jmax (1, getWidth()))); }
void ThresholdMeter::mouseUp (const juce::MouseEvent&) { if (att != nullptr) att->endGesture(); }

//============================================================================== Gráfica
Graph::Graph (MatizProcessor& proc) : p (proc) { setWantsKeyboardFocus (false); }

void Graph::resized()
{
    auto b = getLocalBounds().toFloat(); keys = b.removeFromBottom (opt ("keys", 0) > 0.5f ? 40.0f : 25.0f); plot = b.reduced (1).withTrimmedBottom (-1);
    xs.clear(); for (float x = plot.getX(); x <= plot.getRight() + 2; x += 2.5f) xs.push_back (hzFor (x));
    for (auto& c : cache) c.scale = -1;
}

float Graph::ySpec (float db, int i) const
{
    const float lo = -opt ("floor", 90), t = db + opt ("tilt", 4.5f) * (float) std::log2 (pointHz (i) / 1000.0);
    return juce::jmap (juce::jlimit (lo, 0.0f, t), lo, 0.0f, plot.getBottom(), plot.getY() + 6);
}

juce::Point<float> Graph::dot (const Band& b) const { return { juce::jlimit (plot.getX(), plot.getRight(), xFor (b.freq)), juce::jlimit (plot.getY() + 8, plot.getBottom() - 8, yFor (hasGain (b.shape) ? b.gain * p.getParam (ParamIDs::scale) * 0.01f : 0)) }; }

std::vector<float> Graph::curveOf (const Band& b, double extra) const
{
    SectionList l; const double g = b.gain * p.getParam (ParamIDs::scale) * 0.01 + extra; std::vector<float> y; y.reserve (xs.size());
    buildSections (l, b.shape, 2 * kPi * b.freq, hasGain (b.shape) ? g : 0, effectiveQ (b, g, p.getParam (ParamIDs::qLink) > 0.5f), b.slope);
    for (double hz : xs) y.push_back ((float) (20 * std::log10 (std::abs (analogResponse (l, 2 * kPi * hz)) + 1e-5))); return y;
}

double Graph::snapped (double hz) const { return opt ("keys", 0) > 0.5f ? 440 * std::exp2 (std::round (12 * std::log2 (hz / 440)) / 12) : hz; }

void Graph::tick()
{
    for (int b = 0; b < kBands; ++b) { const float v = p.getEngine().uiDyn[(size_t) b].load(); dyn[(size_t) b] += 0.55f * (v - dyn[(size_t) b]); }
    for (int i = selection.size(); --i >= 0;) if (p.getBand (selection[i], fOn) < 0.5f && p.getBand (selection[i], fGain) == 0 && p.getBand (selection[i], fRange) == 0 && ! moving && p.getBand (selection[i], fHz) == 1000) { selection.remove (i); if (onSelection) onSelection(); }
    repaint();
}

void Graph::paint (juce::Graphics& g)
{
    const float scale = p.getParam (ParamIDs::scale); const bool link = p.getParam (ParamIDs::qLink) > 0.5f, bypassed = p.getParam (ParamIDs::bypass) > 0.5f;
    const auto whole = getLocalBounds().toFloat(); look::drawWell (g, whole, 11);
    juce::Path clip; clip.addRoundedRectangle (whole.reduced (1), 10); g.saveState(); g.reduceClipRegion (clip); g.setColour (juce::Colour (0xff15171c)); g.fillRect (keys); g.setColour (colours::line.withAlpha (0.6f)); g.fillRect (keys.withHeight (1));
    // Rejilla
    g.setFont (font (11));
    for (double f = 20, step = 10; f <= 20000; f += step)
    {
        if (f >= step * 10 - 0.5) step *= 10;
        const int lead = juce::roundToInt (f / step); const float x = xFor (f); g.setColour (colours::line.withAlpha (lead == 1 ? 0.75f : 0.32f)); g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        if ((lead != 1 && lead != 2 && lead != 5) || f < 30 || f > 15000) continue;
        g.setColour (colours::dim); g.drawText (f >= 1000 ? juce::String ((int) f / 1000) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 20, keys.getBottom() - 20, 40, 16), juce::Justification::centred);
    }
    const float stepDb = range() / (range() == 3 ? 3 : range() == 30 ? 3 : 4);
    for (float d = -range(); d <= range() + 0.01f; d += stepDb)
    {
        const float y = yFor (d); g.setColour (colours::line.withAlpha (std::abs (d) < 0.01f ? 1.0f : 0.4f)); g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        g.setColour (colours::dim); g.drawText ((d > 0 ? "+" : "") + juce::String (d, stepDb < 1 ? 1 : 0), juce::Rectangle<float> (plot.getRight() - 42, y - 15, 36, 14), juce::Justification::centredRight);
    }
    if (opt ("keys", 0) > 0.5f)
        for (int n = 12; n < 128; ++n)
        {
            const double hz = 440 * std::exp2 ((n - 69) / 12.0); if (hz < kMinHz || hz > kMaxHz) continue; const float a = xFor (hz * std::exp2 (-0.5 / 12)), z = xFor (hz * std::exp2 (0.5 / 12)); const int k = n % 12; const bool black = k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
            g.setColour (black ? colours::bg.darker (0.4f) : hueFor (hz).withAlpha (k == 0 ? 0.85f : 0.4f)); g.fillRect (a + 0.5f, keys.getY() + 4, z - a - 1, 12.0f);
        }

    look::drawZones (g, plot.withHeight (14).translated (0, 8), [this] (double hz) { return xFor (hz); });
    g.restoreState(); g.saveState(); g.reduceClipRegion (clip); g.reduceClipRegion (plot.toNearestInt());
    // Espectros
    const auto trace = [&] (const std::array<float, kPoints>& v, bool fill) { juce::Path q; for (int i = 0; i < kPoints; ++i) { const float x = xFor (pointHz (i)), y = ySpec (v[(size_t) i], i); if (i == 0) q.startNewSubPath (x, y); else q.lineTo (x, y); } if (fill) { q.lineTo (plot.getRight(), plot.getBottom() + 2); q.lineTo (plot.getX(), plot.getBottom() + 2); q.closeSubPath(); } return q; };
    if (opt ("showPre", 1) > 0.5f) { g.setColour (colours::muted.withAlpha (0.12f)); g.fillPath (trace (p.input.now, true)); }
    if (opt ("showPost", 1) > 0.5f)
    {
        // El espectro lleva el color de cada frecuencia
        const auto grad = look::spectrum (plot.getX(), plot.getRight(), kMinHz, kMaxHz, 0.55f);
        g.setGradientFill (grad); g.fillPath (trace (p.post.now, true)); g.strokePath (trace (p.post.peak, false), juce::PathStrokeType (1.2f));
        g.setGradientFill ({ colours::well.withAlpha (0.0f), 0, plot.getY() + plot.getHeight() * 0.35f, colours::well.withAlpha (0.75f), 0, plot.getBottom(), false }); g.fillRect (plot);
    }
    // Otra pista o la cadena lateral, y dónde chocan
    const Spectrum* rival = compareWith != nullptr ? &compareWith->post : (opt ("showSide", 1) > 0.5f && p.sidechainOn() ? &p.side : nullptr);
    if (rival != nullptr)
    {
        g.setColour (colours::side.withAlpha (0.8f)); g.strokePath (trace (rival->now, false), juce::PathStrokeType (1.2f));
        for (int i = 2; i + 2 < kPoints; i += 2)
        {
            const float a = juce::jlimit (0.0f, 1.0f, (juce::jmin (p.post.now[(size_t) i], rival->now[(size_t) i]) + 4.5f * (float) std::log2 (pointHz (i) / 1000) + 52) / 22) * juce::jlimit (0.0f, 1.0f, 1 - std::abs (p.post.now[(size_t) i] - rival->now[(size_t) i]) / 14);
            if (a > 0.08f) { g.setColour (colours::warn.withAlpha (a * 0.3f)); g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (pointHz (i - 1)), plot.getY(), xFor (pointHz (i + 1)), plot.getBottom())); }
        }
    }

    // Curvas
    std::vector<float> fixed (xs.size()), live (xs.size()); bool anyDyn = false;
    const auto pathOf = [&] (const std::vector<float>& y) { juce::Path q; for (size_t i = 0; i < xs.size(); ++i) { const float x = xFor (xs[i]), yy = juce::jlimit (plot.getY() - 40, plot.getBottom() + 40, yFor (y[i])); if (i == 0) q.startNewSubPath (x, yy); else q.lineTo (x, yy); } return q; };
    const auto between = [&] (const std::vector<float>& a, const std::vector<float>& b) { auto q = pathOf (a); for (size_t i = xs.size(); i-- > 0;) q.lineTo (xFor (xs[i]), juce::jlimit (plot.getY() - 40, plot.getBottom() + 40, yFor (b[i]))); q.closeSubPath(); return q; };
    const std::vector<float> zero (xs.size(), 0.0f);
    for (int b = 0; b < kBands; ++b)
    {
        const auto x = p.readBand (b); const bool shown = x.on || selection.contains (b); if (! shown) continue;
        auto& c = cache[(size_t) b]; const auto& k = c.band; if (c.scale != scale || c.link != link || k.shape != x.shape || k.freq != x.freq || k.gain != x.gain || k.q != x.q || k.slope != x.slope) c.y = curveOf (x, 0); c.band = x; c.scale = scale; c.link = link;
        if (x.on) for (size_t i = 0; i < xs.size(); ++i) { fixed[i] += c.y[i]; }
        auto now = c.y; const bool moves = x.isDynamic();
        if (x.on && moves && x.dyn == Dyn::dynamic && std::abs (dyn[(size_t) b]) > 0.02f) { now = curveOf (x, dyn[(size_t) b]); anyDyn = true; }
        if (moves && x.dyn == Dyn::spectral) anyDyn = true;
        if (x.on) for (size_t i = 0; i < xs.size(); ++i) live[i] += now[i];
        const auto col = hueFor (x.freq); const bool sel = selection.contains (b);
        if (moves && (sel || hover == b))
        {
            const auto lim = curveOf (x, x.range * scale * 0.01); g.setColour (col.withAlpha (0.16f)); g.fillPath (between (c.y, lim)); juce::Path dashed; const float dash[] = { 5, 4 }; juce::PathStrokeType (1.2f).createDashedStroke (dashed, pathOf (lim), dash, 2); g.setColour (col.withAlpha (0.7f)); g.fillPath (dashed);
        }
        if (x.on) { g.setColour (col.withAlpha (sel ? 0.32f : 0.13f)); g.fillPath (between (now, zero)); }
        if (sel || hover == b) { g.setColour (col.withAlpha (x.on ? 0.9f : 0.4f)); g.strokePath (pathOf (now), juce::PathStrokeType (1.2f)); }
    }
    if (anyDyn)
        for (size_t i = 0; i < xs.size(); ++i)
        {
            const double pos = juce::jlimit (0.0, 254.999, 255 * std::log (juce::jmax (20.0, xs[i]) / 20) / std::log (1000.0)); const auto k = (size_t) pos; const float t = (float) (pos - (double) k); const auto& s = p.getEngine().uiSpectral;
            const auto v = [&] (size_t j) { return 0.5f * (s[0][j].load (std::memory_order_relaxed) + s[1][j].load (std::memory_order_relaxed)); }; live[i] += v (k) + t * (v (k + 1) - v (k));
        }
    const auto curveCol = bypassed ? colours::dim : colours::theme.curve;
    if (anyDyn) { g.setColour (curveCol.withAlpha (0.35f)); g.strokePath (pathOf (fixed), juce::PathStrokeType (1.3f)); }
    look::drawCurve (g, pathOf (anyDyn ? live : fixed), bypassed);

    if (sketch.size() > 1) { juce::Path q; q.startNewSubPath (sketch.front()); for (auto& s : sketch) q.lineTo (s); g.setColour (colours::warn); g.strokePath (q, juce::PathStrokeType (3, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
    if (rubber) { g.setColour (colours::ivory.withAlpha (0.12f)); g.fillRect (rubberBox); g.setColour (colours::ivory); g.drawRect (rubberBox, 1); }
    // Propuestas para hacer hueco
    for (size_t i = 0; i < ghosts.size(); ++i)
    {
        auto b = ghosts[i]; b.gain += b.range; const auto y = curveOf (b, 0); g.setColour (colours::side.withAlpha ((int) i == ghostHover ? 0.5f : 0.25f)); g.fillPath (between (y, zero)); g.setColour (colours::side); g.strokePath (pathOf (y), juce::PathStrokeType (1.4f));
        const auto c = juce::Point<float> (xFor (b.freq), yFor (hasGain (b.shape) ? b.gain * (b.shape == Shape::bell ? 1.0f : 0.5f) : -3.0f)); g.setColour (colours::well); g.fillEllipse (juce::Rectangle<float> (20, 20).withCentre (c)); g.setColour (colours::side); g.drawEllipse (juce::Rectangle<float> (20, 20).withCentre (c), 1.6f); g.setFont (font (11, true)); g.drawText (juce::String ((int) i + 1), juce::Rectangle<float> (20, 20).withCentre (c), juce::Justification::centred);
    }
    g.restoreState();

    // Puntos
    for (int b = 0; b < kBands; ++b)
    {
        const auto x = p.readBand (b); if (! x.on && ! selection.contains (b)) continue;
        const auto c = dot (x); const bool hot = hover == b || selection.contains (b); const float r = hot ? 12.0f : 10.0f; const auto col = x.on ? hueFor (x.freq) : colours::dim;
        if (x.isDynamic()) { const float t = juce::jlimit (0.0f, 1.0f, std::abs (dyn[(size_t) b] / x.range)); g.setColour (col.withAlpha (0.35f)); g.drawEllipse (juce::Rectangle<float> (2 * r + 9, 2 * r + 9).withCentre (c), 2.5f); juce::Path a; a.addCentredArc (c.x, c.y, r + 4.5f, r + 4.5f, 0, 0, juce::MathConstants<float>::twoPi * t, true); g.setColour (col); g.strokePath (a, juce::PathStrokeType (2.5f)); }
        look::drawNode (g, c, r, col, juce::String (b + 1), selection.contains (b)); g.setFont (font (11, true));
        if (x.place != Place::stereo) { g.setColour (col); g.drawText (x.place == Place::left || x.place == Place::right ? tr (placeTags[(int) x.place]) : juce::String (placeTags[(int) x.place]), juce::Rectangle<float> (16, 14).withCentre (c.translated (0, -r - 11)), juce::Justification::centred); }
    }
    if (hoverPeak >= 0) { const juce::Point<float> c (xFor (pointHz (hoverPeak)), ySpec (p.post.peak[(size_t) hoverPeak], hoverPeak)); g.setColour (colours::text); g.drawEllipse (juce::Rectangle<float> (14, 14).withCentre (c), 1.6f); }

    // Lectura
    juce::String t; const int hb = moving && ! selection.isEmpty() ? selection[0] : hover;
    if (sketching) t = tr ("Dibuja la curva que quieres, de izquierda a derecha");
    else if (hb >= 0) { const auto x = p.readBand (hb); t = hzText (x.freq) + "  " + noteName (x.freq) + (hasGain (x.shape) ? "   " + signedDb (x.gain) : juce::String()) + "   Q " + juce::String (x.q, 2) + (x.isDynamic() ? "   " + tr ("se mueve {1}", signedDb (dyn[(size_t) hb])) : juce::String()); }
    else if (hoverPeak >= 0) t = tr ("Pico en {1}   arrástralo para bajarlo", hzText (pointHz (hoverPeak)) + "  " + noteName (pointHz (hoverPeak)));
    else if (plot.contains (mouse)) t = hzText (hzFor (mouse.x)) + "  " + noteName (hzFor (mouse.x)) + (selection.isEmpty() ? "   " + tr ("doble clic: banda nueva · con Alt: dinámica") : juce::String());
    if (t.isNotEmpty())
    {
        const float w = (float) juce::GlyphArrangement::getStringWidthInt (font (12), t) + 24; const auto r = juce::Rectangle<float> (plot.getX() + 10, plot.getBottom() - 34, w, 25);
        g.setColour (colours::panel.withAlpha (0.94f)); g.fillRoundedRectangle (r, 11); g.setColour (colours::text); g.setFont (font (12)); g.drawText (t, r, juce::Justification::centred);
    }
}

int Graph::bandAt (juce::Point<float> q) const
{
    int best = -1; float d = 15; for (int b = 0; b < kBands; ++b) { const auto x = p.readBand (b); if (! x.on && ! selection.contains (b)) continue; if (const float e = dot (x).getDistanceFrom (q); e < d) { d = e; best = b; } } return best;
}
int Graph::peakAt (juce::Point<float> q) const
{
    if (opt ("showPost", 1) < 0.5f || opt ("grab", 1) < 0.5f) return -1; const auto& v = p.post.peak; int best = -1; float d = 9;
    for (int i = 4; i + 4 < kPoints; ++i) if (v[(size_t) i] > -85 && v[(size_t) i] >= v[(size_t) i - 1] && v[(size_t) i] > v[(size_t) i + 1] && v[(size_t) i] > v[(size_t) i - 4] + 2 && v[(size_t) i] > v[(size_t) i + 4] + 2)
        if (const float e = juce::Point<float> (xFor (pointHz (i)), ySpec (v[(size_t) i], i)).getDistanceFrom (q); e < d) { d = e; best = i; }
    return best;
}

void Graph::select (juce::Array<int> s) { selection = std::move (s); if (onSelection) onSelection(); repaint(); }
void Graph::mouseMove (const juce::MouseEvent& e) { mouse = e.position; hover = sketching ? -1 : bandAt (mouse); hoverPeak = hover < 0 && ! sketching ? peakAt (mouse) : -1; setMouseCursor (sketching ? juce::MouseCursor::CrosshairCursor : hover >= 0 || hoverPeak >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); }
void Graph::mouseExit (const juce::MouseEvent&) { mouse = { -1, -1 }; hover = hoverPeak = -1; }

void Graph::beginMove()
{
    starts.clear(); moving = true;
    for (int b : selection) { starts.push_back ({ b, p.getBand (b, fHz), p.getBand (b, fGain), p.getBand (b, fQ), p.getBand (b, fRange) }); for (auto f : { fHz, fGain, fRange }) par (b, f)->beginChangeGesture(); }
}
void Graph::endMove() { if (moving) for (auto& s : starts) for (auto f : { fHz, fGain, fRange }) par (s.band, f)->endChangeGesture(); starts.clear(); moving = false; if (soloing) { soloing = false; p.soloBand = -1; } }

int Graph::create (juce::Point<float> q, bool dynamic)
{
    Band b; b.on = true; b.freq = (float) snapped (juce::jlimit (10.0, 30000.0, hzFor (q.x))); const float db = (float) juce::jlimit (-30.0, 30.0, dbFor (q.y));
    // La forma depende de dónde se crea: cortes en los extremos, estantes cerca de ellos.
    if (! dynamic && b.freq < 45) { b.shape = Shape::lowCut; b.q = 0.71f; b.slope = 18; } else if (! dynamic && b.freq > 16000) { b.shape = Shape::highCut; b.q = 0.71f; b.slope = 18; }
    else if (b.freq < 100) { b.shape = Shape::lowShelf; b.q = 0.71f; } else if (b.freq > 9000) { b.shape = Shape::highShelf; b.q = 0.71f; }
    if (dynamic) { b.dyn = Dyn::dynamic; b.range = std::abs (db) < 0.5f ? -4 : db; b.relative = true; b.threshold = -12; } else if (hasGain (b.shape)) b.gain = db;
    return p.addBand (b);
}

void Graph::mouseDown (const juce::MouseEvent& e)
{
    if (moving) endMove();
    if (sketching) { sketch = { e.position }; return; }
    const int b = bandAt (e.position);
    if (b >= 0)
    {
        if (e.mods.isPopupMenu()) { if (! selection.contains (b)) select ({ b }); menuFor (b); return; }
        if (e.mods.isShiftDown()) { auto s = selection; if (s.contains (b)) s.removeFirstMatchingValue (b); else s.add (b); select (s); return; }
        if (e.mods.isAltDown() && e.mods.isCommandDown()) { p.setBand (b, fShape, (float) ((juce::roundToInt (p.getBand (b, fShape)) + 1) % kNumShapes)); return; }
        if (e.mods.isAltDown()) { p.setBand (b, fOn, p.getBand (b, fOn) > 0.5f ? 0.0f : 1.0f); select ({ b }); return; }
        if (! selection.contains (b)) select ({ b }); else if (selection[0] != b) { auto s = selection; s.removeFirstMatchingValue (b); s.insert (0, b); select (s); }
        dragOffset = dot (p.readBand (b)) - e.position; beginMove(); if (e.mods.isCommandDown()) { soloing = true; p.soloDelta = false; p.soloBand = b; } return;
    }
    if (e.mods.isPopupMenu()) { menuFor (-1); return; }
    if (hoverPeak >= 0)
    {
        Band n; n.on = true; n.freq = (float) pointHz (hoverPeak); n.q = 6; const int made = p.addBand (n); if (made < 0) return; hoverPeak = -1; select ({ made }); dragOffset = { 0, yFor (0) - e.position.y }; beginMove(); return;
    }
    if (! plot.contains (e.position)) return;
    rubber = true; rubberBox = { e.position.x, e.position.y, 0, 0 }; if (! e.mods.isShiftDown()) select ({});
}

void Graph::mouseDrag (const juce::MouseEvent& e)
{
    mouse = e.position;
    if (sketching) { if (! sketch.empty() && e.position.x > sketch.back().x) sketch.push_back (e.position); return; }
    if (rubber) { rubberBox = juce::Rectangle<float> (e.mouseDownPosition, e.position); juce::Array<int> s; for (int b = 0; b < kBands; ++b) { const auto x = p.readBand (b); if (x.on && rubberBox.contains (dot (x))) s.add (b); } if (s != selection) select (s); return; }
    if (! moving || starts.empty() || e.getDistanceFromDragStart() < 2) return;
    const auto at = e.mouseDownPosition + (e.position - e.mouseDownPosition) * (e.mods.isShiftDown() ? 0.2f : 1.0f) + dragOffset; const auto set = [this] (int b, BandField f, float v) { auto* q = par (b, f); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
    const auto& m = starts.front(); const double ratio = snapped (juce::jlimit (10.0, 30000.0, hzFor (at.x))) / m.hz; const float sc = juce::jmax (0.05f, p.getParam (ParamIDs::scale) * 0.01f); const float dG = (float) dbFor (at.y) / sc - m.gain;
    for (auto& s : starts)
    {
        const auto x = p.readBand (s.band); set (s.band, fHz, (float) juce::jlimit (10.0, 30000.0, s.hz * ratio));
        if (! hasGain (x.shape)) continue;
        // Con Alt se arrastra el movimiento dinámico en vez de la ganancia
        if (e.mods.isAltDown() && canBeDynamic (x.shape)) { if (x.dyn == Dyn::off) p.setBand (s.band, fDyn, 1); set (s.band, fRange, juce::jlimit (-30.0f, 30.0f, s.range + dG)); }
        else set (s.band, fGain, juce::jlimit (-30.0f, 30.0f, s.gain + dG * (selection.size() > 1 && s.gain * m.gain < 0 ? -1.0f : 1.0f)));
    }
}

void Graph::mouseUp (const juce::MouseEvent&)
{
    endMove(); rubber = false;
    if (sketching && sketch.size() > 4)
    {
        std::array<float, kGrid> t {}; const float x0 = sketch.front().x, x1 = sketch.back().x;
        for (int i = 0; i < kGrid; ++i)
        {
            const float x = xFor (gridHz (i)); if (x < x0 - 30 || x > x1 + 30) continue; size_t k = 1; while (k + 1 < sketch.size() && sketch[k].x < x) ++k; const auto a = sketch[k - 1], b = sketch[k]; const float f = juce::jlimit (0.0f, 1.0f, (x - a.x) / juce::jmax (0.5f, b.x - a.x));
            const float edge = juce::jlimit (0.0f, 1.0f, 1 - juce::jmax (x0 > plot.getX() + 40 ? x0 - x : 0, x1 < plot.getRight() - 40 ? x - x1 : 0) / 30); t[(size_t) i] = (float) dbFor (a.y + f * (b.y - a.y)) * edge;
        }
        juce::Array<int> made; for (const auto& f : fitCurve (t, 6, juce::jmax (0.4, range() * 0.05))) { Band b; b.on = true; b.shape = f.shape; b.freq = f.freq; b.gain = f.gain; b.q = f.q; if (const int n = p.addBand (b); n >= 0) made.add (n); }
        sketching = false; if (onSketchDone) onSketchDone(); select (made);
    }
    sketch.clear();
}

void Graph::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (sketching || e.mods.isPopupMenu()) return; endMove(); rubber = false;
    if (const int b = bandAt (e.position); b >= 0) { p.setBand (b, fGain, 0); return; } // doble clic en un punto: ganancia a 0
    if (plot.contains (e.position)) if (const int n = create (e.position, e.mods.isAltDown()); n >= 0) select ({ n });
}

void Graph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int at = bandAt (e.position); if (at < 0 && selection.isEmpty()) return; juce::Array<int> list = at >= 0 && ! selection.contains (at) ? juce::Array<int> { at } : selection; const float d = (w.isReversed ? -1 : 1) * (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX);
    for (int b : list)
        if (e.mods.isAltDown()) { const auto x = p.readBand (b); if (! canBeDynamic (x.shape)) continue; if (x.dyn == Dyn::off) p.setBand (b, fDyn, 1); p.setBand (b, fRange, juce::jlimit (-30.0f, 30.0f, x.range + d * 6)); }
        else if (e.mods.isShiftDown()) p.setBand (b, fSlope, juce::jlimit (6.0f, 97.0f, p.getBand (b, fSlope) + d * 12));
        else p.setBand (b, fQ, juce::jlimit (0.05f, 40.0f, p.getBand (b, fQ) * std::exp (d * 1.2f)));
}

void Graph::copyBands() { if (! selection.isEmpty()) juce::SystemClipboard::copyTextToClipboard (p.bandsToText (selection)); }
void Graph::pasteBands() { if (auto m = p.bandsFromText (juce::SystemClipboard::getTextFromClipboard()); ! m.isEmpty()) select (m); }
void Graph::deleteSelected() { const auto s = selection; select ({}); for (int b : s) p.writeBand (b, Band()); }

void Graph::menuFor (int b)
{
    juce::PopupMenu m; const juce::Component::SafePointer<Graph> safe (this);
    const auto all = [safe] (std::function<void (Graph&, int)> f) { return [safe, f] { if (safe != nullptr) for (int k : juce::Array<int> (safe->selection)) f (*safe, k); }; };
    if (b >= 0)
    {
        const auto x = p.readBand (b); juce::PopupMenu shapes, places, slopes;
        for (int i = 0; i < kNumShapes; ++i) shapes.addItem (tr (shapeNames[i]), true, (int) x.shape == i, all ([i] (Graph& g, int k) { g.p.setBand (k, fShape, (float) i); }));
        for (int i = 0; i < 5; ++i) places.addItem (tr (placeNames[i]), true, (int) x.place == i, all ([i] (Graph& g, int k) { g.p.setBand (k, fPlace, (float) i); }));
        for (int s : { 6, 12, 18, 24, 36, 48, 72, 96, 97 }) slopes.addItem (s == 97 ? tr ("Muro") : juce::String (s) + " dB/oct", true, juce::roundToInt (x.slope) == s, all ([s] (Graph& g, int k) { g.p.setBand (k, fSlope, (float) s); }));
        const auto split = [&] (int a, int c) { return all ([a, c] (Graph& g, int k) { auto n = g.p.readBand (k); g.p.setBand (k, fPlace, (float) a); n.place = (Place) c; g.p.addBand (n); }); };
        places.addSeparator(); places.addItem (tr ("Separar en izquierda y derecha"), split (1, 2)); places.addItem (tr ("Separar en medio y lados"), split (3, 4));
        m.addSubMenu (tr ("Forma"), shapes); m.addSubMenu (tr ("Pendiente"), slopes); m.addSubMenu (tr ("Canal"), places);
        m.addItem (x.dyn == Dyn::off ? tr ("Hacer dinámica") : tr ("Dejar fija"), canBeDynamic (x.shape), false, all ([on = x.dyn == Dyn::off] (Graph& g, int k) { if (! on) { g.p.setBand (k, fDyn, 0); return; } g.p.setBand (k, fRelative, 1); g.p.setBand (k, fThresh, -12); if (g.p.getBand (k, fRange) == 0) g.p.setBand (k, fRange, -4); g.p.setBand (k, fDyn, 1); }));
        m.addSeparator(); m.addItem (tr ("Invertir ganancia"), hasGain (x.shape), false, all ([] (Graph& g, int k) { g.p.setBand (k, fGain, -g.p.getBand (k, fGain)); g.p.setBand (k, fRange, -g.p.getBand (k, fRange)); }));
        m.addItem (x.on ? tr ("Apagar") : tr ("Encender"), all ([on = x.on] (Graph& g, int k) { g.p.setBand (k, fOn, on ? 0.0f : 1.0f); })); m.addItem (tr ("Copiar"), [safe] { if (safe != nullptr) safe->copyBands(); });
    }
    m.addItem (tr ("Pegar bandas"), [safe] { if (safe != nullptr) safe->pasteBands(); }); 
    if (b >= 0) { m.addSeparator(); m.addItem (tr ("Borrar"), [safe] { if (safe != nullptr) safe->deleteSelected(); }); }
    else { m.addItem (tr ("Seleccionar todas"), [safe] { if (safe == nullptr) return; juce::Array<int> s; for (int k = 0; k < kBands; ++k) if (safe->p.getBand (k, fOn) > 0.5f) s.add (k); safe->select (s); }); m.addItem (tr ("Borrar todas las bandas"), [safe] { if (safe != nullptr) { safe->select ({}); safe->p.clearBands(); } }); }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition().withParentComponent (getTopLevelComponent()));
}
} // namespace ui

//==============================================================================
using namespace ui;

static juce::StringArray micIcons (const mics::MicType& m) // tipo y patrón polar
{
    juce::StringArray a { "micro/" + juce::String::fromUTF8 (m.type), "polar/" + juce::String::fromUTF8 (m.pattern) }; look::addIcon (a[0], mics::typeIcon (juce::String::fromUTF8 (m.type))); look::addIcon (a[1], mics::patternIcon (juce::String::fromUTF8 (m.pattern))); return a;
}
static juce::String micName (const mics::MicType& m) { return tr (m.type) + u (" · ") + tr (m.pattern); }

MatizView::MatizView (MatizProcessor& shown, MatizEditor& ed)
    : graph (shown), p (shown), editor (ed),
      character ({ tr ("Limpio"), tr ("Sutil"), tr ("Cálido") }, tr ("Saturación de todo el EQ. Sutil: armónicos impares. Cálido: también pares.")),
      place ({ tr ("Estéreo"), tr ("I|canal"), tr ("D|canal"), tr ("Medio"), tr ("Lados") }, tr ("En qué parte de la imagen actúa esta banda.")),
      mode ({ tr ("Fija"), tr ("Dinámica"), tr ("Espectral") }, tr ("Fija: EQ normal. Dinámica: la banda entera se mueve con el nivel. Espectral: dentro de la banda, solo se mueve lo que sobresale.")),
      react ({ tr ("Todo"), tr ("Ataques"), tr ("Cuerpo") }, tr ("Todo: sigue el nivel. Ataques: solo los golpes. Cuerpo: deja pasar el golpe y actúa después.")),
      intensity ({ tr ("Suave"), tr ("Normal"), tr ("Fuerte") }, tr ("Cuánto cambia la propuesta.")),
      leadLow ({ tr ("Esta"), tr ("Sin tocar"), tr ("La otra") }, tr ("Quién destaca en esta zona.")), leadHigh (leadLow.labels, tr ("Quién destaca en esta zona.")),
      pairAmount ({ tr ("Suave"), tr ("Medio|cantidad"), tr ("Fuerte") }, tr ("Cuánto se separan. Ni en Fuerte pierden su carácter: son curvas anchas y con tope.")),
      freq (tr ("Frecuencia"), tr ("Escribe 2k, 440 o una nota: A3, C#2+13.")), gain (tr ("Ganancia"), tr ("Lo que sube o baja siempre.")), q ("Q", tr ("Ancho. También con la rueda del ratón sobre el punto.")), slope (tr ("Pendiente"), tr ("De 6 a 96 dB por octava, sin escalones. Al máximo, Muro.")),
      range (tr ("Movimiento"), tr ("Cuánto puede llegar a moverse. Negativo: baja. Positivo: sube.")), attack (tr ("Ataque"), tr ("Lo que tarda en llegar, en milisegundos reales.")), release (tr ("Recuperación"), tr ("Lo que tarda en volver, en milisegundos reales.")),
      density (tr ("Detalle"), tr ("Bajo: zonas anchas. Alto: resonancias finas.")), scLow (tr ("Desde"), tr ("Lo que oye el detector empieza aquí.")), scHigh (tr ("Hasta"), tr ("Lo que oye el detector acaba aquí.")),
      drive (tr ("Empuje"), tr ("Cuánto satura el Carácter. En Limpio no hace nada.")), scale (tr ("Escala"), tr ("Multiplica todas las ganancias a la vez: 0 % es plano, 200 % el doble.")), output (tr ("Salida"), tr ("Nivel final.")), balance (tr ("Balance"), tr ("Izquierda o derecha."))
{
    setWantsKeyboardFocus (true);
    cardLayer.draw = [this] (juce::Graphics& g) { paintCard (g); };
    cardLayer.click = [this] (juce::Point<int> c) { if (! pairCard) for (size_t i = 0; i < rows.size() && i < chosen.size(); ++i) if (rows[i].contains (c + card.getPosition())) { chosen[i] = ! chosen[i]; cardLayer.repaint(); } };
    noteLayer.setInterceptsMouseClicks (false, false);
    noteLayer.draw = [this] (juce::Graphics& g) { if (note.isEmpty()) return; const auto r = noteLayer.getLocalBounds().toFloat(); g.setColour (colours::ivory); g.fillRoundedRectangle (r, 16); g.setColour (colours::bg); g.setFont (font (12.5f, true)); g.drawText (note, r, juce::Justification::centred); };
    for (auto* c : std::initializer_list<juce::Component*> { &graph, &presets, &undo, &redo, &ab, &copyAb, &tracks, &bypass, &sketchB, &matchB, &holeB, &pairB, &adaptB, &viewB, &sizeB, &langB, &phaseB, &prevB, &nextB, &autoB, &invertB, &character, &drive, &scale, &output, &balance }) addAndMakeVisible (c);
    addChildComponent (resetB); addChildComponent (cardLayer); addChildComponent (noteLayer);
    for (auto* c : std::initializer_list<juce::Component*> { &on, &remove, &zone, &delta, &shape, &place, &freq, &gain, &q, &slope, &mode, &range, &meter, &measureB, &relative, &below, &ext, &freeB, &react, &attack, &release, &density, &scLow, &scHigh, &applyB, &laterB, &closeB, &cardResetB, &intensity, &ownB, &starB, &micB, &mateB, &leadLow, &leadHigh, &pairAmount }) addChildComponent (c);

    character.attach (p.getState(), ParamIDs::character);
    for (auto* k : { &drive, &scale, &output, &balance, &scLow, &scHigh }) k->setHorizontal();
    drive.attach (p.getState(), ParamIDs::drive); scale.attach (p.getState(), ParamIDs::scale); output.attach (p.getState(), ParamIDs::output); balance.attach (p.getState(), ParamIDs::balance);

    const auto button = [] (juce::TextButton& b, const juce::String& text, const juce::String& tip, std::function<void()> f) { b.setButtonText (text); b.setTooltip (tip); b.onClick = std::move (f); };
    presets.setTextWhenNothingSelected (tr ("Presets")); presets.onChange = [this] { presetChosen (presets.getSelectedId()); };
    button (undo, tr ("Deshacer"), tr ("Deshace el último cambio."), [this] { p.undo(); }); button (redo, tr ("Rehacer"), tr ("Vuelve a hacer lo deshecho."), [this] { p.redo(); });
    button (prevB, "<", tr ("Preset anterior"), [this] { stepPreset (-1); }); button (nextB, ">", tr ("Preset siguiente"), [this] { stepPreset (1); });
    button (phaseB, phaseText(), tr ("Latencia cero: para grabar y mezclar. Natural: la fase de un EQ analógico hasta 20 kHz. Lineal: no toca la fase; para máster y pistas con varios micros."), [this] { phaseMenu(); });
    button (ab, "A | B", tr ("Alterna entre dos juegos de ajustes."), [this] { p.switchSlot(); }); button (copyAb, tr ("Copiar a {1}", "B"), tr ("Copia los ajustes actuales al otro juego."), [this] { p.copyToOtherSlot(); });
    button (tracks, tr ("Pistas"), tr ("Ver y ecualizar desde aquí las demás pistas que tienen Matiz, o superponer su espectro para ver dónde chocan."), [this] { trackMenu(); });
    button (viewB, tr ("Vista"), tr ("Escala, analizador y teclado de notas."), [this] { viewMenu(); });
    button (sizeB, "100 %", tr ("Tamaño de la ventana, de 50 % a 200 %. También arrastrando la esquina."), [this] { sizeMenu(); }); button (langB, juce::String (lang::info (lang::current()).code).toUpperCase(), tr ("Idioma"), [this] { langMenu(); });
    button (resetB, tr ("Restablecer"), tr ("Quita lo que ha puesto Adaptar y deja tus bandas como estaban."), [this] { graph.select ({}); if (p.resetAdvice() > 0) message (tr ("Quitado lo que puso Adaptar. Con Deshacer vuelve.")); });
    button (cardResetB, tr ("Restablecer"), {}, [this]
    {
        if (adaptCard) { if (p.resetAdvice() > 0) { p.adapt (false); message (tr ("Quitado lo que puso Adaptar. Con Deshacer vuelve.")); } } // con lo ya oído, propone de nuevo
        else if (pairCard) { if (p.resetPair() > 0) message (tr ("Quitado lo que puso Complementar. Con Deshacer vuelve.")); }
        else if (p.resetRoom() > 0) message (tr ("Quitado lo que puso Hacer hueco. Con Deshacer vuelve."));
        chosen.assign ((size_t) cardCount(), true); layoutUnmask();
    });
    button (sketchB, tr ("Dibujar"), tr ("Dibuja la curva de un trazo y Matiz la convierte en bandas."), [this] { graph.sketching = sketchB.getToggleState(); }); sketchB.setClickingTogglesState (true); graph.onSketchDone = [this] { sketchB.setToggleState (false, juce::dontSendNotification); };
    button (matchB, tr ("Igualar"), tr ("Acerca el tono de esta pista al de una referencia: un archivo, la cadena lateral u otra pista."), [this] { matchMenu(); });
    button (holeB, tr ("Hacer hueco"), tr ("Escucha la pista de la cadena lateral (por ejemplo la voz) y propone bandas dinámicas para que esta no la tape."), [this] { openCard (! holeOpen || adaptCard || pairCard, false); });
    button (pairB, tr ("Complementar"), tr ("Reparte los medios entre esta pista y la de la cadena lateral, para que se distingan sin perder su carácter."), [this] { const bool o = ! holeOpen || ! pairCard; if (o) p.checkPairOffer (true); openCard (o, false, true); });
    button (mateB, {}, tr ("Con qué pista se reparte los medios."), [this] { mateMenu(); });
    leadLow.onEdit = [this] (int i) { p.setLead (0, (Lead) i); }; leadHigh.onEdit = [this] (int i) { p.setLead (1, (Lead) i); }; pairAmount.onEdit = [this] (int i) { p.setPairAmount (i); };
    button (adaptB, tr ("Adaptar"), tr ("Propone una EQ para lo que suena en esta pista. No cambia nada hasta que pulses Aplicar."), [this] { const bool o = ! holeOpen || ! adaptCard; if (o) p.adapt (false); openCard (o, true); });
    button (bypass, tr ("Bypass"), tr ("Escucha la señal original, sin saltos ni cambio de latencia."), {}); bypass.setClickingTogglesState (true); bypassAtt = std::make_unique<ButtonAtt> (p.getState(), ParamIDs::bypass, bypass);
    button (autoB, tr ("Auto"), tr ("Autoganancia: compensa el volumen que añade o quita la curva. Se calcula de los ajustes, así que no se mueve con la música."), {}); autoB.setClickingTogglesState (true); autoAtt = std::make_unique<ButtonAtt> (p.getState(), ParamIDs::autoGain, autoB);
    button (invertB, tr ("Fase|polaridad"), tr ("Invierte la polaridad de la salida."), {}); invertB.setClickingTogglesState (true); invertAtt = std::make_unique<ButtonAtt> (p.getState(), ParamIDs::invert, invertB);
    button (on, tr ("Activa"), tr ("Enciende o apaga la banda. También con Alt + clic en el punto."), {}); button (remove, tr ("Borrar"), tr ("Borra la banda."), [this] { graph.deleteSelected(); });
    button (zone, tr ("Oír zona"), tr ("Mientras está encendido se oye solo la zona de esta banda."), [this] { p.soloDelta = false; p.soloBand = zone.getToggleState() ? band : -1; delta.setToggleState (false, juce::dontSendNotification); }); zone.setClickingTogglesState (true);
    button (delta, tr ("Oír cambio"), tr ("Se oye solo lo que esta banda añade o quita."), [this] { p.soloDelta = true; p.soloBand = delta.getToggleState() ? band : -1; zone.setToggleState (false, juce::dontSendNotification); }); delta.setClickingTogglesState (true);
    button (measureB, tr ("Medir"), tr ("Pone el umbral en el nivel habitual de esta zona, según lo que ha sonado hasta ahora."), [this] { if (band >= 0) { const float t = p.getEngine().uiTypical[(size_t) band].load(); if (t == 0) message (tr ("Reproduce unos segundos y vuelve a pulsar Medir.")); else p.setBand (band, fThresh, t); } });
    button (relative, tr ("Relativo"), tr ("El umbral se mide respecto al resto de la señal: funciona igual con la pista alta o baja."), {}); button (below, tr ("Por debajo"), tr ("Actúa cuando el nivel cae por debajo del umbral, en vez de cuando lo supera."), {});
    button (ext, tr ("Oye la lateral"), tr ("Se mueve según la pista elegida en Cadena lateral de Logic."), {}); button (freeB, tr ("Oye otra zona"), tr ("El detector escucha la zona que elijas en vez de la de la banda."), {});
    button (applyB, tr ("Aplicar"), tr ("Añade las bandas marcadas. Después las puedes retocar como cualquier otra."), [this]
    {
        if (pairCard) { p.applyPair(); pairWaits = p.pairPending(); layoutUnmask(); return; } // sigue abierta: se ajusta mientras suena
        juce::Array<int> before, made; for (int b = 0; b < kBands; ++b) if (p.getBand (b, fOn) > 0.5f) before.add (b);
        if (adaptCard) { std::vector<Advice> a; for (size_t i = 0; i < p.adapter.advice.size(); ++i) if (i < chosen.size() && chosen[i]) a.push_back (p.adapter.advice[i]); p.applyAdvice (a); }
        else { std::vector<Proposal> l; for (size_t i = 0; i < p.unmasker.proposals.size(); ++i) if (i < chosen.size() && chosen[i]) l.push_back (p.unmasker.proposals[i]);
        p.applyProposals (l); }
        for (int b = 0; b < kBands; ++b) if (p.getBand (b, fOn) > 0.5f && ! before.contains (b)) made.add (b);
        holeOpen = false; graph.ghosts.clear(); graph.select (made); layoutUnmask();
    });
    button (laterB, tr ("Buscar otra vez"), tr ("Vuelve a escuchar, contando con las bandas que ya hay."), [this] { if (adaptCard) p.adapt (true); else if (pairCard) p.listenPair(); else p.searchAgain(); chosen.clear(); graph.ghosts.clear(); layoutUnmask(); }); button (closeB, tr ("Ocultar"), tr ("Cierra sin aplicar nada."), [this] { openCard (false, adaptCard, pairCard); });
    using look::dress; dress (undo, "undo", true); dress (redo, "redo", true); dress (prevB, "left", true); dress (nextB, "right", true); dress (copyAb, "copy", true); dress (bypass, "power", true, "power"); dress (on, "power", true);
    dress (tracks, "tracks"); dress (viewB, "view"); dress (sizeB, "size"); dress (langB, "globe"); dress (phaseB, "clock"); dress (resetB, "reset"); dress (cardResetB, "reset"); dress (zone, "ear"); dress (delta, "change", true); dress (remove, "trash", true); dress (ext, "chain"); dress (applyB, "check", false, "go"); look::setPair (ab, p.getSlot());
    look::dressHelper (adaptB, "wand", tr ("EQ para esta pista"), hueFor (500)); look::dressHelper (holeB, "room", tr ("Que se oiga la otra"), hueFor (2500)); look::dressHelper (pairB, "pair", tr ("Que no compitan"), hueFor (1100)); dress (mateB, "tracks"); look::dressHelper (matchB, "match", tr ("Copiar un sonido"), hueFor (7000)); look::dressHelper (sketchB, "pen", tr ("Traza tu curva"), hueFor (160));
    intensity.selected = 1; intensity.onEdit = [this] (int i)
    {
        const float v = i == 0 ? 0.6f : i == 1 ? 1.0f : 1.5f;
        if (adaptCard) { p.adapter.intensity = v; if (p.adapter.getState() == Adapter::State::ready) p.adapter.analyse(); }
        else { p.unmasker.intensity = v; if (p.unmasker.getState() == Unmasker::State::ready) p.unmasker.analyse(); }
        chosen.assign ((size_t) cardCount(), true); layoutUnmask();
    };
    button (ownB, {}, {}, [this] { kindMenu (ownB, false); }); button (starB, {}, tr ("Qué suena en la pista de la cadena lateral, la que debe destacar. Se le hace sitio donde mejor se la entiende."), [this] { kindMenu (starB, true); });

    button (micB, {}, tr ("Con qué micro se ha grabado. Ayuda a interpretar lo que se oye; no cambia nada por sí solo."), [this] { micMenu(); });

    // Lo que se toca en el panel vale para todas las bandas seleccionadas
    const auto ratio = [this] (BandField f, float lo, float hi) { return [this, f, lo, hi] (double a, double b) { if (a > 0) forOthers ([&] (int k) { p.setBand (k, f, juce::jlimit (lo, hi, (float) (p.getBand (k, f) * b / a))); }); }; };
    const auto offset = [this] (BandField f, float lo, float hi) { return [this, f, lo, hi] (double a, double b) { forOthers ([&] (int k) { p.setBand (k, f, juce::jlimit (lo, hi, (float) (p.getBand (k, f) + b - a))); }); }; };
    const auto same = [this] (BandField f) { return [this, f] (int v) { forOthers ([&] (int k) { p.setBand (k, f, (float) v); }); }; };
    freq.onEdit = ratio (fHz, 10, 30000); gain.onEdit = offset (fGain, -30, 30); q.onEdit = ratio (fQ, 0.05f, 40); slope.onEdit = offset (fSlope, 6, 97); range.onEdit = offset (fRange, -30, 30); attack.onEdit = ratio (fAttack, 0.5f, 500); release.onEdit = ratio (fRelease, 5, 3000); density.onEdit = offset (fDensity, 0, 100);
    place.onEdit = same (fPlace); react.onEdit = same (fReact); shape.onEdit = same (fShape);
    mode.onEdit = [this] (int v)
    {
        // Al hacerla dinámica por primera vez sale con un punto de partida que ya actúa
        auto list = graph.selection; for (int b : list) { p.setBand (b, fDyn, (float) v); if (v > 0 && p.getBand (b, fRange) == 0) { p.setBand (b, fRelative, 1); p.setBand (b, fThresh, v == 2 ? 7.0f : -12.0f); p.setBand (b, fRange, p.getBand (b, fGain) > 0 ? -p.getBand (b, fGain) : -5.0f); } }
        refreshPanel();
    };
    graph.onSelection = [this] { if (holeOpen && ! graph.selection.isEmpty()) openCard (false, adaptCard, pairCard); refreshPanel(); };
    seenPreset = p.getPresetVersion(); rebuildPresets(); if (seenPreset > 0) presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification);
    refreshPanel();
}

MatizView::~MatizView() { p.soloBand = -1; }

void MatizView::forOthers (const std::function<void (int)>& f) { for (int b : juce::Array<int> (graph.selection)) if (b != band) f (b); }

void MatizView::refreshPanel()
{
    band = graph.selection.isEmpty() ? -1 : graph.selection[0]; const bool has = band >= 0; if (p.soloBand.load() >= 0 && p.soloBand.load() != band) { p.soloBand = -1; zone.setToggleState (false, juce::dontSendNotification); delta.setToggleState (false, juce::dontSendNotification); }
    Knob* knobs[] = { &freq, &gain, &q, &slope, &range, &attack, &release, &density, &scLow, &scHigh }; const BandField kf[] = { fHz, fGain, fQ, fSlope, fRange, fAttack, fRelease, fDensity, fScLow, fScHigh };
    bandAtts.clear(); for (auto* k : knobs) k->detach(); place.detach(); mode.detach(); react.detach(); shape.detach(); meter.setBand (nullptr, 0);
    const auto x = has ? p.readBand (band) : Band(); const bool can = has && canBeDynamic (x.shape), dynOn = can && x.dyn != Dyn::off, spec = dynOn && x.dyn == Dyn::spectral;
    for (auto* c : std::initializer_list<juce::Component*> { &on, &remove, &zone, &delta, &shape, &place, &freq, &gain, &q, &slope }) c->setVisible (has); mode.setVisible (can);
    for (auto* c : std::initializer_list<juce::Component*> { &range, &meter, &measureB, &relative, &below, &ext, &attack, &release }) c->setVisible (dynOn); density.setVisible (spec); react.setVisible (dynOn && ! spec); freeB.setVisible (dynOn && ! spec); scLow.setVisible (dynOn && ! spec && x.freeSc); scHigh.setVisible (scLow.isVisible());
    wasDyn = dynOn; wasSpec = spec; wasFree = x.freeSc; hadBand = has;
    if (has)
    {
        for (int i = 0; i < 10; ++i) knobs[i]->attach (p.getState(), ParamIDs::band (band, kf[i])); place.attach (p.getState(), ParamIDs::band (band, fPlace)); mode.attach (p.getState(), ParamIDs::band (band, fDyn)); react.attach (p.getState(), ParamIDs::band (band, fReact)); shape.attach (p.getState(), ParamIDs::band (band, fShape)); meter.setBand (&p, band);
        const std::pair<juce::TextButton*, BandField> bs[] = { { &on, fOn }, { &relative, fRelative }, { &below, fBelow }, { &ext, fExt }, { &freeB, fFree } };
        for (auto& [b, f] : bs) { b->setClickingTogglesState (true); bandAtts.push_back (std::make_unique<ButtonAtt> (p.getState(), ParamIDs::band (band, f), *b)); }
        gain.slider.setEnabled (hasGain (x.shape)); q.slider.setEnabled (x.shape != Shape::flatTilt);
    }
    resized(); repaint();
}

void MatizView::tick()
{
    // La cadena lateral trae otra pista y hay propuesta: se enseña sola, sin aplicar nada
    if (! holeOpen && ! holeHidden && ! p.canResetPair() && p.unmasker.getState() == Unmasker::State::ready && ! p.unmaskDone && graph.selection.isEmpty()) openCard (true, false);
    if (--offerTicks <= 0) { offerTicks = 30; pairWaits = p.pairPending(); const bool ready = ! p.canResetPair() && p.checkPairOffer (false); if (const auto line = ready ? tr ("Tu mitad está lista") : tr ("Que no compitan"); pairB.getProperties()["line"].toString() != line) { pairB.getProperties().set ("line", line); pairB.repaint(); } }
    if (holeOpen && pairCard) { p.updatePair(); leadLow.selected = (int) p.pair.zone[0].lead; leadHigh.selected = (int) p.pair.zone[1].lead; pairAmount.selected = p.pair.amount; for (auto* s : { &leadLow, &leadHigh, &pairAmount }) s->repaint(); }
    const int n = holeOpen ? cardCount() : 0; if ((int) chosen.size() != n) chosen.assign ((size_t) n, true);
    graph.ghosts.clear(); for (int i = 0; i < n; ++i) if (chosen[(size_t) i] && (! pairCard || (cardBand (i).on && ! p.canResetPair()))) graph.ghosts.push_back (cardBand (i));
    holeB.setToggleState (holeOpen && ! adaptCard && ! pairCard, juce::dontSendNotification); pairB.setToggleState (holeOpen && pairCard, juce::dontSendNotification); adaptB.setToggleState (holeOpen && adaptCard, juce::dontSendNotification);
    if (graph.compareWith != nullptr && ! MatizProcessor::others (&p).contains (graph.compareWith)) graph.compareWith = nullptr;
    graph.tick(); if (meter.isVisible()) meter.repaint();
    for (int c = 0; c < 2; ++c) { const float v = p.getEngine().uiPeak[c].load(), db = juce::Decibels::gainToDecibels (v, -80.0f); level[(size_t) c] = db; hold[(size_t) c] = juce::jmax (hold[(size_t) c], db); } repaint (meterBox);
    drive.slider.setEnabled (p.getParam (ParamIDs::character) > 0.5f); if (const auto t = bandText(); t != headText) { headText = t; repaint (16, 498, 200, 48); }
    const auto set = [] (juce::TextButton& b, const juce::String& t) { if (b.getButtonText() != t) b.setButtonText (t); };
    look::setPair (ab, p.getSlot()); set (phaseB, phaseText()); set (copyAb, tr ("Copiar a {1}", p.getSlot() == 0 ? "B" : "A")); set (tracks, &p == &editor.own ? tr ("Pistas") : p.displayName()); tracks.setToggleState (&p != &editor.own, juce::dontSendNotification);
    set (autoB, p.getParam (ParamIDs::autoGain) > 0.5f ? tr ("Auto") + " " + juce::String (p.getEngine().uiAutoGain.load(), 1) : tr ("Auto")); undo.setEnabled (p.canUndo()); redo.setEnabled (p.canRedo());
    if (band >= 0)
    {
        const auto x = p.readBand (band); const bool can = canBeDynamic (x.shape), d = can && x.dyn != Dyn::off; if (d != wasDyn || (d && x.dyn == Dyn::spectral) != wasSpec || x.freeSc != wasFree || can != mode.isVisible() || hasGain (x.shape) != gain.slider.isEnabled()) refreshPanel();
        const auto col = hueFor (x.freq); for (auto* k : { &freq, &gain, &q, &slope, &range, &attack, &release, &density }) k->setAccent (col); for (auto* s : { &place, &mode, &react }) if (s->accent != col) { s->accent = col; s->repaint(); } if (shape.accent != col) { shape.accent = col; shape.repaint(); } meter.accent = col;
        set (ext, x.external && ! p.getEngine().scActive.load() ? tr ("Lateral: sin señal") : tr ("Oye la lateral"));
    }
    set (sizeB, juce::String (editor.percent()) + " %"); resetB.setVisible (! holeOpen && p.canResetAdvice()); cardResetB.setEnabled (adaptCard ? p.canResetAdvice() : pairCard ? p.canResetPair() : p.canResetRoom());
    if (noteTicks > 0 && --noteTicks == 0) { note.clear(); noteLayer.setVisible (false); }
    if (holeOpen) { if ((int) rows.size() != n || applyB.isVisible() != wantsApply()) layoutUnmask(); cardLayer.repaint(); }
    if (p.getPresetVersion() != seenPreset) { seenPreset = p.getPresetVersion(); userSelected = -1; rebuildPresets(); presets.setSelectedId (p.getCurrentProgram() + 1, juce::dontSendNotification); graph.select ({}); }
}

juce::String MatizView::unmaskText() const
{
    if (p.unmaskDone) return tr ("Propuesta aplicada: esta pista cede solo cuando suena la otra. Con Buscar otra vez vuelve a escuchar contando con lo ya aplicado.");
    if (p.unmasker.getState() == Unmasker::State::waiting || ! p.sidechainOn())
    {
        if (p.isLinked()) return tr ("Dale a reproducir donde suenen las dos: escucho «{1}» a la vez que esta pista.", p.linkedTrack());
        if (p.sideSilent()) return tr ("Por la cadena lateral no llega sonido. En Destaca puedes elegir directamente la pista que quieres que se oiga: basta con que lleve un Matiz.");
    }
    if (! p.sidechainOn() || p.unmasker.getState() == Unmasker::State::waiting) return tr ("Pon Matiz en la pista que debe ceder (la guitarra) y elige la que quieres que se oiga (la voz) en Cadena lateral, arriba a la derecha de la ventana. Luego dale a reproducir.");
    switch (p.unmasker.getState())
    {
        case Unmasker::State::copy: return tr ("Por la cadena lateral llega esta misma pista, no otra. Elige la voz, o la pista que quieras destacar, en Cadena lateral.");
        case Unmasker::State::listening: return tr ("Escuchando las dos pistas a la vez… {1} %", juce::roundToInt (p.unmasker.progress() * 100));
        case Unmasker::State::nothing: return tr ("No se tapan: no hace falta tocar nada.");
        default: return tr ("Aquí es donde esta pista tapa a la otra. Si aplicas estas bandas, cederá solo cuando la otra suene. Clic en una para quitarla o ponerla.");
    }
}

//------------------------------------------------------------------------------ La tarjeta de propuestas
bool MatizView::wantsApply() const { return cardReady() && ! (pairCard && (p.canResetPair() || (! cardBand (0).on && ! cardBand (1).on))); } // Complementar ya aplicado se retoca en directo
bool MatizView::cardReady() const { return pairCard ? p.pair.valid() : adaptCard ? p.adapter.getState() == Adapter::State::ready : p.unmasker.getState() == Unmasker::State::ready && ! p.unmaskDone; }
int  MatizView::cardCount() const { return ! cardReady() ? 0 : pairCard ? 2 : adaptCard ? (int) p.adapter.advice.size() : (int) p.unmasker.proposals.size(); }
Band MatizView::cardBand (int i) const { if (pairCard) return pairBand (p.pair, i); if (adaptCard) return p.adapter.advice[(size_t) i].band; const auto& q = p.unmasker.proposals[(size_t) i]; Band b; b.freq = q.freq; b.q = q.q; b.range = q.range; return b; }

void MatizView::openCard (bool open, bool adapt, bool both)
{
    if (open && both && ! p.pair.valid() && p.pairProgress() < 1) p.frozen = false;
    if (open) { graph.select ({}); const float v = adapt ? p.adapter.intensity : p.unmasker.intensity; intensity.selected = v < 0.8f ? 0 : v > 1.2f ? 2 : 1; intensity.repaint(); }
    if (adaptCard && ! (open && adapt)) p.adapter.stop();
    if (both) holeHidden = true; else if (! adapt) holeHidden = ! open;
    holeOpen = open; adaptCard = adapt; pairCard = both; if (both && open) { p.updatePair(); pairWaits = p.pairPending(); } graph.ghosts.clear(); chosen.clear(); if (open) chosen.assign ((size_t) cardCount(), true); layoutUnmask();
}

juce::String MatizView::pairText() const
{
    const auto* m = p.pairMate(); const auto name = m != nullptr ? m->displayName() : juce::String();
    if (p.pair.valid())
    {
        if (p.canResetPair() && ! p.pairOffered) return m != nullptr ? tr ("Aplicado en las dos pistas, esta y {1}. Puedes cambiar quién destaca o la cantidad mientras suena.", name)
                                                        : pairWaits ? tr ("Esta mitad ya está puesta. Falta la otra: abre Matiz en la otra pista y pulsa Complementar.") : tr ("Aplicado. Puedes cambiar quién destaca o la cantidad mientras suena.");
        if (p.pairOffered) return tr ("La mitad que le toca a esta pista, preparada desde {1}. Pulsa Aplicar y quedan repartidas.", p.pairFrom);
        if (! cardBand (0).on && ! cardBand (1).on) return tr ("Con esta elección no hay nada que cambiar. Prueba a darle una zona a cada pista.");
        return m != nullptr ? tr ("Elige quién destaca en cada zona. Al aplicar cambian las dos pistas, esta y {1}.", name) : tr ("Elige quién destaca en cada zona y pulsa Aplicar. Después abre Matiz en la otra pista y pulsa Complementar: su mitad estará preparada.");
    }
    switch (p.updatePair())
    {
        case MatizProcessor::PairState::copy: return tr ("Por la cadena lateral llega esta misma pista, no otra. Elige allí la otra pista.");
        case MatizProcessor::PairState::waiting: return tr ("Para dos pistas con el mismo peso: dos guitarras, un piano y un pad… Elige la otra en Cadena lateral, arriba a la derecha de la ventana, y dale a reproducir.") + " " + tr ("Si la otra ya lleva Matiz, puedes elegirla aquí abajo sin usar la cadena lateral.");
        default: return p.pairProgress() <= 0 ? tr ("Dale a reproducir en una parte donde suenen las dos pistas. Bastan unos 5 segundos.") : tr ("Escuchando las dos pistas a la vez… {1} %", juce::roundToInt (p.pairProgress() * 100));
    }
}

void MatizView::mateMenu()
{
    juce::PopupMenu m; const juce::Component::SafePointer<MatizView> s (this); auto* now = p.pairMate();
    const auto pick = [s] (MatizProcessor* o) { return [s, o] { if (s == nullptr || (o != nullptr && ! MatizProcessor::others (&s->p).contains (o))) return; s->p.setPairMate (o); s->p.listenPair(); s->layoutUnmask(); }; };
    m.addItem (tr ("La de la cadena lateral"), true, now == nullptr, pick (nullptr)); const auto all = MatizProcessor::others (&p); if (! all.isEmpty()) m.addSectionHeader (tr ("Pistas con Matiz")); for (auto* o : all) m.addItem (o->displayName(), true, o == now, pick (o));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (mateB).withParentComponent (menuParent()));
}

// Los mismos nombres que se ven en la gráfica
static juce::String adviceText (const Advice& a, bool voice)
{
    const juce::String n (juce::roundToInt (a.amount)); const auto& at = look::zoneAt (a.band.freq); auto zone = tr (at.name); if (voice && a.band.freq >= 5000 && a.band.freq < 10000) zone << " (" << tr ("eses") << ")";
    switch (a.why)
    {
        case Advice::Why::rumble: return tr ("ruido grave por debajo de la pista");
        case Advice::Why::excess: return tr ("{1}: unos {2} dB de más casi siempre", zone, n);
        case Advice::Why::jumps:  return tr ("{1}: solo salta a ratos, actúa el {2} % del tiempo", zone, n);
        default: break;
    }
    // Un estante mueve su zona y todo lo que queda hasta el extremo
    const auto& end = a.band.shape == Shape::lowShelf ? look::zones().front() : look::zones().back(); const auto from = tr (at.name), to = tr (end.name); const auto span = &at == &end ? from : a.band.shape == Shape::lowShelf ? to + u (" → ") + from : from + u (" → ") + to;
    return tr (a.amount < 0 ? "{1}: sobra un poco en conjunto" : "{1}: falta un poco en conjunto", span);
}

static juce::String micText (Advice::Mic m) { return m == Advice::Mic::near ? tr ("Tu micro engorda los graves de cerca") : m == Advice::Mic::dark ? tr ("Tu micro recoge menos agudos") : m == Advice::Mic::harsh ? tr ("Tu micro suele destacar aquí") : juce::String(); }

juce::String MatizView::adaptText() const
{
    switch (p.adapter.getState())
    {
        case Adapter::State::listening: return p.adapter.heard() == 0 ? tr ("Dale a reproducir en una parte representativa de la pista. Bastan unos 8 segundos de sonido.") : tr ("Escuchando esta pista… {1} %", juce::roundToInt (p.adapter.progress() * 100));
        case Adapter::State::nothing: return tr ("No encuentro nada que corregir en esta pista con lo que ya tienes puesto.");
        default: return tr ("Esto es lo que propongo para lo que ha sonado. No cambia nada hasta que pulses Aplicar. Clic en una para quitarla o ponerla.");
    }
}

void MatizView::nameKinds()
{
    if (const auto t = tr ("La otra: {1}", p.pairMate() != nullptr ? p.pairMate()->displayName() : p.pairOffered ? p.pairFrom : p.isLinked() ? p.linkedTrack() : tr ("cadena lateral")) + u (" ▾"); mateB.getButtonText() != t) mateB.setButtonText (t);
    const auto name = [] (const Instrument* k) { return k != nullptr ? tr (k->name) : tr ("sin indicar"); };
    ownB.setButtonText ((adaptCard ? (p.adapter.kind != nullptr ? tr (p.adapter.kind->name) : tr ("Su propio tono")) : tr ("Esta: {1}", name (p.unmasker.own))) + u (" ▾")); starB.setButtonText (tr ("Destaca: {1}", p.isLinked() ? p.linkedTrack() : name (p.unmasker.star)) + u (" ▾"));
    if (p.micIndex >= 0) { const auto& m = mics::all()[(size_t) p.micIndex]; look::dress (micB, micIcons (m)[1].toRawUTF8()); micB.setButtonText (tr (m.type) + u (" ▾")); } else { look::dress (micB, "mic"); micB.setButtonText (tr ("Micro sin indicar") + u (" ▾")); }
    ownB.setTooltip (adaptCard ? tr ("Di qué suena en esta pista y la propuesta se ajusta a ese instrumento. Su propio tono: solo corrige lo que sobra.") : tr ("Qué suena en esta pista, la que cede. Se respeta su cuerpo."));
}

void MatizView::kindMenu (juce::TextButton& from, bool star)
{
    juce::PopupMenu m, sub; const juce::Component::SafePointer<MatizView> s (this); const auto* now = star ? p.unmasker.star : p.unmasker.own; const char* group = "";
    const auto pick = [s, star] (const Instrument* k)
    {
        if (s == nullptr) return; s->p.setKind (star, k);
        s->analyseAgain();
    };
    if (star && ! adaptCard)
    {
        const auto link = [s] (MatizProcessor* o) { return [s, o] { if (s == nullptr || (o != nullptr && ! MatizProcessor::others (&s->p).contains (o))) return; s->p.linkTo (o); s->chosen.clear(); s->layoutUnmask(); }; };
        m.addSectionHeader (tr ("De dónde se escucha")); m.addItem (tr ("La cadena lateral"), true, ! p.isLinked(), link (nullptr));
        for (auto* o : MatizProcessor::others (&p)) m.addItem (tr ("Pista: {1}", o->displayName()), true, p.isLinked() && p.linkedTrack() == o->displayName(), link (o));
        m.addSectionHeader (tr ("Qué suena en ella"));
    }
    m.addItem (adaptCard ? tr ("Su propio tono") : tr ("sin indicar"), true, now == nullptr, [pick] { pick (nullptr); }); m.addSeparator(); bool inside = false;
    const auto close = [&] { if (sub.getNumItems() > 0) m.addSubMenu (tr (group), sub, true, nullptr, inside); sub = {}; inside = false; };
    for (const auto& k : instruments())
    {
        if (std::strcmp (k.group, group) != 0) { close(); group = k.group; } const auto choose = [pick, one = &k] { pick (one); };
        if (*k.group != 0) { sub.addItem (tr (k.name), true, now == &k, choose); inside |= now == &k; } else if (adaptCard) { m.addSeparator(); m.addItem (tr (k.name), true, now == &k, choose); }
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (from).withParentComponent (menuParent()));
}

void MatizView::analyseAgain() // con lo ya oído basta para volver a calcular
{
    auto& a = p.adapter; auto& h = p.unmasker; if (adaptCard) { if (a.getState() == Adapter::State::ready || a.getState() == Adapter::State::nothing) a.analyse(); } else if (! p.unmaskDone && (h.getState() == Unmasker::State::ready || h.getState() == Unmasker::State::nothing)) h.analyse();
    chosen.assign ((size_t) cardCount(), true); layoutUnmask();
}

void MatizView::micMenu()
{
    juce::PopupMenu m; const juce::Component::SafePointer<MatizView> s (this); const auto pick = [s] (int i) { return [s, i] { if (s != nullptr) { s->p.setMic (i); s->analyseAgain(); } }; };
    m.addItem (tr ("Micro sin indicar"), true, p.micIndex < 0, pick (-1)); m.addSeparator(); const auto& all = mics::all(); for (int i = 0; i < (int) all.size(); ++i) look::IconItem::add (m, micName (all[(size_t) i]), micIcons (all[(size_t) i]), i + 1, p.micIndex == i, pick (i));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (micB).withParentComponent (menuParent()));
}

void MatizView::layoutUnmask()
{
    const bool ready = holeOpen && cardReady(); const bool both = holeOpen && pairCard; for (auto* c : std::initializer_list<juce::Component*> { &leadLow, &leadHigh, &pairAmount }) c->setVisible (both && ready); mateB.setVisible (both); ownB.setVisible (holeOpen && ! both); starB.setVisible (holeOpen && ! adaptCard && ! both); micB.setVisible (holeOpen && adaptCard); nameKinds(); laterB.setButtonText (adaptCard || pairCard ? tr ("Escuchar otra vez") : tr ("Buscar otra vez")); applyB.setVisible (holeOpen && wantsApply()); intensity.setVisible (ready && ! both); laterB.setVisible (holeOpen); closeB.setVisible (holeOpen); cardResetB.setVisible (holeOpen); cardResetB.setEnabled (adaptCard ? p.canResetAdvice() : pairCard ? p.canResetPair() : p.canResetRoom()); cardResetB.setTooltip (pairCard ? tr ("Quita lo que ha puesto Complementar y deja tus bandas como estaban.") : adaptCard ? tr ("Quita lo que ha puesto Adaptar y deja tus bandas como estaban.") : tr ("Quita lo que ha puesto Hacer hueco y deja tus bandas como estaban.")); cardLayer.setVisible (holeOpen); cardLayer.toFront (false);
    if (holeOpen) for (auto* c : std::initializer_list<juce::Component*> { &applyB, &laterB, &closeB, &cardResetB, &intensity, &ownB, &starB, &micB, &mateB, &leadLow, &leadHigh, &pairAmount }) c->toFront (false);
    resized(); repaint();
}

void MatizView::message (const juce::String& t) { note = t; noteTicks = 150; const int w = juce::GlyphArrangement::getStringWidthInt (font (12.5f, true), t) + 44; noteLayer.setBounds (juce::Rectangle<int> (w, 32).withCentre ({ graph.getBounds().getCentreX(), graph.getY() + 30 })); noteLayer.setVisible (true); noteLayer.toFront (false); noteLayer.repaint(); }

void MatizView::paint (juce::Graphics& g)
{
    look::fillBackground (g, getLocalBounds()); look::drawTopBar (g, { 0, 0, getWidth(), 56 }); look::drawLogo (g, "Matiz", { 20, 10, 90, 34 });
    const auto pan = [&] (juce::Rectangle<int> r) { look::drawPanel (g, r.toFloat()); }; pan ({ 728, 706, 496, 58 });
    if (band >= 0)
    {
        pan ({ 16, 498, 598, 196 }); pan ({ 624, 498, 600, 196 }); const auto hz = p.getBand (band, fHz); g.setColour (hueFor (hz)); g.fillEllipse (30, 510, 28, 28); g.setColour (juce::Colour (0xff14161a)); g.setFont (font (13, true)); g.drawText (juce::String (band + 1), 28, 510, 32, 28, juce::Justification::centred);
        g.setColour (colours::text); g.setFont (font (13, true)); g.drawFittedText (tr (look::zoneAt (hz).name), 66, 508, 110, 17, juce::Justification::centredLeft, 1, 0.8f); g.setColour (colours::muted); g.setFont (font (11)); g.drawFittedText (bandText(), 66, 525, 110, 14, juce::Justification::centredLeft, 1, 0.75f);
        if (! wasDyn) { g.setColour (colours::muted); g.setFont (font (12.5f)); g.drawFittedText (mode.isVisible() ? tr ("Banda fija. Elige Dinámica para que se mueva con el nivel, o Espectral para que solo baje lo que sobresale dentro de ella.") : tr ("Esta forma es siempre fija. Para que se mueva con el nivel, elige una campana o un estante."), 684, 556, 480, 90, juce::Justification::centred, 3, 1.0f); }
    }
    else
    {
        pan ({ 16, 498, 1208, 196 }); g.setColour (colours::text); g.setFont (font (15, true)); g.drawText (tr ("Doble clic en la gráfica para crear una banda"), 16, 532, 1208, 26, juce::Justification::centred);
        g.setColour (colours::muted); g.setFont (font (12.5f)); const juce::String tips2[] = { tr ("Con Alt sale dinámica. Arrastra el punto para afinar, la rueda cambia el ancho y Alt + arrastrar cambia cuánto se mueve."), tr ("Acércate a un pico del espectro y arrástralo hacia abajo para quitarlo."), tr ("Arrastra sobre el fondo para seleccionar varias. Clic derecho para ver todo lo demás.") };
        for (int i = 0; i < 3; ++i) g.drawText (tips2[i], 16, 568 + i * 26, 1208, 22, juce::Justification::centred);
    }
    // Medidor de salida
    look::drawMeter (g, meterBox.toFloat(), level, juce::jmax (hold[0], hold[1]));
}

void MatizView::resized()
{
    // Barra de arriba
    undo.setBounds (122, 12, 34, 33); redo.setBounds (161, 12, 34, 33); ab.setBounds (204, 12, 78, 33); copyAb.setBounds (287, 12, 34, 33);
    prevB.setBounds (336, 12, 32, 33); presets.setBounds (372, 12, 300, 32); nextB.setBounds (676, 12, 32, 33);
    int x = 724; for (auto& [b, w] : { std::pair<juce::TextButton*, int> { &phaseB, 130 }, { &tracks, 88 }, { &viewB, 82 }, { &sizeB, 80 }, { &langB, 58 }, { &bypass, 38 } }) { b->setBounds (x, 12, w, 33); x += w + 5; }
    graph.setBounds (16, 68, 1134, 420); meterBox = { 1160, 68, 64, 420 }; resetB.setBounds (28, 98, 126, 28);
    // La banda
    on.setBounds (180, 510, 30, 29); place.setBounds (215, 510, 200, 28); zone.setBounds (420, 510, 102, 29); delta.setBounds (527, 510, 34, 29); remove.setBounds (566, 510, 34, 29);
    shape.setBounds (28, 552, 212, 112); x = 246; for (auto* k : { &freq, &gain, &q, &slope }) { k->setBounds (x, 550, 86, 134); x += 89; }
    // Su movimiento
    mode.setBounds (638, 510, 238, 28); relative.setBounds (882, 510, 72, 29); below.setBounds (959, 510, 90, 29); ext.setBounds (1054, 510, 156, 29);
    range.setBounds (636, 550, 86, 134); attack.setBounds (725, 550, 86, 134); release.setBounds (814, 550, 90, 134); density.setBounds (907, 550, 86, 134);
    const int mx = density.isVisible() ? 1004 : 916; meter.setBounds (mx, 552, 1210 - mx - 74, 42); measureB.setBounds (1144, 567, 66, 28); react.setBounds (916, 608, 294, 28); freeB.setBounds (916, 650, 100, 29); scLow.setBounds (1022, 644, 92, 46); scHigh.setBounds (1118, 644, 92, 46);
    // Ayudas y salida
    x = 16; for (auto* b : { &adaptB, &holeB, &pairB, &matchB, &sketchB }) { const int w = b == &pairB ? 148 : 133; b->setBounds (x, 706, w, 58); x += w + 6; }
    character.setBounds (738, 720, 140, 30); x = 882; for (auto* k : { &drive, &scale, &balance, &output }) { k->setBounds (x, 711, 63, 49); x += 64; } autoB.setBounds (1142, 711, 74, 24); invertB.setBounds (1142, 737, 74, 24);
    const int n = holeOpen ? cardCount() : 0; card = holeOpen ? juce::Rectangle<int> (16, 498, 1208, 196) : juce::Rectangle<int>();
    rows.clear(); for (int i = 0; i < n; ++i) rows.push_back ({ card.getX() + 560, card.getY() + (n > 4 ? 8 + i * 37 : 14 + i * 43), card.getWidth() - 576, n > 4 ? 33 : 38 });
    if (pairCard) for (int i = 0; i < n; ++i) { auto& r = rows[(size_t) i]; r = { card.getX() + 560, card.getY() + 16 + i * 85, card.getWidth() - 576, 79 }; (i == 0 ? leadLow : leadHigh).setBounds (r.withTrimmedLeft (r.getWidth() - 292).reduced (14, 23)); }
    auto foot = card.reduced (16).removeFromLeft (500).removeFromBottom (30); ownB.setBounds (foot.getX(), foot.getY() - 42, adaptCard ? 160 : 172, 30); micB.setBounds (foot.getX() + 166, foot.getY() - 42, 186, 30); starB.setBounds (foot.getX() + 178, foot.getY() - 42, 172, 30); intensity.setBounds (foot.getX() + (adaptCard ? 358 : 356), foot.getY() - 42, 170, 30); mateB.setBounds (foot.getX(), foot.getY() - 42, 262, 30); pairAmount.setBounds (foot.getX() + 270, foot.getY() - 42, 230, 30); if (n > 0 && wantsApply()) { applyB.setBounds (foot.removeFromLeft (120)); foot.removeFromLeft (8); } laterB.setBounds (foot.removeFromLeft (142)); foot.removeFromLeft (8); cardResetB.setBounds (foot.removeFromLeft (130)); foot.removeFromLeft (8); closeB.setBounds (foot.removeFromLeft (84)); cardLayer.setBounds (card);
}

void MatizView::paintCard (juce::Graphics& g)
{
    const auto b = cardLayer.getLocalBounds().toFloat(); look::drawPanel (g, b, colours::side.withAlpha (0.7f));
    g.setColour (colours::text); g.setFont (font (14.5f, true)); g.drawText (pairCard ? tr ("Complementar") : adaptCard ? tr ("Adaptar a esta pista") : tr ("Hacer hueco"), 16, 14, 300, 22, juce::Justification::centredLeft);
    g.setColour (colours::muted); g.setFont (font (12.5f)); g.drawFittedText (pairCard ? pairText() : adaptCard ? adaptText() : unmaskText(), 16, 42, rows.empty() ? card.getWidth() - 32 : 510, 60, juce::Justification::topLeft, 4, 1.0f);
    if (pairCard)
    {
        for (size_t i = 0; i < rows.size() && p.pair.valid(); ++i)
        {
            const auto r = rows[i].translated (-card.getX(), -card.getY()); const auto hz = p.pair.zone[i].hz; const auto q = pairResult (p.pair, (int) i); look::drawWell (g, r.toFloat(), 9);
            g.setColour (hueFor (hz)); g.fillRoundedRectangle ((float) r.getX() + 14, (float) r.getY() + 16, 4, (float) r.getHeight() - 32, 2); const int x = r.getX() + 30, w = r.getWidth() - 292 - 30;
            g.setColour (colours::text); g.setFont (font (13.5f, true)); g.drawFittedText (tr (i == 0 ? "Medios graves" : "Medios agudos") + u (" · ") + hzText (hz), x, r.getY() + 18, w, 20, juce::Justification::centredLeft, 1, 0.8f);
            g.setColour (colours::muted); g.setFont (font (12)); using What = PairResult::What;
            g.drawFittedText (q.what == What::split ? tr ("esta {1} · la otra {2}", signedDb (q.own), signedDb (q.other)) : q.what == What::already ? tr ("aquí ya se distinguen: no hace falta tocar") : q.what == What::thin ? tr ("la que elegiste apenas suena aquí: no se toca") : tr ("sin cambios en esta zona"), x, r.getY() + 40, w, 32, juce::Justification::topLeft, 2, 0.85f);
        }
        return;
    }
    for (size_t i = 0; i < rows.size() && (int) i < cardCount() && i < chosen.size(); ++i)
    {
        const auto r = rows[i].translated (-card.getX(), -card.getY()); const auto q = cardBand ((int) i); look::drawWell (g, r.toFloat(), 7);
        const auto box = juce::Rectangle<float> (15, 15).withCentre ({ (float) r.getX() + 16, (float) r.getCentreY() }); g.setColour (colours::side); if (chosen[i]) { g.fillRoundedRectangle (box, 4); g.setColour (colours::bg); g.setFont (font (11, true)); g.drawText (juce::String ((int) i + 1), box, juce::Justification::centred); } else g.drawRoundedRectangle (box, 4, 1.2f);
        g.setColour (chosen[i] ? colours::text : colours::dim); g.setFont (font (12, true)); g.drawText (hzText (q.freq), r.getX() + 40, r.getY(), 90, r.getHeight(), juce::Justification::centredLeft); g.drawText (! hasGain (q.shape) ? tr ("corte") : adaptCard && q.range != 0 ? tr ("hasta {1}", signedDb (q.range)) : signedDb (q.range != 0 ? q.range : q.gain), r.getX() + 130, r.getY(), 110, r.getHeight(), juce::Justification::centredLeft);
        g.setFont (font (12)); g.setColour (colours::muted); const auto why = adaptCard ? micText (p.adapter.advice[i].mic) : juce::String(); auto cell = r.withTrimmedLeft (250);
        if (why.isNotEmpty()) { cell = cell.withSizeKeepingCentre (cell.getWidth(), 30); g.setColour (colours::ivory); g.setFont (font (10.5f)); g.drawText (why, cell.removeFromBottom (14), juce::Justification::centredLeft); g.setFont (font (12)); g.setColour (colours::muted); }
        g.drawText (adaptCard ? adviceText (p.adapter.advice[i], p.adapter.kind != nullptr && juce::String (p.adapter.kind->group) == "Voces") : tr ("la otra pista queda tapada el {1} % del tiempo → {2} %", juce::roundToInt (p.unmasker.proposals[i].maskedBefore), juce::roundToInt (p.unmasker.proposals[i].maskedAfter)), cell, juce::Justification::centredLeft);
    }
}

void MatizView::mouseDown (const juce::MouseEvent& e) { if (meterBox.contains (e.getPosition())) hold = { -80, -80 }; }

bool MatizView::keyPressed (const juce::KeyPress& k)
{
    const auto m = k.getModifiers(); const int c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { if (graph.selection.isEmpty()) return false; graph.deleteSelected(); return true; }
    if (k == juce::KeyPress::escapeKey) { graph.select ({}); return true; }
    if (! m.isCommandDown()) return false;
    if (c == 'z') { if (m.isShiftDown()) p.redo(); else p.undo(); return true; } if (c == 'c') { graph.copyBands(); return true; } if (c == 'v') { graph.pasteBands(); return true; }
    if (c == 'a') { juce::Array<int> s; for (int b = 0; b < kBands; ++b) if (p.getBand (b, fOn) > 0.5f) s.add (b); graph.select (s); return true; }
    return false;
}

//============================================================================== Menús
juce::String MatizView::phaseText() const
{
    const int f = juce::roundToInt (p.getParam (ParamIDs::phase)); if (f < 2) return f == 0 ? tr ("Latencia cero") : tr ("Natural"); const char* const sizes[] = { "Baja", "Media", "Alta", "Máx." }; return tr ("Lineal") + u (" · ") + tr (sizes[juce::jlimit (0, 3, juce::roundToInt (p.getParam (ParamIDs::resolution)))]);
}
void MatizView::phaseMenu()
{
    juce::PopupMenu m, sub; const juce::Component::SafePointer<MatizView> s (this); const int f = juce::roundToInt (p.getParam (ParamIDs::phase)), r = juce::roundToInt (p.getParam (ParamIDs::resolution)); const char* const sizes[] = { "Baja", "Media", "Alta", "Máx." };
    const auto pick = [s] (int phase, int res) { return [s, phase, res] { if (s == nullptr) return; if (res >= 0) s->p.setParam (ParamIDs::resolution, (float) res); s->p.setParam (ParamIDs::phase, (float) phase); }; };
    m.addItem (tr ("Latencia cero"), true, f == 0, pick (0, -1)); m.addItem (tr ("Natural"), true, f == 1, pick (1, -1)); for (int i = 0; i < 4; ++i) sub.addItem (tr (sizes[i]), true, f == 2 && r == i, pick (2, i)); m.addSubMenu (tr ("Lineal"), sub, true, nullptr, f == 2);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (phaseB).withParentComponent (menuParent()));
}

// Lo que hace la banda, en una línea
juce::String MatizView::bandText() const
{
    if (band < 0) return {}; if (graph.selection.size() > 1) return tr ("{1} bandas a la vez", graph.selection.size()); const auto x = p.readBand (band); if (! x.on) return tr ("apagada");
    if (! hasGain (x.shape)) return tr (shapeNames[(int) x.shape]); if (std::abs (x.gain) >= 0.05f) return tr (x.gain > 0 ? "sube {1}" : "baja {1}", juce::String (std::abs (x.gain), 1) + " dB");
    return x.isDynamic() ? tr (x.range > 0 ? "sube hasta {1}" : "baja hasta {1}", juce::String (std::abs (x.range), 1) + " dB") : tr ("sin cambios");
}

void MatizView::viewMenu()
{
    juce::PopupMenu m, a, r; const juce::Component::SafePointer<MatizView> s (this);
    const auto opt = [&] (juce::PopupMenu& to, const juce::String& t, const char* k, float v, float def) { to.addItem (t, true, std::abs (graph.opt (k, def) - v) < 0.01f, [s, k, v] { if (s != nullptr) { s->graph.setOpt (k, v); s->graph.resized(); } }); };
    const auto flip = [&] (juce::PopupMenu& to, const juce::String& t, const char* k, float def) { const bool on2 = graph.opt (k, def) > 0.5f; to.addItem (t, true, on2, [s, k, on2] { if (s != nullptr) { s->graph.setOpt (k, on2 ? 0.0f : 1.0f); s->graph.resized(); } }); };
    m.addSectionHeader (tr ("Escala de la curva")); for (int d : { 3, 6, 12, 30 }) opt (m, u ("± ") + juce::String (d) + " dB", "range", (float) d, 12);
    m.addSectionHeader (tr ("Analizador")); flip (m, tr ("Entrada"), "showPre", 1); flip (m, tr ("Salida"), "showPost", 1); flip (m, tr ("Cadena lateral y choques"), "showSide", 1); flip (m, tr ("Agarrar picos del espectro"), "grab", 1); m.addItem (tr ("Congelar"), true, p.frozen, [s] { if (s != nullptr) s->p.frozen = ! s->p.frozen; });
    juce::PopupMenu sp, fl, ti; for (auto& [t, v] : { std::pair<const char*, float> { "Lenta", 0.15f }, { "Media|velocidad", 0.5f }, { "Rápida", 1.0f } }) sp.addItem (tr (t), true, std::abs (p.speed - v) < 0.01f, [s, v = v] { if (s != nullptr) s->p.speed = v; });
    for (int f : { 60, 90, 120 }) opt (fl, juce::String (f) + " dB", "floor", (float) f, 90); for (float t : { 0.0f, 3.0f, 4.5f, 6.0f }) opt (ti, juce::String (t, 1) + " dB/oct", "tilt", t, 4.5f); m.addSubMenu (tr ("Velocidad"), sp); m.addSubMenu (tr ("Rango"), fl); m.addSubMenu (tr ("Inclinación"), ti);
    m.addSeparator(); flip (m, tr ("Teclado de notas (ajusta las bandas a notas)"), "keys", 0); m.addItem (tr ("Q analógico: la campana se estrecha al subirla"), true, p.getParam (ParamIDs::qLink) > 0.5f, [s] { if (s != nullptr) s->p.setParam (ParamIDs::qLink, s->p.getParam (ParamIDs::qLink) > 0.5f ? 0.0f : 1.0f); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (viewB).withParentComponent (menuParent()));
}

juce::Component* MatizView::menuParent() { return editor.percent() >= 90 ? &editor : nullptr; } // en una ventana pequeña el menú no cabría dentro

void MatizView::sizeMenu()
{
    juce::PopupMenu m; const juce::Component::SafePointer<MatizView> s (this); const int now = editor.percent();
    for (int z : winsize::steps) m.addItem (juce::String (z) + " %", true, now == z, [s, z] { if (s != nullptr) s->editor.setPercent (z); });
    m.addSeparator(); m.addItem (tr ("Llenar la pantalla"), [s] { if (s != nullptr) s->editor.setPercent (winsize::fits (MatizEditor::W, MatizEditor::H, &s->editor)); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (sizeB).withParentComponent (menuParent()));
}

void MatizView::langMenu()
{
    juce::PopupMenu m; for (int i = 0; i < lang::count; ++i) m.addItem (lang::nativeName (i), true, i == lang::current(), [i] { lang::choose (i); }); // la ventana se rehace en su siguiente paso
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (langB).withParentComponent (menuParent()));
}

void MatizView::trackMenu()
{
    juce::PopupMenu m; const juce::Component::SafePointer<MatizView> s (this); auto* e = &editor; const auto list = MatizProcessor::others (&editor.own); m.addSectionHeader (tr ("Ecualizar desde aquí")); m.addItem (tr ("Esta pista ({1})", editor.own.displayName()), true, &p == &editor.own, [e] { e->show (&e->own); });
    for (auto* o : list) m.addItem (o->displayName(), true, &p == o, [e, o] { if (MatizProcessor::others (nullptr).contains (o)) e->show (o); });
    if (list.isEmpty()) m.addItem (tr ("No hay otras pistas con Matiz abiertas"), false, false, [] {});
    m.addSectionHeader (tr ("Superponer su espectro")); m.addItem (tr ("Ninguna"), true, graph.compareWith == nullptr, [s] { if (s != nullptr) s->graph.compareWith = nullptr; });
    for (auto* o : MatizProcessor::others (&p)) m.addItem (o->displayName(), true, graph.compareWith == o, [s, o] { if (s != nullptr && MatizProcessor::others (nullptr).contains (o)) s->graph.compareWith = o; });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tracks).withParentComponent (menuParent()));
}

void MatizView::matchMenu()
{
    juce::PopupMenu m; const juce::Component::SafePointer<MatizView> s (this);
    const auto go = [s] (const std::array<float, kGrid>& ref) { if (s == nullptr) return; juce::Array<int> was, made; for (int b = 0; b < kBands; ++b) if (s->p.getBand (b, fOn) > 0.5f) was.add (b); const int n = s->p.matchTo (ref, 8); if (n < 0) { s->message (tr ("Reproduce esta pista unos segundos y vuelve a intentarlo.")); return; } if (n == 0) { s->message (tr ("El tono ya es parecido: no hace falta cambiar nada.")); return; } for (int b = 0; b < kBands; ++b) if (s->p.getBand (b, fOn) > 0.5f && ! was.contains (b)) made.add (b); s->graph.select (made); s->message (tr ("Listo: {1} bandas. Con Escala decides cuánto.", n)); };
    m.addSectionHeader (tr ("Acercar el tono de esta pista a…")); 
    m.addItem (tr ("Un archivo de audio"), [s, go] { if (s == nullptr) return; s->chooser = std::make_unique<juce::FileChooser> (tr ("Referencia"), juce::File(), "*.wav;*.aif;*.aiff;*.mp3;*.m4a;*.flac;*.caf"); s->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [s, go] (const juce::FileChooser& c) { if (s == nullptr || c.getResult() == juce::File()) return; std::array<float, kGrid> r; if (MatizProcessor::averageFile (c.getResult(), r)) go (r); else s->message (tr ("No se ha podido leer ese archivo.")); }); });
    m.addItem (tr ("La cadena lateral"), p.sidechainOn() && p.side.seconds > 2, false, [s, go] { if (s != nullptr) go (MatizProcessor::average (s->p.side)); });
    for (auto* o : MatizProcessor::others (&p)) m.addItem (tr ("Pista: {1}", o->displayName()), o->post.seconds > 2, false, [o, go] { if (MatizProcessor::others (nullptr).contains (o)) go (MatizProcessor::average (o->post)); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (matchB).withParentComponent (menuParent()));
}

void MatizView::stepPreset (int d) // en el orden en que se ven en la lista
{
    if (presetOrder.empty()) return; const auto at = std::find (presetOrder.begin(), presetOrder.end(), presets.getSelectedId()); const int n = (int) presetOrder.size(), i = at == presetOrder.end() ? (d > 0 ? -1 : 0) : (int) (at - presetOrder.begin());
    presets.setSelectedId (presetOrder[(size_t) ((i + d + n) % n)], juce::sendNotificationSync);
}

void MatizView::rebuildPresets()
{
    presetOrder = { 1 }; presets.clear (juce::dontSendNotification); presets.addItem (p.getProgramName (0), 1);
    { // Un submenú por tipo de pista; el número de cada preset no cambia
        juce::StringArray groups; for (int i = 1; i < p.getNumPrograms(); ++i) groups.addIfNotAlreadyThere (p.getProgramGroup (i));
        for (auto& name : groups) { juce::PopupMenu sub; for (int i = 1; i < p.getNumPrograms(); ++i) if (p.getProgramGroup (i) == name) { if (const auto* mic = MatizProcessor::micPreset (i)) look::IconItem::add (sub, p.getProgramName (i), micIcons (*mic), i + 1); else sub.addItem (i + 1, p.getProgramName (i)); presetOrder.push_back (i + 1); } presets.getRootMenu()->addSubMenu (name, sub); }
    }
    userFiles = MatizProcessor::getUserPresets(); if (! userFiles.isEmpty()) { presets.addSeparator(); presets.addSectionHeading (tr ("Mis presets")); for (int i = 0; i < userFiles.size(); ++i) { presets.addItem (userFiles[i].getFileNameWithoutExtension(), userBase + i); presetOrder.push_back (userBase + i); } }
    presets.addSeparator(); presets.addItem (tr ("Guardar ajustes actuales…"), saveId); if (juce::isPositiveAndBelow (userSelected, userFiles.size())) presets.addItem (tr ("Mover a la papelera «{1}»", userFiles[userSelected].getFileNameWithoutExtension()), deleteId);
}
void MatizView::presetChosen (int id)
{
    if (id <= 0) return; if (id <= p.getNumPrograms())
    {
        p.setCurrentProgram (id - 1); const int n = p.fitThresholds(); const auto tip = p.getProgramTip (id - 1);
        if (n >= 0 && tip.isNotEmpty()) message (tip); else if (n > 0) message (tr ("Preset ajustado a lo que suena en esta pista.")); else if (n < 0) message (tr ("Reproduce unos segundos y vuelve a elegirlo: lo ajustaré a esta pista."));
        return;
    }
    if (id >= userBase && id < userBase + userFiles.size()) { userSelected = id - userBase; graph.select ({}); p.loadUserPreset (userFiles[userSelected]); rebuildPresets(); presets.setSelectedId (id, juce::dontSendNotification); return; }
    if (id == deleteId && juce::isPositiveAndBelow (userSelected, userFiles.size())) { userFiles[userSelected].moveToTrash(); userSelected = -1; }
    rebuildPresets(); if (userSelected >= 0) presets.setSelectedId (userBase + userSelected, juce::dontSendNotification); else presets.setText (tr ("Presets"), juce::dontSendNotification); if (id == saveId) askPresetName();
}
void MatizView::askPresetName()
{
    auto* w = new juce::AlertWindow (tr ("Guardar preset"), tr ("Nombre:"), juce::MessageBoxIconType::NoIcon, &editor); w->setLookAndFeel (&getLookAndFeel()); w->addTextEditor ("name", {}, {}); w->addButton (tr ("Guardar"), 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton (tr ("Cancelar"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MatizView> s (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([s, w] (int r)
    {
        const auto name = w->getTextEditorContents ("name").trim(); w->setLookAndFeel (nullptr); if (s == nullptr || r != 1 || ! s->p.saveUserPreset (name)) return;
        s->userFiles = MatizProcessor::getUserPresets(); s->userSelected = -1; for (int i = 0; i < s->userFiles.size(); ++i) if (s->userFiles[i].getFileNameWithoutExtension() == juce::File::createLegalFileName (name)) s->userSelected = i;
        s->rebuildPresets(); s->presets.setSelectedId (userBase + s->userSelected, juce::dontSendNotification);
    }), true);
}

//==============================================================================
MatizEditor::MatizEditor (MatizProcessor& proc) : AudioProcessorEditor (&proc), own (proc)
{
    setLookAndFeel (&lnf); view = std::make_unique<MatizView> (own, *this); addAndMakeVisible (*view); MatizProcessor::watchers().add (this);
    setResizable (true, true); getConstrainer()->setFixedAspectRatio ((double) W / H); setResizeLimits (W * winsize::lowest / 100, H * winsize::lowest / 100, W * winsize::highest / 100, H * winsize::highest / 100);
    const auto s = winsize::initial (W, H, own.viewSet ? own.viewW : 0, "Matiz"); setSize (s.x, s.y); openedW = getWidth(); ready = true;
    startTimerHz (30);
}
MatizEditor::~MatizEditor()
{
    if (getWidth() != openedW) winsize::remember ("Matiz", percent()); // también si se cambió arrastrando la esquina
    stopTimer(); MatizProcessor::watchers().remove (this); view.reset(); setLookAndFeel (nullptr);
}
void MatizEditor::setPercent (int wanted)
{
    const int top = winsize::fits (W, H, this), p = juce::jmin (wanted, top); const auto s = winsize::at (W, H, p); setSize (s.x, s.y); winsize::remember ("Matiz", p);
    if (wanted > top) view->message (tr ("En esta pantalla cabe hasta el {1} %", top));
}
void MatizEditor::resized()
{
    if (ready) { own.viewW = getWidth(); own.viewH = getHeight(); own.viewSet = true; }
    if (view != nullptr) { view->setBounds (0, 0, W, H); view->setTransform (juce::AffineTransform::scale ((float) getWidth() / W, (float) getHeight() / H)); }
}
void MatizEditor::timerCallback()
{
    if (view == nullptr) return;
    if (shownLang != lang::current()) { shownLang = lang::current(); showNow (&view->p); } // elegido aquí o en otra ventana
    view->tick();
}
void MatizEditor::show (MatizProcessor* target)
{
    juce::Component::SafePointer<MatizEditor> s (this);
    juce::MessageManager::callAsync ([s, target] { if (s != nullptr) s->showNow (target); });
}
void MatizEditor::showNow (MatizProcessor* target)
{
    if (! MatizProcessor::others (nullptr).contains (target)) return;
    view.reset(); view = std::make_unique<MatizView> (*target, *this); addAndMakeVisible (*view); resized();
}
void MatizEditor::processorGoing (MatizProcessor* gone)
{
    if (view == nullptr) return; if (view->graph.compareWith == gone) view->graph.compareWith = nullptr;
    if (&view->p == gone) { view.reset(); if (gone != &own) { view = std::make_unique<MatizView> (own, *this); addAndMakeVisible (*view); resized(); } }
}
