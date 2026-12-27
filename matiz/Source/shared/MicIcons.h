#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>

// Iconos de micrófono en una caja de 24 x 24, para trazar (no rellenar) con el color y el grosor que quiera cada plugin.
// Se piden con los textos en español de MicTypes.h; uno desconocido devuelve un trazado vacío.
namespace mics
{
// Patrones polares calculados con su propia fórmula: r = a + (1 - a) cos. El frente del micro mira hacia arriba.
inline juce::Path polar (float a, float turn = 0)
{
    juce::Path p; for (int i = 0; i <= 96; ++i) { const float t = juce::MathConstants<float>::twoPi * (float) i / 96, r = std::abs (a + (1 - a) * std::cos (t)), x = r * std::sin (t + turn), y = -r * std::cos (t + turn); if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); } p.closeSubPath(); return p;
}
inline juce::Path fitted (juce::Path p, float size = 19) { const auto b = p.getBounds(); const float k = size / juce::jmax (0.001f, b.getWidth(), b.getHeight()); p.applyTransform (juce::AffineTransform::translation (-b.getCentreX(), -b.getCentreY()).scaled (k).translated (12, 12)); return p; }

inline const juce::Path& patternIcon (const juce::String& pattern)
{
    static const std::map<juce::String, juce::Path> all = []
    {
        std::map<juce::String, juce::Path> m; const float q = juce::MathConstants<float>::pi / 4; const auto put = [&m] (const char* n, juce::Path p) { m[juce::String (juce::CharPointer_UTF8 (n))] = fitted (std::move (p)); }; const auto dot = [] (juce::Path x) { x.addEllipse (-0.07f, -0.07f, 0.14f, 0.14f); return x; }; /* dónde está el micro */ const auto both = [] (juce::Path x, const juce::Path& y) { x.addPath (y); return x; };
        put ("omnidireccional", dot (polar (1))); put ("subcardioide", dot (polar (0.7f))); put ("cardioide", dot (polar (0.5f))); put ("supercardioide", dot (polar (0.37f))); put ("hipercardioide", dot (polar (0.25f))); put ("figura de 8", polar (0));
        { juce::Path l; for (int i = 0; i <= 96; ++i) { const float t = juce::MathConstants<float>::twoPi * (float) i / 96, c = std::cos (t), r = c > 0 ? std::pow (c, 2.6f) : 0.28f * std::pow (-c, 1.5f); const juce::Point<float> at (r * std::sin (t), -r * c); if (i == 0) l.startNewSubPath (at); else l.lineTo (at); } l.closeSubPath(); put ("lobular", l); }
        { juce::Path h; h.addCentredArc (0, 0, 1, 1, 0, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true); h.closeSubPath(); put ("semiesférico", h); }
        put ("cardioides", both (polar (0.5f, -q), polar (0.5f, q))); put ("figuras de 8", both (polar (0, -q), polar (0, q))); put ("cardioide y figura de 8", both (polar (0.5f), polar (0, 2 * q)));
        { juce::Path o; o.addEllipse (-1.6f, -1, 2, 2); o.addEllipse (-0.4f, -1, 2, 2); put ("omnidireccionales", o); } return m;
    }();
    static const juce::Path none; const auto i = all.find (pattern); return i == all.end() ? none : i->second;
}

