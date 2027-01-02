#include "PluginEditor.h"

using namespace cresta;
namespace
{
    const juce::Rectangle<int> waveArea { 20, 70, 1160, 398 }, overviewArea { 20, 476, 1160, 46 }, peakCard { 20, 534, 424, 190 };
    juce::String dB (double v) { return number (v) + " dB"; }
    juce::String seconds (double ms, int decimals = 2)
    {
        const double s = ms / 1000; if (s < 60) return number (s, decimals) + " s";
        const int m = (int) (s / 60); return juce::String (m) + " min " + number (s - 60 * m, decimals) + " s";
    }
    // Máximo de un lado de la onda entre dos instantes, en amplitud.
    float amplitude (const std::vector<std::uint8_t>& q, std::int64_t a, std::int64_t b)
    {
        a = juce::jlimit<std::int64_t> (0, (std::int64_t) q.size(), a); b = juce::jlimit<std::int64_t> (a, (std::int64_t) q.size(), b);
        const auto i = std::max_element (q.begin() + a, q.begin() + b); return i == q.begin() + b || *i == 0 ? 0.0f : std::pow (10.0f, toDb (*i) * 0.05f);
    }
}

namespace ui
{
//============================================================================== Onda
WaveView::WaveView (CrestaProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true); setBufferedToImage (true); setTitle ("Onda y picos");
}

void WaveView::refresh()
{
    const auto& a = proc.getAnalysis(); const auto& env = proc.getEnvelope();
    if (env.q.size() != length) { length = env.q.size(); viewStart = (double) env.startMs; }
    else if (env.startMs != origin) { viewStart += (double) (env.startMs - origin); for (auto& t : selection) t += env.startMs - origin; } // misma toma, otro sitio
    origin = env.startMs;
    selection.erase (std::remove_if (selection.begin(), selection.end(), [&] (std::int64_t t) { return byTop (t) == nullptr; }), selection.end());
    fullDb = a.valid ? a.maxDb + 1.5f : -6.0f;
    repaint(); if (onSelection) onSelection();
}

void WaveView::setVisible (double start, double length)
{
    const auto& e = proc.getEnvelope(); const double total = juce::jmax (200.0, (double) e.q.size());
    viewLength = juce::jlimit (200.0, total, length); viewStart = juce::jlimit ((double) e.startMs, (double) e.startMs + total - viewLength, start);
    repaint(); if (onView) onView();
}

void WaveView::zoom (double f, float x) { const double at = msFor (x), len = viewLength * f; const auto total = juce::jmax (200.0, (double) proc.getEnvelope().q.size()); const double l = juce::jlimit (200.0, total, len); setVisible (at - (double) x / getWidth() * l, l); }

const Peak* WaveView::byTop (std::int64_t t) const { for (auto& k : proc.getAnalysis().peaks) if (k.top == t) return &k; return nullptr; }
const Peak* WaveView::peakAt (float x) const
{
    const Peak* best = nullptr; float d = 1e9f;
    for (auto& k : proc.getAnalysis().peaks) { const float a = xFor ((double) k.start), b = xFor ((double) k.end); if (x >= a - 2 && x <= b + 2) if (const float e = std::abs (x - (a + b) / 2); e < d) { d = e; best = &k; } }
    return best;
}

void WaveView::selectOnly (std::int64_t top, bool reveal)
{
    selection = { top };
    if (auto* k = byTop (top); k != nullptr && reveal && ((double) k->start < viewStart || (double) k->end > viewStart + viewLength)) setVisible ((double) k->top - viewLength / 2, viewLength);
    repaint(); if (onSelection) onSelection(); if (onView) onView();
}

void WaveView::step (int dir)
{
    const auto& p = proc.getAnalysis().peaks; if (p.empty()) return;
    const auto at = selection.empty() ? (std::int64_t) viewStart : dir > 0 ? *std::max_element (selection.begin(), selection.end()) : *std::min_element (selection.begin(), selection.end());
    const Peak* k = nullptr;
    if (dir > 0) { for (auto& i : p) if (i.top > at) { k = &i; break; } } else { for (auto& i : p) if (i.top < at) k = &i; }
    if (k != nullptr) selectOnly (k->top, true);
}

void WaveView::removeSelected() { if (selection.empty()) return; proc.checkpoint(); const auto s = selection; selection.clear(); proc.remove (s); refresh(); }

WaveView::Grab WaveView::grabAt (juce::Point<float> p, const Peak** hit) const
{
    *hit = nullptr; if (! proc.getAnalysis().valid) return none;
    // Los bordes del pico seleccionado mandan; después, las líneas de umbral.
    for (auto t : selection) if (auto* k = byTop (t)) { if (std::abs (p.x - xFor ((double) k->start)) < 5) { *hit = k; return leftEdge; } if (std::abs (p.x - xFor ((double) k->end)) < 5) { *hit = k; return rightEdge; } }
    const float th = proc.value (ids::threshold); for (int s : { 1, -1 }) if (std::abs (p.y - yFor (th, s)) < 5) return thresholdLine;
    if (auto* k = peakAt (p.x)) { *hit = k; return body; }
    return rubber;
}

