#pragma once
#include "Engine.h"
#include "Instruments.h"

// Ayudas que proponen bandas: ajustar una curva (dibujar, igualar a una referencia)
// y encontrar qué tapa a la pista que llega por la cadena lateral.
// Se ejecutan fuera del hilo de audio.
namespace matiz
{
constexpr int kGrid = 96;
inline double gridHz (int i) noexcept { return 25 * std::pow (19000.0 / 25, i / (double) (kGrid - 1)); }

struct Fitted { Shape shape; float freq, gain, q; };

// Aproxima una curva en dB con el menor número razonable de campanas y estantes.
inline std::vector<Fitted> fitCurve (const std::array<float, kGrid>& target, int maxBands, double tolerance = 0.35)
{
    using Curve = std::array<double, kGrid>;
    const auto curveOf = [] (const Fitted& f)
    {
        SectionList l; buildSections (l, f.shape, 2 * kPi * f.freq, f.gain, f.q, 12); Curve c;
        for (int i = 0; i < kGrid; ++i) c[(size_t) i] = 20 * std::log10 (std::abs (analogResponse (l, 2 * kPi * gridHz (i))) + 1e-9);
        return c;
    };
    const auto sse = [] (const Curve& r) { double s = 0; for (double v : r) s += v * v; return s; };
    std::vector<Fitted> out; std::vector<Curve> curves; Curve res;
    for (int i = 0; i < kGrid; ++i) res[(size_t) i] = target[(size_t) i];

    const auto refine = [&] (int rounds, size_t from)
    {
        double stepF = 0.25, stepQ = 0.3, stepG = 0.2;
        for (int it = 0; it < rounds; ++it)
        {
            bool better = false;
            for (size_t b = from; b < out.size(); ++b)
            {
                Curve base = res; for (int i = 0; i < kGrid; ++i) base[(size_t) i] += curves[b][(size_t) i];
                double best = sse (res);
                for (int p = 0; p < 3; ++p) for (int d = -1; d <= 1; d += 2)
                {
                    Fitted t = out[b];
                    if (p == 0) t.freq = (float) std::clamp (t.freq * std::exp2 (d * stepF), 20.0, 20000.0);
                    if (p == 1) t.gain = (float) std::clamp (t.gain * (1 + d * stepG), -24.0, 24.0);
                    if (p == 2) t.q = (float) std::clamp (t.q * std::exp2 (d * stepQ), 0.2, t.shape == Shape::bell ? 8.0 : 0.9);
                    const auto c = curveOf (t); Curve r; for (int i = 0; i < kGrid; ++i) r[(size_t) i] = base[(size_t) i] - c[(size_t) i];
                    if (const double e = sse (r); e < best * 0.9999) { best = e; out[b] = t; curves[b] = c; res = r; better = true; }
                }
            }
            if (! better) { stepF *= 0.5; stepQ *= 0.5; stepG *= 0.5; if (stepF < 0.005) break; }
        }
    };

    while ((int) out.size() < maxBands)
    {
        double worst = 0; int at = 0;
        for (int i = 0; i < kGrid; ++i) if (std::abs (res[(size_t) i]) > worst) { worst = std::abs (res[(size_t) i]); at = i; }
        if (worst < tolerance) break;
        const double peak = res[(size_t) at]; int lo = at, hi = at;
        while (lo > 0 && res[(size_t) lo] * peak > 0.5 * peak * peak) --lo;
        while (hi < kGrid - 1 && res[(size_t) hi] * peak > 0.5 * peak * peak) ++hi;
        const double width = std::log2 (gridHz (hi) / gridHz (lo)), q = 1 / (std::exp2 (width / 2) - std::exp2 (-width / 2) + 1e-6);
        std::vector<Fitted> cand { { Shape::bell, (float) gridHz (at), (float) peak, (float) std::clamp (q, 0.2, 8.0) } };
        if (lo == 0) cand.push_back ({ Shape::lowShelf, (float) gridHz (hi), (float) peak, 0.7f });
        if (hi == kGrid - 1) cand.push_back ({ Shape::highShelf, (float) gridHz (lo), (float) peak, 0.7f });
        const auto keepOut = out; const auto keepC = curves; const auto keepR = res;
        double best = 1e300; std::vector<Fitted> bo; std::vector<Curve> bc; Curve br {};
        for (const auto& c : cand)
        {
            out = keepOut; curves = keepC; res = keepR;
            out.push_back (c); curves.push_back (curveOf (c)); for (int i = 0; i < kGrid; ++i) res[(size_t) i] -= curves.back()[(size_t) i];
            refine (25, out.size() - 1);
            if (const double e = sse (res); e < best) { best = e; bo = out; bc = curves; br = res; }
        }
        if (best > sse (keepR) * 0.97) { out = keepOut; curves = keepC; res = keepR; break; }
        out = bo; curves = bc; res = br;
        refine (30, 0);
    }
    out.erase (std::remove_if (out.begin(), out.end(), [] (const Fitted& f) { return std::abs (f.gain) < 0.2f; }), out.end());
    std::sort (out.begin(), out.end(), [] (const Fitted& a, const Fitted& b) { return a.freq < b.freq; });
    return out;
}

// Diferencia entre dos espectros medios (dB por punto), suavizada y centrada, lista para ajustar.
inline std::array<float, kGrid> matchTarget (const std::array<float, kGrid>& own, const std::array<float, kGrid>& reference, float smoothOct, float maxDb)
{
    std::array<float, kGrid> d {}, o {}; float top = -200; for (float v : own) top = std::max (top, v); float topR = -200; for (float v : reference) topR = std::max (topR, v);
    double w = 0, m = 0;
    std::array<float, kGrid> conf {};
    for (size_t i = 0; i < kGrid; ++i)
    {
        d[i] = reference[i] - own[i];
        // Donde alguna de las dos no tiene señal, la diferencia no significa nada.
        conf[i] = std::clamp ((std::min (own[i] - top, reference[i] - topR) + 65) / 15, 0.0f, 1.0f);
        const double g = conf[i] * (gridHz ((int) i) > 100 && gridHz ((int) i) < 8000 ? 1 : 0.2); w += g; m += g * d[i];
    }
    if (w > 0) m /= w;
    const double octPer = std::log2 (gridHz (1) / gridHz (0));
    for (int i = 0; i < kGrid; ++i)
    {
        double s = 0, sw = 1e-6;
        for (int k = 0; k < kGrid; ++k) { const double x = (k - i) * octPer / smoothOct, g = std::exp (-x * x) * (conf[(size_t) k] + 1e-4); s += g * (d[(size_t) k] - m) * conf[(size_t) k]; sw += g; }
        o[(size_t) i] = (float) std::clamp (s / sw, (double) -maxDb, (double) maxDb);
    }
    return o;
}

//==============================================================================
// Hueco: la pista de este plugin (guitarra) cede sitio a la de la cadena lateral (voz).
struct Proposal
{
    float freq = 0, q = 1, range = 0, threshold = -40;
    float maskedBefore = 0, maskedAfter = 0; // % del tiempo que la otra pista queda tapada ahí
};

class Unmasker
{
public:
    enum class State { waiting, copy, listening, nothing, ready };
    static constexpr int N = 2048, hop = 1024, kB = 42; // 5 bandas por octava desde 55 Hz
    static double bandHz (int b) noexcept { return 55 * std::exp2 (b / 5.0); }