inline const juce::Path& typeIcon (const juce::String& type)
{
    static const std::map<juce::String, juce::Path> all = []
    {
        std::map<juce::String, juce::Path> m; const auto put = [&m] (const char* n, const char* d) { m[juce::String (juce::CharPointer_UTF8 (n))] = juce::Drawable::parseSVGPath (d); };
        put ("Condensador grande", "M7 11 V6 A3.5 3.5 0 0 1 10.5 2.5 H13.5 A3.5 3.5 0 0 1 17 6 V11 Z M7 11 H17 L15.8 21.5 H8.2 Z M10.4 3 V11 M13.6 3 V11"); // rejilla grande, se habla de lado
        put ("Condensador pequeño", "M9.5 3.5 A1 1 0 0 1 10.5 2.5 H13.5 A1 1 0 0 1 14.5 3.5 V21.5 H9.5 Z M9.5 7.5 H14.5 M9.5 5 H14.5");                       // lápiz
        put ("Condensador", "M7.5 8.5 V5.5 A3 3 0 0 1 10.5 2.5 H13.5 A3 3 0 0 1 16.5 5.5 V8.5 Z M8.5 8.5 L10 21.5 H14 L15.5 8.5");                               // de mano, cabeza plana
        put ("Dinámico", "M12 2.5 A4.7 4.7 0 0 0 7.3 7.2 V8.8 H16.7 V7.2 A4.7 4.7 0 0 0 12 2.5 Z M7.3 8.8 L8.6 11.5 H15.4 L16.7 8.8 M8.9 11.5 L10.3 21.5 H13.7 L15.1 11.5"); // de mano, bola
        put ("Cinta", "M7 5 A2.5 2.5 0 0 1 9.5 2.5 H14.5 A2.5 2.5 0 0 1 17 5 V19 A2.5 2.5 0 0 1 14.5 21.5 H9.5 A2.5 2.5 0 0 1 7 19 Z M12 5.5 L10.4 7.6 L13.6 9.8 L10.4 12 L13.6 14.2 L10.4 16.4 L12 18.5"); // la cinta plegada
        put ("De solapa", "M9 5.5 A3 3 0 0 1 15 5.5 V8 A3 3 0 0 1 9 8 Z M6 12.5 H18 M12 11 V15 C12 18 17 17 17 21.5");                                       // cápsula, pinza y cable
        put ("De diadema", "M5 13 V11 A7 7 0 0 1 19 11 V13 M5 12 V17 M19 12 V17 M5 17 C5 20.5 8 20.5 11 20.5 M11 19 H14.5 V22 H11 Z");                       // arco y brazo hasta la boca
        put ("De cañón", "M2.5 17.5 L17.5 2.5 L21.5 6.5 L6.5 21.5 Z M9.5 14.5 L11 16 M12 12 L13.5 13.5 M14.5 9.5 L16 11 M17 7 L18.5 8.5");                    // tubo largo con ranuras
        put ("De superficie", "M2.5 18 H21.5 M5 18 L7.5 12.5 H16.5 L19 18 M9.5 15.2 H14.5");                                                                 // placa sobre una mesa
        // Los pares, vistos desde arriba: así se colocan las dos cápsulas
        put ("Par XY", "M5 21 L15.4 7.2 M19 21 L8.6 7.2 M17 2.5 A2.6 2.6 0 0 0 17 7.7 A2.6 2.6 0 0 0 17 2.5 M7 2.5 A2.6 2.6 0 0 0 7 7.7 A2.6 2.6 0 0 0 7 2.5"); put ("Par ORTF", "M10 21 L6 8.4 M14 21 L18 8.4 M5 3.2 A2.6 2.6 0 0 0 5 8.4 A2.6 2.6 0 0 0 5 3.2 M19 3.2 A2.6 2.6 0 0 0 19 8.4 A2.6 2.6 0 0 0 19 3.2");
        put ("Par AB", "M4 4 H8 V20 H4 Z M16 4 H20 V20 H16 Z M4 8 H8 M16 8 H20"); put ("Par Blumlein", "M12 3 A9 9 0 0 0 12 21 A9 9 0 0 0 12 3 M5.6 5.6 L18.4 18.4 M18.4 5.6 L5.6 18.4"); put ("Par MS", "M10 3 H14 V11 H10 Z M10 6 H14 M4 14.5 H20 V19.5 H4 Z M12 14.5 V19.5"); return m;
    }();
    static const juce::Path none; const auto i = all.find (type); return i == all.end() ? none : i->second;
}
}
