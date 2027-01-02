#pragma once
#include <LookFonts.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include "Lang.h"

// Aspecto común: colores, letra, iconos, mandos y botones. No depende de ningún procesador.
namespace look
{
//============================================================================== Temas
struct Theme
{
    juce::Colour bgTop, bg, panelTop, panel, panelEdge;    // fondo y paneles
    juce::Colour well, line, keyTop, key;                  // huecos, líneas y botones
    juce::Colour text, muted, dim, ivory, curve, warn, side;
    float radius, keyRadius;
};
inline Theme studio()
{
    using C = juce::Colour;
    return { C (0xff23262d), C (0xff15171c), C (0xff2b2f37), C (0xff21242a), C (0xff0d0f12), C (0xff0d0f12), C (0xff2a2e36), C (0xff3a3f49), C (0xff2b2f37),
             C (0xfff1f3f7), C (0xffb3bac7), C (0xff858d9b), C (0xfff3d48f), C (0xfffff4d6), C (0xffff8e72), C (0xff7cc8ff), 12, 7 };
}
inline Theme& theme() { static Theme t = studio(); return t; }

inline juce::Colour hue (double hz, float sat = 0.58f, float val = 1.0f) // de rojo (graves) a violeta (agudos): el color dice la frecuencia
{
    const float t = juce::jlimit (0.0f, 1.0f, (float) (std::log (juce::jmax (1.0, hz) / 30) / std::log (16000.0 / 30))); return juce::Colour::fromHSV (t * 0.78f, sat, val, 1.0f);
}
inline juce::ColourGradient spectrum (float x0, float x1, double lo, double hi, float alpha = 1)
{
    const auto at = [&] (double t) { return hue (lo * std::pow (hi / lo, t)).withAlpha (alpha); }; juce::ColourGradient g (at (0), x0, 0, at (1), x1, 0, false); for (int i = 1; i < 12; ++i) g.addColour (i / 12.0, at (i / 12.0)); return g;
}

//============================================================================== Zonas con nombre
struct Zone { const char* name; double lo, hi; juce::Colour colour() const { return hue (std::sqrt (lo * hi), 0.46f, 0.88f); } };
inline const std::array<Zone, 7>& zones()
{
    static const std::array<Zone, 7> z { { { "Graves|zona", 20, 120 }, { "Cuerpo|zona", 120, 350 }, { "Caja|zona", 350, 800 }, { "Medios|zona", 800, 1800 }, { "Presencia|zona", 1800, 5000 }, { "Brillo|zona", 5000, 10000 }, { "Aire|zona", 10000, 20000 } } }; return z;
}
inline const Zone& zoneAt (double hz) { for (auto& z : zones()) if (hz < z.hi) return z; return zones().back(); }

//============================================================================== Letra
struct Fonts
{
    juce::Typeface::Ptr medium = juce::Typeface::createSystemTypefaceFor (lookfonts::InterMedium_ttf, (size_t) lookfonts::InterMedium_ttfSize),
                        bold   = juce::Typeface::createSystemTypefaceFor (lookfonts::InterSemiBold_ttf, (size_t) lookfonts::InterSemiBold_ttfSize);
};
// «size» es el cuerpo de la letra en puntos del diseño, como en un programa de dibujo.
inline juce::FontOptions font (float size, bool bold = false) { juce::SharedResourcePointer<Fonts> f; return juce::FontOptions().withTypeface (bold ? f->bold : f->medium).withPointHeight (size); }
inline float widthOf (const juce::String& t, float size, bool bold = true) { return juce::GlyphArrangement::getStringWidth (font (size, bold), t); }

//============================================================================== Iconos (24 x 24, de trazo)
inline std::map<juce::String, juce::Path>& icons()
{
    static std::map<juce::String, juce::Path> all = []
    {
        std::map<juce::String, juce::Path> m; const auto add = [&m] (const char* n, const char* d) { m[n] = juce::Drawable::parseSVGPath (d); };
        add ("undo", "M9 14 L4 9 L9 4 M4 9 H14 A6 6 0 0 1 14 21 H11"); add ("redo", "M15 14 L20 9 L15 4 M20 9 H10 A6 6 0 0 0 10 21 H13");
        add ("power", "M12 3 V12 M18.4 6.6 A9 9 0 1 1 5.6 6.6"); add ("left", "M15 18 L9 12 L15 6"); add ("right", "M9 18 L15 12 L9 6"); add ("down", "M6 9 L12 15 L18 9");
        add ("wand", "M4 20 L15 9 M14 4 V7 M20 10 H17 M18.5 5.5 L17 7 M17 13 L18.5 14.5 M9 5 L10 6"); add ("pair", "M3 7 C12 7 12 17 21 17 M3 17 C12 17 12 7 21 7"); add ("room", "M3 12 H8 M16 12 H21 M8 12 L5.5 9.5 M8 12 L5.5 14.5 M16 12 L18.5 9.5 M16 12 L18.5 14.5 M12 4 V20");
        add ("match", "M3 15 C6 15 6 8 9 8 S12 15 15 15 S18 8 21 8 M3 20 H21"); add ("pen", "M4 20 L5 15 L16 4 L20 8 L9 19 Z M14 6 L18 10");
        add ("ear", "M7 9 A5 5 0 0 1 17 9 C17 13 13 13 13 17 A3 3 0 0 1 8 19 M10 9 A2 2 0 0 1 14 9 C14 10 13 11 12 11"); add ("trash", "M4 7 H20 M9 7 V4 H15 V7 M6 7 L7 20 H17 L18 7");
        add ("globe", "M12 3 A9 9 0 1 0 12 21 A9 9 0 0 0 12 3 M3 12 H21 M12 3 C15 6 15 18 12 21 M12 3 C9 6 9 18 12 21"); add ("size", "M4 14 V20 H10 M20 10 V4 H14 M4 20 L10 14 M20 4 L14 10");
        add ("tracks", "M4 7 H20 M4 12 H14 M4 17 H17"); add ("reset", "M4 12 A8 8 0 1 0 6.5 6.2 L4 8.5 M4 4 V8.5 H8.5"); add ("mic", "M12 3 A3 3 0 0 0 9 6 V11 A3 3 0 0 0 15 11 V6 A3 3 0 0 0 12 3 M6 11 A6 6 0 0 0 18 11 M12 17 V21");
        add ("chain", "M9 12 H15 M8 8 H7 A4 4 0 0 0 7 16 H8 M16 8 H17 A4 4 0 0 1 17 16 H16"); add ("view", "M3 12 C3 12 6.5 6 12 6 S21 12 21 12 S17.5 18 12 18 S3 12 3 12 M12 9.5 A2.5 2.5 0 1 0 12 14.5 A2.5 2.5 0 0 0 12 9.5");
        add ("copy", "M9 9 H20 V20 H9 Z M5 15 H4 V4 H15 V5"); add ("change", "M12 4 V13 M7.5 8.5 H16.5 M7.5 18 H16.5"); add ("check", "M5 13 L10 18 L19 7"); add ("close", "M6 6 L18 18 M18 6 L6 18"); add ("play", "M7 4 L19 12 L7 20 Z");
        add ("clock", "M12 3 A9 9 0 1 0 12 21 A9 9 0 0 0 12 3 M12 7 V12 L15.5 14"); add ("flip", "M4 12 C7 3 9 3 12 12 S17 21 20 12"); return m;
    }();
    return all;
}
inline const juce::Path& icon (const juce::String& name) { static const juce::Path none; const auto i = icons().find (name); return i == icons().end() ? none : i->second; }
inline void addIcon (const juce::String& name, const juce::Path& p) { icons().emplace (name, p); }
inline void drawIcon (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> r, juce::Colour c, float weight = 1.8f)
{
    const float s = juce::jmin (r.getWidth(), r.getHeight()) / 24; const auto at = juce::AffineTransform::scale (s).translated (r.getCentreX() - 12 * s, r.getCentreY() - 12 * s);
    g.setColour (c); g.strokePath (icon (name), juce::PathStrokeType (weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), at);
}

//============================================================================== Superficies
inline void fillBackground (juce::Graphics& g, juce::Rectangle<int> r) { const auto& t = theme(); g.setGradientFill (juce::ColourGradient::vertical (t.bgTop, (float) r.getY(), t.bg, (float) r.getBottom())); g.fillRect (r); }
inline void drawTopBar (juce::Graphics& g, juce::Rectangle<int> r)
{
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xff2f333c), (float) r.getY(), juce::Colour (0xff23262d), (float) r.getBottom())); g.fillRect (r);
    g.setColour (juce::Colour (0xff0b0c0f)); g.fillRect (r.getX(), r.getBottom() - 1, r.getWidth(), 1); g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (r.getX(), r.getBottom(), r.getWidth(), 1);
}
inline void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour edge = {})
{
    const auto& t = theme(); const float rad = t.radius; for (int i = 3; i > 0; --i) { g.setColour (juce::Colours::black.withAlpha (0.10f)); g.fillRoundedRectangle (r.translated (0, 1.0f + (float) i).expanded ((float) i * 0.6f), rad + (float) i * 0.6f); }
    g.setGradientFill (juce::ColourGradient::vertical (t.panelTop, r.getY(), t.panel, r.getBottom())); g.fillRoundedRectangle (r, rad); const auto in = r.reduced (0.5f);
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.10f), r.getY(), juce::Colours::transparentWhite, r.getY() + 14)); g.drawRoundedRectangle (in.reduced (1), rad - 1, 1);
    g.setColour (edge.isTransparent() ? t.panelEdge : edge); g.drawRoundedRectangle (in, rad, 1);
}
inline void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float rad)
{
    const auto& t = theme(); rad = juce::jmin (rad, r.getHeight() * 0.5f); g.setColour (t.well); g.fillRoundedRectangle (r, rad);
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::black.withAlpha (0.55f), r.getY(), juce::Colours::white.withAlpha (0.09f), r.getBottom())); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1);
}
// Tecla en relieve
inline void drawKey (juce::Graphics& g, juce::Rectangle<float> r, float rad, juce::Colour top, juce::Colour bottom, bool down = false)
{
    rad = juce::jmin (rad, r.getHeight() * 0.5f);
    g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (r.translated (0, 1.2f), rad); if (down) std::swap (top, bottom);
    g.setGradientFill (juce::ColourGradient::vertical (top, r.getY(), bottom, r.getBottom())); g.fillRoundedRectangle (r, rad);
    g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.withAlpha (0.18f), r.getY(), juce::Colours::transparentWhite, r.getY() + 8)); g.drawRoundedRectangle (r.reduced (1.3f), juce::jmax (1.0f, rad - 1), 0.9f);
    g.setColour (juce::Colour (0xff0e1013)); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1);
}
inline void drawLogo (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> r, float size = 25) { g.setGradientFill (spectrum (r.getX(), r.getX() + widthOf (name, size), 30, 16000)); g.setFont (juce::Font (font (size, true)).withExtraKerningFactor (-0.03f)); g.drawText (name, r, juce::Justification::centredLeft); }

