#pragma once
#include "Assist.h"
#include "MicTraits.h"
#include <deque>

// Adaptar: escucha la pista unos segundos y propone una EQ para ese sonido.
// Lo que sobra casi siempre se baja con una banda fija; lo que solo salta a ratos
// (una nota que retumba, una ese) con una dinámica. Solo recorta lo que se sale de la
// tendencia de la propia pista; si se dice qué instrumento es, además la acerca un poco a un balance de referencia,
// respeta su cuerpo y mira con más atención donde suele molestar.
// Si además se dice el micro, sus tendencias (MicTraits.h) deciden cuánto se insiste en lo que ya se ha oído.
// Se ejecuta fuera del hilo de audio.
namespace matiz
{
struct Advice
{
    enum class Why { rumble, excess, jumps, tone };
    Band band; Why why = Why::excess;
    enum class Mic { none, near, dark, harsh }; Mic mic = Mic::none; // si el micro elegido lo explica
    float amount = 0; // rumble: dB que hay ahí abajo; excess: dB de más; jumps: % del tiempo que actúa; tone: dB que se corrigen
};

class Adapter
{
public:
    enum class State { idle, listening, nothing, ready };
    static constexpr double seconds = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate; N = sr > 100000 ? 16384 : sr > 50000 ? 8192 : 4096; hop = N / 2; fft.prepare (N); win.resize ((size_t) N); double s = 0;
        for (int i = 0; i < N; ++i) { win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / N)); s += win[(size_t) i] * win[(size_t) i]; }
        scale = 4 / (N * s); buf.assign ((size_t) N, 0); tmp = buf; re.assign ((size_t) N / 2 + 1, 0); im = re;
        forget();
    }
    // Siempre recuerda los últimos segundos con señal. Al pedirlo responde ya si ha oído bastante; si no, espera.
    void ask() { state = State::listening; if (heard() >= needed()) analyse(); }
    void again() { forget(); state = State::listening; } // olvidar lo oído y empezar de cero
    void stop() { advice.clear(); state = State::idle; }
    State getState() const noexcept { return state; }
    double progress() const noexcept { return std::min (1.0, (double) heard() / needed()); }
    int heard() const noexcept { return (int) std::count_if (loud.begin(), loud.end(), [t = loudest()] (float l) { return l >= t - 28; }); }

    std::vector<Advice> advice;
    float intensity = 1; const Instrument* kind = nullptr; // nullptr: su propio tono
    MicTraits mic;                                         // todo a 0: sin indicar
    std::vector<Band> existing; // lo que ya hay puesto: se cuenta con ello y no se propone dos veces

    void push (const float* x, int n) // entrada de la pista en mono, sin ecualizar: lo mismo que oyen los detectores
    {
        for (int i = 0; i < n; ++i)
        {
            buf[(size_t) fill] = x[i];
            if (++fill == N) { frame(); std::copy (buf.begin() + hop, buf.end(), buf.begin()); fill = N - hop; }
        }
        if (state == State::listening && heard() >= needed()) analyse();
    }

    // Umbral relativo para que una banda actúe en la parte alta de esta pista (y no siempre, ni nunca).
    // Con menos de 3 s oídos devuelve false.
    bool threshold (const Band& b, float& out) const
    {
        const auto use = audible(); if ((double) use.size() * hop / sr < 3) return false;
        std::vector<float> v; for (const auto* f : use) v.push_back ((float) detector (*f, b)); out = (float) std::clamp (percentile (v, 0.62), -78.0, 18.0); return true;
    }

    void analyse()
    {
        advice.clear(); std::vector<Frame> frames; for (const auto* f : audible()) frames.push_back (*f); const int n = (int) frames.size(); if (n < 20) { state = State::nothing; return; }
        Curve now {}; for (const auto& b : existing) if (b.on && b.place == Place::stereo) for (int k = 0; k < kGrid; ++k) now[(size_t) k] += Engine::bandDb (b, gridHz (k)); // el EQ fijo que ya hay
        // Media de los instantes, cada uno con el mismo peso, y nivel alto (el 10 % más fuerte) por zona
        Curve mean {}, high {}; std::vector<float> col ((size_t) n);
        for (int k = 0; k < kGrid; ++k)
        {
            double p = 0; for (int f = 0; f < n; ++f) { col[(size_t) f] = frames[(size_t) f][(size_t) k] + (float) now[(size_t) k]; p += std::pow (10, col[(size_t) f] / 10); }
            mean[(size_t) k] = toDb (p / n); high[(size_t) k] = percentile (col, 0.9);
        }
        double hiTop = -200; for (double v : high) hiTop = std::max (hiTop, v);
        int lo = 0; while (lo < kGrid - 1 && high[(size_t) lo] < hiTop - 20) ++lo; // donde empieza de verdad la pista
        // Un zumbido fijo por debajo de 60 Hz no es la pista: suena igual aunque ella suba y baje, y queda separado de ella
        if (gridHz (lo) < 60)
        {
            int e = lo; while (e < kGrid - 1 && high[(size_t) e] >= hiTop - 20) ++e; int up = e; while (up < kGrid - 1 && high[(size_t) up] < hiTop - 20) ++up;
            std::vector<float> own, all; const double tl = loudest(); size_t f = 0; for (float l : loud) if (l >= tl - 28) { double p = 0; for (int k = lo; k < e; ++k) p += std::pow (10, frames[f][(size_t) k] / 10); ++f; own.push_back ((float) (toDb (p) + l)); all.push_back (l); }
            if (up - e >= 4 && gridHz (up) < 400 && percentile (own, 0.9) - percentile (own, 0.1) < 4 && percentile (all, 0.9) - percentile (all, 0.1) > 4) lo = up;
        }
        const double edge = gridHz (lo);

        // 1. Lo que hay por debajo de la pista
        const float cut = (float) std::clamp (edge * 0.72, 25.0, kind != nullptr ? (double) kind->cutTop : 160.0);
        { double p = 0; int m = 0; for (int k = 0; k < kGrid && gridHz (k) < cut * 0.75; ++k, ++m) p += std::pow (10, mean[(size_t) k] / 10); const double below = toDb (p);
          const bool has = std::any_of (existing.begin(), existing.end(), [] (const Band& b) { return b.on && b.shape == Shape::lowCut; });
          if (! has && edge > 45 && m > 0 && below > -50) { Advice a; a.why = Advice::Why::rumble; a.amount = (float) below; a.band.shape = Shape::lowCut; a.band.freq = cut; a.band.q = 0.71f; a.band.slope = 18; add (a); } }

        // 2. Lo que se sale de la tendencia de la propia pista
        const Curve conf = confidence (mean, edge); Curve bend = conf, trend = smooth (mean, bend, 1.5), over {}; const Curve fine = smooth (mean, conf, 0.22);
        // La caída natural de los graves no debe doblar la tendencia: haría parecer que sobra lo de al lado.
        for (int it = 0; it < 4; ++it) { for (int k = 0; k < kGrid; ++k) if (const double hz = gridHz (k); hz < edge * 2.2) bend[(size_t) k] = conf[(size_t) k] * std::clamp (1 - (trend[(size_t) k] - mean[(size_t) k] - 1) / 3, 0.05, 1.0); trend = smooth (mean, bend, 1.5); }
        for (int k = 0; k < kGrid; ++k) over[(size_t) k] = (fine[(size_t) k] - trend[(size_t) k]) * std::min (1.0, conf[(size_t) k] * 1.5);
        if (kind != nullptr) // lo que ese instrumento ya tiene de curva por naturaleza no es un exceso
        {
            Curve ref; for (int k = 0; k < kGrid; ++k) ref[(size_t) k] = reference (gridHz (k)); const Curve rt = smooth (ref, bend, 1.5), rf = smooth (ref, conf, 0.22);
            for (int k = 0; k < kGrid; ++k) over[(size_t) k] -= std::max (0.0, rf[(size_t) k] - rt[(size_t) k]) * std::min (1.0, conf[(size_t) k] * 1.5);
        }
        std::vector<Advice> found; auto left = over;
        const auto silence = [&] (double hz, double oct) { for (int k = 0; k < kGrid; ++k) if (std::abs (std::log2 (gridHz (k) / hz)) < oct) left[(size_t) k] = 0; };
        const int main = (int) (std::max_element (mean.begin(), mean.end()) - mean.begin()); if (gridHz (main) < 120) silence (gridHz (main), 0.5); // el golpe de un bombo, la nota de un bajo
        for (int k = 0; k < kGrid; ++k) if (gridHz (k) < edge * 1.45) left[(size_t) k] = 0; // la fundamental más grave es la pista, no un exceso
        for (const auto& b : existing) if (b.on && b.shape == Shape::bell && (b.gain < 0 || b.range < 0)) silence (b.freq, 0.8);
        const auto care = [this] (int k) { const double hz = gridHz (k); const double m = hz > 90 && hz < 350 ? 1 + 0.35 * mic.proximity : hz > 2500 && hz < 8000 ? 1 + 0.25 * mic.harsh : 1.0; return m * (kind == nullptr ? 1.0 : kind->body.has (hz) ? 0.65 : kind->watch.has (hz) ? 1.25 : 1.0); };
        while (found.size() < 3)
        {
            int at = 1; for (int k = 1; k < kGrid - 1; ++k) if (left[(size_t) k] * care (k) > left[(size_t) at] * care (at)) at = k;
            for (;;) { const int up = left[(size_t) at + 1] > left[(size_t) at - 1] ? at + 1 : at - 1; if (up < 1 || up > kGrid - 2 || left[(size_t) up] <= left[(size_t) at]) break; at = up; } // a la cima de ese bulto
            const double pk = left[(size_t) at]; if (pk * care (at) < 2.2) break;
            if (over[(size_t) at - 1] > pk || over[(size_t) at + 1] > pk) { left[(size_t) at] = 0; continue; } // la falda de otro bulto, no uno propio
            int a = at, b = at; while (a > 0 && left[(size_t) a - 1] > 0 && over[(size_t) a - 1] > 0.5 * pk && over[(size_t) a - 1] < over[(size_t) a] + 0.8) --a; while (b < kGrid - 1 && left[(size_t) b + 1] > 0 && over[(size_t) b + 1] > 0.5 * pk && over[(size_t) b + 1] < over[(size_t) b] + 0.8) ++b;
            double w = 0, c = 0; for (int k = a; k <= b; ++k) { w += over[(size_t) k]; c += over[(size_t) k] * std::log2 (gridHz (k)); }
            const double width = std::max (0.45, std::log2 (gridHz (b) / gridHz (a)) + 0.1), hz = std::exp2 (c / w);
            silence (hz, 0.75); silence (gridHz (at), 0.3);
            Advice x; x.band.freq = (float) hz; x.band.q = (float) std::clamp (1 / (std::exp2 (width / 2) - std::exp2 (-width / 2)), 0.7, 3.0);
            for (int f = 0; f < n; ++f) col[(size_t) f] = (float) detector (frames[(size_t) f], x.band);
            const auto levels = col; const double mid = percentile (col, 0.5), hot = percentile (col, 0.92);
            const bool near = hz > 90 && hz < 350 && mic.proximity >= 0.35f; x.mic = near ? Advice::Mic::near : hz > 2500 && hz < 8000 && mic.harsh >= 0.5f ? Advice::Mic::harsh : Advice::Mic::none;
            if (hot - mid > (hz > 4000 ? 4.5 : near ? 5.5 - 2 * mic.proximity : 5.5)) // a ratos: dinámica. La cercanía va y viene: con esos micros se prefiere
            {
                const double thr = percentile (col, 0.6); const bool sharp = hz > 2000;
                x.why = Advice::Why::jumps; x.band.dyn = Dyn::dynamic; x.band.relative = true; x.band.threshold = (float) std::clamp (thr, -78.0, 18.0); x.band.attack = sharp ? 3.0f : 15.0f; x.band.release = sharp ? 70.0f : 200.0f;
                x.band.range = (float) -std::clamp ((0.35 * (hot - thr) + 0.35 * pk) * intensity, 1.5, 8.0);
                int on = 0; for (float v : levels) if (v > thr + 1) ++on; x.amount = 100.0f * (float) on / (float) n;
            }
            else { x.amount = (float) pk; x.band.gain = (float) -std::clamp ((0.6 * pk) * intensity, 1.0, 6.0); }
            found.push_back (x);
        }

        // 3. Balance general hacia una referencia, solo si se ha dicho qué es
        std::vector<Advice> tone;
        if (kind != nullptr)
        {
            const Curve broad = smooth (mean, conf, 0.8);
            double w = 0, m = 0; for (int k = 0; k < kGrid; ++k) { const double hz = gridHz (k), g = conf[(size_t) k] * (hz > 150 && hz < 6000 ? 1 : 0.1); w += g; m += g * (reference (hz) - broad[(size_t) k]); }
            m /= std::max (1e-9, w);
            // Solo un estante por lado: lo ancho. Se prueban unas pocas esquinas y se queda la que mejor encaja.
            const bool low = ! hasShape (Shape::lowShelf), high = ! hasShape (Shape::highShelf); double best = 1e300; Advice lo2, hi2;
            for (double fl : { 130.0, 180.0, 250.0, 350.0 }) for (double fh : { 2500.0, 4000.0, 6000.0, 9000.0 })
            {
                double A = 1e-6, B = 0, C = 1e-6, X = 0, Y = 0; std::array<double, kGrid> l {}, h {}, want {};
                for (int k = 0; k < kGrid; ++k) { const double hz = gridHz (k), g = conf[(size_t) k]; l[(size_t) k] = low ? shelf (Shape::lowShelf, fl, hz) : 0; h[(size_t) k] = high ? shelf (Shape::highShelf, fh, hz) : 0; want[(size_t) k] = std::clamp (reference (hz) - broad[(size_t) k] - m, -10.0, 10.0); A += g * l[(size_t) k] * l[(size_t) k]; B += g * l[(size_t) k] * h[(size_t) k]; C += g * h[(size_t) k] * h[(size_t) k]; X += g * l[(size_t) k] * want[(size_t) k]; Y += g * h[(size_t) k] * want[(size_t) k]; }
                const double det = A * C - B * B, gl = (X * C - Y * B) / det, gh = (Y * A - X * B) / det; double e = 0;
                for (int k = 0; k < kGrid; ++k) { const double d = want[(size_t) k] - gl * l[(size_t) k] - gh * h[(size_t) k]; e += conf[(size_t) k] * d * d; }
                if (e < best) { best = e; lo2.band.freq = (float) fl; hi2.band.freq = (float) fh; lo2.amount = (float) gl; hi2.amount = (float) gh; }
            }
            lo2.band.shape = Shape::lowShelf; hi2.band.shape = Shape::highShelf;
            // Voz y mezcla tienen una referencia medida; las de los instrumentos son aproximadas y pesan menos.
            const bool measured = kind->balance[0] > 0; const double trust = measured ? 0.4 : 0.3, most = measured ? 3.0 : 2.0;
            for (auto* x : { &lo2, &hi2 })
            {
                x->why = Advice::Why::tone; x->band.q = 0.71f; 
                const bool lows = x == &lo2, cuts = x->amount < 0; const double push = lows && cuts ? mic.proximity : ! lows && ! cuts ? mic.dark : 0; // graves de más por cercanía, o agudos que el micro no recoge
                x->amount = x->band.gain = (float) std::clamp ((trust * (1 + 0.6 * push) - (! lows && cuts ? 0.15 * mic.dark : 0)) * x->amount * intensity, -most - push, most + push); x->mic = push < 0.35 ? Advice::Mic::none : lows ? Advice::Mic::near : Advice::Mic::dark;
                if (std::abs (x->amount) >= 0.8f) tone.push_back (*x);
            }
        }
        while (advice.size() + found.size() + tone.size() > 5) found.pop_back(); // las menores
        for (auto& x : found) add (x); for (auto& x : tone) add (x);
        std::sort (advice.begin(), advice.end(), [] (const Advice& x, const Advice& y) { return x.band.freq < y.band.freq; });
        state = advice.empty() ? State::nothing : State::ready;
    }

    // Balance de referencia en dB por banda de ancho proporcional.
    // Voz: aproximación propia a partir del espectro medio del habla (Byrne y otros, 1994), con el cuerpo
    // de un micro cercano por debajo de 400 Hz y el brillo de una voz ya mezclada por encima de 2 kHz.
    // Los demás instrumentos: Instruments.h. Mezcla: caída media de los discos comerciales (Pestana y otros, 2013), aproximada por tramos.
    double reference (double hz) const noexcept
    {
        static constexpr double vf[] = { 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000 };
        static constexpr double vd[] = { 50, 57, 60, 61, 61.5, 62, 62, 62.1, 62.1, 60.5, 56.8, 53.7, 53.0, 52.0, 48.7, 48.1, 46.8, 45.6, 44.5, 44.3, 43.7, 43.4, 41.3, 40.7 };
        static constexpr double mf[] = { 25, 40, 60, 100, 4000, 8000, 12000, 16000, 19000 }, md[] = { -16, -4, 0, 0, -10.6, -14, -18, -23, -30 };
        const auto at = [hz] (const double* f, const double* d, int m) { if (hz <= f[0]) return d[0]; for (int i = 1; i < m; ++i) if (hz <= f[i]) return d[i - 1] + (d[i] - d[i - 1]) * std::log (hz / f[i - 1]) / std::log (f[i] / f[i - 1]); return d[m - 1]; };
        if (kind == nullptr || kind->balance[0] <= 0) return kind == nullptr ? 0 : balanceAt (*kind, hz);
        return std::strcmp (kind->code, "mix") != 0 ? at (vf, vd, 24) + std::clamp (1.5 * std::log2 (hz / 2000), 0.0, 4.0) : at (mf, md, 9);
    }

