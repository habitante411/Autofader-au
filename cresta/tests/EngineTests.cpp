// Pruebas del motor de Cresta (sin JUCE).
#include "dsp/PeakEngine.h"
#include <cstdio>
#include <random>
using namespace cresta;
static int failures = 0;
#define CHECK(c, ...) do { if (! (c)) { ++failures; std::printf ("FALLO línea %d: ", __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

static std::vector<float> take (int fs, const std::vector<float>& notesDb, double lead = 0.5)
{
    std::vector<float> x ((size_t) ((lead + 0.5 * (double) notesDb.size() + 0.5) * fs), 0.0f);
    for (size_t k = 0; k < notesDb.size(); ++k)
    {
        const int n = (int) (0.35 * fs), at = (int) ((lead + 0.5 * (double) k) * fs);
        const double f = 180.0 + 13.0 * (double) k;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / fs, e = std::min (1.0, t / 0.02) * std::min (1.0, (0.35 - t) / 0.08);
            x[(size_t) (at + i)] = (float) (std::pow (10.0, notesDb[k] / 20.0) * e * std::sin (2 * M_PI * f * t));
        }
    }
    return x;
}

struct Rig
{
    PeakEngine e; int fs; EngineSettings s;
    explicit Rig (int f) : fs (f) { e.prepare (fs, 1); }
    std::vector<float> run (const std::vector<float>& x, std::int64_t pos, int block = 512, bool playing = true)
    {
        const size_t lat = (size_t) e.getLatencySamples();
        auto y = x; y.resize (x.size() + lat, 0.0f);
        for (size_t p = 0; p < y.size(); p += (size_t) block)
        { float* c = y.data() + p; e.process (&c, 1, (int) std::min ((size_t) block, y.size() - p), playing ? pos + (std::int64_t) p : -1, s); }
        y.erase (y.begin(), y.begin() + (std::ptrdiff_t) lat); return y;
    }
    Analysis learn (const std::vector<float>& x, std::int64_t pos, const std::vector<Edit>& ed = {}, AnalysisSettings as = { true, 0, 0 })
    {
        e.startCapture(); run (x, pos);
        auto p = std::make_unique<Plan>(); p->env = e.finishCapture();
        auto a = analyse (p->env, as, ed); p->peaks = a.peaks; p->referenceDb = a.referenceDb;
        e.publish (std::move (p)); return a;
    }
};
static float peakDb (const std::vector<float>& x, double a, double b, int fs)
{ float m = 0; for (size_t i = (size_t) (a * fs); i < std::min (x.size(), (size_t) (b * fs)); ++i) m = std::max (m, std::abs (x[i])); return 20 * std::log10 (std::max (m, 1e-6f)); }