void WaveView::mouseMove (juce::ModifierKeys m, juce::Point<float> p)
{
    lastMouse = p; using C = juce::MouseCursor; const Peak* k; C c = C::NormalCursor;
    if (tool == marquee) c = C::CrosshairCursor; else switch (grabAt (p, &k)) { case thresholdLine: case body: c = C::UpDownResizeCursor; break; case leftEdge: case rightEdge: c = C::LeftRightResizeCursor; break; default: break; }
    juce::ignoreUnused (m); setMouseCursor (c);
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus(); from = e.position; moved = false; drawn = {}; const Peak* k; grab = grabAt (e.position, &k); if (! proc.getAnalysis().valid) return;
    if (tool == marquee) { grab = paintRegion; erasing = e.mods.isAltDown(); return; }
    if (grab == thresholdLine) { proc.getState().getParameter (ids::threshold)->beginChangeGesture(); return; }
    if (grab == leftEdge || grab == rightEdge) { grabbed = k->top; edgeStart = k->start; edgeEnd = k->end; return; }
    if (grab == body)
    {
        if (e.mods.isShiftDown() || e.mods.isCommandDown()) { if (isSelected (k->top)) selection.erase (std::find (selection.begin(), selection.end(), k->top)); else selection.push_back (k->top); grab = none; repaint(); if (onSelection) onSelection(); return; }
        if (! isSelected (k->top)) selectOnly (k->top, false);
        bases.clear(); for (auto t : selection) if (auto* s = byTop (t)) bases.emplace_back (t, s->active ? s->reduction (proc.value (ids::amount) * 0.01f) : s->recommendedDb);
        return;
    }
    if (grab == rubber && ! e.mods.isShiftDown()) { selection.clear(); repaint(); if (onSelection) onSelection(); }
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (grab == none || (! moved && e.getDistanceFromDragStart() < 3)) return;
    const bool first = ! moved; moved = true; const auto ms = (std::int64_t) std::llround (msFor (e.position.x));
    switch (grab)
    {
        case thresholdLine:
        {
            const float a = juce::jmax (1.0f, std::abs (e.position.y - middle())) / half(), v = juce::jlimit (-48.0f, 0.0f, fullDb + 20 * std::log10 (a));
            auto* p = proc.getState().getParameter (ids::threshold); p->setValueNotifyingHost (p->convertTo0to1 (v)); proc.update(); refresh(); break;
        }
        case leftEdge: case rightEdge:
            if (first) proc.checkpoint();
            proc.setEdges (grabbed, grab == leftEdge ? ms : edgeStart, grab == rightEdge ? ms : edgeEnd); refresh(); break;
        case body:
            if (first) proc.checkpoint();
            for (auto& [t, db] : bases) proc.setReduction ({ t }, juce::jlimit (0.0f, maxReductionDb, std::round ((db + (e.position.y - from.y) * (e.mods.isShiftDown() ? 0.01f : 0.05f)) * 10) * 0.1f));
            refresh(); break;
        case rubber: case paintRegion: drawn = juce::Range<float>::between (from.x, juce::jlimit (0.0f, (float) getWidth(), e.position.x)); repaint(); break;
        case none: break;
    }
}

void WaveView::mouseUp (const juce::MouseEvent& e)
{
    const auto g = grab; grab = none;
    if (g == thresholdLine) { proc.getState().getParameter (ids::threshold)->endChangeGesture(); return; }
    if (g == paintRegion && ! moved) { if (auto* k = peakAt (e.position.x)) selectOnly (k->top, false); return; }
    if ((g != rubber && g != paintRegion) || ! moved) return;
    const auto a = (std::int64_t) std::llround (msFor (drawn.getStart())), b = (std::int64_t) std::llround (msFor (drawn.getEnd())); drawn = {};
    std::vector<std::int64_t> inside; for (auto& k : proc.getAnalysis().peaks) if (k.end > a && k.start < b) inside.push_back (k.top);
    if (g == rubber) { for (auto t : inside) if (! isSelected (t)) selection.push_back (t); repaint(); if (onSelection) onSelection(); return; }
    if (erasing) { if (! inside.empty()) { proc.checkpoint(); proc.remove (inside); refresh(); } repaint(); return; }
    proc.checkpoint(); const auto t = proc.add (a, b); refresh(); if (t >= 0) selectOnly (t, false);
}

void WaveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const Peak* k; if (const auto g = grabAt (e.position, &k); g == thresholdLine && proc.getAnalysis().valid) { auto* p = proc.getState().getParameter (ids::threshold); p->setValueNotifyingHost (p->convertTo0to1 (proc.getAnalysis().recommendedThresholdDb)); proc.update(); refresh(); return; }
    if (tool == pointer && (k = peakAt (e.position.x)) != nullptr) { const auto t = k->top; const bool on = ! k->active; proc.checkpoint(); proc.setActive ({ t }, on); refresh(); }
}

void WaveView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (std::abs (w.deltaX) > std::abs (w.deltaY)) setVisible (viewStart - w.deltaX * viewLength * 0.8, viewLength); else zoom (std::pow (2.0, -w.deltaY * 2.0), e.position.x);
}
void WaveView::mouseMagnify (const juce::MouseEvent& e, float f) { zoom (1.0 / juce::jmax (0.1f, f), e.position.x); }
bool WaveView::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { if (selection.empty()) return false; removeSelected(); return true; }
    return false; // lo demás (barra espaciadora, atajos) es de Logic
}

void WaveView::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); look::drawWell (g, r, 10); { juce::Path clip; clip.addRoundedRectangle (r.reduced (1), 9); g.reduceClipRegion (clip); }
    const auto& a = proc.getAnalysis(); const auto& env = proc.getEnvelope(); const auto& t = look::theme(); const float w = r.getWidth(), h = r.getHeight(), top = labels, bottom = h - ruler, mid = middle(), hf = half();
    if (dropHere)
    {
        g.setColour (red.withAlpha (0.12f)); g.fillRect (r); g.setColour (red); g.drawRoundedRectangle (r.reduced (6), 7, 2); g.setColour (t.text); g.setFont (look::font (19, true));
        g.drawText (es ("Suelta aquí la toma"), r, juce::Justification::centred); return;
    }
    if (! a.valid)
    {
        const bool busy = proc.isAnalysing(); g.setColour (t.text); g.setFont (look::font (19, true));
        g.drawText (busy ? (proc.hasHeard() ? es ("Escuchando la toma…") : es ("Dale a reproducir en Logic")) : es ("Arrastra aquí el audio de la toma"), r.withTrimmedBottom (40), juce::Justification::centred);
        g.setColour (t.muted); g.setFont (look::font (13));
        g.drawText (busy ? es ("Deja que suene entera, desde el principio. Cuando pares, aparecerán los picos.") : es ("En Logic, elige la región y pulsa ⇧⌘R: se abre en el Finder y de ahí la arrastras. Los picos salen al momento."), r.withTrimmedTop (30), juce::Justification::centred);
        return;
    }
    // Segundos
    const double steps[] = { 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 30, 60, 120, 300, 600 }; double step = 600; for (double s : steps) if (s * 1000 / viewLength * w > 90) { step = s; break; }
    for (double s = std::ceil (viewStart / 1000 / step) * step; s * 1000 < viewStart + viewLength; s += step)
    {
        const float x = xFor (s * 1000); g.setColour (juce::Colour (0xff1c1f25)); g.fillRect (x, 0.0f, 1.0f, h);
        const int m = (int) ((s + 1e-6) / 60); const double rest = s - 60 * m; const int dec = step < 1 ? 1 : 0;
        g.setColour (t.dim); g.setFont (look::font (11)); g.drawText (m > 0 ? juce::String (m) + ":" + (rest < 9.95 ? "0" : "") + number (std::abs (rest), dec) : number (std::abs (rest), dec) + " s", juce::Rectangle<float> (x + 5, bottom + 3, 70, 16), juce::Justification::centredLeft);
    }
    // Regiones
    const float amount = proc.value (ids::amount) * 0.01f, fade = proc.value (ids::fade); float lastLabel = -100;
    for (auto& k : a.peaks)
    {
        const float x0 = xFor ((double) k.start), x1 = juce::jmax (x0 + 2, xFor ((double) k.end)); if (x1 < 0 || x0 > w) continue;
        const auto box = juce::Rectangle<float>::leftTopRightBottom (x0, top, x1, bottom); const auto hc = heat (k.excessDb); const bool sel = isSelected (k.top);
        juce::Path p; p.addRoundedRectangle (box.reduced (juce::jmin (0.5f, box.getWidth() / 4)), 4);
        if (k.active) { g.setColour (hc.colour.withAlpha (hc.alpha)); g.fillPath (p); g.setColour (sel ? juce::Colours::white : hc.colour.withAlpha (0.8f)); g.strokePath (p, juce::PathStrokeType (sel ? 1.6f : 1.0f)); }
        else { juce::Path dash; const float d[] = { 4, 4 }; juce::PathStrokeType (sel ? 1.6f : 1.0f).createDashedStroke (dash, p, d, 2); g.setColour (sel ? juce::Colours::white : juce::Colour (0xff6a7180)); g.fillPath (dash); }
        const float cx = juce::jlimit (22.0f, w - 22, (x0 + x1) / 2);
        if (sel || cx - lastLabel > 40) { if (sel && cx - lastLabel <= 40) { g.setColour (t.well); g.fillRect (cx - 20, 4.0f, 40.0f, 17.0f); } g.setColour (k.active ? t.text : t.dim); g.setFont (look::font (12, true)); const float red_ = k.reduction (amount); g.drawText (red_ > 0.04f ? number (-red_) : juce::String ("0"), juce::Rectangle<float> (cx - 24, 4, 48, 17), juce::Justification::centred); lastLabel = cx; }
    }
    // Onda: en rosa lo que se quita, en gris lo que queda
    {
        juce::Path before, after; const int n = juce::roundToInt (w); const float scale = std::pow (10.0f, -fullDb * 0.05f) * hf; std::vector<std::array<float, 4>> y ((size_t) n + 1);
        for (int i = 0; i <= n; ++i)
        {
            const auto m0 = (std::int64_t) std::floor (msFor ((float) i)), m1 = juce::jmax (m0 + 1, (std::int64_t) std::floor (msFor ((float) i + 1)));
            const float u = amplitude (env.pos, m0 - env.startMs, m1 - env.startMs) * scale, d = amplitude (env.neg, m0 - env.startMs, m1 - env.startMs) * scale, gain = std::pow (10.0f, -gainAt (a.peaks, (m0 + m1) / 2, amount, fade) * 0.05f);
            y[(size_t) i] = { juce::jmin (u, hf), juce::jmin (d, hf), juce::jmin (u * gain, hf), juce::jmin (d * gain, hf) };
        }
        for (int part = 0; part < 2; ++part)
        {
            auto& p = part == 0 ? before : after; const size_t o = part == 0 ? 0 : 2; p.startNewSubPath (0, mid - y[0][o]); for (int i = 1; i <= n; ++i) p.lineTo ((float) i, mid - y[(size_t) i][o]); for (int i = n; i >= 0; --i) p.lineTo ((float) i, mid + y[(size_t) i][o + 1]); p.closeSubPath();
        }
        g.setColour (juce::Colour (0xffff8d85).withAlpha (0.78f)); g.fillPath (before); g.setColour (wave); g.fillPath (after);
    }
    g.setColour (t.well.withAlpha (0.6f)); g.fillRect (0.0f, mid - 0.5f, w, 1.0f);
    // Media fuerte y umbral, simétricos respecto al cero
    const float th = proc.value (ids::threshold);
    for (int s : { 1, -1 })
    {
        const float y = yFor (a.referenceDb, s); g.setColour (green.withAlpha (0.8f)); const float d[] = { 2, 5 }; g.drawDashedLine ({ 0, y, w, y }, d, 2, 1);
        if (const float yt = yFor (th, s); yt > top - 12 && yt < bottom + 12) { g.setColour (amber); g.fillRect (0.0f, yt - 0.8f, w, 1.6f); const auto tag = juce::Rectangle<float> (w - 94, yt - 10, 86, 20); g.fillRoundedRectangle (tag, 5); g.setColour (t.bg); g.setFont (look::font (11.5f, true)); g.drawText (s > 0 ? juce::String ("Umbral") : dB (th), tag, juce::Justification::centred); }
    }
    { const float y = yFor (a.referenceDb, 1); const auto tag = juce::Rectangle<float> (6, y - 9, 82, 18); g.setColour (t.bg); g.fillRoundedRectangle (tag, 4); g.setColour (green); g.setFont (look::font (11)); g.drawText ("Media fuerte", tag, juce::Justification::centred); }
    // Tiradores del pico seleccionado y lo que se está dibujando
    if (selection.size() == 1) if (auto* k = byTop (selection[0])) for (auto m : { k->start, k->end }) { g.setColour (juce::Colours::white); g.fillRoundedRectangle (juce::Rectangle<float> (6, 36).withCentre ({ xFor ((double) m), mid }), 3); }
    if (! drawn.isEmpty()) { const auto box = juce::Rectangle<float>::leftTopRightBottom (drawn.getStart(), top, drawn.getEnd(), bottom); const auto c = grab == paintRegion && ! erasing ? red : juce::Colours::white; g.setColour (c.withAlpha (0.18f)); g.fillRect (box); g.setColour (c); g.drawRect (box, 1.2f); }
}

