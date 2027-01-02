#pragma once
// Análisis de la toma completa (sin JUCE). Trabaja sobre la envolvente de pico
// por milisegundo de la línea de tiempo y devuelve los picos, sus límites y la
// reducción recomendada respecto al nivel medio de las notas fuertes.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace cresta
{
// Envolvente en pasos de 0,25 dB: 0 = silencio, 255 = +6 dBFS.
constexpr float stepDb = 0.25f, topDb = 6.0f;
constexpr float floorDb = topDb - 255.0f * stepDb;
inline float toDb (std::uint8_t q) noexcept { return floorDb + stepDb * (float) q; }
inline std::uint8_t quantise (float linearPeak) noexcept
{
    if (! (linearPeak > 1.0e-4f)) return 0;
    const float q = (20.0f * std::log10 (linearPeak) - floorDb) / stepDb;
    return (std::uint8_t) std::clamp ((int) std::lround (q), 0, 255);
}

struct Envelope
{
    std::int64_t startMs = 0;            // posición del primer valor en la línea de tiempo
    std::vector<std::uint8_t> q;         // pico absoluto, un valor por milisegundo
    std::vector<std::uint8_t> pos, neg;  // lo mismo por cada lado del cero, para dibujar la onda
    void combine()
    {
        q.resize (pos.size());
        for (size_t i = 0; i < q.size(); ++i) q[i] = std::max (pos[i], neg[i]);
    }
    bool empty() const noexcept { return q.empty(); }
    std::int64_t endMs() const noexcept { return startMs + (std::int64_t) q.size(); }
    std::uint8_t at (std::int64_t ms) const noexcept
    {
        return ms >= startMs && ms < endMs() ? q[(size_t) (ms - startMs)] : (std::uint8_t) 0;
    }
};

// Decisión del usuario sobre un pico (o pico añadido a mano). Se guarda aparte
// del análisis: al mover el umbral, cada pico recupera lo que se decidió.
struct Edit
{
    std::int64_t ms = 0;                 // punto más alto del pico
    std::int64_t start = -1, end = -1;   // bordes puestos a mano (< 0: automáticos)
    float reductionDb = -1.0f;           // reducción elegida (< 0: la recomendada)
    bool active = true;
    bool added = false;                  // creado con la marquesina
    bool removed = false;                // quitado por el usuario
};

struct Peak
{
    std::int64_t start = 0, end = 0, top = 0;   // ms en la línea de tiempo
    float levelDb = 0.0f;        // nivel de pico original
    float excessDb = 0.0f;       // cuánto sobresale de las notas fuertes
    float recommendedDb = 0.0f;  // reducción recomendada (positiva)
    float userDb = -1.0f;        // reducción elegida a mano (< 0: usar la recomendada)
    bool active = true, added = false, manualEdges = false;
    // Cuánto se alarga el fundido en cada borde: si ahí la voz aún suena, el
    // cambio es más lento, como una mano en el fader, para que no se oiga.
    float fadeIn = 1.0f, fadeOut = 2.0f;
    bool edited() const noexcept { return userDb >= 0.0f; }
    float reduction (float amount) const noexcept { return ! active ? 0.0f : edited() ? userDb : recommendedDb * amount; }
};

struct AnalysisSettings
{
    bool  autoThreshold = false;   // usar el umbral recomendado en lugar de thresholdDb
    float thresholdDb = -12.0f;    // a partir de qué nivel una nota cuenta como pico
    float regionMs = 0.0f;         // ensancha (+) o estrecha (-) cada pico por ambos lados
};

struct Analysis
{
    bool valid = false;
    float referenceDb = -18.0f;             // nivel medio de las notas fuertes
    float recommendedThresholdDb = -16.0f;  // algo por encima de ese nivel
    float thresholdDb = -16.0f;             // el que se ha usado
    float maxDb = floorDb;      // pico más alto de la toma
    float quietDb = floorDb;    // nivel de las notas suaves
    int notes = 0;
    std::vector<Peak> peaks;
};

namespace detail
{
    // Máximo deslizante de ±r muestras.
    inline std::vector<float> hold (const std::vector<std::uint8_t>& q, int r)
    {
        const int n = (int) q.size();
        std::vector<float> out ((size_t) n);
        std::vector<int> dq ((size_t) n + 1);
        int head = 0, tail = 0, next = 0;
        for (int i = 0; i < n; ++i)
        {
            for (; next < n && next <= i + r; ++next)
            {
                while (tail > head && q[(size_t) dq[(size_t) tail - 1]] <= q[(size_t) next]) --tail;
                dq[(size_t) tail++] = next;
            }
            while (dq[(size_t) head] < i - r) ++head;
            out[(size_t) i] = toDb (q[(size_t) dq[(size_t) head]]);
        }
        return out;
    }

    struct Note { int left, top, right; float level; };

    // Notas o sílabas: máximos separados por valles de al menos `depth` dB.
    inline std::vector<Note> findNotes (const std::vector<float>& p, float gate, float depth)
    {
        std::vector<Note> notes;
        const int n = (int) p.size();
        bool rising = true;
        int lo = 0, hi = 0;
        Note cur { 0, 0, 0, -200.0f };
        for (int i = 0; i < n; ++i)
        {
            const float v = std::max (p[(size_t) i], gate - depth);
            const float vLo = std::max (p[(size_t) lo], gate - depth), vHi = std::max (p[(size_t) hi], gate - depth);
            if (rising)
            {
                if (v > vHi) hi = i;
                else if (v <= vHi - depth) { cur.top = hi; cur.level = p[(size_t) hi]; rising = false; lo = i; }
            }
            else
            {
                if (v < vLo) lo = i;
                else if (v >= vLo + depth)
                {
                    cur.right = lo;
                    if (cur.level > gate) notes.push_back (cur);
                    // El valle puede ser un silencio largo: cada lado se ajusta luego.
                    cur = { lo, i, i, v };
                    rising = true; hi = i;
                }
            }
        }
        if (rising) { cur.top = hi; cur.level = p.empty() ? -200.0f : p[(size_t) hi]; }
        cur.right = std::max (0, n - 1);
        if (n > 0 && cur.level > gate) notes.push_back (cur);
        return notes;
    }

    inline float percentile (std::vector<float> v, float f)
    {
        if (v.empty()) return floorDb;
        const size_t k = (size_t) std::lround (f * (float) (v.size() - 1));
        std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) k, v.end());
        return v[k];
    }
}

