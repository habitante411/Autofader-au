#pragma once

// Señales sintéticas para las pruebas: voz armónica con vibrato, respiración
// (ruido filtrado 300 Hz..4 kHz), sibilante (ruido por encima de 5 kHz) y
// ruido de sala de fondo.

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace testsig
{

struct Segment { double start, end; };

struct Scene
{
    std::vector<float> audio;
    std::vector<Segment> voice, breaths, sibilants, fricatives;
};

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }

struct OnePole
{
    float a = 0, z = 0;
    void setLowpass (double fc, double fs) { a = (float) std::exp (-2.0 * 3.14159265358979 * fc / fs); }
    float lp (float x) { z = x + a * (z - x); return z; }
    float hp (float x) { return x - lp (x); }
};

inline Scene makeScene (double fs, unsigned seed = 1234)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    const double pi = 3.14159265358979;

    Scene sc;
    auto add = [&] (double dur) { return (size_t) (dur * fs); };

    // Guion: (tipo, duración). 0 silencio, 1 voz, 2 respiración, 3 sibilante,
    // 4 fricativa suave ("f") pegada al ataque de la nota siguiente,
    // 5 "s" suave (ruido por encima de 2,5 kHz) pegada al ataque.
    const std::vector<std::pair<int, double>> script {
        { 0, 0.40 }, { 2, 0.35 }, { 0, 0.05 }, { 1, 1.00 }, { 0, 0.15 }, { 2, 0.40 }, { 0, 0.08 },
        { 1, 0.90 }, { 3, 0.09 }, { 0, 0.30 }, { 1, 1.10 }, { 0, 0.20 }, { 2, 0.30 }, { 1, 0.80 }, { 0, 0.30 }, { 4, 0.09 }, { 1, 0.70 }, { 0, 0.15 }, { 2, 0.35 }, { 0, 0.15 }, { 5, 0.13 }, { 1, 0.70 }, { 0, 0.40 }
    };

    double t = 0.0, phase = 0.0;
    OnePole hp1, hp2, lp1, lp2, sib1, sib2, room;
    hp1.setLowpass (300, fs); hp2.setLowpass (300, fs);
    lp1.setLowpass (4000, fs); lp2.setLowpass (4000, fs);
    sib1.setLowpass (5000, fs); sib2.setLowpass (5000, fs);
    room.setLowpass (2000, fs);

    for (auto [kind, dur] : script)
    {
        const size_t n = add (dur);
        Segment seg { t, t + dur };
        if (kind == 1) sc.voice.push_back (seg);
        if (kind == 2) sc.breaths.push_back (seg);
        if (kind == 3) sc.sibilants.push_back (seg);
        if (kind == 4 || kind == 5) sc.fricatives.push_back (seg);

        for (size_t i = 0; i < n; ++i)
        {
            const double u = (double) i / (double) n;
            const float env = (float) std::min ({ 1.0, u / 0.08, (1.0 - u) / 0.08 }); // fundidos de ~8 % por lado
            float x = room.lp (gauss (rng)) * dbToGain (-62.0f);

            if (kind == 1)
            {
                const double f0 = 220.0 * (1.0 + 0.01 * std::sin (2.0 * pi * 5.5 * (t + i / fs)));
                phase += 2.0 * pi * f0 / fs;
                float v = 0.0f;
                for (int hnum = 1; hnum <= 25; ++hnum)
                    if (hnum * f0 < fs * 0.45)
                        v += (float) (std::sin (hnum * phase) / std::pow (hnum, 1.2));
                v += 0.02f * gauss (rng); // algo de aire en la voz
                x += 0.25f * v * std::min (1.0f, env * 3.0f);
            }
            else if (kind == 2)
            {
                const float b = lp2.lp (lp1.lp (hp2.hp (hp1.hp (gauss (rng)))));
                x += b * dbToGain (-22.0f) * (float) std::sin (pi * u); // forma de campana típica
            }
            else if (kind == 3)
            {
                const float sb = sib2.hp (sib1.hp (gauss (rng)));
                x += sb * dbToGain (-18.0f) * env;
            }
            else if (kind == 4)
            {
                const float fr = lp2.lp (lp1.lp (hp2.hp (hp1.hp (gauss (rng)))));
                x += fr * dbToGain (-26.0f) * (float) std::min (1.0, u / 0.3); // crece hacia la vocal
            }
            else if (kind == 5)
            {
                const float ss = sib2.hp (sib1.hp (lp2.lp (lp1.lp (gauss (rng)))) ) + 0.6f * hp2.hp (hp1.hp (gauss (rng))) * 0.3f;
                x += ss * dbToGain (-14.0f) * (float) std::min (1.0, u / 0.25);
            }
            sc.audio.push_back (x);
        }
        t += dur;
    }
    return sc;
}

} // namespace testsig
