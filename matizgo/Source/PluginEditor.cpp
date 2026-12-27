#include "PluginEditor.h"
#include "shared/WindowSize.h"

namespace go
{
namespace
{
    const juce::Colour bg { 0xff16141b }, panel { 0xff201d27 }, well { 0xff0f0d13 }, line { 0xff353041 }, ink { 0xfff4f0f8 }, muted { 0xffb7afc4 }, dim { 0xff8d859b }, ivory { 0xfff1e4c3 };
    juce::FontOptions font (float size, bool bold = false) { return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain); }
    juce::Colour hueFor (double hz) { return juce::Colour::fromHSV (juce::jlimit (0.0f, 1.0f, (float) (std::log (hz / 30) / std::log (16000.0 / 30))) * 0.78f, 0.58f, 1.0f, 1.0f); } // el color dice la frecuencia, como en Matiz
    juce::Colour colourOf (int problem) { static constexpr double hz[] = { 210, 95, 500, 1100, 2100, 3600, 6800, 12500, 150 }; return hueFor (hz[problem]); }
    bool shownFor (int problem, bool isVoice) { return isVoice || ! (problem == nasal || problem == unclear || problem == esses); } // solo tienen sentido en una voz
    float block (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& t, float size, juce::Colour c, bool bold = false) // texto con saltos; devuelve lo que ocupa
    {
        for (float s = size;; s -= 0.5f)
        {
            juce::AttributedString a; a.setWordWrap (juce::AttributedString::byWord); a.setLineSpacing (2); a.append (t, font (s, bold), c); juce::TextLayout l; l.createLayout (a, r.getWidth());
            if (l.getHeight() > r.getHeight() && s > size - 3) continue; l.draw (g, r); return l.getHeight();
        }
    }
    void menuLook (juce::PopupMenu& m, juce::LookAndFeel& l) { m.setLookAndFeel (&l); }
    juce::PopupMenu::Options under (juce::Component& c) { return juce::PopupMenu::Options().withTargetComponent (c); }
}

//==============================================================================
Look::Look()
{
    const std::pair<int, juce::Colour> c[] = {
        { juce::PopupMenu::backgroundColourId, panel }, { juce::PopupMenu::textColourId, ink }, { juce::PopupMenu::headerTextColourId, dim }, { juce::PopupMenu::highlightedBackgroundColourId, ivory }, { juce::PopupMenu::highlightedTextColourId, bg },
        { juce::TooltipWindow::backgroundColourId, panel }, { juce::TooltipWindow::textColourId, ink }, { juce::TooltipWindow::outlineColourId, line },
        { juce::Slider::textBoxTextColourId, ink }, { juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack }, { juce::Slider::textBoxHighlightColourId, ivory.withAlpha (0.35f) }, { juce::Slider::trackColourId, ivory },
        { juce::TextEditor::backgroundColourId, well }, { juce::TextEditor::textColourId, ink }, { juce::TextEditor::focusedOutlineColourId, ivory },
        { juce::TextButton::buttonColourId, panel }, { juce::TextButton::buttonOnColourId, ivory }, { juce::TextButton::textColourOffId, ink }, { juce::TextButton::textColourOnId, bg } };
    for (auto& [id, col] : c) setColour (id, col);
}
void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.75f); const float rad = juce::jmin (12.0f, r.getHeight() * 0.5f);
    g.setColour ((down ? c.darker (0.15f) : over ? c.brighter (0.08f) : c).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f)); g.fillRoundedRectangle (r, rad);
    if (! b.getToggleState()) { g.setColour (line); g.drawRoundedRectangle (r, rad, 1); }
}
void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (font (b.getHeight() >= 48 ? 17.0f : 14.0f, true)); g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (10, 2), juce::Justification::centred, b.getHeight() >= 48 ? 2 : 1, 0.75f);
}
void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const float cy = (float) y + (float) h * 0.5f, x0 = (float) x, x1 = (float) (x + w); const auto col = s.findColour (juce::Slider::trackColourId).withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.35f);
    const double rest = s.getMinimum() < 0 ? 0.0 : s.getMinimum(); const float from = x0 + (float) s.valueToProportionOfLength (rest) * (x1 - x0);
    g.setColour (line); g.fillRoundedRectangle (x0, cy - 3, x1 - x0, 6, 3); g.setColour (col); g.fillRoundedRectangle (juce::jmin (from, pos), cy - 3, std::abs (pos - from), 6, 3);
    if (s.getDoubleClickReturnValue() > s.getMinimum() && s.getMinimum() >= 0) { const float r = x0 + (float) s.valueToProportionOfLength (s.getDoubleClickReturnValue()) * (x1 - x0); g.setColour (muted); g.fillRect (r - 1, cy - 9, 2.0f, 18.0f); }
    g.setColour (ink); g.fillEllipse (juce::Rectangle<float> (16, 16).withCentre ({ pos, cy }));
}