// Nombres de zona dentro de la gráfica. xFor: de frecuencia a posición.
inline void drawZones (juce::Graphics& g, juce::Rectangle<float> r, const std::function<float (double)>& xFor)
{
    g.setFont (font (11, true)); for (const auto& z : zones()) { const auto c = r.withLeft (juce::jmax (r.getX(), xFor (z.lo))).withRight (juce::jmin (r.getRight(), xFor (z.hi))); g.setColour (z.colour()); g.drawFittedText (tr (z.name), c.toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.8f); }
}
// La curva, con un resplandor suave.
inline void drawCurve (juce::Graphics& g, const juce::Path& p, bool dimmed = false)
{
    const auto& t = theme(); const auto fill = [&] (float a) { g.setColour ((dimmed ? t.dim : t.curve).withAlpha (a)); };
    if (! dimmed) { for (auto [w, a] : { std::pair<float, float> { 14, 0.035f }, { 10, 0.05f }, { 6.5f, 0.09f } }) { fill (a); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved)); } }
    fill (1); g.strokePath (p, juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
// Punto de una banda. Con «label» vacío queda liso.
inline void drawNode (juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, const juce::String& label, bool selected)
{
    const auto disc = [&] (float k) { return juce::Rectangle<float> (2 * k, 2 * k).withCentre (c); };
    if (selected) { g.setColour (col.withAlpha (0.25f)); g.fillEllipse (disc (r + 7)); } g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillEllipse (disc (r + 1).translated (0, 1.5f));
    g.setColour (col); g.fillEllipse (disc (r)); g.setColour (selected ? juce::Colours::white : juce::Colour (0xff0d0f12)); g.drawEllipse (disc (r), 2.0f);
    if (label.isNotEmpty()) { g.setColour (juce::Colour (0xff14161a)); g.setFont (font (r > 10.5f ? 11.5f : 10.5f, true)); g.drawText (label, disc (r + 2), juce::Justification::centred); }
}
// Medidor de dos canales, de -60 a 0 dB
inline void drawMeter (juce::Graphics& g, juce::Rectangle<float> r, std::array<float, 2> db, float peak)
{
    const auto& t = theme(); drawWell (g, r, 10); auto b = r.reduced (0, 8); g.setColour (peak > 0 ? t.warn : t.text); g.setFont (font (12, true)); g.drawText (peak <= -79 ? juce::String ("-") : juce::String (peak, 1), b.removeFromTop (18), juce::Justification::centred); b.removeFromTop (6);
    const float w = juce::jmin (15.0f, (r.getWidth() - 22) / 2), x0 = r.getCentreX() - w - 2; const auto part = [&] (float v) { return juce::jlimit (0.0f, 1.0f, (v + 60) / 60); };
    for (int c = 0; c < 2; ++c)
    {
        const juce::Rectangle<float> col (x0 + (w + 4) * (float) c, b.getY(), w, b.getHeight()); const float on = part (db[(size_t) c]);
        const int n = juce::jmax (1, (int) (col.getHeight() / 8)); for (int i = 0; i < n; ++i) { const float k = (float) i / (float) n; g.setColour (k < on ? (k > 0.95f ? t.warn : juce::Colour::fromHSV (0.42f - 0.30f * k, 0.62f, 0.86f, 1.0f)) : juce::Colour (0xff20242a)); g.fillRoundedRectangle (col.getX(), col.getBottom() - 8 * (float) (i + 1) + 1, w, 6, 1.5f); }
    }
}

//============================================================================== Botones
// Cómo se dibuja un TextButton. El texto sigue siendo el nombre del botón (accesibilidad y pruebas) aunque solo se vea el icono.
//   ""       tecla normal            "power"  encendido mientras NO está marcado (para Bypass)
//   "helper" ayuda grande: icono de color, nombre y una línea que la explica       "pair"  A y B, con setPair
//   "go"     acción principal
inline void dress (juce::TextButton& b, const char* iconName, bool iconOnly = false, const char* kind = "") { auto& p = b.getProperties(); p.set ("icon", iconName); p.set ("iconOnly", iconOnly); p.set ("kind", kind); }
inline void dressHelper (juce::TextButton& b, const char* iconName, const juce::String& line, juce::Colour c) { dress (b, iconName, false, "helper"); b.getProperties().set ("line", line); b.getProperties().set ("tint", (juce::int64) c.getARGB()); }
inline void setPair (juce::TextButton& b, int slot) { auto& p = b.getProperties(); if (p.contains ("slot") && (int) p["slot"] == slot) return; p.set ("kind", "pair"); p.set ("slot", slot); b.repaint(); }
constexpr float buttonText = 12.0f;
// Sitio que le queda al texto: para comprobar que cabe en todos los idiomas
inline juce::Rectangle<int> textArea (const juce::Button& b)
{
    const auto& p = b.getProperties(); const auto kind = p["kind"].toString(); auto r = b.getLocalBounds(); if (kind == "helper") return r.withTrimmedLeft (r.getWidth() < 150 ? 44 : 54).withTrimmedRight (r.getWidth() < 150 ? 4 : 6);
    r = r.reduced (r.getWidth() < 60 ? 5 : 8, 0); return p["icon"].toString().isEmpty() ? r : r.withTrimmedLeft (20);
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        const auto& t = theme(); const auto menu = juce::Colour (0xff262a31), none = juce::Colours::transparentBlack; const std::pair<int, juce::Colour> c[] = {
            { juce::PopupMenu::backgroundColourId, menu }, { juce::PopupMenu::textColourId, t.text }, { juce::PopupMenu::headerTextColourId, t.dim }, { juce::PopupMenu::highlightedBackgroundColourId, t.ivory }, { juce::PopupMenu::highlightedTextColourId, t.bg },
            { juce::ComboBox::backgroundColourId, t.well }, { juce::ComboBox::outlineColourId, t.line }, { juce::ComboBox::textColourId, t.text }, { juce::ComboBox::arrowColourId, t.muted },
            { juce::TooltipWindow::backgroundColourId, menu }, { juce::TooltipWindow::textColourId, t.text }, { juce::TooltipWindow::outlineColourId, t.line },
            { juce::Slider::textBoxTextColourId, t.text }, { juce::Slider::textBoxOutlineColourId, none }, { juce::Slider::textBoxHighlightColourId, t.ivory.withAlpha (0.35f) }, { juce::Slider::rotarySliderFillColourId, t.ivory }, { juce::Slider::trackColourId, t.ivory },
            { juce::TextEditor::backgroundColourId, t.well }, { juce::TextEditor::textColourId, t.text }, { juce::TextEditor::focusedOutlineColourId, t.ivory }, { juce::TextEditor::outlineColourId, t.line },
            { juce::AlertWindow::backgroundColourId, menu }, { juce::AlertWindow::textColourId, t.text }, { juce::AlertWindow::outlineColourId, t.line },
            { juce::TextButton::buttonColourId, t.key }, { juce::TextButton::buttonOnColourId, t.ivory }, { juce::TextButton::textColourOffId, juce::Colour (0xffcdd2dc) }, { juce::TextButton::textColourOnId, juce::Colour (0xff1d180d) } };
        for (auto& [id, col] : c) setColour (id, col);
    }
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font& f) override { return f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName() ? (f.isBold() ? fonts->bold : fonts->medium) : LookAndFeel_V4::getTypefaceForFont (f); }

    //---------------------------------------------------------------- Botones
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        const auto& t = theme(); const auto kind = b.getProperties()["kind"].toString(); auto r = b.getLocalBounds().toFloat().reduced (0.5f); r.removeFromBottom (1);
        const bool lit = kind == "power" ? ! b.getToggleState() : kind == "go" || b.getToggleState(); const float dimmed = b.isEnabled() ? 1.0f : 0.45f;
        if (kind == "pair") { drawWell (g, r, t.keyRadius + 1); return; }
        if (kind == "helper")
        {
            const auto tint = juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["tint"]);
            drawKey (g, r, 11, t.keyTop.brighter (over ? 0.10f : 0.0f), juce::Colour (0xff2a2e36).brighter (over ? 0.06f : 0.0f), down); if (b.getToggleState()) { g.setColour (tint.withAlpha (0.9f)); g.drawRoundedRectangle (r.reduced (1), 10, 1.8f); } return;
        }
        if (lit)
        {
            const auto a = b.getProperties().contains ("tint") ? juce::Colour ((juce::uint32) (juce::int64) b.getProperties()["tint"]) : kind == "go" ? t.side : t.ivory; g.setColour (a.withAlpha (0.13f * dimmed)); g.fillRoundedRectangle (r.expanded (0.5f), t.keyRadius + 1);
            drawKey (g, r, t.keyRadius, a.brighter (over ? 0.25f : 0.10f).withMultipliedAlpha (dimmed), a.darker (0.10f).withMultipliedAlpha (dimmed), down); return;
        }
        drawKey (g, r, t.keyRadius, t.keyTop.brighter (over && b.isEnabled() ? 0.12f : 0.0f).withMultipliedAlpha (dimmed), t.key.brighter (over && b.isEnabled() ? 0.08f : 0.0f).withMultipliedAlpha (dimmed), down);
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto& t = theme(); const auto& p = b.getProperties(); const auto kind = p["kind"].toString(), ic = p["icon"].toString(); const bool lit = kind == "power" ? ! b.getToggleState() : kind == "go" || b.getToggleState(); auto r = b.getLocalBounds().toFloat(); r.removeFromBottom (1);
        const auto col = b.findColour (lit ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.35f);
        if (kind == "pair")
        {
            const int slot = p["slot"]; for (int i = 0; i < 2; ++i) { const auto c = r.withWidth (r.getWidth() / 2).translated (r.getWidth() / 2 * (float) i, 0).reduced (3); if (i == slot) drawKey (g, c, t.keyRadius - 1, juce::Colour (0xff4e5562), juce::Colour (0xff3a3f4a)); g.setColour (i == slot ? t.text : t.dim); g.setFont (font (12.5f, true)); g.drawText (i == 0 ? "A" : "B", c, juce::Justification::centred); } return;
        }
        if (kind == "helper")
        {
            const auto tint = juce::Colour ((juce::uint32) (juce::int64) p["tint"]); const bool narrow = r.getWidth() < 150; const float s = narrow ? 30.0f : 34.0f; const auto sq = juce::Rectangle<float> (s, s).withCentre ({ r.getX() + (narrow ? 8 : 12) + s / 2, r.getCentreY() });
            g.setGradientFill (juce::ColourGradient::vertical (tint.withMultipliedBrightness (1.0f), sq.getY(), tint.withMultipliedBrightness (0.80f), sq.getBottom())); g.fillRoundedRectangle (sq, 9.0f); drawIcon (g, ic, sq.reduced (7.0f), juce::Colour (0xff14161a), 2.0f);
            const auto a = textArea (b);
            const auto line = p["line"].toString(); auto lines = a.withSizeKeepingCentre (a.getWidth(), 34); g.setColour (t.text); g.setFont (font (13, true)); g.drawFittedText (b.getButtonText(), lines.removeFromTop (18), juce::Justification::centredLeft, 1, 0.75f); g.setColour (t.muted); g.setFont (font (10.5f)); g.drawFittedText (line, lines, juce::Justification::centredLeft, 1, 0.75f); return;
        }
        if (ic.isNotEmpty() && (bool) p["iconOnly"]) { drawIcon (g, ic, r.withSizeKeepingCentre (17, 17), col, kind == "power" ? 2.3f : 1.9f); return; }
        const auto a = textArea (b).toFloat().withHeight (r.getHeight()); g.setFont (font (buttonText, true)); const auto text = b.getButtonText();
        if (ic.isNotEmpty()) { const float w = juce::jmin (a.getWidth(), widthOf (text, buttonText)) + 20, x = juce::jmax (a.getX() - 20, r.getCentreX() - w / 2); drawIcon (g, ic, { x, r.getCentreY() - 7.5f, 15, 15 }, col); g.setColour (col); g.drawFittedText (text, juce::Rectangle<float> (x + 20, r.getY(), juce::jmin (w - 19, a.getRight() - x - 20), r.getHeight()).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f); }
        else { g.setColour (col); g.drawFittedText (text, a.toNearestInt(), juce::Justification::centred, 1, 0.75f); }
    }

    //---------------------------------------------------------------- Listas y menús
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b) override
    {
        const auto r = juce::Rectangle<int> (w, h).toFloat().reduced (0.5f); const auto& t = theme(); drawWell (g, r, t.keyRadius); if (b.isMouseOver (true)) { g.setColour (juce::Colours::white.withAlpha (0.04f)); g.fillRoundedRectangle (r, juce::jmin (t.keyRadius, r.getHeight() / 2)); }
        drawIcon (g, "down", { (float) w - 26, h / 2.0f - 7.5f, 15, 15 }, t.muted);
    }
    void positionComboBoxText (juce::ComboBox& b, juce::Label& l) override { l.setBounds (8, 1, b.getWidth() - 38, b.getHeight() - 2); l.setFont (getComboBoxFont (b)); }
    void drawComboBoxTextWhenNothingSelected (juce::Graphics& g, juce::ComboBox& b, juce::Label& l) override { g.setColour (theme().muted); g.setFont (getComboBoxFont (b)); g.drawText (b.getTextWhenNothingSelected(), l.getBounds().withTrimmedLeft (5), juce::Justification::centredLeft); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (font (12.5f, true)); }
    juce::Font getPopupMenuFont() override { return juce::Font (font (13)); }
    juce::Font getAlertWindowTitleFont() override { return juce::Font (font (15, true)); }
    juce::Font getAlertWindowMessageFont() override { return juce::Font (font (13)); }

    //---------------------------------------------------------------- Mandos
    juce::Slider::SliderLayout getSliderLayout (juce::Slider& s) override
    {
        juce::Slider::SliderLayout l; auto b = s.getLocalBounds();
        if (! s.isRotary()) { l.textBoxBounds = b.removeFromBottom (15); l.sliderBounds = b.reduced (9, 0); return l; }
        l.textBoxBounds = b.removeFromBottom (18); l.sliderBounds = b; return l;
    }
    juce::Label* createSliderTextBox (juce::Slider& s) override { auto* l = LookAndFeel_V4::createSliderTextBox (s); l->setFont (juce::Font (font (s.isRotary() ? 13.0f : 11.0f, true))); l->setMinimumHorizontalScale (0.7f); l->setJustificationType (juce::Justification::centred); l->setBorderSize ({ 0, 0, 0, 0 }); return l; }
    int getSliderThumbRadius (juce::Slider&) override { return 8; }
    static float neutral (juce::Slider& s) { return s.getMinimum() < 0 && s.getMaximum() > 0 ? (float) s.valueToProportionOfLength (0) : 0.0f; } // desde dónde se llena

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s) override
    {
        const auto& t = theme(); const auto b = juce::Rectangle<int> (x, y, w, h).toFloat(); const auto c = b.getCentre().translated (0, 3.0f); const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f - 6, a = a0 + pos * (a1 - a0), from = a0 + neutral (s) * (a1 - a0);
        const auto col = s.isEnabled() ? s.findColour (juce::Slider::rotarySliderFillColourId) : t.line.brighter (0.2f); const auto arc = [&] (float p, float q) { juce::Path k; k.addCentredArc (c.x, c.y, r, r, 0, juce::jmin (p, q), juce::jmax (p, q), true); return k; }; const auto disc = [&] (float k) { return juce::Rectangle<float> (2 * k, 2 * k).withCentre (c); };
        const auto stroke = [] (float k) { return juce::PathStrokeType (k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
        g.setColour (juce::Colour (0xff0c0e11)); g.strokePath (arc (a0, a1), stroke (5.0f)); const auto lit = arc (from, a);
        if (std::abs (a - from) > 0.01f) { g.setColour (col.withAlpha (0.16f)); g.strokePath (lit, stroke (9)); g.setColour (col); g.strokePath (lit, stroke (4.5f)); }
        const float o = r * 0.78f, in = r * 0.69f; const bool over = s.isMouseOverOrDragging(); for (int i = 3; i > 0; --i) { g.setColour (juce::Colours::black.withAlpha (0.16f)); g.fillEllipse (disc (o + (float) i * 0.7f).translated (0, 1.0f + (float) i)); }
        g.setGradientFill (juce::ColourGradient::vertical (juce::Colour (0xff747c8a), c.y - o, juce::Colour (0xff282b32), c.y + o)); g.fillEllipse (disc (o)); // canto
        g.setGradientFill ({ juce::Colour (0xff5b626f).brighter (over ? 0.12f : 0.0f), c.x, c.y - in, juce::Colour (0xff2d3138), c.x, c.y + in * 1.1f, true }); g.fillEllipse (disc (in));
        g.setColour (s.isEnabled() ? juce::Colours::white : t.dim); g.drawLine ({ c.getPointOnCircumference (in * 0.45f, a), c.getPointOnCircumference (in * 0.90f, a) }, 3.0f);
    }
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float lo, float hi, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearHorizontal) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, lo, hi, style, s); return; }
        const auto& t = theme(); const float cy = (float) y + (float) h / 2, x0 = (float) x, x1 = (float) (x + w), n = x0 + neutral (s) * (x1 - x0); drawWell (g, juce::Rectangle<float>::leftTopRightBottom (x0 - 3, cy - 2.5f, x1 + 3, cy + 2.5f), 2.5f);
        g.setColour (s.findColour (juce::Slider::trackColourId).withMultipliedAlpha (s.isEnabled() ? 1.0f : 0.3f)); g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (n, pos), cy - 2, juce::jmax (n, pos), cy + 2), 2);
        const auto k = juce::Rectangle<float> (13, 13).withCentre ({ pos, cy }); g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillEllipse (k.translated (0, 1.5f)); const float d = s.isEnabled() ? 0.0f : 0.8f; g.setGradientFill (juce::ColourGradient::vertical (juce::Colours::white.darker (d), k.getY(), juce::Colour (0xffb4bac6).darker (d), k.getBottom())); g.fillEllipse (k);
    }
