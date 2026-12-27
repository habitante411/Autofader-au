#pragma once
#include "dsp/Assist.h" // del motor de Matiz
#include <deque>

// Diagnóstico de Matiz Go: parte de lo que se nota («suena pesada»), lo busca en la toma,
// lo mide y prepara la corrección. Se ejecuta fuera del hilo de audio.
namespace go
{
using matiz::Band; using matiz::Shape; using matiz::Dyn; using matiz::kGrid; using matiz::gridHz; using matiz::toDb;

enum Problem { heavy, boomy, boxy, nasal, unclear, harsh, esses, noAir, thin, kProblems };

struct Fix
{
    // general: aún no ha oído la toma; notFound: la ha oído y no mide nada raro, así que propone algo suave
    // empty: ahí arriba no hay sonido que levantar
    enum class Level { general, notFound, slight, clear, empty };
    Level level = Level::general;
    float hz = 0, db = 0, percent = 0; // dónde, cuánto se sale de lo normal y qué parte del tiempo (eses)
    float severity = 0;                // para ordenar: 1 = se nota claramente
    std::array<Band, 2> bands {};      // con la cantidad al 100 %
};

class Diagnosis
{
public:
    using Curve = std::array<double, kGrid>; using Frame = std::array<float, kGrid>;
    static constexpr double seconds = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate; N = sr > 100000 ? 16384 : sr > 50000 ? 8192 : 4096; hop = N / 2; fft.prepare (N); win.resize ((size_t) N); double s = 0;
        for (int i = 0; i < N; ++i) { win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * matiz::kPi * (i + 0.5) / N)); s += win[(size_t) i] * win[(size_t) i]; }
        scale = 4 / (N * s); buf.assign ((size_t) N, 0); tmp = buf; re.assign ((size_t) N / 2 + 1, 0); im = re; forget();
    }
    void forget() { fill = 0; past.clear(); loud.clear(); }
    double progress() const noexcept { return std::min (1.0, (double) heard() / needed()); }
    bool ready() const noexcept { return heard() >= needed(); }

    void push (const float* x, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            buf[(size_t) fill] = x[i];
            if (++fill == N) { frame(); std::copy (buf.begin() + hop, buf.end(), buf.begin()); fill = N - hop; }
        }
    }

    // Corrección de partida, sin haber oído nada: suave y en el sitio habitual.
    static Fix general (Problem p)
    {
        Fix f; auto& a = f.bands[0]; auto& b = f.bands[1]; a.on = true;
        const auto bell = [] (Band& x, float hz, float gain, float q) { x.on = true; x.freq = hz; x.gain = gain; x.q = q; };
        const auto moving = [] (Band& x, float hz, float range, float q, float thr, float atk, float rel) { x.on = true; x.freq = hz; x.q = q; x.dyn = Dyn::dynamic; x.relative = true; x.range = range; x.threshold = thr; x.attack = atk; x.release = rel; };
        switch (p)
        {
            case heavy:   bell (a, 220, -2.5f, 0.8f); break;
            case boomy:   moving (a, 140, -4, 1.4f, -4, 20, 200); b.on = true; b.shape = Shape::lowCut; b.freq = 75; b.q = 0.71f; b.slope = 18; break;
            case boxy:    bell (a, 500, -2.5f, 1.3f); break;
            case nasal:   bell (a, 1100, -2.5f, 1.6f); break;
            case unclear: bell (a, 3000, 2, 0.8f); bell (b, 300, -1, 0.8f); break;
            case harsh:   moving (a, 3400, -3.5f, 1.1f, -13, 4, 100); break;
            case esses:   moving (a, 7000, -5, 1.3f, -12, 1, 60); break;
            case noAir:   bell (a, 9500, 2.5f, 0.71f); a.shape = Shape::highShelf; break;
            case thin:    bell (a, 190, 2.5f, 0.7f); break;
            case kProblems: break;
        }
        f.hz = a.freq; return f;
    }

    // voice: compara con el balance medio de una voz; si no, con la tendencia de la propia pista.
    std::array<Fix, kProblems> run (bool voice) const
    {
        std::array<Fix, kProblems> out; for (int i = 0; i < kProblems; ++i) out[(size_t) i] = general ((Problem) i);
        std::vector<const Frame*> use; std::vector<double> power; { const double t = loudest(); for (size_t i = 0; i < loud.size(); ++i) if (loud[i] >= t - 28) { use.push_back (&past[i]); power.push_back (std::pow (10, loud[i] / 10)); } }
        const auto n = use.size(); if (n < 20) return out;

        // Espectro medio de potencia, como se define el de referencia: lo fuerte pesa más y las eses no lo tuercen
        Curve mean {}; { double w = 0; for (size_t i = 0; i < n; ++i) { w += power[i]; for (int k = 0; k < kGrid; ++k) mean[(size_t) k] += power[i] * std::pow (10, (*use[i])[(size_t) k] / 10); } for (auto& m : mean) m = toDb (m / w); }
        const double top = *std::max_element (mean.begin(), mean.end());
        int e = 0; while (e < kGrid - 1 && mean[(size_t) e] < top - 20) ++e; const double edge = gridHz (e); // donde empieza la pista
        const Curve fine = smooth (mean, 0.22), trend = smooth (mean, 1.2);
        Curve dev; // cuánto se sale cada zona de lo normal
        if (voice) { for (int k = 0; k < kGrid; ++k) dev[(size_t) k] = mean[(size_t) k] - voiceBalance (gridHz (k)); }
        else
        {
            // Recta por mínimos cuadrados entre el principio de la pista y 8 kHz: lo «normal» es la caída de la propia pista
            double s = 0, sx = 0, sy = 0, sxx = 0, sxy = 0; for (int k = e; k < kGrid && gridHz (k) < 8000; ++k) { const double x = std::log2 (gridHz (k)); ++s; sx += x; sy += mean[(size_t) k]; sxx += x * x; sxy += x * mean[(size_t) k]; }
            const double det = s * sxx - sx * sx, m = det > 1e-6 ? (s * sxy - sx * sy) / det : 0, c = (sy - m * sx) / std::max (1.0, s);
            for (int k = 0; k < kGrid; ++k) dev[(size_t) k] = mean[(size_t) k] - (m * std::log2 (gridHz (k)) + c);
        }
        Curve normal; for (int k = 0; k < kGrid; ++k) normal[(size_t) k] = mean[(size_t) k] - dev[(size_t) k]; // lo esperado en cada zona, sin suavizar
        dev = smooth (dev, 0.25);
// Cada zona se compara con el resto del sonido, no consigo misma: si no, un exceso ancho se taparía solo.
        const auto rest = [&dev] (double lo, double hi) { std::vector<float> v; for (int k = 0; k < kGrid; ++k) if (gridHz (k) >= lo && gridHz (k) <= hi) v.push_back ((float) dev[(size_t) k]); return percentile (v, 0.5); };
        { const double m = rest (250, 5000); for (auto& d : dev) d -= m; }

        const auto average = [&dev] (double lo, double hi) { double s = 0; int m = 0; for (int k = 0; k < kGrid; ++k) if (gridHz (k) >= lo && gridHz (k) <= hi) { s += dev[(size_t) k]; ++m; } return m > 0 ? s / m : 0; };
        const auto peakOf = [] (const Curve& c, double lo, double hi) { int at = -1; for (int k = 0; k < kGrid; ++k) if (gridHz (k) >= lo && gridHz (k) <= hi && (at < 0 || c[(size_t) k] > c[(size_t) at])) at = k; return at; };
        Curve bump; for (int k = 0; k < kGrid; ++k) bump[(size_t) k] = fine[(size_t) k] - trend[(size_t) k];
        // slight: a partir de cuándo se avisa; clear: a partir de cuándo se nota claramente
        const auto grade = [&out] (Problem p, double hz, double db, double slight, double clear)
        {
            auto& f = out[(size_t) p]; f.hz = (float) hz; f.db = (float) std::max (0.0, db); f.severity = (float) (db / clear);
            f.level = db >= clear ? Fix::Level::clear : db >= slight ? Fix::Level::slight : Fix::Level::notFound; return f.level != Fix::Level::notFound;
        };
        const auto size = [] (double v, double lo, double hi) { return (float) std::clamp (v, lo, hi); };
        // Parte del exceso que se quita: algo más de la mitad si es leve y casi todo si es claro. Con menos, a igual
        // sonoridad, el cambio no se oye; con todo, la pista pierde el carácter.
        const auto share = [] (double db, double slight, double clear) { return db * std::clamp (0.6 + 0.25 * (db - slight) / (clear - slight), 0.6, 0.85); };
        const auto band = [&out] (Problem p) -> Band& { return out[(size_t) p].bands[0]; };
        const auto levels = [&use] (const Band& b) { std::vector<float> v; for (auto* f : use) v.push_back ((float) detector (*f, b)); return v; };

        // Pesada: energía total de 110 a 420 Hz frente al resto. Se mide la zona entera y no un pico: en una voz cantada
        // el pico es la nota, y por sí solo no quiere decir que sobren graves.
        { const auto zone = [&] (double lo, double hi) { double p = 0, q = 0; for (int k = 0; k < kGrid; ++k) if (gridHz (k) >= lo && gridHz (k) <= hi) { p += std::pow (10, mean[(size_t) k] / 10); q += std::pow (10, normal[(size_t) k] / 10); } return toDb (p) - toDb (q); };
          const double lo = std::max (110.0, edge), db = lo < 300 ? zone (lo, 420) - zone (600, 5000) : 0; const Curve wide = smooth (dev, 0.6); double w = 0, c = 0; for (int k = 0; k < kGrid; ++k) if (gridHz (k) >= lo && gridHz (k) <= 420) { const double x = std::max (0.0, wide[(size_t) k]); w += x; c += x * std::log2 (gridHz (k)); }
          const double hz = w > 0 ? std::exp2 (c / w) : 220; band (heavy).q = 0.7f; if (grade (heavy, hz, db, voice ? 5 : 3.5, voice ? 7.5 : 5.5)) { band (heavy).freq = (float) hz; band (heavy).gain = -size (share (db, voice ? 5 : 3.5, voice ? 7.5 : 5.5), 3, 9); } else band (heavy).gain = -2.5f; }
        // Retumba: unas notas graves suenan mucho más que las otras. Se compara cada nota con las demás,
        // para no confundir la nota que más se canta con una resonancia.
        { const auto [hz, db] = ringing (use); auto& f = out[boomy]; f.bands[1].freq = (float) std::clamp (edge * 0.72, 30.0, 120.0);
          const bool found = grade (boomy, hz, db, 5, 8); if (found) { band (boomy).freq = (float) hz; band (boomy).q = 2; } else f.hz = band (boomy).freq;
          band (boomy).range = found ? -size (1.2 * db, 4, 11) : -3.0f; band (boomy).threshold = (float) std::clamp (percentile (levels (band (boomy)), found ? 0.5 : 0.7), -78.0, 18.0); }
        // Caja y nariz: bultos en los medios
        const auto mid = [&] (Problem p, double lo, double hi, double q) { const int k = peakOf (bump, lo, hi); if (k < 0) return; const bool edgePeak = (k > 0 && bump[(size_t) k - 1] > bump[(size_t) k]) || (k < kGrid - 1 && bump[(size_t) k + 1] > bump[(size_t) k]); // la falda de otro bulto
            const double db = edgePeak ? 0 : std::min (bump[(size_t) k] + 1, dev[(size_t) k] + 2); if (grade (p, gridHz (k), db, 3.2, 4.8)) { band (p).freq = (float) gridHz (k); band (p).q = (float) q; band (p).gain = -size (db, 3, 8); } else { out[(size_t) p].hz = band (p).freq; band (p).gain = -2.5f; } };
        mid (boxy, 340, 760, 1.4); mid (nasal, 800, 1700, 1.8);
        // No se entiende: las consonantes quedan por debajo del cuerpo
        { const double db = average (150, 400) - average (1500, 4500); if (grade (unclear, 3000, db, 3, 6)) { band (unclear).gain = size (0.5 * db, 2, 5.5); out[unclear].bands[1].gain = -size (0.35 * db, 1, 4); } else { band (unclear).gain = 2; out[unclear].bands[1].gain = -1; } }
        // Áspera: 2,2 a 5,5 kHz por encima de lo normal; solo se baja cuando salta
        { const Curve w = smooth (dev, 0.2); const int k = peakOf (w, 2200, 5200); const double db = w[(size_t) k] - rest (300, 2000); band (harsh).freq = (float) gridHz (k); const bool found = grade (harsh, gridHz (k), db, 5, 7.5); const auto v = levels (band (harsh)); band (harsh).threshold = (float) std::clamp (percentile (v, 0.7), -78.0, 18.0); band (harsh).range = found ? -size (db, 4.5, 10) : -3.0f; }
        // Eses: ratos en los que casi toda la energía está entre 5 y 10 kHz
        { std::vector<std::pair<float, const Frame*>> v; const auto l = levels (band (esses)); for (size_t i = 0; i < n; ++i) v.push_back ({ l[i], use[i] }); std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a.first > b.first; });
          Curve hot {}; const size_t m = std::max<size_t> (3, n / 25); for (int k = 0; k < kGrid; ++k) { double p = 0; for (size_t i = 0; i < m; ++i) p += std::pow (10, (*v[i].second)[(size_t) k] / 10); hot[(size_t) k] = toDb (p / (double) m); }
          const int k = peakOf (smooth (hot, 0.3), 4800, 9500); band (esses).freq = (float) gridHz (k); const auto w = levels (band (esses)); const double top97 = percentile (w, 0.97), midway = percentile (w, 0.5);
          const bool found = grade (esses, gridHz (k), top97 + 10, 4, 7); band (esses).threshold = (float) std::clamp (std::max (midway + 3, top97 - 17), -78.0, 18.0); band (esses).q = found ? 0.9f : 1.3f; band (esses).range = found ? -size (1.3 * (top97 + 10), 6, 12) : -4.0f;
          int on = 0; for (float x : w) if (x > band (esses).threshold + 2) ++on; out[esses].percent = 100.0f * (float) on / (float) n; }
        // Áspera y eses a menos de media octava se pisan: cada una algo menos, para que juntas no apaguen las consonantes
        if (out[harsh].level != Fix::Level::notFound && out[esses].level != Fix::Level::notFound && std::abs (std::log2 (band (esses).freq / band (harsh).freq)) < 0.5f) { band (harsh).range *= 0.75f; band (esses).range *= 0.75f; }
        // Aire: lo que falta entre 9 y 15 kHz
        { const double db = rest (1000, 6000) - average (9000, 15000); if (grade (noAir, 11000, db, 6, 9)) band (noAir).gain = size (0.35 * db, 2.5, 5); else band (noAir).gain = 2;
          const double up = [&] { double p = 0; for (int k = 0; k < kGrid; ++k) if (gridHz (k) >= 9500) p += std::pow (10, mean[(size_t) k] / 10); return toDb (p); }(); if (up < -52) { out[noAir].level = Fix::Level::empty; band (noAir).freq = 5500; band (noAir).gain = 1.5f; } }
        // Fina: le falta cuerpo
        { const double db = rest (450, 4000) - average (std::max (120.0, edge), std::max (300.0, edge * 1.5)); if (grade (thin, std::clamp (edge * 1.3, 150.0, 260.0), db, 5.5, 9)) band (thin).gain = size (0.65 * db, 3, 6.5); else band (thin).gain = 2; band (thin).freq = (float) std::clamp (edge * 1.3, 150.0, 260.0); }
        // Fuerza elegida de oído por Manuel (27-12-2026). El aire no sube más: junto a «pesada» sacaría las eses.
        // 12 dB es lo máximo que se guarda en un proyecto.
        // «Pesada» y «caja» pegadas ya suman mucho entre las dos: con más, los medios quedan ásperos.
        const bool together = out[heavy].level != Fix::Level::notFound && out[boxy].level != Fix::Level::notFound && std::abs (std::log2 (band (boxy).freq / band (heavy).freq)) < 1.1f;
        for (int p = 0; p < kProblems; ++p) if (p != noAir && ! (together && (p == heavy || p == boxy))) for (auto& b : out[(size_t) p].bands) { b.gain = std::clamp (b.gain * 1.3f, -12.0f, 12.0f); b.range = std::clamp (b.range * 1.3f, -12.0f, 12.0f); }
        return out;
    }

    // «No lo sé, escúchala tú»: lo que de verdad se nota, como mucho tres cosas y sin contradecirse.
    static std::vector<Problem> worst (const std::array<Fix, kProblems>& all, bool voice)
    {
        std::vector<Problem> v; for (int i = 0; i < kProblems; ++i) if (all[(size_t) i].level == Fix::Level::clear && (voice || ! (i == nasal || i == unclear || i == esses))) v.push_back ((Problem) i);
        std::sort (v.begin(), v.end(), [&all] (Problem a, Problem b) { return all[(size_t) a].severity > all[(size_t) b].severity; });
        const auto drop = [&v] (Problem keep, Problem gone) { if (std::find (v.begin(), v.end(), keep) != v.end()) v.erase (std::remove (v.begin(), v.end(), gone), v.end()); };
        drop (heavy, unclear); drop (boomy, unclear); drop (harsh, unclear); drop (heavy, thin); drop (boomy, thin);
        if (std::abs (std::log2 (all[heavy].hz / std::max (1.0f, all[boomy].hz))) < 0.9f) drop (heavy, boomy); // el mismo exceso, contado una vez
        if (v.size() > 3) v.resize (3);
        return v;
    }

    // Dos correcciones que bajan la misma zona no se suman enteras.
    static float overlap (const std::array<Fix, kProblems>& all, Problem p, const std::array<float, kProblems>& amount) noexcept
    {
        const auto near = [&] (Problem o) { return amount[(size_t) o] > 0.01f && std::abs (std::log2 (all[(size_t) o].bands[0].freq / all[(size_t) p].bands[0].freq)) < 0.9f; };
        return (p == heavy && near (boomy)) || (p == boomy && near (heavy)) ? 0.65f : 1.0f;
    }

    // Espectro medio del habla (Byrne y otros, 1994), con el brillo de una voz ya mezclada desde 2 kHz.
    static double voiceBalance (double hz) noexcept
    {
        static constexpr double f[] = { 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000 };
        static constexpr double d[] = { 50, 57, 60, 61, 61.5, 62, 62, 62.1, 62.1, 60.5, 56.8, 53.7, 53.0, 52.0, 48.7, 48.1, 46.8, 45.6, 44.5, 44.3, 43.7, 43.4, 41.3, 40.7 };
        double v = d[23]; if (hz <= f[0]) v = d[0]; else for (int i = 1; i < 24; ++i) if (hz <= f[i]) { v = d[i - 1] + (d[i] - d[i - 1]) * std::log (hz / f[i - 1]) / std::log (f[i] / f[i - 1]); break; }
        return v + std::clamp (1.5 * std::log2 (hz / 2000), 0.0, 4.0);
    }