//============================================================================== Toma completa
void Overview::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); look::drawWell (g, r, 8); const auto& a = proc.getAnalysis(); if (! a.valid) return; { juce::Path clip; clip.addRoundedRectangle (r.reduced (1), 7); g.reduceClipRegion (clip); }
    const auto& e = proc.getEnvelope(); const double total = (double) e.q.size(); const float w = r.getWidth(), mid = r.getCentreY(), scale = std::pow (10.0f, -(a.maxDb + 1) * 0.05f) * r.getHeight() * 0.46f; const auto x = [&] (double ms) { return (float) ((ms - (double) e.startMs) / total * w); };
    for (auto& k : a.peaks) { const auto hc = heat (k.excessDb); g.setColour (k.active ? hc.colour.withAlpha (juce::jmin (0.9f, hc.alpha + 0.25f)) : juce::Colour (0xff3a3f49)); g.fillRect (x ((double) k.start), 0.0f, juce::jmax (2.0f, x ((double) k.end) - x ((double) k.start)), r.getHeight()); }
    g.setColour (juce::Colour (0xff7d8796)); for (int i = 0; i < (int) w; ++i) { const auto m0 = (std::int64_t) (i / w * total), m1 = juce::jmax (m0 + 1, (std::int64_t) ((i + 1) / w * total)); const float u = amplitude (e.pos, m0, m1) * scale, d = amplitude (e.neg, m0, m1) * scale; g.fillRect ((float) i, mid - u, 1.0f, juce::jmax (0.5f, u + d)); }
    const auto v = juce::Rectangle<float>::leftTopRightBottom (x (view.viewStart), 1, x (view.viewStart + view.viewLength), r.getHeight() - 1); g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (v, 5); g.setColour (juce::Colours::white.withAlpha (0.8f)); g.drawRoundedRectangle (v.reduced (0.6f), 5, 1.2f);
}
void Overview::mouseDrag (const juce::MouseEvent& e) { const auto& env = proc.getEnvelope(); if (! env.empty()) view.setVisible ((double) env.startMs + e.position.x / getWidth() * (double) env.q.size() - view.viewLength / 2, view.viewLength); }