private:
    juce::SharedResourcePointer<Fonts> fonts;
};

//============================================================================== Línea de menú con iconos delante
class IconItem : public juce::PopupMenu::CustomComponent
{
public:
    IconItem (juce::String t, juce::StringArray i) : text (std::move (t)), names (std::move (i)) {}
    static void add (juce::PopupMenu& m, const juce::String& text, juce::StringArray icons, int id, bool ticked = false, std::function<void()> action = {}) { juce::PopupMenu::Item i (text); i.itemID = id; i.isTicked = ticked; i.action = std::move (action); i.customComponent = new IconItem (text, std::move (icons)); m.addItem (std::move (i)); }
    void getIdealSize (int& w, int& h) override { w = 44 + 26 * names.size() + juce::roundToInt (widthOf (text, 13, false)); h = 27; }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); const bool hot = isItemHighlighted(); const auto& t = theme(); if (hot) { g.setColour (t.ivory); g.fillRect (r.reduced (1, 0)); } const auto col = hot ? juce::Colour (0xff1d180d) : t.text;
        const auto tick = r.removeFromLeft (24).withSizeKeepingCentre (13, 13); if (const auto* i = getItem(); i != nullptr && i->isTicked) drawIcon (g, "check", tick, col, 2.4f);
        for (auto& n : names) drawIcon (g, n, r.removeFromLeft (26).withSizeKeepingCentre (19, 19), hot ? col : t.ivory, 1.6f); g.setColour (col); g.setFont (font (13)); g.drawText (text, r.withTrimmedLeft (6), juce::Justification::centredLeft);
    }
