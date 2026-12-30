#pragma once
#include "Assist.h"
#include <array>
#include <vector>

// Complementar: dos señales con el mismo peso en la mezcla se reparten los medios para que se distingan.
// En cada zona destaca una: sube un poco ahí y la otra baja un poco más en el mismo sitio. Son campanas anchas
// y con tope, así que cada una conserva su timbre. Si en una zona ya se distinguen, no se toca.
// Las dos mitades salen de los mismos datos: la otra pista calcula la suya con mirrored().
namespace matiz
{
enum class Lead { own, none, other };

struct PairData
{
    struct Zone { Lead lead = Lead::none; float hz = 0, have = 0; }; // have: dB que esta pista tiene de más que la otra ahí, a igual nivel
    std::array<Zone, 2> zone; int amount = 1;                        // 0 suave, 1 medio, 2 fuerte
    bool valid() const noexcept { return zone[0].hz > 0; }
    PairData mirrored() const { auto d = *this; for (auto& z : d.zone) { z.have = -z.have; z.lead = z.lead == Lead::own ? Lead::other : z.lead == Lead::other ? Lead::own : Lead::none; } return d; }
};

struct PairResult { enum class What { split, already, thin, off } what = What::off; float own = 0, other = 0; }; // dB en cada pista

inline PairResult pairResult (const PairData& d, int z)
{
    const auto& q = d.zone[(size_t) z]; if (q.lead == Lead::none) return {};
    const float target[] = { 3.0f, 4.5f, 6.0f }, h = q.lead == Lead::own ? q.have : -q.have, t = target[std::clamp (d.amount, 0, 2)];
    if (h < -22) return { PairResult::What::thin }; // la que debería destacar apenas suena ahí: subirla solo traería ruido
    const float need = std::min (t, t - h); if (need < 0.8f) return { PairResult::What::already };
    const float up = std::round (4 * need) / 10, down = -std::round (6 * need) / 10; return q.lead == Lead::own ? PairResult { PairResult::What::split, up, down } : PairResult { PairResult::What::split, down, up };
}
inline Band pairBand (const PairData& d, int z, bool other = false)
{
    const auto r = pairResult (d, z); Band b; b.on = r.what == PairResult::What::split; b.freq = d.zone[(size_t) z].hz; b.gain = other ? r.other : r.own; b.q = 0.85f; return b;
}

// Espectros medios de las dos pistas, en dB. suggest: elige también quién destaca en cada zona.
inline void measurePair (PairData& d, const std::array<float, kGrid>& own, const std::array<float, kGrid>& other, bool suggest)
{
    using Curve = std::array<double, kGrid>; const double per = std::log2 (gridHz (1) / gridHz (0));
    const auto shape = [&] (const std::array<float, kGrid>& x)
    {
        double top = -200, w = 0, m = 0; for (float v : x) top = std::max (top, (double) v);
        for (int i = 0; i < kGrid; ++i) { const double hz = gridHz (i), v = std::max ((double) x[(size_t) i], top - 60), g = hz > 100 && hz < 8000 ? std::clamp ((v - top + 60) / 20, 0.05, 1.0) : 0; w += g; m += g * v; }
        Curve o; for (int i = 0; i < kGrid; ++i) { double s = 0, a = 0; for (int k = 0; k < kGrid; ++k) { const double t = (k - i) * per / 0.4, g = std::exp (-0.5 * t * t); s += g; a += g * std::max ((double) x[(size_t) k], top - 60); } o[(size_t) i] = a / s - m / w; }
        return o;
    };
    const auto a = shape (own), b = shape (other); const double lo[] = { 240, 1500 }, hi[] = { 520, 3500 };
    for (int z = 0; z < 2; ++z)
    {
        // El centro, donde más coinciden las dos dentro de la zona; el mismo para ambas. Se descuenta la caída natural hacia los agudos (unos 5 dB por octava).
        double best = -1e9; int at = 0; const double mid = std::log2 (std::sqrt (lo[z] * hi[z]));
        for (int i = 0; i < kGrid; ++i) if (const double hz = gridHz (i); hz >= lo[z] && hz <= hi[z]) if (const double s = std::min (a[(size_t) i], b[(size_t) i]) + 5 * std::log2 (hz) - 2 * std::abs (std::log2 (hz) - mid); s > best) { best = s; at = i; }
        double w = 0, m = 0; for (int i = 0; i < kGrid; ++i) { const double t = (i - at) * per / 0.5, g = std::exp (-0.5 * t * t); w += g; m += g * (a[(size_t) i] - b[(size_t) i]); }
        d.zone[(size_t) z].hz = (float) gridHz (at); d.zone[(size_t) z].have = (float) (m / w);
    }
    if (suggest) { const bool low = d.zone[0].have >= d.zone[1].have; d.zone[0].lead = low ? Lead::own : Lead::other; d.zone[1].lead = low ? Lead::other : Lead::own; } // cada una refuerza lo que ya tiene
}

// Diferencia de carácter entre dos espectros medios, a igual nivel, en dB
inline double pairDistance (const std::array<float, kGrid>& a, const std::array<float, kGrid>& b)
{
    double ta = -200, tb = -200; for (int i = 0; i < kGrid; ++i) { ta = std::max (ta, (double) a[(size_t) i]); tb = std::max (tb, (double) b[(size_t) i]); }
    double w = 0, m = 0, s = 0; for (int i = 0; i < kGrid; ++i) if (a[(size_t) i] > ta - 45 || b[(size_t) i] > tb - 45) { const double d = std::max ((double) a[(size_t) i], ta - 60) - std::max ((double) b[(size_t) i], tb - 60); ++w; m += d; s += d * d; }
    return w < 4 ? 99 : std::sqrt (std::max (0.0, s / w - m * m / (w * w)));
}
}