//============================================================================== Cifra
DbField::DbField() { setEditable (false, true, false); setJustificationType (juce::Justification::centredRight); setFont (juce::Font (look::font (32, true))); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); setTooltip (es ("Arrastra para cambiarlo o haz doble clic para escribirlo.")); setTitle ("Bajar este pico"); setMinimumHorizontalScale (0.6f); }
void DbField::show (float v, bool mixed) { value = v; if (! isBeingEdited()) setText (mixed ? juce::String ("varios") : (v > 0.04f ? number (-v) : juce::String ("0,0")) + " dB", juce::dontSendNotification); }
void DbField::mouseDown (const juce::MouseEvent& e) { juce::Label::mouseDown (e); base = value; if (isEnabled() && onStart) onStart(); }
void DbField::mouseDrag (const juce::MouseEvent& e) { if (isEnabled() && onValue && e.getDistanceFromDragStart() > 2) onValue (juce::jlimit (0.0f, maxReductionDb, std::round ((base + (float) e.getDistanceFromDragStartY() * (e.mods.isShiftDown() ? 0.01f : 0.05f)) * 10) * 0.1f)); }
void DbField::textWasEdited() { if (onValue) onValue (juce::jmin (maxReductionDb, std::abs (parseNumber (getText())))); }

void Card::paint (juce::Graphics& g) { look::drawPanel (g, getLocalBounds().toFloat().reduced (1)); g.setColour (look::theme().dim); g.setFont (look::font (11)); g.drawFittedText (line, getLocalBounds().reduced (10, 0).removeFromBottom (44).withTrimmedBottom (12), juce::Justification::centredTop, 2, 0.9f); }
}

