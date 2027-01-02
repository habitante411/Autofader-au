#pragma once
// Coloca en la línea de tiempo una toma analizada desde su archivo: busca en ella
// el trozo que está sonando. También la recoloca si se mueve la región en Logic.
#include "PeakAnalysis.h"

namespace cresta
{
struct Live { std::int64_t ms; std::uint8_t q; };     // envolvente de lo que suena, contigua

struct Placement
{
    bool found = false;
    std::int64_t startMs = 0;   // dónde empieza el archivo en la línea de tiempo
    float gainDb = 0.0f;        // cuánto más alto suena en la pista que en el archivo
};

inline constexpr int alignStep = 10, minAlignMs = 2000;

inline Placement align (const Envelope& env, const std::vector<Live>& live)
{
    Placement out;
    const int nLive = (int) live.size();
    if (nLive < minAlignMs || env.empty()) return out;

    // Búsqueda gruesa: correlación de las envolventes cada 10 ms (no depende del volumen).
    const int n = nLive / alignStep, m = (int) env.q.size() / alignStep, pad = n;
    std::vector<float> a ((size_t) n), b ((size_t) (m + 2 * pad), 0.0f);
    std::uint8_t loudest = 0;
    for (int i = 0; i < n; ++i) { std::uint8_t v = 0; for (int k = 0; k < alignStep; ++k) v = std::max (v, live[(size_t) (i * alignStep + k)].q); a[(size_t) i] = v; loudest = std::max (loudest, v); }
    for (int i = 0; i < m; ++i) { std::uint8_t v = 0; for (int k = 0; k < alignStep; ++k) v = std::max (v, env.q[(size_t) (i * alignStep + k)]); b[(size_t) (i + pad)] = v; }
    if (toDb (loudest) < -45.0f) return out;
    double ma = 0, va = 0; for (float v : a) ma += v; ma /= n; for (float& v : a) { v -= (float) ma; va += (double) v * v; }
    if (va / n < 144.0) return out;                       // menos de 3 dB de variación: no basta para reconocerla

    const int lags = (int) b.size() - n + 1;
    std::vector<float> score ((size_t) lags, -1.0f);
    double s1 = 0, s2 = 0; for (int i = 0; i < n; ++i) { s1 += b[(size_t) i]; s2 += (double) b[(size_t) i] * b[(size_t) i]; }
    for (int d = 0; d < lags; ++d)
    {
        const double vb = s2 - s1 * s1 / n;
        if (vb > 1.0) { float x = 0; const float* p = b.data() + d; for (int i = 0; i < n; ++i) x += a[(size_t) i] * p[i]; score[(size_t) d] = (float) (x / std::sqrt (va * vb)); }
        if (d + 1 < lags) { const double o = b[(size_t) d], w = b[(size_t) (d + n)]; s1 += w - o; s2 += w * w - o * o; }
    }
    const int best = (int) (std::max_element (score.begin(), score.end()) - score.begin());
    if (score[(size_t) best] < 0.85f) return out;
    float second = -1.0f; for (int d = 0; d < lags; ++d) if (std::abs (d - best) > 15) second = std::max (second, score[(size_t) d]);
    if (second > score[(size_t) best] - 0.05f) return out; // dos sitios parecidos: hay que escuchar más

    // Ajuste fino al milisegundo, descontando la diferencia de volumen.
    const std::int64_t coarse = (std::int64_t) (best - pad) * alignStep;   // índice del archivo que corresponde a live[0]
    const int quiet = std::max (1, (int) loudest - 100);                   // solo cuenta lo que suena (25 dB)
    float bestErr = 1e9f; std::vector<float> diff; diff.reserve ((size_t) nLive);
    const auto at = [&] (std::int64_t i) { return i >= 0 && i < (std::int64_t) env.q.size() ? (int) env.q[(size_t) i] : 0; };
    for (std::int64_t d = coarse - 20; d <= coarse + 20; ++d)
    {
        diff.clear();
        for (int i = 0; i < nLive; ++i) if (live[(size_t) i].q >= quiet) diff.push_back ((float) (live[(size_t) i].q - at (d + i)));
        if (diff.empty()) return out;
        auto sorted = diff; std::nth_element (sorted.begin(), sorted.begin() + (std::ptrdiff_t) (sorted.size() / 2), sorted.end());
        const float mid = sorted[sorted.size() / 2]; float e = 0; for (float v : diff) e += std::abs (v - mid); e /= (float) diff.size();
        if (e < bestErr) { bestErr = e; out.gainDb = mid * stepDb; out.startMs = live[0].ms - d; }
    }
    out.found = bestErr * stepDb < 2.0f;
    return out;
}
} // namespace cresta
