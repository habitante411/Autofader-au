// Pruebas de dibujar/igualar y del buscador de enmascaramiento.
// Uso: MatizAssistTests [voz.f32 mono 48 kHz]
#include "dsp/Adapt.h"
#include "dsp/Pair.h"
#include "shared/MicTypes.h"
#include <cstdio>
#include <memory>
#include <random>
using namespace matiz;
static int failures = 0;
static void check (bool ok, const char* what, double v) { std::printf ("%s  %-86s %.4g\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }
using Buf = std::vector<float>;
constexpr double SR = 48000;

static Buf guitar (int n, int seed) // cuerdas pulsadas: acordes con armónicos y caída
{
    Buf x ((size_t) n); std::mt19937 r ((unsigned) seed); const double chords[4][5] = { { 82.4, 123.5, 164.8, 207.7, 329.6 }, { 110, 164.8, 220, 277.2, 440 }, { 98, 146.8, 196, 246.9, 392 }, { 146.8, 220, 293.7, 370, 587 } };
    for (int hit = 0; hit * 12000 < n; ++hit) for (int s = 0; s < 5; ++s) for (int h = 1; h < 30; ++h)
    {
        const double f = chords[(hit / 4) % 4][s] * h * (1 + 0.00005 * h * h); if (f > 9000) break; const double a = 0.05 / std::pow (h, 0.75) * (0.8 + 0.4 * (r() % 100) / 100.0), ph = r() % 628 / 100.0; const int at = hit * 12000 + s * 120;
        for (int i = at; i < std::min (n, at + 30000); ++i) x[(size_t) i] += (float) (a * std::exp (-(i - at) / (SR * 0.35 / std::sqrt (h))) * std::sin (2 * kPi * f * (i - at) / SR + ph));
    }
    return x;
}
static Buf voice (int n) // fuente glotal con formantes y pausas
{
    Buf x ((size_t) n); double ph = 0; SvfState s[5]; const double F[5] = { 600, 1200, 2700, 3400, 4500 }, G[5] = { 1, 0.6, 0.45, 0.35, 0.2 };
    for (int i = 0; i < n; ++i)
    {
        const double t = i / SR, f = 190 * (1 + 0.02 * std::sin (2 * kPi * 5.5 * t)) * (1 + 0.2 * std::sin (t * 1.3)); ph += f / SR; ph -= std::floor (ph);
        const double src = ph < 0.02 ? 1 : -0.02, on = std::fmod (t, 3.0) < 2.2 ? 1 : 0; double y = 0; for (int k = 0; k < 5; ++k) y += G[k] * s[k].run (plainSvf (2 * kPi * F[k] * (1 + 0.15 * std::sin (t * (2 + k))) / SR, 6, 1), src * on);
        x[(size_t) i] = (float) (0.5 * y);
    }
    return x;
}
static double rms (const Buf& x) { double s = 0; for (float v : x) s += v * v; return std::sqrt (s / (double) x.size()); }
static void setRms (Buf& x, double db) { const double g = std::pow (10, db / 20) / rms (x); for (auto& v : x) v *= (float) g; }
static Unmasker::State listen (Unmasker& u, const Buf& own, const Buf& sc) { u.prepare (SR); for (size_t p = 0; p + 480 <= own.size(); p += 480) u.push (own.data() + p, sc.data() + p, 480); return u.getState(); }

int main (int argc, char** argv)
{
    { // Ajuste de curvas: recupera un EQ hecho a mano
        std::array<float, kGrid> t {}; Band b[3]; b[0].shape = Shape::lowShelf; b[0].freq = 150; b[0].gain = 4; b[0].q = 0.7f; b[1].freq = 500; b[1].gain = -5; b[1].q = 1.4f; b[2].freq = 4000; b[2].gain = 3; b[2].q = 1;
        for (int i = 0; i < kGrid; ++i) for (auto& x : b) t[(size_t) i] += (float) Engine::bandDb (x, gridHz (i));
        const auto f = fitCurve (t, 8); double e = 0; for (int i = 0; i < kGrid; ++i) { double y = 0; for (auto& x : f) { Band k; k.shape = x.shape; k.freq = x.freq; k.gain = x.gain; k.q = x.q; y += Engine::bandDb (k, gridHz (i)); } e = std::max (e, std::abs (y - t[(size_t) i])); }
        check (e < 0.5, "dibujar: error máximo de la curva ajustada (dB)", e); check (f.size() <= 5, "   ...con pocas bandas", (double) f.size());
        t.fill (0); check (fitCurve (t, 8).empty(), "curva plana: ninguna banda", 0);
        for (int i = 0; i < kGrid; ++i) t[(size_t) i] = (float) (3 * std::sin (i * 0.12) + (i > 70 ? (i - 70) * -0.25 : 0)); const auto g = fitCurve (t, 8); e = 0; for (int i = 0; i < kGrid; ++i) { double y = 0; for (auto& x : g) { Band k; k.shape = x.shape; k.freq = x.freq; k.gain = x.gain; k.q = x.q; y += Engine::bandDb (k, gridHz (i)); } e += std::pow (y - t[(size_t) i], 2); } check (std::sqrt (e / kGrid) < 0.6, "curva a mano alzada: error medio (dB)", std::sqrt (e / kGrid));
        std::array<float, kGrid> own, ref; for (int i = 0; i < kGrid; ++i) { own[(size_t) i] = (float) (-20 - i * 0.3); ref[(size_t) i] = own[(size_t) i] - 14 + (float) Engine::bandDb (b[2], gridHz (i)); } const auto m = matchTarget (own, ref, 0.2f, 12); double d = 0; for (int i = 8; i < kGrid - 8; ++i) d = std::max (d, std::abs (m[(size_t) i] - Engine::bandDb (b[2], gridHz (i)) - (m[20] - Engine::bandDb (b[2], gridHz (20))))); check (d < 0.6, "igualar: ignora la diferencia de volumen y saca la de tono", d);
    }
    const int n = 48000 * 14; auto gt = guitar (n, 1), vo = voice (n);
    std::vector<std::pair<const char*, Buf>> voices { { "voz sintética", vo } };
    if (argc > 1) if (auto* f = std::fopen (argv[1], "rb")) { Buf r ((size_t) n); std::fseek (f, 48000 * 4 * 2, SEEK_SET); if (std::fread (r.data(), 4, r.size(), f) > 48000) voices.push_back ({ "voz real", r }); std::fclose (f); }
    for (auto& [name, v] : voices)
    {
        setRms (gt, -20); setRms (v, -24); char t[120]; auto up = std::make_unique<Unmasker>(); auto& u = *up; const auto st = listen (u, gt, v);
        std::printf ("  -- %s contra guitarra\n", name); for (auto& p : u.proposals) std::printf ("     %5.0f Hz  Q %.2f  %.1f dB  umbral %.0f  tapada %.0f%% -> %.0f%%\n", p.freq, p.q, p.range, p.threshold, p.maskedBefore, p.maskedAfter);
        std::snprintf (t, 120, "%s: encuentra dónde la tapa la guitarra (propuestas)", name); check (st == Unmasker::State::ready && u.proposals.size() <= 4, t, (double) u.proposals.size());
        double b = 0, a = 0; for (auto& p : u.proposals) { b += p.maskedBefore; a += p.maskedAfter; } std::snprintf (t, 120, "%s: el tiempo tapado baja a esta fracción", name); check (a < b * 0.75, t, a / b);
        // Se aplica de verdad con el motor y se mide el audio
        Settings s; int i = 0; for (auto& p : u.proposals) { auto& x = s.bands[(size_t) i++]; x.on = true; x.freq = p.freq; x.q = p.q; x.dyn = Dyn::dynamic; x.range = p.range; x.threshold = p.threshold; x.external = true; x.attack = 15; x.release = 180; }
        auto e = std::make_unique<Engine>(); e->prepare (SR); Buf o = gt, silent ((size_t) n), o2 = gt; for (int p = 0; p < n; p += 256) { const int m = std::min (256, n - p); float* io[] = { o.data() + p }; const float* sc[] = { v.data() + p }; e->setSettings (s); e->process (io, 1, m, sc, 1); }
        auto e2 = std::make_unique<Engine>(); e2->prepare (SR); for (int p = 0; p < n; p += 256) { const int m = std::min (256, n - p); float* io[] = { o2.data() + p }; const float* sc[] = { silent.data() + p }; e2->setSettings (s); e2->process (io, 1, m, sc, 1); }
        double dq = 0; for (int k = 0; k < n; ++k) dq = std::max (dq, (double) std::abs (o2[(size_t) k] - gt[(size_t) k])); std::snprintf (t, 120, "%s callada: la guitarra queda intacta", name); check (dq < 1e-5, t, dq);
        const double loss = 20 * std::log10 (rms (o) / rms (gt)); std::snprintf (t, 120, "%s sonando: lo que pierde la guitarra en total (dB)", name); check (loss < -0.2 && loss > -3.5, t, loss);
        Unmasker w; w.intensity = 1; listen (w, o, v); double left = 0; for (auto& p : u.proposals) for (auto& q : w.proposals) if (std::abs (std::log2 (p.freq / q.freq)) < 0.3) left += q.maskedBefore; std::snprintf (t, 120, "%s: tras aplicarlo, lo que sigue tapado frente a antes", name); check (left < b * 0.8, t, left / b);
    }
    { // Casos en los que no debe proponer
        Unmasker u; auto cp = gt; for (auto& v : cp) v *= 0.5f; check (listen (u, gt, cp) == Unmasker::State::copy, "copia de la propia pista: la detecta y no propone", (double) u.proposals.size());
        Buf dl ((size_t) n); for (int i = 200; i < n; ++i) dl[(size_t) i] = gt[(size_t) (i - 200)]; check (listen (u, gt, dl) == Unmasker::State::copy, "copia con retraso: también", (double) u.proposals.size());
        const Buf z ((size_t) n); check (listen (u, gt, z) == Unmasker::State::waiting, "sin cadena lateral: espera", 0);
        auto soft = gt; setRms (soft, -55); auto loud = vo; setRms (loud, -16); check (listen (u, soft, loud) == Unmasker::State::nothing, "guitarra muy baja: no hay conflicto, no propone", (double) u.proposals.size());
        Buf hat ((size_t) n); std::mt19937 r (3); std::normal_distribution<float> d (0, 0.05f); SvfState s; const auto c = plainSvf (2 * kPi * 10500 / SR, 0.7, 2); SvfState s2; for (int i = 0; i < n; ++i) hat[(size_t) i] = (float) s2.run (c, s.run (c, d (r))); auto low = guitar (n, 5); SvfState l1, l2; const auto k = plainSvf (2 * kPi * 900 / SR, 0.7, 0); for (auto& v : low) v = (float) l2.run (k, l1.run (k, v)); check (listen (u, hat, low) == Unmasker::State::nothing, "platos contra graves: no se molestan, no propone", (double) u.proposals.size());
    }
    { // Bombo y bajo
        Buf kick ((size_t) n), bass ((size_t) n); for (int i = 0; i < n; ++i) { const double t = std::fmod (i / SR, 0.5); kick[(size_t) i] = (float) (0.5 * std::exp (-t * 14) * std::sin (2 * kPi * (55 * t + 6 * (1 - std::exp (-t * 40))))); double b = 0; for (int h = 1; h < 8; ++h) b += std::sin (2 * kPi * 61.7 * h * i / SR) / (h * h); bass[(size_t) i] = (float) (0.35 * b); }
        Unmasker u; const auto st = listen (u, bass, kick); check (st == Unmasker::State::ready && u.proposals.front().freq < 140, "bombo contra bajo: propone ceder en los graves (Hz)", u.proposals.empty() ? 0 : u.proposals.front().freq);
        for (auto& p : u.proposals) std::printf ("     %5.0f Hz  Q %.2f  %.1f dB  umbral %.0f  tapada %.0f%% -> %.0f%%\n", p.freq, p.q, p.range, p.threshold, p.maskedBefore, p.maskedAfter);
    }
    { // Adaptar: defectos puestos a propósito sobre ruido rosa modulado
        const auto run = [&] (const Settings& defect, Adapter& ad, double rumble = 0, double burst = 0)
        {
            Buf x ((size_t) n); std::mt19937 r (7); std::normal_distribution<float> d (0, 0.1f); double b0 = 0, b1 = 0, b2 = 0; SvfState bs; const auto bc = plainSvf (2 * kPi * 7000 / SR, 2, 1);
            SvfState hp; const auto hc = plainSvf (2 * kPi * 100 / SR, 0.7, 2), hc2 = hc; SvfState hp2;
            for (int i = 0; i < n; ++i) { const double w = d (r); b0 = 0.99765 * b0 + w * 0.099; b1 = 0.963 * b1 + w * 0.2965; b2 = 0.57 * b2 + w * 1.0526; const double t = i / SR; double y = hp2.run (hc2, hp.run (hc, b0 + b1 + b2 + w * 0.1848)) * (0.6 + 0.4 * std::sin (t * 9)); y += burst * (std::fmod (t, 0.7) < 0.12 ? 1 : 0) * bs.run (bc, d (r)); y += rumble * std::sin (2 * kPi * 31 * t); x[(size_t) i] = (float) (0.1 * y); }
            auto e = std::make_unique<Engine>(); e->prepare (SR); e->setSettings (defect); for (int p = 0; p < n; p += 256) { float* io[] = { x.data() + p }; e->process (io, 1, std::min (256, n - p), nullptr, 0); }
            ad.prepare (SR); for (size_t p = 0; p < x.size(); p += 480) ad.push (x.data() + p, (int) std::min<size_t> (480, x.size() - p)); ad.ask();
        };
        { Adapter a; run ({}, a); double worst = 0; for (auto& q : a.advice) std::printf ("     %d %.0f Hz %.1f / %.1f\n", (int) q.why, q.band.freq, q.band.gain, q.band.range); for (auto& q : a.advice) worst = std::max (worst, (double) std::abs (q.band.gain + q.band.range)); check (worst < 1.5, "adaptar: sonido sin defectos, no inventa correcciones (dB)", worst); }
        { Settings s; s.bands[0].on = true; s.bands[0].freq = 500; s.bands[0].gain = 8; s.bands[0].q = 1.4f; Adapter a; run (s, a); const Advice* f = nullptr; for (auto& q : a.advice) if (std::abs (std::log2 (q.band.freq / 500)) < 0.25) f = &q; check (f != nullptr && f->why == Advice::Why::excess && f->band.gain < -2 && f->band.gain > -8, "adaptar: +8 dB a 500 Hz: lo encuentra y lo baja con una fija", f ? f->band.gain : 0); a.intensity = 0.6f; const float g = f ? f->band.gain : 0; a.analyse(); check (! a.advice.empty() && a.advice.front().band.gain > g, "   Suave baja menos", a.advice.empty() ? 0 : a.advice.front().band.gain); }
        { Adapter a; run ({}, a, 0, 12); const Advice* f = nullptr; for (auto& q : a.advice) if (std::abs (std::log2 (q.band.freq / 7000)) < 0.35) f = &q; check (f != nullptr && f->why == Advice::Why::jumps && f->band.range < -2, "adaptar: golpes a 7 kHz: los controla con una dinámica", f ? f->band.range : 0); }
        { Adapter a; run ({}, a, 0.12); check (! a.advice.empty() && a.advice.front().why == Advice::Why::rumble && a.advice.front().band.freq > 31 && a.advice.front().band.freq < 110, "adaptar: zumbido grave por debajo: propone cortar ahí (Hz)", a.advice.empty() ? 0 : a.advice.front().band.freq); }
        { Adapter a; a.prepare (SR); const Buf z ((size_t) n); a.push (z.data(), n); a.ask(); check (a.getState() == Adapter::State::listening && a.heard() == 0, "adaptar: el silencio no cuenta", a.heard()); }
    }
    { // Instrumentos: un sonido que ya tiene el balance de su tipo no se toca, y el corte nunca se come el cuerpo
        for (const auto& kind : instruments())
        {
            Buf x ((size_t) n); std::mt19937 r (5); std::normal_distribution<float> d (0, 0.1f); Adapter ad; ad.kind = &kind; ad.prepare (SR); const double base = 1000;
            RealFft f (4096); std::vector<float> in (4096), re (2049), im (2049); std::vector<double> gain (2049); for (int k = 1; k <= 2048; ++k) { const double hz = k * SR / 4096; gain[(size_t) k] = std::pow (10, (ad.reference (hz) - ad.reference (base)) / 20) * std::sqrt (base / hz); }
            for (int p = 0; p + 4096 <= n; p += 2048) // ruido con esa forma, por trozos solapados
            {
                for (auto& v : in) v = d (r); f.forward (in.data(), re.data(), im.data()); for (size_t k = 0; k <= 2048; ++k) { re[k] *= (float) gain[k]; im[k] *= (float) gain[k]; } f.inverse (re.data(), im.data(), in.data());
                for (int i = 0; i < 4096; ++i) x[(size_t) (p + i)] += in[(size_t) i] * (float) (std::sin (kPi * (i + 0.5) / 4096));
            }
            setRms (x, -20); ad.push (x.data(), n); ad.ask(); double worst = 0, cut = 0; for (auto& q : ad.advice) if (q.why == Advice::Why::rumble) cut = q.band.freq; else worst = std::max (worst, (double) std::abs (q.band.gain + q.band.range));
            char t[120]; std::snprintf (t, 120, "adaptar como %s: con su propio balance no corrige (dB)", kind.code); check (worst < 1.6 && cut <= kind.cutTop, t, worst);
        }
        { // El micro elegido solo pesa sobre lo que se oye: con un sonido equilibrado no inventa nada
            const auto noise = [&] (const Adapter& ref, double lows, double highs) // ruido con el balance de ref, con dB de más por debajo de 200 Hz y por encima de 5 kHz
            {
                Buf x ((size_t) n); std::mt19937 r (5); std::normal_distribution<float> d (0, 0.1f); RealFft f (4096); std::vector<float> in (4096), re (2049), im (2049), gain (2049);
                for (int k = 1; k <= 2048; ++k) { const double hz = k * SR / 4096; gain[(size_t) k] = (float) (std::pow (10, (ref.reference (hz) - ref.reference (1000) + lows / (1 + std::pow (hz / 200, 4)) + highs / (1 + std::pow (5000 / hz, 4))) / 20) * std::sqrt (1000 / hz)); }
                for (int p = 0; p + 4096 <= n; p += 2048) { for (auto& v : in) v = d (r); f.forward (in.data(), re.data(), im.data()); for (size_t k = 0; k <= 2048; ++k) { re[k] *= gain[k]; im[k] *= gain[k]; } f.inverse (re.data(), im.data(), in.data()); for (int i = 0; i < 4096; ++i) x[(size_t) (p + i)] += in[(size_t) i] * (float) (std::sin (kPi * (i + 0.5) / 4096)); }
                setRms (x, -20); return x;
            };
            const auto shelfOf = [&] (const Buf& x, MicTraits m, Shape s, Advice::Mic& why) { Adapter a; a.kind = findInstrument ("voice"); a.mic = m; a.prepare (SR); a.push (x.data(), n); a.ask(); why = Advice::Mic::none; for (auto& q : a.advice) if (q.band.shape == s) { why = q.mic; return (double) q.band.gain; } return 0.0; };
            Adapter ref; ref.kind = findInstrument ("voice"); const auto even = noise (ref, 0, 0), boomy = noise (ref, 7, 0), dull = noise (ref, 0, -7); double worst = 0; int known = 0;
            for (const auto& m : mics::all()) { const auto t = mics::traits (m); if (t.dark + t.harsh > 0) ++known; Adapter a; a.kind = ref.kind; a.mic = t; a.prepare (SR); a.push (even.data(), n); a.ask(); for (auto& q : a.advice) if (q.why != Advice::Why::rumble) worst = std::max (worst, (double) std::abs (q.band.gain + q.band.range)); }
            check (worst < 1.6, "adaptar con cada micro: si la voz ya está equilibrada no inventa nada (dB)", worst); check (known == (int) mics::all().size(), "   todos los tipos de micro tienen sus tendencias", known);
            const auto omni = mics::traits (mics::all()[1]), eight = mics::traits (mics::all()[2]), ribbon = mics::traits (mics::all()[10]); Advice::Mic w0, w1; const double a0 = shelfOf (boomy, omni, Shape::lowShelf, w0), a1 = shelfOf (boomy, eight, Shape::lowShelf, w1);
            check (a0 < -0.8 && a1 < a0 - 0.4 && w0 == Advice::Mic::none && w1 == Advice::Mic::near, "   graves de más: con figura de 8 baja más que con omni, y lo explica (dB)", a1 - a0); const double b0 = shelfOf (dull, omni, Shape::highShelf, w0), b1 = shelfOf (dull, ribbon, Shape::highShelf, w1);
            check (b0 > 0.8 && b1 > b0 + 0.4 && w0 == Advice::Mic::none && w1 == Advice::Mic::dark, "   agudos de menos: con cinta sube más, y lo explica (dB)", b1 - b0);
        }
        check (findInstrument ("voice") != nullptr && findInstrument ("no") == nullptr, "instrumentos por código", (double) instruments().size());
    }
    { // Hacer hueco sabiendo qué es cada una: se cede más donde se entiende la voz y menos en el cuerpo de la guitarra
        auto g2 = gt, v2 = voices.back().second; setRms (g2, -20); setRms (v2, -24); const auto sum = [] (const Unmasker& u, double lo, double hi) { double s = 0; for (auto& p : u.proposals) if (p.freq >= lo && p.freq < hi) s -= p.range; return s; };
        Unmasker plain, known; known.own = findInstrument ("acoustic"); known.star = findInstrument ("voice"); listen (plain, g2, v2); listen (known, g2, v2); check (known.getState() == Unmasker::State::ready && sum (known, 0, 900) <= sum (plain, 0, 900) + 0.01, "hacer hueco: guitarra y voz: cede menos en su cuerpo (dB)", sum (known, 0, 900) - sum (plain, 0, 900));
        check (sum (known, 1000, 5200) >= sum (plain, 1000, 5200) - 0.01, "   ...y no menos donde se entiende la voz", sum (known, 1000, 5200) - sum (plain, 1000, 5200));
    }
    { // Complementar: las dos se separan justo en lo pedido y ninguna cambia de carácter
        using Curve = std::array<float, kGrid>; const auto make = [] (double tilt, double bumpHz, double bump, double level) { Curve c; for (int i = 0; i < kGrid; ++i) { const double hz = gridHz (i), o = std::log2 (hz / bumpHz); c[(size_t) i] = (float) (level - (hz < 90 ? 24 * std::log2 (90 / hz) : 0) - (hz > 6000 ? 18 * std::log2 (hz / 6000) : 0) + tilt * std::log2 (hz / 700) + bump * std::exp (-o * o)); } return c; };
        const auto dist = [] (const Curve& c, const PairData& d, bool other) { Curve e = c; for (int z = 0; z < 2; ++z) if (const auto b = pairBand (d, z, other); b.on) for (int i = 0; i < kGrid; ++i) e[(size_t) i] += (float) Engine::bandDb (b, gridHz (i)); double w = 0, m = 0, s = 0; for (int i = 0; i < kGrid; ++i) { const double g = std::pow (10, c[(size_t) i] / 20), x = e[(size_t) i] - c[(size_t) i]; w += g; m += g * x; s += g * x * x; } return std::sqrt (s / w - m * m / (w * w)); };
        const auto a = make (-4, 300, 3, -30), b = make (-4, 2500, 2, -18); double last = 0; const char* names[] = { "suave", "medio", "fuerte" };
        for (int k = 0; k < 3; ++k)
        {
            PairData d; d.amount = k; measurePair (d, a, b, true); PairData o; o.amount = k; measurePair (o, b, a, true); double same = 0, most = 0; for (int z = 0; z < 2; ++z) { same = std::max ({ same, std::abs ((double) d.zone[(size_t) z].hz - o.zone[(size_t) z].hz), std::abs ((double) pairBand (d, z, true).gain - pairBand (o, z).gain), std::abs ((double) pairBand (d.mirrored(), z).gain - pairBand (d, z, true).gain) }); most = std::max ({ most, std::abs ((double) pairBand (d, z).gain), std::abs ((double) pairBand (d, z, true).gain) }); }
            check (d.zone[0].lead == Lead::own && d.zone[1].lead == Lead::other && same < 1e-3, "complementar: cada una refuerza lo suyo y las dos mitades encajan", same); auto r = d; r.zone[0].lead = Lead::other; r.zone[1].lead = Lead::own; const double split = pairBand (r, 0, true).gain - pairBand (r, 0).gain, change = std::max (dist (a, r, false), dist (b, r, true));
            char t[120]; std::snprintf (t, 120, "   %s: separación añadida en el centro (dB)", names[k]); check (split > last + 1 && split < 7, t, split); last = split; std::snprintf (t, 120, "   %s: cuánto cambia el timbre de cada pista, como mucho (dB)", names[k]); check (change < 1.6 && most < 4, t, change);
        }
        PairData far; measurePair (far, make (-7, 300, 0, -20), make (-1, 300, 0, -20), true); check (pairResult (far, 0).what == PairResult::What::already && pairResult (far, 1).what == PairResult::What::already, "   si ya se distinguen no toca nada", far.zone[0].have);
        PairData thin; measurePair (thin, make (-14, 100, 0, -20), make (-3, 300, 0, -20), false); thin.zone[1].lead = Lead::own; check (pairResult (thin, 1).what == PairResult::What::thin, "   no sube donde la elegida no suena", thin.zone[1].have); check (pairResult (thin, 0).what == PairResult::What::off && pairDistance (a, a) < 0.01 && pairDistance (a, b) > 1, "   zona sin tocar; reconoce si son la misma pista", pairDistance (a, b));
    }
    std::printf ("%d fallos\n", failures); return failures ? 1 : 0;
}
