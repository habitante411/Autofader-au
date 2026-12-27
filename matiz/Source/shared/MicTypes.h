#pragma once
#include "../dsp/Engine.h"
#include "../dsp/MicTraits.h"
#include <string>
#include <vector>

// Micrófonos por tipo de cápsula y patrón polar, sin modelos. Son puntos de partida según cómo se comporta cada tipo,
// no medidas de un micro concreto: cuánto sube el grave de cerca depende del patrón (omni, nada; figura de 8, lo que más).
namespace mics
{
using namespace matiz;
struct MicType { const char* type; const char* pattern; const char* tip; std::vector<Band> bands; }; // textos en español, para tr()

inline Band fixed (Shape s, float hz, float gain, float q = 0.71f, float slope = 12, Place at = Place::stereo) { Band b; b.on = true; b.shape = s; b.freq = hz; b.gain = gain; b.q = q; b.slope = slope; b.place = at; return b; }
inline Band moving (Shape s, float hz, float range, float q, float threshold, float attack, float release, Dyn mode = Dyn::dynamic) // umbral relativo: vale igual con la pista alta o baja
{ auto b = fixed (s, hz, 0, q); b.dyn = mode; b.range = range; b.threshold = threshold; b.relative = true; b.attack = attack; b.release = release; b.density = 60; return b; }

inline const std::vector<MicType>& all()
{
    static const char* const near = "De cerca engorda los graves: la banda baja lo controla solo cuando pasa.";
    static const char* const veryNear = "De cerca sube mucho los graves. Rechaza más por los lados, pero recoge algo por detrás.";
    static const char* const none = "No engorda los graves al acercarse, y recoge más la sala.";
    static const char* const eight = "Es el que más engorda los graves de cerca. Recoge por delante y por detrás.";
    static const char* const pair = "Pista estéreo: los graves quedan en el centro y los lados se abren arriba.";
    const auto cut = [] (float hz, float slope = 18) { return fixed (Shape::lowCut, hz, 0, 0.71f, slope); };
    const auto bell = [] (float hz, float gain, float q) { return fixed (Shape::bell, hz, gain, q); };
    const auto air = [] (float hz, float gain) { return fixed (Shape::highShelf, hz, gain); };
    const auto close = [] (float hz, float range) { return moving (Shape::lowShelf, hz, range, 0.8f, -6, 25, 250); };
    const auto ess = [] (float hz, float range) { return moving (Shape::bell, hz, range, 1.4f, -18, 2, 70); };
    const auto harsh = [] (float hz, float range) { return moving (Shape::bell, hz, range, 0.8f, 9, 8, 120, Dyn::spectral); };
    const auto side = [] (Shape s, float hz, float gain) { return fixed (s, hz, gain, 0.71f, 12, Place::side); };
    static const std::vector<MicType> list {
        { "Condensador grande", "cardioide", near, { cut (75), close (170, -4), ess (6800, -4), air (11000, 1) } },
        { "Condensador grande", "omnidireccional", none, { cut (50, 12), bell (350, -1.5f, 0.8f), ess (7000, -3), air (11000, 1.5f) } },
        { "Condensador grande", "figura de 8", eight, { cut (85), close (200, -7), bell (400, -1.5f, 0.9f), ess (6800, -4) } },
        { "Condensador grande", "subcardioide", "Engorda poco los graves de cerca y suena parecido por los lados.", { cut (65, 12), close (160, -2.5f), ess (7000, -3), air (11000, 1) } },
        { "Condensador pequeño", "cardioide", near, { cut (70, 12), close (150, -3), harsh (3500, -3), air (12000, 0.8f) } },
        { "Condensador pequeño", "omnidireccional", none, { cut (40, 12), bell (300, -1, 0.8f), harsh (4000, -2.5f) } },
        { "Condensador", "supercardioide", veryNear, { cut (90), close (180, -5), harsh (3500, -3), ess (7200, -4) } },
        { "Dinámico", "cardioide", near, { cut (90), close (180, -5), bell (350, -2, 1), bell (4000, 1.5f, 0.8f), air (9000, 3) } },
        { "Dinámico", "supercardioide", veryNear, { cut (95), close (190, -6), bell (400, -2, 1), harsh (4200, -3), air (9500, 2.5f) } },
        { "Dinámico", "hipercardioide", veryNear, { cut (100), close (200, -6.5f), bell (400, -2, 1), air (9000, 3) } },
        { "Cinta", "figura de 8", "Agudos suaves y muchos graves de cerca: abre arriba y sujeta abajo.", { cut (75), close (200, -7), bell (350, -1.5f, 0.8f), bell (4500, 1.5f, 0.7f), air (8000, 4) } },
        { "De solapa", "omnidireccional", "En el pecho sobra cuerpo hacia 700 Hz y faltan consonantes: baja lo primero y sube lo segundo.", { cut (100), bell (700, -4, 0.9f), bell (4000, 3.5f, 0.8f), air (9000, 2) } },
        { "De diadema", "omnidireccional", "Junto a la mejilla: poco grave de cerca, cuidado con las eses y los soplidos.", { cut (110, 24), bell (350, -1.5f, 0.9f), harsh (3800, -3), ess (7000, -5) } },
        { "De cañón", "lobular", "Muy directivo en agudos. En interiores colorea los medios: los suaviza cuando sobresalen.", { cut (90, 24), harsh (900, -3), harsh (4500, -3), air (10000, 1) } },
        { "De superficie", "semiesférico", "Sobre una mesa o el suelo: quita retumbe y suaviza el brillo de la superficie.", { cut (60, 24), bell (300, -2.5f, 0.9f), harsh (5000, -3) } },
        { "Par XY", "cardioides", pair, { cut (70, 12), moving (Shape::bell, 200, -3, 1, -6, 20, 240), side (Shape::lowCut, 140, 0), side (Shape::highShelf, 7000, 1.5f) } },
        { "Par ORTF", "cardioides", pair, { cut (60, 12), moving (Shape::bell, 200, -2.5f, 1, -6, 20, 240), side (Shape::lowCut, 110, 0), side (Shape::highShelf, 9000, 0.8f) } },
        { "Par AB", "omnidireccionales", pair, { cut (35, 12), bell (300, -1.5f, 0.8f), side (Shape::lowCut, 100, 0) } },
        { "Par Blumlein", "figuras de 8", pair, { cut (65, 12), close (180, -4), side (Shape::lowCut, 120, 0), air (9000, 1.5f) } },
        { "Par MS", "cardioide y figura de 8", pair, { cut (70, 12), moving (Shape::bell, 220, -3, 1, -6, 20, 240), side (Shape::lowCut, 130, 0), side (Shape::highShelf, 8000, 1) } } };
    return list;
}
inline int find (const std::string& type, const std::string& pattern) { const auto& l = all(); for (size_t i = 0; i < l.size(); ++i) if (type == l[i].type && pattern == l[i].pattern) return (int) i; return -1; }

// El mismo criterio para Matiz y Matiz Go. La cercanía depende del patrón; el agudo, del tipo de cápsula.
inline MicTraits traits (const MicType& m)
{
    struct Row { const char* name; float a, b; }; MicTraits t; const std::string type (m.type), pattern (m.pattern);
    static const Row near[] = { { "subcardioide", 0.35f, 0 }, { "cardioide", 0.6f, 0 }, { "supercardioide", 0.75f, 0 }, { "hipercardioide", 0.85f, 0 }, { "figura de 8", 1, 0 }, { "lobular", 0.4f, 0 }, { "cardioides", 0.4f, 0 }, { "figuras de 8", 0.7f, 0 }, { "cardioide y figura de 8", 0.5f, 0 } }; // los omni, 0
    static const Row tone[] = { { "Condensador grande", 0, 0.3f }, { "Condensador pequeño", 0, 0.5f }, { "Condensador", 0, 0.5f }, { "Dinámico", 0.6f, 0.3f }, { "Cinta", 1, 0 }, { "De solapa", 0.5f, 0.2f }, { "De diadema", 0.2f, 0.5f }, { "De cañón", 0, 0.7f }, { "De superficie", 0, 0.5f }, { "Par XY", 0, 0.4f }, { "Par ORTF", 0, 0.4f }, { "Par AB", 0, 0.3f }, { "Par Blumlein", 0.3f, 0.2f }, { "Par MS", 0, 0.3f } };
    for (const auto& r : near) if (pattern == r.name) t.proximity = r.a; for (const auto& r : tone) if (type == r.name) { t.dark = r.a; t.harsh = r.b; } return t;
}
}