//============================================================================== Botones de problema
ProblemButton::ProblemButton (Processor& proc, int problem) : Button (problemName (problem)), p (proc), index (problem) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
void ProblemButton::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto r = getLocalBounds().toFloat().reduced (1.5f); const float a = p.getAmount (index); const bool on = a > 0; const auto col = colourOf (index);
    g.setColour (on ? col : over ? panel.brighter (0.08f) : panel); g.fillRoundedRectangle (r, 14);
    g.setColour (selected ? ink : on ? col : line); g.drawRoundedRectangle (r, 14, selected ? 2.5f : 1.0f);
    auto t = r.reduced (12, 10); const auto foot = t.removeFromBottom (6);
    g.setColour (on ? bg : ink); g.setFont (font (17, true)); g.drawFittedText (getName(), t.toNearestInt(), juce::Justification::centred, 2, 0.95f);
    // Debajo, la cantidad
    if (on) { g.setColour (bg.withAlpha (0.22f)); g.fillRoundedRectangle (foot, 3); g.setColour (bg); g.fillRoundedRectangle (foot.withWidth (juce::jmax (6.0f, foot.getWidth() * a / 150)), 3); }
    else { g.setColour (col.withAlpha (0.8f)); g.fillRoundedRectangle (foot.withSizeKeepingCentre (22, 4), 2); }
}