private:
    juce::String text; juce::StringArray names;
};

//============================================================================== Mando con nombre y valor
// Doble clic: valor de partida. Clic en el número: escribirlo. setHorizontal: versión pequeña, con carril.
class Knob : public juce::Component
{
public:
    Knob (juce::String n, juce::String tip) : name (std::move (n))
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag); slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true); slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 18); slider.setTooltip (tip); slider.setTitle (name);
        slider.onValueChange = [this] { const double v = slider.getValue(), w = last; last = v; if (onEdit != nullptr && (slider.isMouseButtonDown() || slider.isMouseOverOrDragging() || slider.hasKeyboardFocus (true))) onEdit (w, v); };
        addAndMakeVisible (slider);
    }
    void attach (juce::AudioProcessorValueTreeState& state, const juce::String& id)
    {
        att.reset(); auto* par = state.getParameter (id); const auto edit = std::move (onEdit); onEdit = nullptr; att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, id, slider);
        slider.setTextValueSuffix (par->getLabel().isEmpty() ? juce::String() : " " + par->getLabel()); slider.setDoubleClickReturnValue (true, par->convertFrom0to1 (par->getDefaultValue())); slider.updateText(); last = slider.getValue(); onEdit = edit;
    }
    void detach() { att.reset(); }
    void parentHierarchyChanged() override { slider.sendLookAndFeelChange(); } // el número se crea con el aspecto de la ventana
    void setAccent (juce::Colour c) { slider.setColour (juce::Slider::rotarySliderFillColourId, c); }
    void setHorizontal() { horizontal = true; slider.setSliderStyle (juce::Slider::LinearHorizontal); resized(); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (slider.isEnabled() ? theme().muted : theme().dim); g.setFont (font (horizontal ? 10.5f : 12.0f)); auto b = getLocalBounds();
        g.drawFittedText (name, b.removeFromTop (horizontal ? 13 : 17), juce::Justification::centred, 1, 0.7f);
    }
    void resized() override { auto b = getLocalBounds(); b.removeFromTop (horizontal ? 13 : 17); slider.setBounds (b); }
    juce::Slider slider;
    std::function<void (double before, double now)> onEdit; // para mover a la vez lo seleccionado
