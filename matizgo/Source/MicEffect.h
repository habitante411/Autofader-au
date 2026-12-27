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
    const auto type = juce::String (juce::CharPointer_UTF8 (m.type)), pattern = juce::String (juce::CharPointer_UTF8 (m.pattern));
    const bool omni = pattern.startsWith ("omni"), eight = pattern.startsWith ("figura"), tight = pattern == "supercardioide" || pattern == "hipercardioide", cardioid = pattern.startsWith ("cardioide");
    if (p == heavy || p == boomy)
    {
        if (omni) return { 0.85f, "Algo menos de lo habitual: tu micro no engorda los graves de cerca." };
        if (eight || tight || cardioid) return { eight ? 1.3f : tight ? 1.2f : 1.15f, "Algo más de lo habitual: tu micro engorda los graves de cerca." };
    }
    if (p == boxy && omni) return { 1.15f, "Algo más de lo habitual: tu micro recoge más la sala." };
    if (p == noAir && (type == juce::String (juce::CharPointer_UTF8 ("Din\xc3\xa1mico")) || type == "Cinta")) return { type == "Cinta" ? 1.3f : 1.2f, "Algo más de lo habitual: tu micro recoge menos aire que un condensador." };
    return {};
}
}
