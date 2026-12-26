// Pruebas del motor de Terso: señales sintéticas con resonancias conocidas.
#include "dsp/TersoEngine.h"
#include <cstdio>
#include <memory>
#include <random>

using namespace terso;
using Buf = std::vector<float>;
static int failures = 0;
static void check (bool ok, const char* what, double v = 0) { std::printf ("%s  %s  (%.4g)\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }

static Buf peak (const Buf& x, double sr, double f, double Q, double g)
{
    const double A = std::pow (10, g / 40), w = 2 * M_PI * f / sr, a = std::sin (w) / 2 / Q, a0 = 1 + a / A;
    const double b0 = (1 + a * A) / a0, b1 = -2 * std::cos (w) / a0, b2 = (1 - a * A) / a0, a2 = (1 - a / A) / a0;
    double z1 = 0, z2 = 0; Buf y (x.size());
    for (size_t i = 0; i < x.size(); ++i) { const double v = b0 * x[i] + z1; z1 = b1 * x[i] - b1 * v + z2; z2 = b2 * x[i] - a2 * v; y[i] = (float) v; }
    return y;
}
// "Voz": armónicos con vibrato, caída 1/k y formantes anchos.
static Buf voice (double sr, double secs, double f0)
{
    Buf x ((size_t) (sr * secs)); std::mt19937 g (3); std::normal_distribution<float> nd (0, 0.0006f); double ph = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / sr, f = f0 * std::pow (2, 0.3 * std::sin (2 * M_PI * 5.5 * t) / 12); ph += f / sr;
        double v = 0; for (int k = 1; k * f < std::min (15000.0, sr * 0.45); ++k) v += std::cos (2 * M_PI * k * ph) / k;
        x[i] = (float) (0.05 * v) + nd (g);
    }
    return peak (peak (peak (x, sr, 700, 1.5, 7), sr, 1200, 1.8, 6), sr, 2700, 2.0, 5);
}
struct Run { Buf l, r; std::array<float, Engine::kMaxBands> cut {}; float meanMax = 0; int bands = 0; };
static Run run (const Settings& s, double sr, Buf l, Buf r = {}, int block = 512, const Buf* sc = nullptr, bool randomBlocks = false)
{
    auto e = std::make_unique<Engine>(); e->prepare (sr); e->setSettings (s);
    Run o; std::mt19937 g (5); int cnt = 0; const int n = (int) l.size();
    for (int p = 0; p < n;)
    {
        const int c = std::min (n - p, randomBlocks ? 1 + (int) (g() % 700) : block);
        float* io[2] = { l.data() + p, r.empty() ? nullptr : r.data() + p };
        const float* sp[1] = { sc ? sc->data() + p : nullptr };
        e->process (io, r.empty() ? 1 : 2, c, sc ? sp : nullptr, sc ? 1 : 0);
        p += c;
        if (p > n / 3) { ++cnt; for (int b = 0; b < Engine::kMaxBands; ++b) o.cut[(size_t) b] += e->uiCut[(size_t) b]; o.meanMax += e->uiMaxCut; }
    }
    for (auto& v : o.cut) v /= (float) std::max (1, cnt);
    o.meanMax /= (float) std::max (1, cnt); o.l = std::move (l); o.r = std::move (r); o.bands = e->getNumBands();
    return o;
}
static float cutAt (const Run& r, double f) { const int b = (int) std::lround (24 * std::log2 (f / 40)); float m = 0; for (int i = b - 2; i <= b + 2; ++i) m = std::max (m, r.cut[(size_t) i]); return m; }
static double rmsDiff (const Buf& a, const Buf& b, int delay)
{
    double s = 0; size_t n = 0; for (size_t i = (size_t) delay; i < a.size(); ++i, ++n) { const double d = a[i] - b[i - (size_t) delay]; s += d * d; } return std::sqrt (s / (double) n);
}

int main()
{
    Settings base; base.amount = 60;

    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const double secs = sr > 100000 ? 1.5 : 3.0;
        std::printf ("-- %.0f Hz\n", sr);
        const auto v = voice (sr, secs, 150), h = voice (sr, secs, 310);
        const auto rv = run (base, sr, v), rh = run (base, sr, h);
        check (rv.meanMax < 2.5f, "voz limpia grave casi intacta (corte max medio dB)", rv.meanMax);
        check (rh.meanMax < 2.5f, "voz limpia aguda casi intacta", rh.meanMax);
        const auto bad = run (base, sr, peak (v, sr, 3100, 10, 12));
        check (cutAt (bad, 3100) > 2.0f, "resonancia en 3,1 kHz recortada", cutAt (bad, 3100));
        check (cutAt (bad, 3100) > 3 * std::max (cutAt (bad, 1600), cutAt (bad, 6000)), "y solo ahí", cutAt (bad, 1600));

        Settings z = base; z.amount = 0;
        auto o = run (z, sr, v); Engine e; e.prepare (sr);
        check (rmsDiff (o.l, v, e.getLatency (false)) == 0.0, "cantidad 0 = señal intacta con la latencia declarada", rmsDiff (o.l, v, e.getLatency (false)));
        z.live = true; o = run (z, sr, v);
        check (rmsDiff (o.l, v, 0) == 0.0, "Directo: latencia 0 real", 0);
        Settings lv = base; lv.live = true;
        const auto bl = run (lv, sr, peak (v, sr, 3100, 10, 12));
        check (cutAt (bl, 3100) > 1.8f, "Directo también recorta", cutAt (bl, 3100));
    }

    const double sr = 48000; const int lat = [] { Engine e; e.prepare (48000); return e.getLatency (false); }();
    const auto v = peak (voice (sr, 3, 150), sr, 3100, 10, 12);

    {   // Tiempo real y bounce: el resultado no depende del buffer.
        const auto a = run (base, sr, v, {}, 64), b = run (base, sr, v, {}, 4096), c = run (base, sr, v, {}, 0, nullptr, true);
        check (a.l == b.l && a.l == c.l, "mismo audio exacto con cualquier buffer", rmsDiff (a.l, b.l, 0));
    }
    {   // El filtro aplicado de verdad baja lo que dice el medidor.
        Settings s = base; s.attackMs = 1; s.releaseMs = 1; Buf x = v; const auto o = run (s, sr, x);
        const auto g = [&] (const Buf& y, double f, size_t off) { double re = 0, im = 0, e = 0; for (size_t i = off; i + 2048 < y.size(); i += 1024) { re = im = 0; for (size_t k = 0; k < 2048; ++k) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * k / 2048.); re += w * y[i + k] * std::cos (2 * M_PI * f * k / sr); im += w * y[i + k] * std::sin (2 * M_PI * f * k / sr); } e += re * re + im * im; } return 10 * std::log10 (e); };
        double best = 0; for (double f = 3000; f < 3200; f += 25) best = std::min (best, g (o.l, f, 48000 + (size_t) lat) - g (v, f, 48000));
        check (best < -2.0, "energía real reducida en la resonancia (dB)", best);
    }
    {   // Delta + procesado = original.
        Settings s = base; const auto w = run (s, sr, v); s.delta = true; const auto d = run (s, sr, v); Buf sum (v.size());
        for (size_t i = 0; i < sum.size(); ++i) sum[i] = w.l[i] + d.l[i];
        check (rmsDiff (sum, v, lat) < 1.0e-7, "lo que quita + lo que deja = original", rmsDiff (sum, v, lat));
        s = base; s.bypass = true; const auto y = run (s, sr, v); check (rmsDiff (y.l, v, lat) == 0.0, "comparar (bypass) = original exacto", 0);
        s = base; s.maxCutDb = 2; const auto t = run (s, sr, v); check (t.meanMax <= 2.0f, "el tope se respeta", t.meanMax);
        s = base; s.mix = 0; const auto m = run (s, sr, v); check (rmsDiff (m.l, v, lat) < 1e-7, "mezcla 0 = original", 0);
        s = base; s.lowHz = 5000; const auto zz = run (s, sr, v); check (cutAt (zz, 3100) < 0.1f, "fuera de la zona no actúa", cutAt (zz, 3100));
        s = base; s.nodes[0] = { true, 3100, -12, 1 }; const auto pr = run (s, sr, v); check (cutAt (pr, 3100) < 0.1f, "un nodo a -12 protege", cutAt (pr, 3100));
        s.nodes[0].weightDb = 6; const auto up = run (s, sr, v); check (cutAt (up, 3100) > cutAt (w, 3100) * 1.2f, "un nodo a +6 refuerza", cutAt (up, 3100));
    }
    {   // Estéreo, medio/lado y sidechain.
        const auto clean = voice (sr, 3, 150); const auto mono = run (base, sr, v);
        const auto st = run (base, sr, v, v); check (rmsDiff (st.l, mono.l, 0) < 1e-6 && st.l == st.r, "estéreo con lo mismo en los dos lados = mono", rmsDiff (st.l, mono.l, 0));
        Settings s = base; s.link = 0; const auto un = run (s, sr, v, clean);
        double e = rmsDiff (un.r, clean, lat), f = rmsDiff (un.l, v, lat); check (e < 0.25 * f, "enlace 0: cada canal por su cuenta", e / f);
        s = base; s.midSide = true; s.amount = 0; const auto msr = run (s, sr, v, clean); check (rmsDiff (msr.l, v, lat) < 1e-7 && rmsDiff (msr.r, clean, lat) < 1e-7, "M/S reconstruye", rmsDiff (msr.l, v, lat));
        s = base; s.sidechain = true; const auto si = run (s, sr, v); check (rmsDiff (si.l, v, lat) == 0.0, "sidechain sin señal: no hace nada", 0);
        const auto sc = run (s, sr, clean, {}, 512, &v); check (cutAt (sc, 3100) > 2.0f, "sidechain: recorta donde manda la otra pista", cutAt (sc, 3100));
    }
    {   // Eses: ruido agudo fuerte tras voz.
        Buf x = voice (sr, 3, 150); std::mt19937 g (9); std::normal_distribution<float> nd (0, 0.25f);
        Buf n (x.size()); for (auto& q : n) q = nd (g); n = peak (n, sr, 7000, 1.0, 12); double lp = 0;
        for (size_t i = 0; i < x.size(); ++i) { lp += 0.35 * (n[i] - lp); if ((i / 9600) % 5 == 4) x[i] = (float) (n[i] - lp) * 0.6f; }
        Settings s = base; s.amount = 0; s.sibilance = 60; const auto o = run (s, sr, x);
        double a = 0, b = 0, c = 0, d = 0; for (size_t i = 48000; i + (size_t) lat < x.size(); ++i) { const size_t ph = i % 48000; const double q = x[i], w = o.l[i + (size_t) lat]; if (ph > 40000) { a += q * q; b += w * w; } else if (ph > 6000 && ph < 36000) { c += q * q; d += w * w; } }
        check (10 * std::log10 (b / a) < -2.5, "Eses baja las eses (dB)", 10 * std::log10 (b / a)); check (std::abs (10 * std::log10 (d / c)) < 0.2, "y no toca las vocales (dB)", 10 * std::log10 (d / c));
    }
    {   // Uso general: material que no es una voz.
        std::mt19937 g (21); std::normal_distribution<float> nd (0, 1);
        Buf pink (144000); double a = 0, b = 0, c = 0;
        for (auto& q : pink) { const double w = nd (g); a = 0.99765 * a + w * 0.0990460; b = 0.963 * b + w * 0.2965164; c = 0.57 * c + w * 1.0526913; q = (float) (0.03 * (a + b + c + w * 0.1848)); }
        const auto pn = run (base, sr, pink); check (pn.meanMax < 2.5f, "ruido rosa casi intacto", pn.meanMax);
        const auto pr = run (base, sr, peak (pink, sr, 2400, 8, 12)); check (cutAt (pr, 2400) > 3.0f, "resonancia en material sin tono", cutAt (pr, 2400));
        Buf dr (144000, 0.0f); for (size_t i = 0; i < dr.size(); ++i) dr[i] = nd (g) * 0.3f * (float) std::exp (-(double) (i % 12000) / 1500.0);
        const auto drc = run (base, sr, peak (dr, sr, 900, 12, 14)), drl = run (base, sr, dr); check (cutAt (drc, 900) > cutAt (drl, 900) + 2.5f, "anillo de una caja", cutAt (drc, 900));
        Buf ch (144000, 0.0f); for (double f : { 130.8, 196.0, 261.6, 329.6, 392.0 }) for (int k = 1; k * f < 9000; ++k) for (size_t i = 0; i < ch.size(); ++i) ch[i] += (float) (0.03 / k * std::sin (2 * M_PI * std::fmod (k * f * (double) i / sr, 1.0) + k));
        const auto cc = run (base, sr, ch), cr = run (base, sr, peak (ch, sr, 2500, 10, 12));
        check (cutAt (cr, 2500) > cutAt (cc, 2500) + 2.0f, "resonancia dentro de un acorde", cutAt (cr, 2500));
        check (cutAt (cc, 130.8) < 1.0f, "la nota más grave del acorde no se toca", cutAt (cc, 130.8));
        Buf q = v; for (auto& s1 : q) s1 *= 0.03f; const auto lo = run (base, sr, q), hi2 = run (base, sr, v);
        check (std::abs (cutAt (lo, 3100) - cutAt (hi2, 3100)) < 0.3f, "Natural actúa igual 30 dB más bajo", cutAt (lo, 3100) - cutAt (hi2, 3100));
    }
    {   // Robustez: basura, silencio y cambios de ajustes sin clics.
        Buf x = v; x[5000] = NAN; x[6000] = INFINITY; const auto o = run (base, sr, x); bool fin = true; for (float q : o.l) fin = fin && std::isfinite (q); check (fin, "NaN e infinito no rompen el sonido");
        Buf z (96000, 0.0f); const auto s0 = run (base, sr, z); double m = 0; for (float q : s0.l) m = std::max (m, (double) std::abs (q)); check (m == 0, "silencio = silencio", m);
        Buf t (144000); for (size_t i = 0; i < t.size(); ++i) t[i] = 0.3f * (float) std::sin (2 * M_PI * 200 * (double) i / sr);
        auto e = std::make_unique<Engine>(); e->prepare (sr); Settings s = base; std::mt19937 g (2); double jump = 0, prev = 0, prev2 = 0;
        for (size_t p = 0; p + 256 <= t.size(); p += 256)
        {
            if ((p / 256) % 20 == 0) { s.amount = (float) (g() % 100); s.detail = (float) (g() % 100); s.delta = false; s.mix = (float) (g() % 100); s.outDb = -(float) (g() % 6); s.bypass = g() % 2; s.lowHz = 80 + (float) (g() % 400); e->setSettings (s); }
            float* io[1] = { t.data() + p }; e->process (io, 1, 256);
            for (size_t i = p; i < p + 256; ++i) { if (i > 4000) jump = std::max (jump, std::abs (t[i] - 2 * prev + prev2)); prev2 = prev; prev = t[i]; }
        }
        check (jump < 0.004, "mover los mandos no produce clics (2.a diferencia)", jump);
    }
    std::printf ("%d fallos\n", failures);
    return failures ? 1 : 0;
}
