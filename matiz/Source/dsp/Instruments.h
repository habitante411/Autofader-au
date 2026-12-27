#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

// Qué suena en una pista. Sirve a Adaptar (hacia qué balance se acerca y dónde mira más o menos)
// y a Hacer hueco (qué zona hace que se entienda la que debe destacar y cuál es el cuerpo de la que cede).
namespace matiz
{
struct Zone { float lo, hi; bool has (double hz) const noexcept { return hz >= lo && hz <= hi; } };

struct Instrument
{
    const char* code;  // con el que se guarda en el proyecto: no cambiarlo
    const char* name;  // en español, clave de la traducción
    const char* group;
    // Balance aproximado, en dB por banda de ancho proporcional, a 31, 63, 125, 250, 500, 1k, 2k, 4k, 8k y 16k. Aproximación
    // propia para orientar un estante de 3 dB como mucho; no es una medida. Sin él (primer valor > 0) la referencia tiene su propia curva.
    float balance[10];
    float cutTop;      // hasta dónde puede llegar el corte de graves sin comerse el instrumento
    Zone body;         // su cuerpo: ahí se corrige y se cede menos
    Zone watch;        // donde suele molestar: ahí se mira con más atención
    Zone clear;        // lo que hace que se le entienda: ahí se le hace sitio
};

inline const std::vector<Instrument>& instruments()
{
    static const std::vector<Instrument> list {
        { "voice",    "Voz principal",             "Voces",      { 1 },                                                 130, { 150, 300 },   { 2500, 8000 }, { 1000, 5000 } },
        { "speech",   "Voz hablada",               "Voces",      { 1 },                                                 110, { 120, 280 },   { 2500, 8000 }, { 1000, 5000 } },
        { "backing",  "Coros",                     "Voces",      { -45, -28, -10, -3, 0, -6, -10, -11, -13, -19 },      180, { 300, 600 },   { 2500, 8000 }, { 1500, 5000 } },
        { "acoustic", "Guitarra acústica",         "Guitarras",  { -35, -12, 0, 0, -4, -9, -12, -15, -20, -30 },        100, { 100, 160 },   { 180, 320 },   { 2000, 6000 } },
        { "nylon",    "Guitarra española",         "Guitarras",  { -35, -12, 0, 0, -4, -10, -16, -22, -31, -44 },        90, { 100, 160 },   { 180, 320 },   { 1500, 4500 } },
        { "eclean",   "Guitarra eléctrica limpia", "Guitarras",  { -40, -16, -2, 0, -1, -5, -8, -13, -25, -44 },        110, { 200, 500 },   { 2000, 4500 }, { 1500, 4500 } },
        { "edrive",   "Guitarra distorsionada",    "Guitarras",  { -40, -14, -3, 0, -1, -2, -3, -6, -20, -42 },         120, { 200, 500 },   { 2500, 5500 }, { 1000, 4000 } },
        { "ebass",    "Bajo eléctrico",            "Bajos",      { -14, 0, 0, -4, -10, -16, -20, -26, -36, -50 },        38, { 50, 140 },    { 180, 350 },   { 60, 200 } },
        { "upright",  "Contrabajo",                "Bajos",      { -16, -2, 0, -4, -11, -18, -24, -30, -38, -50 },       38, { 50, 140 },    { 150, 300 },   { 70, 250 } },
        { "synbass",  "Bajo de sintetizador",      "Bajos",      { -5, 0, -1, -5, -9, -13, -17, -22, -30, -42 },         30, { 35, 120 },    { 150, 350 },   { 45, 180 } },
        { "kick",     "Bombo",                     "Batería",    { -10, 0, -4, -12, -18, -20, -18, -19, -26, -38 },      32, { 45, 100 },    { 250, 500 },   { 45, 110 } },
        { "snare",    "Caja",                      "Batería",    { -35, -20, -6, 0, -5, -6, -6, -7, -10, -18 },         120, { 160, 280 },   { 400, 1000 },  { 1500, 5000 } },
        { "toms",     "Toms",                      "Batería",    { -20, -3, 0, -4, -12, -16, -16, -18, -24, -34 },       55, { 70, 180 },    { 300, 700 },   { 70, 200 } },
        { "cymbals",  "Platos y charles",          "Batería",    { -60, -45, -35, -25, -17, -10, -6, -2, 0, -4 },       320, { 6000, 14000 },{ 2500, 5000 }, { 5000, 14000 } },
        { "kit",      "Batería completa",          "Batería",    { -12, 0, -2, -6, -9, -10, -11, -11, -12, -18 },        32, { 45, 110 },    { 250, 600 },   { 2000, 6000 } },
        { "perc",     "Percusión",                 "Batería",    { -40, -22, -10, -4, 0, -1, -3, -5, -8, -16 },         140, { 200, 500 },   { 2500, 6000 }, { 2000, 7000 } },
        { "piano",    "Piano",                     "Teclas",     { -28, -10, -1, 0, -2, -7, -14, -21, -30, -44 },        45, { 100, 180 },   { 200, 450 },   { 1500, 5000 } },
        { "epiano",   "Piano eléctrico",           "Teclas",     { -35, -12, -1, 0, -3, -9, -16, -24, -35, -50 },        60, { 120, 220 },   { 230, 500 },   { 1000, 4000 } },
        { "organ",    "Órgano",                    "Teclas",     { -20, -6, 0, 0, -2, -5, -11, -18, -28, -45 },          45, { 120, 400 },   { 1500, 3500 }, { 800, 3000 } },
        { "pad",      "Pad",                       "Sintetizadores", { -28, -9, -1, 0, -2, -6, -11, -16, -22, -34 },     90, { 250, 600 },   { 200, 500 },   { 500, 3000 } },
        { "pluck",    "Pluck",                     "Sintetizadores", { -35, -14, -4, 0, -1, -3, -6, -9, -14, -24 },     120, { 250, 700 },   { 2500, 6000 }, { 1500, 6000 } },
        { "lead",     "Solista",                   "Sintetizadores", { -40, -16, -5, 0, -1, -2, -4, -8, -14, -26 },     130, { 300, 900 },   { 2000, 5000 }, { 1000, 5000 } },
        { "arp",      "Arpegio",                   "Sintetizadores", { -38, -18, -7, -1, 0, -2, -4, -7, -12, -22 },     140, { 300, 800 },   { 2500, 6000 }, { 1500, 6000 } },
        { "stab",     "Acordes cortos",            "Sintetizadores", { -32, -12, -3, 0, -1, -4, -8, -12, -18, -30 },    110, { 200, 600 },   { 2000, 5000 }, { 1000, 4500 } },
        { "texture",  "Texturas y efectos",        "Sintetizadores", { -24, -10, -4, -1, 0, -3, -6, -9, -14, -24 },     110, { 250, 700 },   { 2500, 6000 }, { 1500, 7000 } },
        { "strings",  "Cuerdas",                   "Cuerdas y vientos", { -30, -12, -3, 0, -1, -5, -10, -15, -22, -36 }, 60, { 200, 500 },   { 2000, 5000 }, { 1000, 4500 } },
        { "brass",    "Metales",                   "Cuerdas y vientos", { -45, -20, -6, 0, 0, -1, -6, -14, -26, -44 },  120, { 250, 700 },   { 1500, 4500 }, { 1000, 4000 } },
        { "winds",    "Saxo y maderas",            "Cuerdas y vientos", { -45, -24, -8, 0, 0, -4, -9, -15, -24, -40 },  130, { 200, 600 },   { 1500, 4500 }, { 1000, 4000 } },
        { "mix",      "Mezcla completa",           "",           { 1 },                                                  30, { 50, 120 },    { 200, 500 },   { 1000, 5000 } } };
    return list;
}
inline const Instrument* findInstrument (const char* code) { for (const auto& i : instruments()) if (std::strcmp (i.code, code) == 0) return &i; return nullptr; }
inline double balanceAt (const Instrument& i, double hz) noexcept { const double x = std::clamp (std::log2 (hz / 31.25), 0.0, 9.0); const int k = std::min (8, (int) x); return i.balance[k] + (i.balance[k + 1] - i.balance[k]) * (x - k); }
} // namespace matiz