//============================================================================== Ventana
CrestaEditor::CrestaEditor (CrestaProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      tools ({ "Puntero", "Marquesina" }, es ("Puntero: selecciona, arrastra arriba o abajo para cambiar los dB y estira los bordes. Marquesina: arrastra sobre la onda para añadir un pico; con Opción (⌥), para quitar los que toques.")),
      listen ({ "Resultado", "Solo lo que quita" }, es ("Escucha el resultado o únicamente lo que Cresta está restando.")),
      wave (p), overview (p, wave)
{
    setLookAndFeel (&lnf); addAndMakeVisible (content);
    struct Def { const char *id, *name, *hint; juce::Colour c; };
    const Def defs[] = { { ids::threshold, "Umbral", "A partir de dónde cuenta como pico", ui::amber }, { ids::amount, "Cantidad", "Cuánto aplicar de lo recomendado", ui::red }, { ids::region, "Región", "Ensancha o estrecha cada pico", ui::green }, { ids::fade, "Suavizado", "Fundido en los bordes", ui::wave }, { ids::output, "Salida", "Nivel final", ui::wave } };
    for (size_t i = 0; i < cards.size(); ++i) { cards[i] = std::make_unique<ui::Card> (defs[i].name, defs[i].hint, defs[i].c); cards[i]->knob.attach (proc.getState(), defs[i].id); content.addAndMakeVisible (*cards[i]); }
    for (size_t i : { (size_t) 0, (size_t) 2 }) cards[i]->knob.onEdit = [this] (double, double) { proc.update(); };
    for (size_t i : { (size_t) 1, (size_t) 3 }) cards[i]->knob.onEdit = [this] (double, double) { wave.repaint(); refreshSelection(); };

    for (juce::Component* c : std::initializer_list<juce::Component*> { &analyse, &undo, &size, &power, &previous, &next, &active, &recommended, &removeButton, &tools, &listen, &wave, &overview, &reduction }) content.addAndMakeVisible (c);
    content.addChildComponent (head);
    look::dress (undo, "undo", true); look::dress (power, "power", true, "power"); power.setClickingTogglesState (true); power.setTooltip ("Encender o apagar Cresta"); powerAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.getState(), ids::bypass, power);
    look::dress (size, "size"); look::dress (previous, "left"); look::dress (next, "right"); look::dress (removeButton, "trash"); look::dress (recommended, "reset");
    look::dress (analyse, "", false, "go"); analyse.getProperties().set ("tint", (juce::int64) ui::red.getARGB()); analyse.setColour (juce::TextButton::textColourOnId, juce::Colours::white); analyse.setTooltip (es ("Elige el archivo de la toma o deja que Cresta la escuche. También puedes arrastrar el audio a la ventana."));
    undo.setTooltip (es ("Deshacer el último cambio en los picos")); active.setTooltip (es ("Activa o desactiva el pico. También con doble clic sobre él.")); removeButton.setTooltip (es ("Quita la región de la lista. También con la tecla Suprimir."));
    tools.onEdit = [this] (int i) { wave.setTool (i == 0 ? ui::WaveView::pointer : ui::WaveView::marquee); };
    listen.attach (proc.getState(), ids::listen); listen.accent = tools.accent = ui::red;

    analyse.onClick = [this] { if (! proc.isAnalysing()) analyseMenu(); else if (proc.hasHeard()) proc.finishAnalysis(); else proc.cancelAnalysis(); };
    undo.onClick = [this] { proc.undo(); }; size.onClick = [this] { sizeMenu(); };
    previous.onClick = [this] { wave.step (-1); }; next.onClick = [this] { wave.step (1); };
    active.onClick = [this] { bool any = false; for (auto& k : proc.getAnalysis().peaks) any = any || (wave.isSelected (k.top) && k.active); proc.checkpoint(); proc.setActive (wave.selection, ! any); refresh(); };
    recommended.onClick = [this] { proc.checkpoint(); proc.setReduction (wave.selection, -1); refresh(); };
    removeButton.onClick = [this] { wave.removeSelected(); };
    reduction.onStart = [this] { proc.checkpoint(); }; reduction.onValue = [this] (float v) { proc.setReduction (wave.selection, v); refresh(); };
    reduction.setColour (juce::Label::textColourId, look::theme().text); reduction.setColour (juce::Label::textWhenEditingColourId, look::theme().text);
    wave.onSelection = [this] { refreshSelection(); }; wave.onView = [this] { overview.repaint(); };

    proc.addChangeListener (this); content.setSize (designW, designH); layoutContent();
    { const auto& e = proc.getEnvelope(); wave.setVisible ((double) e.startMs, 8000); }
    refresh();
    const int saved = proc.editorWidth;   // antes de tocar los límites, que ya cambian el tamaño
    setResizable (true, true); getConstrainer()->setFixedAspectRatio ((double) designW / designH); setResizeLimits (designW / 2, designH / 2, designW * 2, designH * 2);
    const auto s = winsize::initial (designW, designH, saved, "Cresta"); setSize (s.x, s.y); startTimerHz (30);
}
CrestaEditor::~CrestaEditor() { stopTimer(); proc.removeChangeListener (this); setLookAndFeel (nullptr); }