//============================================================================== Gráfica
void Graph::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat(); g.setColour (well); g.fillRoundedRectangle (b, 14); g.saveState(); { juce::Path c; c.addRoundedRectangle (b, 14); g.reduceClipRegion (c); }
    const auto plot = b.withTrimmedBottom (22); const auto xOf = [&] (double hz) { return plot.getX() + plot.getWidth() * (float) (std::log (hz / 20) / std::log (1000.0)); };
    const auto yDb = [&] (double db) { return plot.getCentreY() - (float) db * plot.getHeight() / 26; }; // de -12 a +12 dB con margen
    g.setFont (font (12)); for (double f : { 50., 100., 200., 500., 1000., 2000., 5000., 10000. })
    {
        g.setColour (line.withAlpha (0.5f)); g.drawVerticalLine ((int) xOf (f), plot.getY(), plot.getBottom()); g.setColour (dim); g.drawText (f >= 1000 ? juce::String ((int) f / 1000) + "k" : juce::String ((int) f), juce::Rectangle<float> (40, 18).withCentre ({ xOf (f), b.getBottom() - 11 }), juce::Justification::centred);
    }
    for (int d : { -6, 0, 6 }) { g.setColour (line.withAlpha (d == 0 ? 1.0f : 0.45f)); g.drawHorizontalLine ((int) yDb (d), plot.getX(), plot.getRight()); g.setColour (dim); g.drawText ((d > 0 ? "+" : "") + juce::String (d) + " dB", juce::Rectangle<float> (plot.getRight() - 52, yDb (d) - 17, 46, 15), juce::Justification::centredRight); }

    const auto shape = [&] (const std::array<float, kPoints>& v) { juce::Path q; q.startNewSubPath (plot.getX(), plot.getBottom()); for (int i = 0; i < kPoints; ++i) { const double hz = pointHz (i), t = juce::jlimit (0.0, 1.0, (v[(size_t) i] + 4.5 * std::log2 (hz / 1000) + 92) / 82); q.lineTo (xOf (hz), plot.getBottom() - (float) t * plot.getHeight()); } q.lineTo (plot.getRight(), plot.getBottom()); q.closeSubPath(); return q; };
    g.setColour (muted.withAlpha (0.22f)); g.fillPath (shape (p.before));
    { juce::ColourGradient grad (hueFor (20).withAlpha (0.5f), plot.getX(), 0, hueFor (20000).withAlpha (0.5f), plot.getRight(), 0, false); for (int i = 1; i < 10; ++i) grad.addColour (i / 10.0, hueFor (20 * std::pow (1000.0, i / 10.0)).withAlpha (0.5f)); g.setGradientFill (grad); g.fillPath (shape (p.after)); }

    // Curva: la fija más lo que se mueve en este momento
    const auto bands = p.activeBands(); juce::Path now;
    for (int i = 0; i < kPoints; ++i)
    {
        const double hz = pointHz (i); double db = 0; for (size_t k = 0; k < bands.size(); ++k) if (bands[k].on) db += matiz::Engine::bandDb (bands[k], hz, bands[k].dyn == Dyn::dynamic ? p.movement ((int) k) : 0);
        const auto y = juce::jlimit (plot.getY() - 5, plot.getBottom() + 5, yDb (db)); if (i == 0) now.startNewSubPath (xOf (hz), y); else now.lineTo (xOf (hz), y);
    }
    g.setColour (ivory); g.strokePath (now, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved));

    // Dónde actúa cada corrección
    for (int k = 0; k < kProblems; ++k)
    {
        if (p.getAmount (k) <= 0) continue; const auto& m = bands[(size_t) Processor::slotOf (k, 0)]; double db = 0; for (size_t j = 0; j < bands.size(); ++j) if (bands[j].on) db += matiz::Engine::bandDb (bands[j], m.freq, bands[j].dyn == Dyn::dynamic ? p.movement ((int) j) : 0);
        const juce::Point<float> c { xOf (m.freq), juce::jlimit (plot.getY() + 8, plot.getBottom() - 8, yDb (db)) }; const bool me = k == selected; const float r = me ? 8.0f : 5.5f;
        g.setColour (colourOf (k)); g.fillEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (c)); if (! me) continue;
        g.setColour (ink); g.drawEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (c), 2); const auto label = problemName (k); g.setFont (font (14, true)); const float w = juce::GlyphArrangement::getStringWidth (font (14, true), label) + 18;
        const auto tag = juce::Rectangle<float> (w, 24).withCentre ({ juce::jlimit (plot.getX() + w * 0.5f + 6, plot.getRight() - w * 0.5f - 6, c.x), c.y > plot.getY() + 48 ? c.y - 26 : c.y + 26 }); g.setColour (bg.withAlpha (0.9f)); g.fillRoundedRectangle (tag, 8); g.setColour (ink); g.drawText (label, tag, juce::Justification::centred);
    }
    g.restoreState();
}