private:
    juce::String name; bool horizontal = false; double last = 0;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

//============================================================================== Selector de varias opciones
class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (juce::StringArray l, juce::String tip) : labels (std::move (l)) { setTooltip (tip); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void attach (juce::AudioProcessorValueTreeState& state, const juce::String& id) { att = std::make_unique<juce::ParameterAttachment> (*state.getParameter (id), [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr); att->sendInitialUpdate(); }
    void detach() { att.reset(); }
    void paint (juce::Graphics& g) override
    {
        const auto& t = theme(); const auto b = getLocalBounds().toFloat().reduced (0.5f); drawWell (g, b, t.keyRadius + 1); g.setFont (font (buttonText, true));
        for (int i = 0; i < labels.size(); ++i)
        {
            const auto r = cell (i).reduced (3); if (i == selected) drawKey (g, r, t.keyRadius - 1, juce::Colour (0xff525966), juce::Colour (0xff3a3f4a)); if (i == selected) { g.setColour (accent.withAlpha (0.95f)); g.fillRoundedRectangle (r.withTrimmedTop (r.getHeight() - 3.5f).withSizeKeepingCentre (juce::jmin (18.0f, r.getWidth() - 8), 2), 1); }
            g.setColour (i != selected ? t.muted.withMultipliedAlpha (0.85f) : t.text); g.drawFittedText (labels[i], r.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override { int i = 0; while (i + 1 < labels.size() && e.position.x > cell (i).getRight()) ++i; selected = i; repaint(); if (att != nullptr) att->setValueAsCompleteGesture ((float) i); if (onEdit != nullptr) onEdit (i); }
    float tightness() const { float w = 0; for (auto& l : labels) w += widthOf (l, buttonText); return w / juce::jmax (1.0f, (float) getWidth() - 7.0f * (float) labels.size()); } // más de 1/0,7: no cabe
    std::function<void (int)> onEdit; juce::Colour accent = theme().ivory;
    juce::StringArray labels; int selected = 0;
private:
    juce::Rectangle<float> cell (int i) const // cada opción ocupa según su texto
    {
        const auto b = getLocalBounds().toFloat().reduced (0.5f); float total = 0, before = 0, mine = 0; for (int k = 0; k < labels.size(); ++k) { const float w = widthOf (labels[k], buttonText) + 18; if (k < i) before += w; if (k == i) mine = w; total += w; }
        const float k = b.getWidth() / juce::jmax (1.0f, total); return b.withX (b.getX() + before * k).withWidth (mine * k);
    }
    std::unique_ptr<juce::ParameterAttachment> att;
};
}