void CrestaEditor::resized()
{
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / designW)); proc.editorWidth = getWidth(); size.setButtonText (juce::String (juce::roundToInt (100.0 * getWidth() / designW)) + " %");
}
void CrestaEditor::dropping (bool on) { wave.dropHere = on; wave.repaint(); }
void CrestaEditor::open (const juce::File& f) { juce::MouseCursor::showWaitCursor(); proc.openFile (f); juce::MouseCursor::hideWaitCursor(); refresh(); wave.setVisible ((double) proc.getEnvelope().startMs, 8000); }
void CrestaEditor::analyseMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&lnf); m.addItem (1, es ("Elegir el archivo de la toma…")); m.addItem (2, es ("Escucharla mientras la reproduzco"));
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (analyse), [safe = juce::Component::SafePointer<CrestaEditor> (this)] (int i)
    {
        if (safe == nullptr || i == 0) return; if (i == 2) { safe->proc.startAnalysis(); return; }
        safe->chooser = std::make_unique<juce::FileChooser> (es ("Elige el audio de la toma"), juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.aifc;*.caf;*.m4a;*.mp3;*.flac;*.w64;*.bwf");
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& c) { if (safe != nullptr && c.getResult().existsAsFile()) safe->open (c.getResult()); });
    });
}
void CrestaEditor::sizeMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&lnf); const int top = winsize::fits (designW, designH, this), now = juce::roundToInt (100.0 * getWidth() / designW);
    for (int s : winsize::steps) m.addItem (s, juce::String (s) + " %", s <= top, s == now);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (size), [safe = juce::Component::SafePointer<CrestaEditor> (this)] (int s) { if (safe != nullptr && s > 0) { const auto z = winsize::at (designW, designH, s); winsize::remember ("Cresta", s); safe->setSize (z.x, z.y); } });
}
void CrestaEditor::layoutContent()
{
    analyse.setBounds (120, 12, 124, 32); power.setBounds (1144, 12, 36, 32); size.setBounds (1054, 12, 82, 32); undo.setBounds (1010, 12, 36, 32); listen.setBounds (784, 11, 216, 34); tools.setBounds (584, 11, 190, 34);
    wave.setBounds (waveArea); overview.setBounds (overviewArea);
    previous.setBounds (peakCard.getRight() - 212, 545, 98, 29); next.setBounds (peakCard.getRight() - 108, 545, 98, 29);
    active.setBounds (32, 682, 92, 30); recommended.setBounds (130, 682, 200, 30); removeButton.setBounds (336, 682, 96, 30); reduction.setBounds (270, 608, 164, 46);
    const int w = (1160 - 424 - 12 * 5) / 5; for (size_t i = 0; i < cards.size(); ++i) cards[i]->setBounds (peakCard.getRight() + 12 + (int) i * (w + 12), 534, w, 190);
}

juce::String CrestaEditor::status (bool& warn) const
{
    warn = false; const auto& a = proc.getAnalysis();
    if (proc.isAnalysing()) return proc.hasHeard() ? "Escuchando: " + seconds (proc.heardSeconds() * 1000, 1) : juce::String ("Dale a reproducir en Logic");
    if (proc.silentAnalysis) { warn = true; return es ("No ha llegado sonido. Prueba otra vez."); }
    if (proc.problem.isNotEmpty()) { warn = true; return proc.problem; }
    if (! a.valid) return {};
    if (! proc.isPlaced()) { warn = true; return es ("Reproduce unos segundos para colocarlo en la pista"); }
    if (proc.audioChanged()) { warn = true; return es ("No coincide con la pista: analiza otra vez"); }
    int on = 0; float out = cresta::floorDb; for (auto& k : a.peaks) on += k.active;
    const float amount = proc.value (ids::amount) * 0.01f; const auto& e = proc.getEnvelope(); std::int64_t at = e.startMs; // máximo que queda: lo de fuera de los picos y los propios picos
    const auto scan = [&] (std::int64_t to, float red) { for (; at < to; ++at) out = juce::jmax (out, cresta::toDb (e.at (at)) - red); };
    for (auto& k : a.peaks) { scan (k.start, 0); scan (k.end + 1, k.reduction (amount)); } scan (e.endMs(), 0);
    return juce::String (a.peaks.size()) + (a.peaks.size() == 1 ? " pico" : " picos") + ", " + juce::String (on) + (on == 1 ? " activo" : " activos") + es (". Máximo: ") + number (a.maxDb) + es (" → ") + dB (out + proc.value (ids::output));
}