//============================================================================== Explicación
void Card::set (int i, const Story& s, const juce::String& t)
{
    if (i == problem && t == idle && s.badge == story.badge && s.measured == story.measured && s.action == story.action && s.cause == story.cause && s.tip == story.tip) return;
    problem = i; story = s; idle = t; setTitle (i < 0 ? t : problemName (i)); setDescription (s.measured + " " + s.cause + " " + s.action + " " + s.tip); repaint();
}
void Card::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat(); g.setColour (panel); g.fillRoundedRectangle (b, 14);
    if (problem < 0) { const auto r = b.reduced (60, 0); block (g, r.withTrimmedTop (r.getHeight() * 0.5f - 34).withHeight (100), idle, 20, muted, true); return; }
    const auto col = colourOf (problem); auto r = b.reduced (22, 16); auto head = r.removeFromTop (32); g.setColour (ink); g.setFont (font (23, true)); const auto title = problemName (problem); const float w = juce::GlyphArrangement::getStringWidth (font (23, true), title);
    g.drawText (title, head, juce::Justification::centredLeft);
    if (story.badge.isNotEmpty()) { const float bw = juce::GlyphArrangement::getStringWidth (font (13, true), story.badge) + 22; const juce::Rectangle<float> tag (head.getX() + w + 14, head.getCentreY() - 12, bw, 24); g.setColour (col.withAlpha (0.2f)); g.fillRoundedRectangle (tag, 12); g.setColour (col); g.setFont (font (13, true)); g.drawText (story.badge, tag, juce::Justification::centred); }
    { const auto row = r.removeFromTop (62).withTrimmedTop (12).withHeight (32); g.setColour (muted); g.setFont (font (15, true)); g.drawFittedText (tr ("Cantidad"), row.withWidth (92).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f); }
    const auto cell = [&] (juce::Rectangle<float> q, const char* name, const juce::String& text) { if (text.isEmpty()) return; g.setColour (col); g.setFont (font (13, true)); g.drawText (tr (name), q.removeFromTop (20), juce::Justification::centredLeft); block (g, q, text, 15, ink); };
    if (story.cause.isEmpty() && story.tip.isEmpty()) { auto left = r.removeFromLeft (r.getWidth() * 0.6f - 12); r.removeFromLeft (24); cell (left, "Qué he medido", story.measured); cell (r, "Qué hago", story.action); return; }
    auto top = r.removeFromTop (r.getHeight() * 0.5f); auto tl = top.removeFromLeft (top.getWidth() * 0.5f - 12); top.removeFromLeft (24); auto bl = r.removeFromLeft (r.getWidth() * 0.5f - 12); r.removeFromLeft (24);
    cell (tl.withTrimmedBottom (8), "Qué he medido", story.measured); cell (top.withTrimmedBottom (8), "Por qué suele pasar", story.cause); cell (bl, "Qué hago", story.action); cell (r, "La próxima vez que grabes", story.tip);
}

//============================================================================== Ventana
Content::Content (Processor& proc) : p (proc), graph (proc)
{
    setLookAndFeel (&look);
    for (auto* c : std::initializer_list<juce::Component*> { &preset, &voice, &instrument, &mic, &language, &size, &findOut, &again, &graph, &card, &remove, &amount, &before, &after, &change, &output }) addAndMakeVisible (c);
    for (int i = 0; i < kProblems; ++i)
    {
        auto& b = problems[(size_t) i]; b = std::make_unique<ProblemButton> (p, i); addAndMakeVisible (*b);
        // Tocar uno apagado lo enciende; uno encendido, enseña su explicación; otra vez, lo apaga
        b->onClick = [this, i] { if (p.getAmount (i) <= 0 || selected == i) p.toggle ((Problem) i); select (i); };
    }
    preset.onClick = [this] { showPresets(); }; mic.onClick = [this] { showMics(); }; language.onClick = [this] { showLanguages(); }; size.onClick = [this] { showSizes(); };
    voice.setButtonText (tr ("Voz")); instrument.setButtonText (tr ("Instrumento")); voice.onClick = [this] { p.setSource (true); refresh(); }; instrument.onClick = [this] { p.setSource (false); if (selected >= 0 && ! shownFor (selected, false)) selected = -1; refresh(); };
    findOut.setButtonText (tr ("No lo sé, escúchala tú")); findOut.setColour (juce::TextButton::buttonColourId, ivory); findOut.setColour (juce::TextButton::textColourOffId, bg);
    findOut.onClick = [this] { selected = -1; p.findOut(); refresh(); };
    again.setButtonText (tr ("Escuchar otra vez")); again.setTooltip (tr ("Olvida lo que ha oído y vuelve a ajustarse a lo que suene ahora")); again.onClick = [this] { p.listenAgain(); refresh(); };
    remove.setButtonText (tr ("Quitar")); remove.onClick = [this] { if (selected >= 0 && p.getAmount (selected) > 0) p.toggle ((Problem) selected); refresh(); };
    before.setButtonText (tr ("Antes")); after.setButtonText (tr ("Después")); change.setButtonText (tr ("Solo lo que cambia"));
    before.onClick = [this] { p.monitor = Processor::Monitor::before; refresh(); }; after.onClick = [this] { p.monitor = Processor::Monitor::after; refresh(); }; change.onClick = [this] { p.monitor = Processor::Monitor::change; refresh(); };
    for (auto* s : { &amount, &output }) { s->setSliderStyle (juce::Slider::LinearHorizontal); s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 24); }
    amount.setTooltip (tr ("100 % es lo que te recomiendo")); amount.setTitle (tr ("Cantidad")); output.setTitle (tr ("Volumen de salida"));
    outputAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getState(), "output", output); output.setTextValueSuffix (" dB"); output.setDoubleClickReturnValue (true, 0);
    for (int i = 0; i < kProblems && selected < 0; ++i) if (p.getAmount (i) > 0) selected = i;
    setSize (W, H); refresh();
}
Content::~Content() { setLookAndFeel (nullptr); }

