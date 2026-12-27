// Pruebas del diagnóstico: se parte de una voz equilibrada, se le añade un defecto
// conocido y debe encontrarlo, en su sitio, sin inventar otros.
// Uso: MatizGoDiagnoseTests [voz.f32 (mono, 48 kHz)]
#include "dsp/Engine.h"
#include "dsp/Diagnose.h"
#include "dsp/LevelMatch.h"
#include <cstdio>
#include <random>
using namespace go;

static int failures = 0;
static void check (bool ok, const char* what, double v = 0) { std::printf ("%s  %-86s %.4g\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }
using Audio = std::vector<float>;
constexpr double sr = 48000;

// Ruido con el balance de una voz, en sílabas: sirve de toma «sin problemas»
static Audio balanced (int n, unsigned seed)
{
    matiz::RealFft fft (8192); std::mt19937 r (seed); std::uniform_real_distribution<float> u (0, 6.2831853f); Audio out ((size_t) n + 8192, 0.0f); std::vector<float> re (4097), im (4097), t (8192);
    for (int at = 0; at < n; at += 2048)
    {
        const double syl = 0.35 + 0.65 * std::pow (std::sin (at / sr * 6), 2);
        for (int k = 0; k <= 4096; ++k) { const double hz = std::max (1.0, k * sr / 8192), a = hz < 75 || hz > 19000 ? 0 : std::pow (10, (Diagnosis::voiceBalance (hz) - 10 * std::log10 (hz) - 62) / 20) * syl; const float ph = u (r); re[(size_t) k] = (float) (a * std::cos (ph)); im[(size_t) k] = (float) (a * std::sin (ph)); }
        im[0] = im[4096] = 0; fft.inverse (re.data(), im.data(), t.data()); for (int i = 0; i < 8192 && at + i < n; ++i) out[(size_t) (at + i)] += t[(size_t) i] * (float) (0.5 - 0.5 * std::cos (6.2831853 * i / 8192));
    }
    out.resize ((size_t) n); double e = 0; for (float x : out) e += x * x; const float g = (float) (0.08 / std::sqrt (e / n)); for (auto& x : out) x *= g; return out;
}
// Voz cantada: armónicos con el mismo balance. stay: parte del tiempo en la primera nota
static Audio sung (int n, std::vector<double> notes, double stay)
{
    Audio out ((size_t) n, 0.0f); double ph = 0, f = notes[0]; std::mt19937 r (5); std::normal_distribution<float> hiss (0, 1); int left = 0;
    for (int i = 0; i < n; ++i)
    {
        if (--left <= 0) { left = 14400; f = (r() % 1000) / 1000.0 < stay ? notes[0] : notes[1 + r() % (notes.size() - 1)]; }
        const double hz = f * (1 + 0.006 * std::sin (i / sr * 34)); ph += hz / sr; double v = 0; for (int k = 1; k * hz < 14000 && k < 60; ++k) v += std::pow (10, (Diagnosis::voiceBalance (k * hz) - 10 * std::log10 (k * hz) - 40) / 20) * std::sin (6.2831853 * std::fmod (ph * k, 1.0) + k * k);
        out[(size_t) i] = (float) (v * 0.3 * (0.4 + 0.6 * std::pow (std::sin (i / sr * 6), 2))) + 0.00005f * hiss (r);
    }
    double e = 0; for (float x : out) e += x * x; const float g = (float) (0.08 / std::sqrt (e / n)); for (auto& x : out) x *= g; return out;
}
static Audio with (const Audio& in, std::vector<Band> bands)
{
    matiz::Engine e; e.prepare (sr); matiz::Settings s; for (size_t i = 0; i < bands.size(); ++i) { bands[i].on = true; s.bands[i] = bands[i]; } e.setSettings (s); auto out = in; auto copy = in;
    for (size_t at = 0; at < in.size(); at += 512) { const int n = (int) std::min<size_t> (512, in.size() - at); float* io[2] = { out.data() + at, copy.data() + at }; e.process (io, 2, n); } return out;
}
static Band bell (float hz, float gain, float q = 1, Shape s = Shape::bell) { Band b; b.freq = hz; b.gain = gain; b.q = q; b.shape = s; return b; }
static std::array<Fix, kProblems> run (const Audio& a, bool voice = true) { Diagnosis d; d.prepare (sr); for (size_t at = 0; at < a.size(); at += 512) d.push (a.data() + at, (int) std::min<size_t> (512, a.size() - at)); check (d.ready(), "   ha oído bastante", d.progress()); return d.run (voice); }
static bool clear (const std::array<Fix, kProblems>& r, Problem p) { return r[p].level == Fix::Level::clear; }
static bool hasTop (const std::array<Fix, kProblems>& r, Problem p) { const auto w = Diagnosis::worst (r, true); return std::find (w.begin(), w.end(), p) != w.end(); }

int main (int argc, char** argv)
{
    const auto clean = balanced (48000 * 12, 1);
    { const auto r = run (clean); const auto w = Diagnosis::worst (r, true); check (w.empty(), "toma equilibrada: no inventa ningún problema", (double) w.size()); }

    { const auto r = run (with (clean, { bell (220, 13, 0.8f) })); check (clear (r, heavy) && hasTop (r, heavy) && std::abs (std::log2 (r[heavy].hz / 220)) < 0.5, "13 dB de más en 220 Hz: pesada, y en su sitio (Hz)", r[heavy].hz); check (std::abs (r[heavy].db - 9) < 3, "   dice cuánto sobra de media en la zona (unos 9 dB)", r[heavy].db); check (r[heavy].bands[0].gain < -2, "   y propone bajarlo", r[heavy].bands[0].gain); }
{ const std::vector<double> tune { 155, 116, 130, 139, 174, 196, 220 }; const auto song = sung (48000 * 14, tune, 0.6), even = sung (48000 * 14, tune, 0.15);
      auto r = run (song); check (r[boomy].level == Fix::Level::notFound, "melodía casi siempre en la misma nota: no la confunde con una resonancia (dB)", r[boomy].db); check (! clear (r, heavy), "   ni con exceso de graves (dB)", r[heavy].db);
      r = run (with (even, { bell (130, 16, 5) })); check (r[boomy].level != Fix::Level::notFound && std::abs (std::log2 (r[boomy].hz / 130)) < 0.15, "habitación que refuerza 130 Hz: retumba (Hz)", r[boomy].hz); check (r[boomy].bands[0].range < -3, "   con cuánto (dB)", r[boomy].db); check (r[boomy].bands[0].range < -3, "   y la baja solo cuando salta (dB)", r[boomy].bands[0].range); }
    { const auto r = run (with (clean, { bell (500, 10, 2.5f) })); check (clear (r, boxy) && std::abs (std::log2 (r[boxy].hz / 500)) < 0.3, "bulto en 500 Hz: caja (Hz)", r[boxy].hz); check (! clear (r, nasal), "   y no nasal", r[nasal].db); }
    { const auto r = run (with (clean, { bell (1100, 10, 2.5f) })); check (clear (r, nasal) && std::abs (std::log2 (r[nasal].hz / 1100)) < 0.3, "bulto en 1,1 kHz: nasal (Hz)", r[nasal].hz); check (! clear (r, boxy), "   y no caja", r[boxy].db); }
    { const auto r = run (with (clean, { bell (2600, -10, 0.6f) })); check (clear (r, unclear) && hasTop (r, unclear), "consonantes hundidas 10 dB: no se entiende (dB)", r[unclear].db); check (r[unclear].bands[0].gain > 1.4, "   y propone subirlas", r[unclear].bands[0].gain); }
    { const auto r = run (with (clean, { bell (3500, 11, 1.4f) })); check (clear (r, harsh) && std::abs (std::log2 (r[harsh].hz / 3500)) < 0.3, "11 dB de más en 3,5 kHz: áspera (Hz)", r[harsh].hz); }
    { const auto r = run (with (clean, { bell (9000, -13, 0.71f, Shape::highShelf) })); check (clear (r, noAir) && hasTop (r, noAir), "agudos caídos 13 dB: le falta aire (dB)", r[noAir].db); }
    { Band cut; cut.shape = Shape::highCut; cut.freq = 7000; cut.slope = 96; const auto r = run (with (clean, { cut })); check (r[noAir].level == Fix::Level::empty, "nada grabado por encima de 7 kHz: lo dice en vez de prometer aire"); }
    { const auto r = run (with (clean, { bell (190, -14, 0.6f) })); check (clear (r, thin) && ! clear (r, heavy), "cuerpo hundido 14 dB: fina (dB)", r[thin].db); }
    { auto a = clean; std::mt19937 g (3); std::normal_distribution<float> nd (0, 0.5f); Band hp; hp.shape = Shape::lowCut; hp.freq = 5500; hp.slope = 24; Band lp; lp.shape = Shape::highCut; lp.freq = 8500; lp.slope = 24; Audio hiss (a.size(), 0.0f); for (size_t i = 0; i < a.size(); ++i) if (std::fmod ((double) i / sr, 0.9) < 0.09) { hiss[i] = nd (g); a[i] *= 0.1f; } hiss = with (hiss, { hp, lp }); for (size_t i = 0; i < a.size(); ++i) a[i] += hiss[i];
      const auto r = run (a); check (clear (r, esses) && hasTop (r, esses), "eses fuertes de 90 ms: molestan (Hz)", r[esses].hz); check (r[esses].percent > 3 && r[esses].percent < 25, "   y solo a ratos (% del tiempo)", r[esses].percent); }

    // Corregir de verdad: tras aplicar la propuesta, el exceso baja
    { const auto bad = with (clean, { bell (220, 13, 0.8f) }); const auto r = run (bad); const auto after = run (with (bad, { r[heavy].bands[0] })); check (after[heavy].db < r[heavy].db - 2, "aplicar la corrección reduce lo que medía (dB que quedan)", after[heavy].db); }
    // Con una sola pulsación se tiene que oír: lo claro baja hasta dejar de avisar, sin pasarse a «fina»
    for (float extra : { 11.0f, 13.0f, 15.0f }) { const auto bad = with (clean, { bell (220, extra, 0.8f) }); const auto r = run (bad), after = run (with (bad, { r[heavy].bands[0] })); check (! clear (after, heavy) && after[heavy].db < 0.5f * r[heavy].db, "lo claro se corrige más de la mitad (dB que quedan)", after[heavy].db); check (after[thin].level == Fix::Level::notFound, "   sin dejarla fina (dB)", after[thin].db); }
    // En un ruido constante lo dinámico baja poco: en voces reales, que saltan, baja mucho más
    { const auto r = run (with (clean, { bell (4700, 13, 1.2f) })), after = run (with (with (clean, { bell (4700, 13, 1.2f) }), { r[harsh].bands[0], r[esses].bands[0] })); check (after[harsh].db < r[harsh].db - 2 && after[unclear].level == Fix::Level::notFound, "áspera, y eses si las hay: baja sin apagar las consonantes (dB)", after[harsh].db); }
    // Instrumento: sin referencia de voz, contra su propia caída
    { const auto r = run (with (clean, { bell (200, 10, 0.9f) }), false); check (r[heavy].level != Fix::Level::notFound, "instrumento con 10 dB de más en 200 Hz: pesada", r[heavy].db); for (auto p : Diagnosis::worst (r, false)) check (p != esses && p != nasal && p != unclear, "   sin problemas que solo tienen sentido en una voz", p); }
    // Otras frecuencias de muestreo no se probaban con voz: que al menos no fallen y digan lo mismo
    for (double rate : { 44100.0, 96000.0, 192000.0 }) { Diagnosis d; d.prepare (rate); Audio a ((size_t) (rate * 11)); for (size_t i = 0; i < a.size(); ++i) { const double x = (double) i * sr / rate; const auto k = (size_t) x; if (k + 1 < clean.size()) a[i] = (float) (clean[k] + (x - (double) k) * (clean[k + 1] - clean[k])); } d.push (a.data(), (int) a.size()); check (d.ready() && ! clear (d.run (true), heavy), "otra frecuencia de muestreo: mismo diagnóstico", rate); }
    // Silencio y pista muda
    { Diagnosis d; d.prepare (sr); Audio z (48000 * 20, 0.0f); d.push (z.data(), (int) z.size()); check (d.progress() == 0, "el silencio no cuenta como escuchado"); const auto r = d.run (true); check (r[heavy].level == Fix::Level::general, "   y sin oír nada no afirma nada"); }
    // Misma sonoridad
    { LevelMatch m; m.prepare (sr); const auto quieter = with (clean, { bell (300, -8, 0.5f) }); for (size_t at = 0; at < clean.size(); at += 512) { const int n = (int) std::min<size_t> (512, clean.size() - at); m.add (0, 0, clean.data() + at, n); m.add (1, 0, quieter.data() + at, n); } const double g = m.update(); check (g < -1 && g > -8, "comparar: el «antes» baja lo que ha bajado el «después» (dB)", g);
      LevelMatch s; s.prepare (sr); Audio half = clean; for (auto& x : half) x *= 0.5f; s.add (0, 0, clean.data(), (int) clean.size()); s.add (1, 0, half.data(), (int) half.size()); check (std::abs (s.update() + 6.02) < 0.01, "   exacto si solo cambia el volumen (dB)", s.update()); }

    if (argc > 1) if (auto* f = std::fopen (argv[1], "rb"))
    {
        Audio v (48000 * 40); v.resize (std::fread (v.data(), 4, v.size(), f)); std::fclose (f); const auto r = run (v); for (int p = 0; p < kProblems; ++p) std::printf ("   %d: nivel %d, %.0f Hz, %.1f dB, %.0f %%\n", p, (int) r[(size_t) p].level, r[(size_t) p].hz, r[(size_t) p].db, r[(size_t) p].percent);
        const auto h = run (with (v, { bell (230, 9, 0.8f) })); check (clear (h, heavy), "voz real con 9 dB añadidos en 230 Hz: pesada (dB)", h[heavy].db); const auto a = run (with (v, { bell (9000, -10, 0.71f, Shape::highShelf) })); check (clear (a, noAir), "voz real con los agudos caídos: le falta aire (dB)", a[noAir].db);
    }
    std::printf (failures == 0 ? "\nTodo bien\n" : "\n%d FALLOS\n", failures); return failures != 0;
}