    void prepare (double sampleRate)
    {
        sr = sampleRate; fft.prepare (N); win.resize (N); double s = 0;
        for (int i = 0; i < N; ++i) { win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / N)); s += win[(size_t) i] * win[(size_t) i]; }
        scale = 4 / (N * s);
        for (auto* v : { &a, &b, &c0, &ar, &ai, &br, &bi, &cr, &ci, &tmp }) v->assign (N, 0);
        sxyR.assign (N / 2 + 1, 0); sxyI = sxx = syy = sxyR;
        restart();
    }

    void restart()
    {
        fill = 0; mine.clear(); other.clear(); proposals.clear(); state = State::waiting; frames = 0; voiceTop = -100;
        for (auto* v : { &sxyR, &sxyI, &sxx, &syy }) std::fill (v->begin(), v->end(), 0.0);
    }

    // Mono de esta pista (ya ecualizada), de la cadena lateral y, si se tiene, de la entrada
    // sin ecualizar, que es la que sirve para reconocer una copia.
    void push (const float* own, const float* side, int n, const float* input = nullptr)
    {
        if (state == State::ready || state == State::nothing) return;
        for (int i = 0; i < n; ++i)
        {
            a[(size_t) fill] = own[i]; b[(size_t) fill] = side[i]; c0[(size_t) fill] = input != nullptr ? input[i] : own[i];
            if (++fill == N) { frame(); std::copy (a.begin() + hop, a.end(), a.begin()); std::copy (b.begin() + hop, b.end(), b.begin()); std::copy (c0.begin() + hop, c0.end(), c0.begin()); fill = N - hop; }
        }
    }

    State getState() const noexcept { return state; }
    double progress() const noexcept { return std::min (1.0, (double) mine.size() / needed()); }
    std::vector<Proposal> proposals;
    float intensity = 1; // 0.5 suave ... 1.5 fuerte
    const Instrument* own = nullptr; const Instrument* star = nullptr; // qué es esta pista y qué es la que debe destacar, si se sabe

    void analyse()
    {
        proposals.clear();
        const int n = (int) mine.size(); if (n < 20) { state = State::nothing; return; }
        // En cada instante: cuánto le falta a la otra pista para sobresalir 4 dB de la nuestra.
        std::vector<std::array<float, kB>> need ((size_t) n); std::array<double, kB> score {};
        const auto evaluate = [&] (const std::vector<Bandwise>& own, std::vector<std::array<float, kB>>* out, std::array<double, kB>* sc, std::array<double, kB>* frac)
        {
            std::array<double, kB> hits {}, seen {}; if (sc) sc->fill (0);
            for (int f = 0; f < n; ++f)
            {
                const auto E = spread (own[(size_t) f]); const auto& V = other[(size_t) f]; float top = -200;
                for (int k = 0; k < kB; ++k) top = std::max (top, V[(size_t) k] + tilt (k));
                for (int k = 0; k < kB; ++k)
                {
                    const float prom = std::clamp ((V[(size_t) k] + tilt (k) - top + 20) / 8, 0.0f, 1.0f);
                    const float d = std::clamp (E[(size_t) k] + 4 - V[(size_t) k], 0.0f, 15.0f) * (prom > 0 ? 1.0f : 0.0f);
                    if (out) (*out)[(size_t) f][(size_t) k] = d;
                    if (sc) (*sc)[(size_t) k] += d * prom * weight (k) / n;
                    if (prom > 0.3f) { seen[(size_t) k] += 1; if (E[(size_t) k] - 2 > V[(size_t) k]) hits[(size_t) k] += 1; }
                }
            }
            if (frac) for (int k = 0; k < kB; ++k) (*frac)[(size_t) k] = seen[(size_t) k] > n * 0.05 ? 100 * hits[(size_t) k] / seen[(size_t) k] : 0;
        };
        std::array<double, kB> before {}, after {};
        evaluate (mine, &need, &score, &before);
        std::array<double, kB> sm {}; for (int k = 0; k < kB; ++k) sm[(size_t) k] = (score[(size_t) std::max (0, k - 1)] + 2 * score[(size_t) k] + score[(size_t) std::min (kB - 1, k + 1)]) / 4;
        auto left = sm;
        for (int c = 0; c < 4; ++c)
        {
            int at = 0; for (int k = 1; k < kB; ++k) if (left[(size_t) k] > left[(size_t) at]) at = k;
            const double pk = left[(size_t) at]; if (pk < 0.9 || (c > 0 && pk < 0.3 * *std::max_element (sm.begin(), sm.end()))) break;
            int lo = at, hi = at; while (lo > 0 && left[(size_t) lo - 1] > 0.55 * pk && at - lo < 4) --lo; while (hi < kB - 1 && left[(size_t) hi + 1] > 0.55 * pk && hi - at < 4) ++hi;
            double cw = 0, cf = 0, d = 0, dn = 0; for (int k = lo; k <= hi; ++k) { cw += left[(size_t) k]; cf += left[(size_t) k] * std::log2 (bandHz (k)); }
            const int mid = std::clamp ((int) std::lround ((cf / cw - std::log2 (55.0)) * 5), 0, kB - 1);
            for (const auto& fr : need) if (fr[(size_t) mid] > 0.5f) { d += fr[(size_t) mid]; ++dn; }
            const double width = std::max (0.5, (hi - lo + 1) / 5.0);
            Proposal p; p.freq = (float) std::exp2 (cf / cw); p.q = (float) std::clamp (1 / (std::exp2 (width / 2) - std::exp2 (-width / 2)), 0.7, 3.0);
            // En los graves se cede menos: ahí está el cuerpo de esta pista.
            p.range = (float) -std::max (1.5, std::min (0.55 * (dn > 0 ? d / dn : 0) + 1, 6.0) * intensity * std::min (1.15, weight (mid) + 0.1));
            // Umbral: por debajo del nivel normal de la otra pista en esa zona, para que ceda cuando suena y suelte cuando calla.
            std::vector<double> lev; for (const auto& V : other) lev.push_back (detector (V, p.freq, p.q));
            std::sort (lev.begin(), lev.end()); p.threshold = (float) std::clamp (lev[(size_t) (lev.size() * 0.35)] - 3, -78.0, 0.0);
            p.maskedBefore = (float) before[(size_t) mid];
            if (p.maskedBefore > 12) proposals.push_back (p);
            for (int k = std::max (0, lo - 2); k <= std::min (kB - 1, hi + 2); ++k) left[(size_t) k] = 0;
        }
        // Se simula el resultado con todas las propuestas a la vez.
        auto treated = mine;
        for (const auto& p : proposals)
        {
            SectionList l; buildSections (l, Shape::bell, 2 * kPi * p.freq, -6, p.q, 12); std::array<float, kB> w {};
            for (int k = 0; k < kB; ++k) w[(size_t) k] = (float) (-20 * std::log10 (std::abs (analogResponse (l, 2 * kPi * bandHz (k)))) / 6);
            for (int f = 0; f < n; ++f) { const double over = detector (other[(size_t) f], p.freq, p.q) - p.threshold, g = -std::abs (p.range) * (1 - std::exp (-2 * std::log1p (std::exp (std::min (60.0, over) / 2)) / std::abs (p.range))); for (int k = 0; k < kB; ++k) treated[(size_t) f][(size_t) k] += (float) g * w[(size_t) k]; }
        }
        evaluate (treated, nullptr, nullptr, &after);
        for (auto& p : proposals) p.maskedAfter = (float) after[(size_t) std::clamp ((int) std::lround (std::log2 (p.freq / 55) * 5), 0, kB - 1)];
        std::sort (proposals.begin(), proposals.end(), [] (const Proposal& x, const Proposal& y) { return x.freq < y.freq; });
        state = proposals.empty() ? State::nothing : State::ready;
    }