inline constexpr float noteDepthDb = 3.0f;       // valle mínimo entre dos notas
inline constexpr float loudSpanDb  = 9.0f;       // notas que forman el grupo fuerte
inline constexpr float thresholdAboveDb = 2.0f;  // umbral recomendado sobre la referencia
inline constexpr float keepFraction = 0.25f;     // parte del exceso que se conserva
inline constexpr float maxReductionDb = 24.0f;
inline constexpr float maxFadeFactor = 4.0f;

inline Analysis analyse (const Envelope& env, const AnalysisSettings& s, const std::vector<Edit>& edits)
{
    using namespace detail;
    Analysis a;
    if (env.q.size() < 200) return a;

    const auto p = hold (env.q, 10);
    const int n = (int) p.size();
    a.maxDb = *std::max_element (p.begin(), p.end());
    if (a.maxDb < -50.0f) return a;                              // solo silencio

    // Puerta: 35 dB por debajo de un nivel alto pero no extremo de la toma.
    std::vector<float> sounding;
    for (int i = 0; i < n; i += 5) if (p[(size_t) i] > floorDb + 3.0f) sounding.push_back (p[(size_t) i]);
    const float gate = std::max (percentile (sounding, 0.9f) - 35.0f, floorDb + 3.0f);

    const auto notes = findNotes (p, gate, noteDepthDb);
    if (notes.empty()) return a;
    a.notes = (int) notes.size();

    // Referencia: nivel medio de las notas fuertes. El techo del grupo es el
    // percentil 90, para que unos pocos picos no arrastren la referencia, y la
    // media recorta a ese techo.
    std::vector<float> levels;
    for (auto& k : notes) levels.push_back (k.level);
    const float high = percentile (levels, 0.9f);
    a.quietDb = percentile (levels, 0.2f);
    double sum = 0.0; int count = 0;
    for (float l : levels) if (l >= high - loudSpanDb) { sum += std::min (l, high); ++count; }
    a.referenceDb = (float) (sum / count);
    a.recommendedThresholdDb = std::round ((a.referenceDb + thresholdAboveDb) * 10.0f) * 0.1f;
    a.thresholdDb = s.autoThreshold ? a.recommendedThresholdDb : s.thresholdDb;
    a.valid = true;
    const float ref = a.referenceDb;
    // Con el umbral por debajo de las notas fuertes, la recomendación parte del umbral.
    const float base = std::min (ref, a.thresholdDb);

    auto makePeak = [&] (int left, int top, int right, float level)
    {
        Peak k;
        k.levelDb = level;
        k.excessDb = level - ref;
        k.recommendedDb = std::clamp ((1.0f - keepFraction) * (level - base), 0.0f, maxReductionDb);
        // El pico se baja entero, desde donde arranca la nota hasta que cae, para
        // que la ganancia cambie en los valles y no en medio de la nota.
        const float edge = std::min (ref, level) - 15.0f;
        int b = top, e = top;
        while (b > left && top - b < 400 && p[(size_t) b] > edge) --b;
        while (e < right && p[(size_t) e] > edge) ++e;
        // Nota muy larga antes del pico: se entra por su punto más flojo.
        if (top - b >= 400 && p[(size_t) b] > edge) b = (int) (std::min_element (p.begin() + b, p.begin() + top) - p.begin());
        k.start = env.startMs + b; k.end = env.startMs + e; k.top = env.startMs + top;
        return k;
    };

    for (auto& k : notes)
    {
        if (k.level < a.thresholdDb) continue;
        auto pk = makePeak (k.left, k.top, k.right, k.level);
        // Nota larga con vibrato: un solo movimiento de fader, no uno por ciclo.
        if (! a.peaks.empty())
        {
            auto& prev = a.peaks.back();
            const float valley = p[(size_t) k.left];
            const bool sameSyllable = pk.top - prev.top < 120;
            if (pk.start - prev.end <= 2 && std::min (prev.levelDb, pk.levelDb) - valley < (sameSyllable ? 9.0f : 6.0f)
                && (sameSyllable || std::abs (prev.recommendedDb - pk.recommendedDb) < 2.0f))
            {
                prev.end = pk.end;
                if (pk.levelDb > prev.levelDb)
                { prev.top = pk.top; prev.levelDb = pk.levelDb; prev.excessDb = pk.excessDb; prev.recommendedDb = pk.recommendedDb; }
                continue;
            }
        }
        a.peaks.push_back (pk);
    }

    const std::int64_t first = env.startMs, last = env.endMs() - 1;
    const auto resize = [&] (Peak& k, std::int64_t st, std::int64_t en)
    {
        k.start = std::clamp (st, first, last); k.end = std::clamp (en, k.start, last);
        k.top = std::clamp (k.top, k.start, k.end);
        k.manualEdges = true;
    };

    // Decisiones del usuario sobre los picos encontrados.
    std::vector<bool> gone (a.peaks.size(), false);
    for (auto& ed : edits)
    {
        if (ed.added) continue;
        for (size_t i = 0; i < a.peaks.size(); ++i)
        {
            auto& k = a.peaks[i];
            if (k.manualEdges || ed.ms < k.start || ed.ms > k.end) continue;
            if (ed.removed) { gone[i] = true; break; }
            k.userDb = ed.reductionDb; k.active = ed.active;
            if (ed.start >= 0 && ed.end > ed.start) resize (k, ed.start, ed.end);
            break;
        }
    }
    std::vector<Peak> kept;
    for (size_t i = 0; i < a.peaks.size(); ++i) if (! gone[i]) kept.push_back (a.peaks[i]);

    // Región: todos los picos automáticos a la vez, sin perder nunca su punto más alto.
    const auto grow = (std::int64_t) std::lround (s.regionMs);
    for (auto& k : kept)
        if (! k.manualEdges)
        {
            k.start = std::clamp (std::min (k.start - grow, k.top - 5), first, last);
            k.end   = std::clamp (std::max (k.end + grow, k.top + 5), first, last);
        }

    // Picos añadidos con la marquesina: mandan sobre los automáticos que pisan.
    for (auto& ed : edits)
    {
        if (! ed.added || ed.end <= ed.start || ed.end < first || ed.start > last) continue;
        Peak k;
        k.added = true;
        const auto from = std::clamp (ed.start, first, last), to = std::clamp (ed.end, first, last);
        k.top = first + (std::max_element (p.begin() + (from - first), p.begin() + (to - first) + 1) - p.begin());
        k.levelDb = p[(size_t) (k.top - first)];
        k.excessDb = k.levelDb - ref;
        k.recommendedDb = std::clamp ((1.0f - keepFraction) * (k.levelDb - base), 0.0f, maxReductionDb);
        k.userDb = ed.reductionDb; k.active = ed.active;
        resize (k, from, to);
        std::vector<Peak> rest;
        for (auto& o : kept)
        {
            if (o.top >= k.start && o.top <= k.end) continue;
            if (o.top < k.start) o.end = std::min (o.end, k.start); else o.start = std::max (o.start, k.end);
            rest.push_back (o);
        }
        rest.push_back (k);
        kept.swap (rest);
    }
    std::sort (kept.begin(), kept.end(), [] (const Peak& x, const Peak& y) { return x.top < y.top; });

    // Dos vecinos nunca se solapan: se reparten el hueco.
    for (size_t i = 1; i < kept.size(); ++i)
    {
        auto& l = kept[i - 1]; auto& r = kept[i];
        if (l.end > r.start) { const auto m = std::clamp ((l.end + r.start) / 2, l.top, r.top); l.end = m; r.start = m; }
    }
    for (auto& k : kept)
    {
        const auto loud = [&] (std::int64_t ms) { return std::clamp ((p[(size_t) (ms - first)] - (std::min (ref, k.levelDb) - 15.0f)) / 9.0f, 0.0f, 1.0f); };
        k.fadeIn = 1.0f + (maxFadeFactor - 1.0f) * loud (k.start); k.fadeOut = 2.0f + (maxFadeFactor - 2.0f) * loud (k.end);
    }
    a.peaks.swap (kept);
    return a;
}

// Forma del fundido: coseno, de 0 (fuera) a 1 (dentro).
inline float ease (float x) noexcept
{
    x = std::clamp (x, 0.0f, 1.0f);
    return 0.5f - 0.5f * std::cos (3.14159265f * x);
}

// Reducción (dB, positiva) que aplica un pico en el instante t.
inline float peakGain (const Peak& k, std::int64_t t, float amount, float fadeMs) noexcept
{
    const float g = k.reduction (amount);
    if (t < k.start) return g * ease (1.0f - (float) (k.start - t) / (fadeMs * k.fadeIn));
    if (t > k.end)   return g * ease (1.0f - (float) (t - k.end) / (fadeMs * k.fadeOut));
    return g;
}

inline float gainAt (const std::vector<Peak>& peaks, std::int64_t t, float amount, float fadeMs) noexcept
{
    const auto margin = (std::int64_t) (maxFadeFactor * fadeMs) + 1;
    float g = 0.0f;
    for (auto i = std::partition_point (peaks.begin(), peaks.end(), [&] (const Peak& k) { return k.end + margin < t; });
         i != peaks.end() && t >= i->start - margin; ++i)
        g = std::max (g, peakGain (*i, t, amount, fadeMs));
    return g;
}
} // namespace cresta
