#pragma once
#include "dsp/Engine.h" // motor de Matiz

// Las siete zonas con nombre: su mando de volumen (bandas anchas del motor) y Solo / Mute para escuchar.
namespace go
{
constexpr int kZones = 7;
struct Zone { const char* name; double lo, hi; double centre() const { return std::sqrt (lo * hi); } };
inline constexpr Zone zones[kZones] = { { "Graves", 20, 120 }, { "Cuerpo", 120, 350 }, { "Caja|zona", 350, 800 }, { "Medios", 800, 1800 }, { "Presencia", 1800, 5000 }, { "Brillo", 5000, 10000 }, { "Aire", 10000, 20000 } };
inline int zoneAt (double hz) { int z = 0; while (z < kZones - 1 && hz >= zones[z].hi) ++z; return z; }

// Los extremos son estanterías; el resto, campanas tan anchas como su zona (a mitad de ganancia en los bordes)
inline matiz::Band zoneBand (int z, float db)
{
    matiz::Band b; b.on = std::abs (db) > 0.01f; b.gain = db; b.q = 0.71f; if (z == 0) { b.shape = matiz::Shape::lowShelf; b.freq = (float) zones[0].hi; return b; } if (z == kZones - 1) { b.shape = matiz::Shape::highShelf; b.freq = (float) zones[z].lo; return b; }
    b.shape = matiz::Shape::bell; b.freq = (float) zones[z].centre(); b.q = (float) (b.freq / (zones[z].hi - zones[z].lo)); return b;
}

// Parte el sonido en las siete zonas (Linkwitz-Riley de 48 dB/oct) y deja pasar solo las que se piden.
// Si suenan todas, no toca nada.
class ZoneListen
{
public:
    void prepare (double sampleRate) noexcept
    {
        glide = 1 - (float) std::exp (-1 / (0.008 * sampleRate));
        for (int i = 0; i < kZones - 1; ++i) { const double k = std::tan (3.141592653589793 * std::min (zones[i].hi, sampleRate * 0.45) / sampleRate), damp[2] = { 1.8477590650225735, 0.7653668647301796 }; for (int q = 0; q < 2; ++q) { const double r = damp[q], a0 = 1 + r * k + k * k; auto& c = cut[i][q]; c.a1 = 2 * (k * k - 1) / a0; c.a2 = (1 - r * k + k * k) / a0; c.low = k * k / a0; c.high = 1 / a0; } }
        clear();
    }
    void clear() noexcept { for (auto& ch : st) for (auto& i : ch) for (auto& f : i) f[0] = f[1] = 0; wet = 0; for (auto& g : gain) g = 1; }
    void process (float* const* x, int channels, int n, const std::array<bool, kZones>& open) noexcept
    {
        bool all = true; for (bool o : open) all &= o; if (all && wet <= 0) return;
        if (wet <= 0) { clear(); for (int z = 0; z < kZones; ++z) gain[z] = open[(size_t) z] ? 1.0f : 0.0f; }
        for (int i = 0; i < n; ++i)
        {
            wet += glide * ((all ? 0.0f : 1.0f) - wet); for (int z = 0; z < kZones; ++z) gain[z] += glide * ((open[(size_t) z] ? 1.0f : 0.0f) - gain[z]);
            for (int c = 0; c < channels; ++c)
            {
                double rest = x[c][i], sum = 0;
                for (int z = 0; z < kZones - 1; ++z)
                {
                    const auto& f = cut[z]; auto& s = st[c][z]; double low = rest; for (int k = 0; k < 4; ++k) { const auto& e = f[k & 1]; low = run (e, s[k], e.low, 2, low); rest = run (e, s[4 + k], e.high, -2, rest); }
                    sum = through (f[1], s[9], through (f[0], s[8], sum)) + gain[z] * low; // las de abajo giran la fase igual que las de arriba: juntas suman plano
                }
                x[c][i] += wet * ((float) (sum + gain[kZones - 1] * rest) - x[c][i]);
            }
        }
        if (all && wet < 1.0e-4f) wet = 0;
    }
private:
    struct Cut { double a1, a2, low, high; };
    static double run (const Cut& c, double* s, double b, double mid, double x) noexcept { const double y = b * x + s[0]; s[0] = mid * b * x - c.a1 * y + s[1]; s[1] = b * x - c.a2 * y; return y; }
    static double through (const Cut& c, double* s, double x) noexcept { const double y = c.a2 * x + s[0]; s[0] = c.a1 * x - c.a1 * y + s[1]; s[1] = x - c.a2 * y; return y; }
    Cut cut[kZones - 1][2] {}; double st[2][kZones - 1][10][2] {}; float gain[kZones] { 1, 1, 1, 1, 1, 1, 1 }, wet = 0, glide = 0.01f;
};
}