private:
    using Bandwise = std::array<float, kB>;
    int needed() const noexcept { return (int) (6 * sr / hop); } // 6 s con las dos sonando
    static float tilt (int b) noexcept { return (float) (3 * std::log2 (std::max (1.0, bandHz (b) / 400))); }
    static double importance (int b) noexcept { const double f = bandHz (b); return f < 120 ? 0.6 : f < 400 ? 0.75 : f < 1000 ? 0.9 : f < 6000 ? 1.0 : 0.6; }
    // Sabiendo qué es cada una: se cede de lleno donde se entiende la que destaca, y poco en el cuerpo de la que cede.
    double weight (int b) const noexcept
    {
        const double f = bandHz (b), w = importance (b);
        if (star != nullptr && star->clear.has (f)) return std::max (0.95, w * 1.1);
        return w * (own != nullptr && own->body.has (f) ? 0.6 : 1.0) * (star != nullptr ? 0.8 : 1.0);
    }

    static Bandwise spread (const Bandwise& g) noexcept
    {
        Bandwise e = g;
        for (int k = 1; k < kB; ++k) e[(size_t) k] = std::max (e[(size_t) k], e[(size_t) k - 1] - 8);
        for (int k = kB - 2; k >= 0; --k) e[(size_t) k] = std::max (e[(size_t) k], e[(size_t) k + 1] - 17);
        return e;
    }
    // Lo que leerá el detector de la banda (paso banda con el mismo Q).
    static double detector (const Bandwise& V, double f, double q) noexcept
    {
        double p = 0; for (int k = 0; k < kB; ++k) { const double x = bandHz (k) / f, u = q * (x - 1 / x); p += std::pow (10, V[(size_t) k] / 10) / (1 + u * u); }
        return toDb (p);
    }

    void frame()
    {
        const auto spec = [&] (const std::vector<float>& x, std::vector<float>& re, std::vector<float>& im) { for (int i = 0; i < N; ++i) tmp[(size_t) i] = x[(size_t) i] * win[(size_t) i]; fft.forward (tmp.data(), re.data(), im.data()); };
        spec (a, ar, ai); spec (b, br, bi); spec (c0, cr, ci);
        double ea = 0, eb = 0; Bandwise A, B; A.fill (-120); B.fill (-120);
        std::array<double, kB> pa {}, pb {};
        for (int k = 1; k <= N / 2; ++k)
        {
            const double x = ar[(size_t) k] * ar[(size_t) k] + ai[(size_t) k] * ai[(size_t) k], y = br[(size_t) k] * br[(size_t) k] + bi[(size_t) k] * bi[(size_t) k];
            ea += x; eb += y;
            sxx[(size_t) k] += cr[(size_t) k] * cr[(size_t) k] + ci[(size_t) k] * ci[(size_t) k]; syy[(size_t) k] += y; sxyR[(size_t) k] += cr[(size_t) k] * br[(size_t) k] + ci[(size_t) k] * bi[(size_t) k]; sxyI[(size_t) k] += ci[(size_t) k] * br[(size_t) k] - cr[(size_t) k] * bi[(size_t) k];
        }
        // Reparto en bandas: cada raya cuenta en proporción a lo que cae dentro.
        const double hz = sr / N;
        for (int b2 = 0; b2 < kB; ++b2)
        {
            const double l = bandHz (b2) * std::exp2 (-0.1) / hz, h = bandHz (b2) * std::exp2 (0.1) / hz;
            for (int k = std::max (1, (int) std::floor (l + 0.5)); k <= std::min (N / 2, (int) std::floor (h + 0.5)); ++k)
            {
                const double in = std::min (h, k + 0.5) - std::max (l, k - 0.5); if (in <= 0) continue;
                pa[(size_t) b2] += in * (ar[(size_t) k] * ar[(size_t) k] + ai[(size_t) k] * ai[(size_t) k]); pb[(size_t) b2] += in * (br[(size_t) k] * br[(size_t) k] + bi[(size_t) k] * bi[(size_t) k]);
            }
            A[(size_t) b2] = (float) toDb (pa[(size_t) b2] * scale); B[(size_t) b2] = (float) toDb (pb[(size_t) b2] * scale);
        }
        const double la = toDb (ea * scale), lb = toDb (eb * scale);
        voiceTop = std::max (voiceTop - 0.01, lb);
        if (lb < -65) return;
        ++frames;
        // Logic, con «Cadena lateral: No», puede mandar una copia de la propia pista.
        // Dos pistas distintas nunca son coherentes en todo el espectro; una copia, sí.
        if (frames >= 12 && la > -65)
        {
            double num = 0, den = 0; for (int k = 2; k < N / 2; ++k) { const double w = std::sqrt (sxx[(size_t) k] * syy[(size_t) k]); if (w <= 0) continue; num += (sxyR[(size_t) k] * sxyR[(size_t) k] + sxyI[(size_t) k] * sxyI[(size_t) k]) / w; den += w; }
            if (den > 0 && num / den > 0.8) { state = State::copy; mine.clear(); other.clear(); return; }
        }
        if (state != State::listening) state = State::listening;
        if (la < -65 || lb < voiceTop - 25) return;
        mine.push_back (A); other.push_back (B);
        if ((int) mine.size() >= needed()) analyse();
    }

    double sr = 48000, scale = 1, voiceTop = -100; int fill = 0, frames = 0;
    RealFft fft; std::vector<float> win, a, b, c0, ar, ai, br, bi, cr, ci, tmp; std::vector<double> sxyR, sxyI, sxx, syy;
    std::vector<Bandwise> mine, other; State state = State::waiting;
};
} // namespace matiz