private:
    int needed() const noexcept { return (int) (seconds * sr / hop); }
    int heard() const noexcept { return (int) std::count_if (loud.begin(), loud.end(), [t = loudest()] (float l) { return l >= t - 28; }); }
    double loudest() const noexcept { double t = -100; for (float l : loud) t = std::max (t, (double) l); return t; }
    static double percentile (std::vector<float> v, double p) { const auto i = (std::ptrdiff_t) (p * (double) (v.size() - 1)); std::nth_element (v.begin(), v.begin() + i, v.end()); return v[(size_t) i]; }
    // Nota grave que más destaca: por instante, el armónico más fuerte entre 70 y 250 Hz frente a los medios; luego, esa
    // nota frente a lo habitual en las otras. Tiene que repetirse en las dos mitades de lo oído: una vocal abierta o un
    // final de frase no se repiten en la misma nota; una resonancia de la habitación, sí.
    static std::pair<double, double> ringing (const std::vector<const Frame*>& use)
    {
        using Notes = std::array<std::vector<float>, kGrid>; std::array<Notes, 2> half; int lo = 0, hi = 0; while (gridHz (lo) < 70) ++lo; while (gridHz (hi) < 250) ++hi;
        for (size_t i = 0; i < use.size(); ++i)
        {
            const auto& f = *use[i]; int at = lo; double p = 0, m = 0; for (int k = lo; k < hi; ++k) if (f[(size_t) k] > f[(size_t) at]) at = k;
            for (int k = 0; k < kGrid; ++k) { const double e = std::pow (10, f[(size_t) k] / 10); if (std::abs (k - at) <= 1) p += e; else if (gridHz (k) > 500 && gridHz (k) < 3000) m += e; }
            if (p > 0.05) for (int k = at - 1; k <= at + 1; ++k) half[i * 2 / use.size()][(size_t) k].push_back ((float) (toDb (p) - toDb (m))); // solo si hay nota de verdad
        }
        const auto excess = [&] (const Notes& n, int note) { std::vector<float> others; for (int k = lo; k < hi; ++k) if (std::abs (k - note) > 2 && n[(size_t) k].size() >= 4) others.push_back ((float) percentile (n[(size_t) k], 0.5)); return others.size() < 3 || n[(size_t) note].size() < 4 ? 0.0 : percentile (n[(size_t) note], 0.5) - percentile (others, 0.5); };
        std::pair<double, double> best { 140, 0 }; for (int k = lo; k < hi; ++k) if (const double x = std::min (excess (half[0], k), excess (half[1], k)); x > best.second) best = { gridHz (k), x };
        return best;
    }
    static Curve smooth (const Curve& x, double oct) // media local con pendiente, ancho en octavas
    {
        const double per = std::log2 (gridHz (1) / gridHz (0)) / oct; Curve o;
        for (int i = 0; i < kGrid; ++i)
        {
            double s = 0, sx = 0, sxx = 0, sy = 0, sxy = 0; for (int k = 0; k < kGrid; ++k) { const double d = (k - i) * per, g = std::exp (-0.5 * d * d); s += g; sx += g * d; sxx += g * d * d; sy += g * x[(size_t) k]; sxy += g * d * x[(size_t) k]; }
            o[(size_t) i] = (sy * sxx - sx * sxy) / (s * sxx - sx * sx);
        }
        return o;
    }
    static double detector (const Frame& v, const Band& b) noexcept // lo que leerá la banda: su zona frente al total
    {
        double p = 0; for (int k = 0; k < kGrid; ++k) { const double x = gridHz (k) / b.freq, y = std::clamp ((double) b.q, 0.3, 12.0) * (x - 1 / x); p += std::pow (10, v[(size_t) k] / 10) / (1 + y * y); } return toDb (p);
    }
    void frame()
    {
        for (int i = 0; i < N; ++i) tmp[(size_t) i] = buf[(size_t) i] * win[(size_t) i];
        fft.forward (tmp.data(), re.data(), im.data());
        double e = 0; for (int k = 1; k <= N / 2; ++k) e += re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
        const double l = toDb (e * scale); if (l < -65 || l < loudest() - 28) return; // silencios y colas no cuentan
        Frame g; const double hz = sr / N, half = std::exp2 (0.5 * std::log2 (gridHz (1) / gridHz (0)));
        for (int b = 0; b < kGrid; ++b)
        {
            const double a = gridHz (b) / half / hz, z = gridHz (b) * half / hz; double p = 0;
            for (int k = std::max (1, (int) std::floor (a + 0.5)); k <= std::min (N / 2, (int) std::floor (z + 0.5)); ++k) { const double in = std::min (z, k + 0.5) - std::max (a, k - 0.5); if (in > 0) p += in * (re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]); }
            g[(size_t) b] = (float) toDb (p / e);
        }
        past.push_back (g); loud.push_back ((float) l); if ((int) past.size() > needed() * 5 / 3) { past.pop_front(); loud.pop_front(); }
    }

    double sr = 48000, scale = 1; int N = 4096, hop = 2048, fill = 0;
    matiz::RealFft fft; std::vector<float> win, buf, tmp, re, im; std::deque<Frame> past; std::deque<float> loud;
};
} // namespace go