private:
    using Curve = std::array<double, kGrid>; using Frame = std::array<float, kGrid>;
    int needed() const noexcept { return (int) (seconds * sr / hop); }
    bool hasShape (Shape s) const { return std::any_of (existing.begin(), existing.end(), [s] (const Band& b) { return b.on && b.shape == s; }); }
    static double shelf (Shape s, double f, double hz) { Band b; b.shape = s; b.freq = (float) f; b.gain = 1; b.q = 0.71f; return Engine::bandDb (b, hz); }
    void add (Advice a) { a.band.on = true; advice.push_back (a); }
    static double percentile (std::vector<float> v, double p) { const auto i = (std::ptrdiff_t) (p * (double) (v.size() - 1)); std::nth_element (v.begin(), v.begin() + i, v.end()); return v[(size_t) i]; }
    static Curve confidence (const Curve& m, double edge)
    {
        double t = -200; for (double v : m) t = std::max (t, v); Curve c;
        for (int k = 0; k < kGrid; ++k) c[(size_t) k] = std::clamp ((m[(size_t) k] - t + 60) / 15, 0.0, 1.0) * std::clamp (1 + 4 * std::log2 (gridHz (k) / edge), 0.0, 1.0) + 1e-4;
        return c;
    }
    // Media local con pendiente (no se tuerce en los extremos); ancho en octavas
    static Curve smooth (const Curve& x, const Curve& w, double oct)
    {
        const double per = std::log2 (gridHz (1) / gridHz (0)) / oct; Curve o;
        for (int i = 0; i < kGrid; ++i)
        {
            double s = 0, sx = 0, sxx = 0, sy = 0, sxy = 0; for (int k = 0; k < kGrid; ++k) { const double d = (k - i) * per, g = std::exp (-0.5 * d * d) * w[(size_t) k]; s += g; sx += g * d; sxx += g * d * d; sy += g * x[(size_t) k]; sxy += g * d * x[(size_t) k]; }
            const double det = s * sxx - sx * sx; o[(size_t) i] = det > 1e-6 * s * s ? (sy * sxx - sx * sxy) / det : sy / s;
        }
        return o;
    }
    // Lo que leerá el detector relativo de la banda: su zona frente al total.
    static double detector (const Frame& v, const Band& b) noexcept
    {
        double p = 0; const double q = std::clamp ((double) b.q, 0.3, 12.0);
        for (int k = 0; k < kGrid; ++k)
        {
            const double x = gridHz (k) / b.freq, y = q * (x - 1 / x), e = std::pow (10, v[(size_t) k] / 10);
            p += b.shape == Shape::bell ? e / (1 + y * y) : b.shape == Shape::lowShelf ? e / (1 + x * x * x * x) : e / (1 + 1 / (x * x * x * x));
        }
        return toDb (p);
    }
    double loudest() const noexcept { double t = -100; for (float l : loud) t = std::max (t, (double) l); return t; }
    std::vector<const Frame*> audible() const { std::vector<const Frame*> o; const double t = loudest(); for (size_t i = 0; i < loud.size(); ++i) if (loud[i] >= t - 28) o.push_back (&past[i]); return o; }
    void forget() { fill = 0; past.clear(); loud.clear(); advice.clear(); }

    void frame()
    {
        for (int i = 0; i < N; ++i) tmp[(size_t) i] = buf[(size_t) i] * win[(size_t) i];
        fft.forward (tmp.data(), re.data(), im.data());
        double e = 0; for (int k = 1; k <= N / 2; ++k) e += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
        const double l = toDb (e * scale); if (l < -65) return;
        Frame g; const double hz = sr / N, half = std::exp2 (0.5 * std::log2 (gridHz (1) / gridHz (0)));
        for (int b = 0; b < kGrid; ++b)
        {
            const double a = gridHz (b) / half / hz, z = gridHz (b) * half / hz; double p = 0; // reparto exacto: la suma de todas es el total
            for (int k = std::max (1, (int) std::floor (a + 0.5)); k <= std::min (N / 2, (int) std::floor (z + 0.5)); ++k) { const double in = std::min (z, k + 0.5) - std::max (a, k - 0.5); if (in > 0) p += in * (re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]); }
            g[(size_t) b] = (float) toDb (p / e);
        }
        if (l < loudest() - 28) return; // silencios y colas no cuentan
        past.push_back (g); loud.push_back ((float) l); if ((int) past.size() > needed() * 4 / 3) { past.pop_front(); loud.pop_front(); }
    }

    double sr = 48000, scale = 1; int N = 4096, hop = 2048, fill = 0;
    RealFft fft; std::vector<float> win, buf, tmp, re, im; std::deque<Frame> past; std::deque<float> loud; State state = State::idle;
};
} // namespace matiz
