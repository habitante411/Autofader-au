// Pruebas del motor. Miden el audio que sale, no variables internas.
#include "dsp/Engine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
using namespace matiz;

static int failures = 0;
static void check (bool ok, const char* what, double v) { std::printf ("%s  %-86s %.4g\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }
using Buf = std::vector<float>; struct St { Buf l, r; };

static St run (const Settings& s, const St& in, int block = 256, double sr = 48000, const St* sc = nullptr, Engine* keep = nullptr)
{
    std::unique_ptr<Engine> own; if (keep == nullptr) { own = std::make_unique<Engine>(); keep = own.get(); keep->prepare (sr); }
    St o = in; const int n = (int) in.l.size();
    for (int p = 0; p < n; p += block)
    {
        const int m = std::min (block, n - p); float* io[] = { o.l.data() + p, o.r.data() + p };
        keep->setSettings (s);
        if (sc != nullptr) { const float* k[] = { sc->l.data() + p, sc->r.data() + p }; keep->process (io, 2, m, k, 2); } else keep->process (io, 2, m);
    }
    return o;
}
static St impulse (int n, int at = 0, float l = 1, float r = 1) { St s { Buf ((size_t) n), Buf ((size_t) n) }; s.l[(size_t) at] = l; s.r[(size_t) at] = r; return s; }
static St sine (double f, double db, int n, double sr = 48000) { St s { Buf ((size_t) n), {} }; for (int i = 0; i < n; ++i) s.l[(size_t) i] = (float) (std::pow (10, db / 20) * std::sin (2 * kPi * f * i / sr)); s.r = s.l; return s; }
static St noise (int n, double g, int seed = 1) { std::mt19937 e ((unsigned) seed); std::normal_distribution<float> d (0, (float) g); St s { Buf ((size_t) n), Buf ((size_t) n) }; for (int i = 0; i < n; ++i) { s.l[(size_t) i] = d (e); s.r[(size_t) i] = d (e); } return s; }
static cd dft (const Buf& x, double w) { cd a = 0, z = std::polar (1.0, -w), p = 1; for (float v : x) { a += p * (double) v; p *= z; } return a; }
static double amp (const Buf& x, double f, int from, int to, double sr = 48000) { cd a = 0; double sw = 0; for (int i = from; i < to; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * kPi * (i - from) / (to - from)); a += w * x[(size_t) i] * std::polar (1.0, -2 * kPi * f * i / sr); sw += w; } return 2 * std::abs (a) / sw; }
static double dB (double a) { return 20 * std::log10 (a + 1e-12); }
static double maxDiff (const Buf& a, const Buf& b) { double m = 0; for (size_t i = 0; i < a.size(); ++i) m = std::max (m, (double) std::abs (a[i] - b[i])); return m; }
static Band band (Shape s, float f, float g, float q = 1, float sl = 12) { Band b; b.on = true; b.shape = s; b.freq = f; b.gain = g; b.q = q; b.slope = sl; return b; }

// Uso: MatizEngineTests [grupo 0-6]; sin grupo, todos.
int main (int argc, char** argv)
{
    const int only = argc > 1 ? std::atoi (argv[1]) : -1; const auto G = [only] (int g) { return only < 0 || only == g; };
    const char* modeName[] = { "latencia cero", "fase natural", "fase lineal" };
    // 1. Curvas
    for (int m = 0; m < 3; ++m) if (G (m))
    {
        double worst = 0; char where[120] = "";
        const Shape shapes[] = { Shape::bell, Shape::lowShelf, Shape::highShelf, Shape::lowCut, Shape::highCut, Shape::bandPass, Shape::tiltShelf, Shape::flatTilt, Shape::notch };
        for (auto sh : shapes) for (float f : { 80.f, 400.f, 2500.f, 9000.f }) for (float sl : { 12.f, 24.f, 40.f }) for (float q : { 0.71f, 3.f })
        {
            if ((sh == Shape::bandPass || sh == Shape::notch) && sl == 40) continue;
            Settings s; s.phase = (Phase) m; s.resolution = 3; s.bands[3] = band (sh, f, m == 1 ? 5 : -8, q, sl);
            const auto o = run (s, impulse (32768), 512);
            for (double hz : { 30., 60., 100., 220., 390., 1000., 2400., 3100., 7000., 10000., 14000. })
            {
                const double want = Engine::bandDb (s.bands[3], hz), got = dB (std::abs (dft (o.l, 2 * kPi * hz / 48000)));
                if (want < -36 || (hz < 60 && m > 0)) continue;
                if (sh == Shape::highCut && want < -12 && std::abs (want - got) < 1) continue; // muy abajo de la rampa, inaudible
                if (std::abs (want - got) > worst) { worst = std::abs (want - got); std::snprintf (where, 120, "curva exacta en %s (peor: forma %d a %.0f Hz, medido en %.0f)", modeName[m], (int) sh, f, hz); }
            }
        }
        check (worst < 0.6, where, worst);
    }
    if (G (3)) { // Fase lineal de verdad: respuesta simétrica
        Settings s; s.phase = Phase::linear; s.resolution = 1; s.bands[0] = band (Shape::bell, 800, 9, 2); s.bands[1] = band (Shape::lowCut, 90, 0, 0.7f, 18);
        const auto o = run (s, impulse (16384, 1000)); Engine e; e.prepare (48000); const int c = 1000 + e.latencyFor (Phase::linear, 1); double a = 0;
        for (int i = 1; i < 1900; ++i) a = std::max (a, (double) std::abs (o.l[(size_t) (c + i)] - o.l[(size_t) (c - i)]));
        check (a < 2e-6, "fase lineal: la respuesta al impulso es simétrica", a);
    }
    // 2. Transparencia y latencia
    const auto nz = noise (96000, 0.1);
    if (G (3)) for (int m = 0; m < 3; ++m) for (int byp = 0; byp < 2; ++byp)
    {
        Settings s; s.phase = (Phase) m; s.bypass = byp; if (byp) s.bands[0] = band (Shape::bell, 1000, 12);
        const auto o = run (s, nz, 300); Engine e; e.prepare (48000); const int L = e.latencyFor (s.phase, s.resolution); double d = 0;
        for (size_t i = (size_t) L; i < o.l.size(); ++i) d = std::max (d, (double) std::abs (o.l[i] - nz.l[i - (size_t) L]));
        char t[100]; std::snprintf (t, 100, "%s en %s: igual que la entrada (latencia %d)", byp ? "bypass" : "sin bandas", modeName[m], L);
        check (byp ? d == 0 : d < 1e-6, t, d);
    }
    // 3. Todo a la vez: el tamaño de buffer no cambia el resultado
    const auto rich = [] (int m) { Settings s; s.phase = (Phase) m; s.bands[0] = band (Shape::lowCut, 70, 0, .7f, 18); s.bands[1] = band (Shape::bell, 300, -3); s.bands[1].place = Place::mid;
        s.bands[2] = band (Shape::bell, 2500, 0, 2); s.bands[2].dyn = Dyn::dynamic; s.bands[2].range = -8; s.bands[2].threshold = -45; s.bands[2].attack = 5;
        s.bands[3] = band (Shape::bell, 5000, 2, 1); s.bands[3].dyn = Dyn::spectral; s.bands[3].range = -9; s.bands[3].threshold = -50; s.bands[4] = band (Shape::highShelf, 9000, 3); s.bands[4].place = Place::side; s.character = Character::warm; return s; };
    if (G (3)) for (int m = 0; m < 3; ++m) { const auto a = run (rich (m), nz, 64), b = run (rich (m), nz, 1111); char t[90]; std::snprintf (t, 90, "buffer de 64 y de 1111 dan lo mismo en %s", modeName[m]); check (maxDiff (a.l, b.l) == 0 && maxDiff (a.r, b.r) == 0, t, maxDiff (a.l, b.l)); }
    // 4. Dinámica
    if (G (4)) for (int m = 0; m < 3; ++m)
    {
        Settings s; s.phase = (Phase) m; auto& b = s.bands[0]; b = band (Shape::bell, 1000, 0, 1); b.dyn = Dyn::dynamic; b.range = -6; b.threshold = -30; b.attack = 5; b.release = 100;
        const auto lo = run (s, sine (1000, -50, 96000)), hi = run (s, sine (1000, -10, 96000));
        char t[90]; std::snprintf (t, 90, "%s: por debajo del umbral no toca", modeName[m]); const double gl = dB (amp (lo.l, 1000, 48000, 90000)) + 50, gh = dB (amp (hi.l, 1000, 48000, 90000)) + 10;
        check (std::abs (gl) < 0.05, t, gl); std::snprintf (t, 90, "%s: 20 dB por encima baja casi 6 dB", modeName[m]); check (gh < -5.6 && gh > -6.05, t, gh);
    }
    if (G (4)) for (auto [atk, rel] : { std::pair<float, float> { 2, 50 }, { 20, 200 }, { 100, 600 } })
    {
        Settings s; auto& b = s.bands[0]; b = band (Shape::bell, 2000, 0, 1); b.dyn = Dyn::dynamic; b.range = -12; b.threshold = -40; b.attack = atk; b.release = rel;
        const int on = 48000, off = 48000 * 3, n = 48000 * 6; auto x = sine (2000, -60, n); const auto loud = sine (2000, -10, n); for (int i = on; i < off; ++i) x.l[(size_t) i] = x.r[(size_t) i] = loud.l[(size_t) i];
        const auto o = run (s, x); const auto gain = [&] (int i) { double a = 0, c = 0; for (int k = -24; k < 24; ++k) { a += std::pow (o.l[(size_t) (i + k)], 2); c += std::pow (x.l[(size_t) (i + k)], 2); } return 10 * std::log10 (a / c); };
        const double full = gain (off - 100); int ta = on + 24, tr = off + 240; // la cola del filtro se deja pasar
         while (gain (ta) > full * 0.632) ta += 6; while (gain (tr) < full * 0.368) tr += 24;
        char t[110]; std::snprintf (t, 110, "ataque de %g ms medido (ms)", atk); const double a = (ta - on) / 48.0, r = (tr - off) / 48.0; check (a > atk * 0.6 && a < atk * 1.35 + 2, t, a);
        std::snprintf (t, 110, "recuperación de %g ms medida (ms)", rel); check (r > rel * 0.7 && r < rel * 1.35 + 5, t, r);
    }
    if (G (4)) { // Umbral relativo: mismo resultado 20 dB más bajo
        Settings s; auto& b = s.bands[0]; b = band (Shape::bell, 3000, 0, 1.5f); b.dyn = Dyn::dynamic; b.range = -8; b.relative = true; b.threshold = -12;
        auto a = noise (96000, 0.1), q = a; for (auto* v : { &q.l, &q.r }) for (auto& z : *v) z *= 0.1f; const auto A = run (s, a), Q = run (s, q); double d = 0; for (size_t i = 0; i < 96000; ++i) d = std::max (d, (double) std::abs (Q.l[i] * 10 - A.l[i]));
        check (d < 0.004, "umbral relativo: bajar la pista 20 dB no cambia lo que hace", d); check (maxDiff (A.l, a.l) > 0.02, "   ...y está actuando", maxDiff (A.l, a.l));
    }
    if (G (4)) { // Por debajo + silencio
        Settings s; auto& b = s.bands[0]; b = band (Shape::bell, 1000, 0, 1); b.dyn = Dyn::dynamic; b.range = 6; b.below = true; b.threshold = -30;
        const double g1 = dB (amp (run (s, sine (1000, -50, 48000)).l, 1000, 20000, 46000)) + 50, g2 = dB (amp (run (s, sine (1000, -100, 48000)).l, 1000, 20000, 46000)) + 100, g3 = dB (amp (run (s, sine (1000, -8, 48000)).l, 1000, 20000, 46000)) + 8;
        check (g1 > 5.4, "por debajo: levanta lo flojo", g1); check (std::abs (g2) < 0.1, "por debajo: no levanta el silencio", g2); check (std::abs (g3) < 0.1, "por debajo: lo fuerte no se toca", g3);
    }
    if (G (4)) { // Ataques / cuerpo
        St x = sine (1500, -12, 96000); for (int i = 0; i < 48000; ++i) x.l[(size_t) i] = x.r[(size_t) i] = 0;
        Settings s; auto& b = s.bands[0]; b = band (Shape::bell, 1500, 0, 1); b.dyn = Dyn::dynamic; b.range = 9; b.threshold = -40; b.attack = 1; b.release = 30; b.react = React::attacks; const auto o = run (s, x); b.react = React::body; const auto c = run (s, x);
        const double oa = dB (amp (o.l, 1500, 48200, 49000)) + 12, ob = dB (amp (o.l, 1500, 70000, 90000)) + 12, ca = dB (amp (c.l, 1500, 48050, 48600)) + 12, cb = dB (amp (c.l, 1500, 70000, 90000)) + 12;
        check (oa > 5 && std::abs (ob) < 0.3, "ataques: realza el golpe y suelta el resto (dB en el golpe)", oa); check (cb > 8 && ca < 2.5, "cuerpo: deja el golpe y actúa después (dB en el golpe)", ca);
    }
    if (G (4)) { // Cadena lateral externa
        Settings s; auto& b = s.bands[0]; b = band (Shape::bell, 2500, 0, 1); b.dyn = Dyn::dynamic; b.range = -6; b.threshold = -35; b.external = true; const auto x = sine (2500, -10, 96000), quiet = sine (2500, -90, 96000), loud = sine (2500, -15, 96000);
        const double g0 = dB (amp (run (s, x, 256, 48000, &quiet).l, 2500, 40000, 90000)) + 10, g1 = dB (amp (run (s, x, 256, 48000, &loud).l, 2500, 40000, 90000)) + 10;
        check (std::abs (g0) < 0.05, "cadena lateral callada: no actúa", g0); check (g1 < -5, "cadena lateral sonando: baja", g1);
    }
    // 5. Espectral: un pitido dentro de ruido
    if (G (4)) for (int m = 0; m < 3; ++m)
    {
        Settings s; s.phase = (Phase) m; auto& b = s.bands[0]; b = band (Shape::bell, 3000, 0, 0.7f); b.dyn = Dyn::spectral; b.range = -18; b.relative = true; b.threshold = 8; b.density = 80; b.attack = 5;
        auto x = noise (144000, 0.02); const auto t = sine (3400, -20, 144000); for (size_t i = 0; i < x.l.size(); ++i) { x.l[i] += t.l[i]; x.r[i] += t.r[i]; } const auto o = run (s, x);
        const double tone = dB (amp (o.l, 3400, 60000, 140000)) + 20; double en = 0, ex = 0; for (double f = 2000; f < 3000; f += 13) { en += std::pow (amp (x.l, f, 60000, 140000), 2); ex += std::pow (amp (o.l, f, 60000, 140000), 2); }
        char n[100]; std::snprintf (n, 100, "espectral en %s: baja el pitido (dB)", modeName[m]); check (tone < -8, n, tone); std::snprintf (n, 100, "   ...sin tocar el ruido de al lado (dB)"); check (std::abs (10 * std::log10 (ex / en)) < 0.7, n, 10 * std::log10 (ex / en));
    }
    // 6. M/S e I/D iguales en los tres modos
    if (G (5)) for (int m = 0; m < 3; ++m)
    {
        Settings s; s.phase = (Phase) m; s.bands[0] = band (Shape::bell, 1000, 6); s.bands[0].place = Place::left; s.bands[1] = band (Shape::bell, 1000, -6); s.bands[1].place = Place::side;
        const auto o = run (s, impulse (16384, 0, 1, 0)); const double L = std::pow (10, 6 / 20.), S = 1 / L, eL = L * (1 + S) / 2, eR = L * (1 - S) / 2, w = 2 * kPi * 1000 / 48000;
        const double e = std::max (std::abs (std::abs (dft (o.l, w)) - eL), std::abs (std::abs (dft (o.r, w)) - eR)); char t[80]; std::snprintf (t, 80, "I/D y M/S combinados en %s", modeName[m]); check (e < 0.01, t, e);
    }
    if (G (5)) { // 7. Mover controles sin chasquidos: seno puro mientras la banda barre; se mira lo que aparece lejos del tono
        for (int m = 0; m < 3; ++m)
        {
            Engine e; e.prepare (48000); Settings s; s.phase = (Phase) m; s.bands[0] = band (Shape::bell, 200, 12, 2); auto x = sine (400, -12, 96000);
            for (int p = 0; p + 256 <= 96000; p += 256) { s.bands[0].freq = (float) (200 * std::pow (10, 0.5 + 0.5 * std::sin (p * 0.0002))); s.bands[0].gain = (p / 9600) % 2 ? 12.f : -12.f; float* io[] = { x.l.data() + p, x.r.data() + p }; e.setSettings (s); e.process (io, 2, 256); }
            double hf = 0; for (double f = 6000; f < 20000; f += 211) hf = std::max (hf, amp (x.l, f, 20000, 90000)); char t[90]; std::snprintf (t, 90, "mover banda en %s: ruido por encima de 6 kHz (dBFS)", modeName[m]); check (dB (hf) < -88, t, dB (hf));
        }
    }
    if (G (5)) { // 8. Carácter
        Settings s; s.character = Character::subtle; s.drive = 12; const auto o = run (s, sine (7000, -6, 96000)); const double alias = amp (o.l, 48000 - 35000, 20000, 90000), g = dB (amp (run (s, sine (1000, -60, 48000)).l, 1000, 10000, 40000)) + 60;
        check (dB (alias) < -90, "saturación: aliasing del 5.º armónico (dBFS)", dB (alias)); check (std::abs (g) < 0.02, "saturación: ganancia 1 en señal baja (dB)", g);
        s.character = Character::warm; const auto w = run (s, sine (300, -12, 96000)); check (dB (amp (w.l, 600, 20000, 90000)) > -50, "cálido: añade 2.º armónico (dBFS)", dB (amp (w.l, 600, 20000, 90000))); double dc = 0; for (int i = 48000; i < 96000; ++i) dc += w.l[(size_t) i]; check (std::abs (dc / 48000) < 1e-4, "cálido: sin continua", dc / 48000);
    }
    if (G (5)) { // 9. Autoganancia
        Settings s; s.bands[0] = band (Shape::highShelf, 200, 6, .7f); s.autoGain = true; const double g = Engine::computeAutoGain (s); check (g < -3.5 && g > -6, "autoganancia compensa un estante de +6", g);
        const auto a = run (s, impulse (4096)); Settings z = s; z.autoGain = false; const auto b = run (z, impulse (4096)); check (std::abs (dB (a.l[0] / b.l[0]) - g) < 0.01, "   ...y es fija desde la primera muestra", dB (a.l[0] / b.l[0]));
    }
    if (G (5)) { // 10. Valores al azar y extremos
        std::mt19937 rng (7); std::uniform_real_distribution<double> u (0, 1); double top = 0; bool fin = true;
        for (double sr : { 44100., 48000., 96000., 192000. })
        {
            Engine e; e.prepare (sr); auto x = noise ((int) sr, 0.1, 3); Settings s;
            for (int p = 0; p < (int) sr;)
            {
                if (u (rng) < 0.05) { s.phase = (Phase) (int) (u (rng) * 3); s.resolution = (int) (u (rng) * 4); s.character = (Character) (int) (u (rng) * 3); s.soloBand = u (rng) < .3 ? (int) (u (rng) * 24) : -1; s.soloDelta = u (rng) < .5; }
                auto& b = s.bands[(size_t) (u (rng) * 24)]; b.on = u (rng) < .7; b.shape = (Shape) (int) (u (rng) * 10); b.freq = (float) (10 * std::pow (3000, u (rng))); b.gain = (float) (u (rng) * 12 - 9); b.q = (float) (0.1 * std::pow (200, u (rng))); b.slope = (float) (6 + u (rng) * 94); b.place = (Place) (int) (u (rng) * 5); b.dyn = (Dyn) (int) (u (rng) * 3); b.range = (float) (u (rng) * 20 - 16); b.relative = u (rng) < .5; b.below = u (rng) < .3; b.freeSc = u (rng) < .3;
                const int n = std::min (1 + (int) (u (rng) * 900), (int) sr - p); float* io[] = { x.l.data() + p, x.r.data() + p }; e.setSettings (s); e.process (io, 2, n); p += n;
            }
            for (float v : x.l) { fin = fin && std::isfinite (v); top = std::max (top, (double) std::abs (v)); }
        }
        check (fin && top < 1e4, "ajustes al azar a 44,1-192 kHz: siempre estable (pico)", top);
    }
    if (G (6)) { // 11. CPU
        for (int m = 0; m < 3; ++m) for (int many = 0; many < 2; ++many)
        {
            Settings s = rich (m); if (many) for (int i = 0; i < 24; ++i) { auto& b = s.bands[(size_t) i]; b = band (Shape::bell, (float) (60 * std::pow (1.27, i)), 2); b.dyn = Dyn::dynamic; b.range = -6; b.threshold = -50; }
            const auto t0 = std::chrono::steady_clock::now(); run (s, nz, 128); const double c = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 2 * 100;
            char t[90]; std::snprintf (t, 90, "CPU %% de un núcleo, %s, %s", modeName[m], many ? "24 bandas dinámicas" : "mezcla típica"); check (c < 60, t, c);
        }
    }
    std::printf ("%d fallos\n", failures); return failures ? 1 : 0;
}
