#pragma once
#include <algorithm>
#include <cmath>

// Para comparar «antes» y «después» al mismo volumen: sonoridad (ponderación K, ITU-R BS.1770)
// de la entrada y de la salida en la misma ventana. El cociente dice cuánto hay que mover el «antes».
namespace go
{
class LevelMatch
{
public:
    void prepare (double sampleRate) noexcept
    {
        sr = sampleRate; keep = std::exp (-1 / (2.0 * sr));
        const auto K = [this] (double f) { return std::tan (3.141592653589793 * f / sr); };
        { const double k = K (1681.974450955533), q = 0.7071752369554196, vh = std::pow (10, 3.999843853973347 / 20), vb = std::pow (vh, 0.4996667741545416), a0 = 1 + k / q + k * k;
          shelf = { (vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 }; }
        { const double k = K (38.13547087602444), q = 0.5003270373238773, a0 = 1 + k / q + k * k; pass = { 1, -2, 1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0 }; }
        clear();
    }
    void clear() noexcept { for (auto& a : state) for (auto& c : a) for (auto& s : c) s[0] = s[1] = 0; energy[0] = energy[1] = 0; db = 0; }
    void add (int which, int channel, const float* x, int n) noexcept // 0: antes, 1: después
    {
        double e = energy[which]; auto& s = state[which][channel];
        for (int i = 0; i < n; ++i) { const double y = run (pass, s[1], run (shelf, s[0], x[i])); e = e * keep + y * y * (1 - keep); }
        energy[which] = e;
    }
    // dB que hay que sumar al «antes». Con silencio se queda como estaba.
    double update() noexcept { if (energy[0] > 1e-7 && energy[1] > 1e-9) db = std::clamp (10 * std::log10 (energy[1] / energy[0]), -18.0, 18.0); return db; }
private:
    struct Coef { double b0, b1, b2, a1, a2; };
    static double run (const Coef& c, double* s, double x) noexcept { const double y = c.b0 * x + s[0]; s[0] = c.b1 * x - c.a1 * y + s[1]; s[1] = c.b2 * x - c.a2 * y; return y; }
    double sr = 48000, keep = 0.99999, energy[2] {}, db = 0, state[2][2][2][2] {}; Coef shelf {}, pass {};
};
}