int main()
{
    std::vector<float> notes { -20, -19, -21, -18, -10, -20, -19, -18, -30, -20, -18, -6, -19, -18, -20, -19, -18, -20, -19, -18 };
    for (int fs : { 44100, 48000, 96000 })
    {
        const auto x = take (fs, notes); Rig r (fs);
        const auto pos = (std::int64_t) fs * 37 + 123;
        const auto a = r.learn (x, pos);
        CHECK (a.peaks.size() == 2, "%d Hz: %d picos", fs, (int) a.peaks.size());
        CHECK (a.referenceDb > -20.5f && a.referenceDb < -17, "referencia %.1f", a.referenceDb);
        for (int block : { 64, 511, 2048 })
        {
            const auto y = r.run (x, pos, block);
            for (size_t k = 0; k < notes.size(); ++k)
            {
                const double t = 0.5 + 0.5 * (double) k; const float in = peakDb (x, t, t + 0.4, fs), out = peakDb (y, t, t + 0.4, fs);
                float want = 0; for (auto& p : a.peaks) if (p.levelDb > notes[k] - 0.5f && p.levelDb < notes[k] + 0.5f) want = p.recommendedDb;
                CHECK (std::abs (in - out - want) < 0.05f, "%d Hz bloque %d nota %d: baja %.2f, esperado %.2f", fs, block, (int) k, in - out, want);
            }
            // Dentro de la nota la ganancia es constante: misma forma de onda.
            const auto& p = a.peaks[1]; const double g = std::pow (10.0, -p.recommendedDb / 20);
            double err = 0; for (size_t i = (size_t) (6.05 * fs); i < (size_t) (6.25 * fs); ++i) err = std::max (err, std::abs ((double) y[i] - g * x[i]));
            CHECK (err < 1e-4, "ganancia no constante: %g", err);
            // Fuera de los picos, intacto.
            double d = 0; for (size_t i = 0; i < (size_t) (2.3 * fs); ++i) d = std::max (d, std::abs ((double) y[i] - x[i]));
            CHECK (d == 0, "toca fuera de los picos: %g", d);
        }
        CHECK (r.e.getMismatched() == 0, "falsas discrepancias %d", r.e.getMismatched());

        // Empezar a mitad de la toma.
        { const size_t from = (size_t) (6.1 * fs); std::vector<float> half (x.begin() + (std::ptrdiff_t) from, x.end());
          const auto y = r.run (half, pos + (std::int64_t) from); CHECK (std::abs (peakDb (half, 0.02, 0.15, fs) - peakDb (y, 0.02, 0.15, fs) - a.peaks[1].recommendedDb) < 0.1f, "arranque a mitad del pico"); }
        // Audio desplazado 20 ms: se realinea. Otro audio en esa posición: no se toca.
        { auto late = x; late.insert (late.begin(), (size_t) (fs / 50), 0.0f); const auto y = r.run (late, pos);
          CHECK (std::abs (peakDb (late, 6, 6.4, fs) - peakDb (y, 6, 6.4, fs) - a.peaks[1].recommendedDb) < 0.1f, "no realinea 20 ms"); }
        { auto other = take (fs, { -18, -12, -25, -14, -30, -12, -19, -25, -13, -20, -30, -22, -12 }, 0.3); const auto y = r.run (other, pos);
          double d = 0; for (size_t i = 0; i < other.size(); ++i) d = std::max (d, std::abs ((double) y[i] - other[i]));
          CHECK (d == 0 && r.e.getMismatched() > 0, "aplica picos a otro audio: %g", d); }
        { const auto y = r.run (x, 0, 512, false); CHECK (y == x, "parado debe pasar intacto"); }
        { r.s.listenRemoved = true; r.e.prepare (fs, 1); auto d = r.run (x, pos); r.s.listenRemoved = false; r.e.prepare (fs, 1); auto y = r.run (x, pos);
          double e = 0; for (size_t i = 0; i < x.size(); ++i) e = std::max (e, std::abs ((double) d[i] + y[i] - x[i])); CHECK (e < 1e-5, "lo que quita + resultado != original: %g", e); }
        { r.s.bypassed = true; r.e.prepare (fs, 1); CHECK (r.run (x, pos) == x, "bypass"); r.s.bypassed = false; }
    }

    // Decisiones del usuario.
    const int fs = 48000; const auto x = take (fs, notes); Rig r (fs); const auto base = r.learn (x, 0); CHECK (base.peaks.size() == 2, "base");
    r.e.startCapture(); r.run (x, 0); const auto env = r.e.finishCapture();
    AnalysisSettings as { true, 0, 0 };
    const auto& loud = base.peaks[1];
    { Edit e; e.ms = loud.top; e.reductionDb = 9; const auto a = analyse (env, as, { e }); CHECK (a.peaks[1].reduction (1) == 9 && a.peaks[1].reduction (0.5f) == 9, "valor a mano"); CHECK (a.peaks[0].reduction (0.5f) == 0.5f * a.peaks[0].recommendedDb, "cantidad"); }
    { Edit e; e.ms = loud.top; e.active = false; CHECK (analyse (env, as, { e }).peaks[1].reduction (1) == 0, "desactivar"); e.removed = true; CHECK (analyse (env, as, { e }).peaks.size() == 1, "quitar"); }
    { Edit e; e.added = true; e.start = 1000; e.end = 1300; e.ms = 1100; e.reductionDb = 3; const auto a = analyse (env, as, { e }); CHECK (a.peaks.size() == 3 && a.peaks[0].added && a.peaks[0].start == 1000 && a.peaks[0].end == 1300, "marquesina"); }
    { Edit e; e.added = true; e.start = loud.start - 100; e.end = loud.top + 20; e.ms = loud.top; const auto a = analyse (env, as, { e }); CHECK (a.peaks.size() == 2 && a.peaks[1].added, "marquesina sobre un pico lo sustituye"); }
    { auto w = as; w.regionMs = 40; auto n = as; n.regionMs = -30; const auto a = analyse (env, w, {}), b = analyse (env, n, {});
      CHECK (a.peaks[1].start == loud.start - 40 && a.peaks[1].end == loud.end + 40, "ensanchar"); CHECK (b.peaks[1].end - b.peaks[1].start < loud.end - loud.start, "estrechar");
      w.regionMs = 2000; const auto c = analyse (env, w, {}); CHECK (c.peaks.size() == 2 && c.peaks[0].end <= c.peaks[1].start, "sin solaparse"); }
    { AnalysisSettings t { false, -8, 0 }; CHECK (analyse (env, t, {}).peaks.size() == 1, "umbral alto"); t.thresholdDb = -19.5f; const auto a = analyse (env, t, {}); CHECK (a.peaks.size() > 8, "umbral bajo"); for (auto& p : a.peaks) CHECK (p.recommendedDb >= 0, "recomendación negativa"); }
    { std::vector<std::uint8_t> z (5000, 0); Envelope s; s.pos = z; s.neg = z; s.combine(); CHECK (! analyse (s, as, {}).valid, "silencio"); CHECK (! analyse ({}, as, {}).valid, "vacío"); }

    // Colocar un archivo en la línea de tiempo: desde cualquier punto, con otro volumen y sin confundirse.
    {
        // Notas de duración irregular, como una voz (una serie regular se repite y Cresta espera a oír más).
        std::vector<float> x ((size_t) fs * 12, 0.0f); std::mt19937 rnd (3); for (int at = fs / 2, k = 0; at < fs * 11; ++k) { const int len = (int) (fs * (0.1 + 0.05 * (double) (rnd() % 9))); const double a = std::pow (10.0, (-26.0 + (double) (rnd() % 17)) / 20); for (int i = 0; i < len; ++i) { const double t = (double) i / fs; x[(size_t) (at + i)] = (float) (a * std::min ({ 1.0, t / 0.02, (double) (len - i) / fs / 0.05 }) * std::sin (6.2831853 * (170 + k * 9) * t)); } at += len + (int) (fs * 0.03 * (double) (rnd() % 8)); }
        Rig s (fs); s.e.startCapture(); s.run (x, 0); Envelope file = s.e.finishCapture(); file.startMs = 0;
        for (int from : { 0, 1200, 3003 }) for (float gain : { 1.0f, 0.5f, 1.6f })
        {
            auto y = x; for (auto& v : y) v *= gain; y.insert (y.begin(), 48 * 3000 + 17, 0.0f); Rig p (fs);
            std::vector<float> part (y.begin() + 48 * (1500 + from), y.begin() + 48 * (1500 + from) + 48 * 7500); p.run (part, 48LL * (100000 + 1500 + from));
            const auto live = p.e.recent (12000); const auto f = align (file, live);
            CHECK (f.found && std::abs ((double) f.startMs - 103000) <= 3, "colocar desde %d: %d, %d", from, f.found, (int) f.startMs); CHECK (std::abs (f.gainDb - 20 * std::log10 (gain)) < 0.4f, "ganancia %.2f", f.gainDb);
        }
        Rig p (fs); p.run (take (fs, { -18, -30, -12, -25, -14, -33, -12, -29, -25, -13 }, 0.37), 0); CHECK (! align (file, p.e.recent (12000)).found, "coloca otra toma");
        Rig q (fs); q.run (std::vector<float> (fs * 4, 0.0f), 0); CHECK (! align (file, q.e.recent (12000)).found, "coloca silencio");
    }

    // Aleatorio: nunca se solapan, siempre en orden y ninguna nota se hunde bajo la referencia.
    std::mt19937 rng (7);
    for (int round = 0; round < 300; ++round)
    {
        Envelope e; e.startMs = (std::int64_t) (rng() % 5000); float v = 120;
        for (int i = 0; i < 6000; ++i) { v = std::clamp (v + (float) ((int) (rng() % 41) - 20), 0.0f, 250.0f); e.pos.push_back ((std::uint8_t) v); } e.neg = e.pos; e.combine();
        std::vector<Edit> ed; for (int i = 0; i < 6; ++i) { Edit d; d.ms = e.startMs + (std::int64_t) (rng() % 6000); d.start = rng() % 2 ? d.ms - (std::int64_t) (rng() % 300) : -1; d.end = d.ms + (std::int64_t) (rng() % 300); d.added = rng() % 2; d.removed = rng() % 4 == 0; ed.push_back (d); }
        AnalysisSettings t { rng() % 2 == 0, -40.0f + (float) (rng() % 40), (float) ((int) (rng() % 300) - 100) };
        const auto a = analyse (e, t, ed);
        for (size_t i = 0; i < a.peaks.size(); ++i) { auto& p = a.peaks[i]; CHECK (p.start <= p.top && p.top <= p.end && p.start >= e.startMs && p.end < e.endMs(), "límites %d", round); if (i) CHECK (a.peaks[i - 1].end <= p.start, "solape %d", round); }
    }
    std::printf (failures ? "%d fallos\n" : "Todo correcto\n", failures);
    return failures != 0;
}
