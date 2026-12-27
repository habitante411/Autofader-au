#pragma once
// Cómo colorea un micro según su tipo y su patrón polar, de 0 a 1. Son tendencias generales, no medidas de un modelo.
// Sirven para interpretar lo que se oye: nunca añaden una corrección donde la pista no la pide.
namespace matiz
{
struct MicTraits
{
    float proximity = 0; // cuánto engorda los graves de cerca (omni, nada; figura de 8, lo que más)
    float dark = 0;      // cuánto agudo le falta (cinta, mucho; dinámico, algo)
    float harsh = 0;     // tendencia a resaltar entre 2,5 y 8 kHz, sobre todo fuera de eje
};
}