void CrestaEditor::paintContent (juce::Graphics& g)
{
    const auto& t = look::theme(); look::fillBackground (g, { 0, 0, designW, designH }); look::drawTopBar (g, { 0, 0, designW, 56 });
    { juce::ColourGradient c (juce::Colour (0xffffb199), 20, 0, juce::Colour (0xffe8404a), 102, 0, false); c.addColour (0.5, juce::Colour (0xffff6a5c)); g.setGradientFill (c); g.setFont (juce::Font (look::font (25, true)).withExtraKerningFactor (-0.03f)); g.drawText ("Cresta", juce::Rectangle<int> (20, 8, 96, 40), juce::Justification::centredLeft); }
    bool warn; const auto s = status (warn); g.setColour (warn ? t.warn : t.muted); g.setFont (look::font (12.5f, warn)); g.drawFittedText (s, 256, 12, 318, 32, juce::Justification::centredLeft, 1, 0.8f);

    look::drawPanel (g, peakCard.toFloat().reduced (1)); const auto& a = proc.getAnalysis(); const Peak* k = nullptr; for (auto& i : a.peaks) if (wave.isSelected (i.top)) k = &i;
    const auto title = juce::Rectangle<int> (56, 545, 172, 29); g.setFont (look::font (14.5f, true));
    if (k == nullptr) { g.setColour (t.muted); g.drawText (a.valid ? es ("Ningún pico elegido") : es ("Sin analizar"), title.withX (34), juce::Justification::centredLeft); g.setFont (look::font (12.5f)); g.drawFittedText (a.valid ? es ("Haz clic en una región para ver cuánto sobresale y decidir cuánto bajarla. Con la marquesina añades las tuyas.") : es ("Aquí verás cada pico: su nivel, cuánto sobresale y cuánto recomienda bajarlo Cresta."), 34, 590, 390, 60, juce::Justification::topLeft, 3, 1.0f); return; }
    g.setColour (k->active ? ui::heat (k->excessDb).colour : t.dim); g.fillRoundedRectangle (34, 552, 14, 14, 4); g.setColour (t.text); const auto n = wave.selection.size(); g.drawText (n > 1 ? juce::String (n) + " picos elegidos" : "Pico en " + seconds ((double) k->top), title, juce::Justification::centredLeft);
    float hi = -200, ex = -200, rec = 0; for (auto& i : a.peaks) if (wave.isSelected (i.top)) { hi = juce::jmax (hi, i.levelDb); ex = juce::jmax (ex, i.excessDb); rec = juce::jmax (rec, i.recommendedDb); }
    struct Row { juce::String name, value; juce::Colour c; }; const Row rows[] = { { n > 1 ? es ("El más alto") : es ("Nivel del pico"), dB (hi), t.text }, { es ("Sobre la media fuerte"), (ex > 0 ? "+" : "") + dB (ex), ui::heat (ex).colour.brighter (0.3f) }, { n > 1 ? es ("Recomendado, hasta") : es ("Recomendado"), dB (-rec), t.text } };
    for (int i = 0; i < 3; ++i) { const auto r = juce::Rectangle<int> (34, 586 + i * 27, 222, 22); g.setColour (t.muted); g.setFont (look::font (12.5f)); g.drawText (rows[i].name, r, juce::Justification::centredLeft); g.setColour (rows[i].c); g.setFont (look::font (13.5f, true)); g.drawText (rows[i].value, r, juce::Justification::centredRight); }
    g.setColour (t.muted); g.setFont (look::font (11.5f, true)); g.drawText (n > 1 ? es ("Bajar estos picos") : es ("Bajar este pico"), juce::Rectangle<int> (280, 588, 150, 18), juce::Justification::centredRight);
}

void CrestaEditor::refresh()
{
    analyse.setButtonText (! proc.isAnalysing() ? (proc.getAnalysis().valid ? "Analizar otra vez" : "Analizar toma") : proc.hasHeard() ? "Terminar" : "Cancelar");
    undo.setEnabled (proc.canUndo());
    wave.refresh(); wave.setVisible (wave.viewStart, wave.viewLength); overview.repaint(); content.repaint();
}

void CrestaEditor::refreshSelection()
{
    const bool any = ! wave.selection.empty(); for (juce::Component* c : std::initializer_list<juce::Component*> { &active, &recommended, &removeButton, &reduction }) c->setVisible (any);
    const bool some = ! proc.getAnalysis().peaks.empty(); previous.setEnabled (some); next.setEnabled (some); undo.setEnabled (proc.canUndo());
    float lo = 1e9f, hi = -1; bool on = false, edited = false; for (auto& k : proc.getAnalysis().peaks) if (wave.isSelected (k.top)) { const float r = k.reduction (proc.value (ids::amount) * 0.01f); lo = juce::jmin (lo, r); hi = juce::jmax (hi, r); on = on || k.active; edited = edited || k.edited(); }
    reduction.show (juce::jmax (0.0f, hi), hi - lo > 0.05f); active.setButtonText (on ? "Activo" : "Desactivado"); active.setToggleState (on, juce::dontSendNotification); recommended.setEnabled (edited); content.repaint();
}

void CrestaEditor::timerCallback()
{
    bool warn; if (const auto s = status (warn); s != shownStatus) { shownStatus = s; if (proc.isAnalysing()) { analyse.setButtonText (proc.hasHeard() ? "Terminar" : "Cancelar"); if (! proc.getAnalysis().valid) wave.repaint(); } content.repaint (0, 0, designW, 56); }
    const auto ms = proc.getPlayMs(); const bool show = ms >= 0 && proc.getAnalysis().valid && (double) ms >= wave.viewStart && (double) ms <= wave.viewStart + wave.viewLength; head.setVisible (show);
    if (show) head.setBounds (wave.getX() + juce::roundToInt (wave.xFor ((double) ms)) - 1, wave.getY() + (int) ui::WaveView::labels, 3, wave.getHeight() - (int) (ui::WaveView::labels + ui::WaveView::ruler));
}