void Content::resized()
{
    auto r = getLocalBounds().reduced (20, 0); auto head = r.removeFromTop (64).withSizeKeepingCentre (r.getWidth(), 36); head.removeFromLeft (140);
    preset.setBounds (head.removeFromLeft (230)); head.removeFromLeft (14); voice.setBounds (head.removeFromLeft (110)); head.removeFromLeft (4); instrument.setBounds (head.removeFromLeft (120)); head.removeFromLeft (14);
    size.setBounds (head.removeFromRight (74)); head.removeFromRight (8); language.setBounds (head.removeFromRight (104)); head.removeFromRight (14); mic.setBounds (head);
    auto foot = r.removeFromBottom (92).withTrimmedBottom (20).withTrimmedTop (8); before.setBounds (foot.removeFromLeft (130)); foot.removeFromLeft (6); after.setBounds (foot.removeFromLeft (130)); foot.removeFromLeft (14); change.setBounds (foot.removeFromLeft (170));
    output.setBounds (foot.removeFromRight (260).withTrimmedTop (24));
    auto left = r.removeFromLeft (420); r.removeFromLeft (20); left.removeFromTop (40);
    const bool v = p.isVoice(); int n = 0; for (int i = 0; i < kProblems; ++i) n += shownFor (i, v); auto keys = left.removeFromTop (366); const int rows = (n + 2) / 3, h = keys.getHeight() / rows, w = keys.getWidth() / 3; int k = 0;
    for (int i = 0; i < kProblems; ++i) { auto& b = *problems[(size_t) i]; b.setVisible (shownFor (i, v)); if (b.isVisible()) { b.setBounds (juce::Rectangle<int> (keys.getX() + w * (k % 3), keys.getY() + h * (k / 3), w, h).reduced (4)); ++k; } }
    left.removeFromTop (8); findOut.setBounds (left.removeFromTop (56).reduced (4, 0)); left.removeFromTop (28); again.setBounds (left.removeFromTop (34).removeFromRight (170).reduced (4, 0));
    graph.setBounds (r.removeFromTop (220)); r.removeFromTop (12); card.setBounds (r.withTrimmedBottom (8)); const auto c = card.getBounds().reduced (22, 16);
    remove.setBounds (c.getRight() - 110, c.getY(), 110, 32); amount.setBounds (c.getX() + 100, c.getY() + 44, c.getWidth() - 100, 32);
}

