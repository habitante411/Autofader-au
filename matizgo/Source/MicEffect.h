#pragma once
#include "dsp/Diagnose.h"
#include "shared/MicTypes.h" // de Matiz

// Cómo cambia una corrección según el micro. Es criterio de ingeniero, no una medida: la toma decide si hay problema
// y dónde; el micro solo dice cuánto más, o menos, fiarse de esa corrección. Nunca más de un 30 %.
namespace go
{
struct MicEffect { float weight = 1; const char* why = nullptr; };

inline MicEffect micEffect (const mics::MicType& m, Problem p)
{
    const auto t = mics::traits (m); // mismo criterio que Matiz
    const bool omni = juce::String (juce::CharPointer_UTF8 (m.pattern)).startsWith ("omni");
    if (p == heavy || p == boomy)
    {
        if (omni) return { 0.85f, "Algo menos de lo habitual: tu micro no engorda los graves de cerca." };
        if (t.proximity > 0.5f) return { 1 + 0.25f * t.proximity, "Algo más de lo habitual: tu micro engorda los graves de cerca." };
    }
    if (p == boxy && omni) return { 1.15f, "Algo más de lo habitual: tu micro recoge más la sala." };
    if (p == noAir && t.dark > 0.55f) return { 1 + 0.3f * t.dark, "Algo más de lo habitual: tu micro recoge menos aire que un condensador." };
    return {};
}
}