void Content::refresh()
{
    const bool v = p.isVoice(); if (voice.getToggleState() != v || instrument.getToggleState() == v) { voice.setToggleState (v, juce::dontSendNotification); instrument.setToggleState (! v, juce::dontSendNotification); resized(); }
    // Tras «escúchala tú», enseña lo primero que ha encontrado
    if (p.takeNews()) { selected = -1; float worst = -1; for (int i = 0; i < kProblems; ++i) if (p.getAmount (i) > 0 && p.getFix (i).severity > worst) { worst = p.getFix (i).severity; selected = i; } }
    for (int i = 0; i < kProblems; ++i) { problems[(size_t) i]->selected = i == selected; problems[(size_t) i]->repaint(); }
    const auto set = [] (juce::TextButton& b, const juce::String& t) { if (b.getButtonText() != t) b.setButtonText (t); };
    set (preset, p.matchesProgram() ? p.getProgramName (p.getCurrentProgram()) : tr ("Presets")); set (language, lang::nativeName ((int) lang::current())); set (size, juce::String (sizeNow != nullptr ? sizeNow() : 100) + " %");
    const auto* m = findMic (p.mic); set (mic, m == nullptr ? tr ("Micro") : micName (*m));
    findOut.setToggleState (false, juce::dontSendNotification); findOut.setEnabled (! p.isSearching());
    const auto mon = p.monitor.load(); before.setToggleState (mon == Processor::Monitor::before, juce::dontSendNotification); after.setToggleState (mon == Processor::Monitor::after, juce::dontSendNotification); change.setToggleState (mon == Processor::Monitor::change, juce::dontSendNotification);
    if (selected != attached)
    {
        attached = selected; amountAtt.reset(); amount.setVisible (selected >= 0); remove.setVisible (selected >= 0);
        if (selected >= 0) { amountAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getState(), Processor::amountId (selected), amount); amount.setTextValueSuffix (" %"); amount.setDoubleClickReturnValue (true, 100); amount.setColour (juce::Slider::trackColourId, colourOf (selected)); }
    }
    if (selected >= 0) remove.setEnabled (p.getAmount (selected) > 0);
    const bool omni = m != nullptr && juce::String (m->pattern).startsWith ("omni");
    card.set (selected, selected < 0 ? Story() : explain ((Problem) selected, p.getFix (selected), p.getAmount (selected), p.isPending (selected) && p.getAmount (selected) > 0, v, omni), p.isSearching() ? tr ("Dale al play para que la oiga") : p.foundNothing() ? tr ("No encuentro ningún problema claro. Si algo te molesta, tócalo tú.") : tr ("Toca lo que notes y te explico qué pasa y cómo lo arreglo."));
    graph.selected = selected; graph.repaint(); repaint (0, findOut.getBottom(), 460, 70); repaint (0, 610, W, 90);
}

void Content::paint (juce::Graphics& g)
{
    g.fillAll (bg); g.setColour (ink); g.setFont (font (25, true)); g.drawText ("Matiz", 20, 14, 80, 36, juce::Justification::centredLeft); const float w = juce::GlyphArrangement::getStringWidth (font (25, true), "Matiz "); g.setColour (ivory); g.drawText ("Go", (int) (20 + w), 14, 60, 36, juce::Justification::centredLeft);
    g.setColour (ink); g.setFont (font (20, true)); g.drawText (tr ("¿Qué le notas?"), 24, 64, 400, 34, juce::Justification::centredLeft);
    // Cuánto ha oído
    const double heard = p.heard(); const juce::Rectangle<float> bar (24, (float) findOut.getBottom() + 10, 412, 8); g.setColour (well); g.fillRoundedRectangle (bar, 4); g.setColour (heard >= 1 ? hueFor (900) : ivory); if (heard > 0.01) g.fillRoundedRectangle (bar.withWidth (juce::jmax (8.0f, bar.getWidth() * (float) heard)), 4);
    g.setColour (muted); g.setFont (font (14)); g.drawFittedText (heard >= 1 ? tr ("Ya la he oído") : heard > 0.01 ? tr ("Escuchando: {1} %", juce::String (juce::roundToInt (heard * 100))) : tr ("Dale al play para que la oiga"), 24, again.getY(), 234, again.getHeight(), juce::Justification::centredLeft, 2, 0.8f);
    // Pie
    const auto n = output.getBounds(); g.drawText (tr ("Volumen de salida"), n.getX(), n.getY() - 24, 190, 20, juce::Justification::centredLeft);
    const float pk = p.peakOut.load(), db = juce::Decibels::gainToDecibels (pk, -99.0f); g.setColour (db > -0.1f ? juce::Colour (0xffff8e72) : dim); if (db > -90) g.drawText (number (db, 1) + " dB", n.getRight() - 90, n.getY() - 24, 84, 20, juce::Justification::centredRight);
    const auto c = change.getBounds(); const juce::Rectangle<float> note ((float) c.getRight() + 16, (float) c.getY(), (float) (n.getX() - c.getRight() - 36), (float) c.getHeight()); const float m = p.matchDb.load();
    block (g, note, tr ("Mismo volumen: «Antes» se ajusta {1} dB para que no te engañe el oído", (m >= 0.05f ? "+" : "") + number (std::abs (m) < 0.05f ? 0 : m, 1)), 13.5f, dim);
}

//============================================================================== Menús
void Content::showPresets()
{
    juce::PopupMenu m; menuLook (m, look); m.addSectionHeader (tr ("Presets")); for (int i = 0; i < p.getNumPrograms(); ++i) m.addItem (i + 1, p.getProgramName (i), true, i == p.getCurrentProgram());
    m.showMenuAsync (under (preset), [safe = SafePointer<Content> (this)] (int r) { if (safe == nullptr || r <= 0) return; safe->p.setCurrentProgram (r - 1); safe->p.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true)); safe->selected = -1; float most = 0; for (int i = 0; i < kProblems; ++i) if (safe->p.getAmount (i) > most) { most = safe->p.getAmount (i); safe->selected = i; } safe->refresh(); });
}
void Content::showMics()
{
    juce::PopupMenu m; menuLook (m, look); m.addItem (1, tr ("No sé cuál es"), true, findMic (p.mic) == nullptr); m.addSeparator(); int i = 2; for (const auto& t : mics::all()) m.addItem (i++, micName (t), true, p.mic == micCode (t));
    m.showMenuAsync (under (mic), [safe = SafePointer<Content> (this)] (int r) { if (safe == nullptr || r <= 0) return; safe->p.mic = r == 1 ? juce::String() : micCode (mics::all()[(size_t) r - 2]); safe->refresh(); });
}
void Content::showLanguages()
{
    juce::PopupMenu m; menuLook (m, look); m.addSectionHeader (tr ("Idioma")); for (int i = 0; i < 10; ++i) m.addItem (i + 1, lang::nativeName (i), true, i == (int) lang::current());
    m.showMenuAsync (under (language), [safe = SafePointer<Content> (this)] (int r) { if (safe != nullptr && r > 0) { lang::choose (r - 1); if (safe->onLanguage != nullptr) safe->onLanguage(); } });
}
void Content::showSizes()
{
    juce::PopupMenu m; menuLook (m, look); m.addSectionHeader (tr ("Tamaño de la ventana")); for (int s : winsize::steps) m.addItem (s, juce::String (s) + " %", true, sizeNow != nullptr && s == sizeNow());
    m.showMenuAsync (under (size), [safe = SafePointer<Content> (this)] (int r) { if (safe != nullptr && r > 0 && safe->onSize != nullptr) { safe->onSize (r); if (safe != nullptr) safe->refresh(); } });
}

//============================================================================== Marco: escala el contenido
Editor::Editor (Processor& proc) : AudioProcessorEditor (proc), p (proc)
{
    addTexts(); const auto start = winsize::initial (Content::W, Content::H, p.viewW, "MatizGo");
    limits.setFixedAspectRatio ((double) Content::W / Content::H); limits.setSizeLimits (Content::W / 2, Content::H / 2, Content::W * 2, Content::H * 2); setConstrainer (&limits); setResizable (true, true);
    rebuild(); setSize (start.x, start.y); openedW = getWidth(); startTimerHz (30);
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
void Editor::paint (juce::Graphics& g) { g.fillAll (bg); }
void Editor::resized()
{
    if (content == nullptr || getWidth() <= 0) return;
    content->setTransform (juce::AffineTransform::scale ((float) getWidth() / Content::W, (float) getHeight() / Content::H)); if (openedW > 0) p.viewW = getWidth(); content->refresh();
}
void Editor::timerCallback() { if (shownLanguage != (int) lang::current()) rebuild(); else refresh(); } // otra ventana puede haber cambiado el idioma
} // namespace go
