#pragma once

// FFT radix-2 compleja e iterativa, sin dependencias. Suficiente para el
// análisis por tramas del detector (una FFT directa y una inversa por salto).

#include <cmath>
#include <complex>
#include <vector>

namespace debreath
{

class Fft
{
public:
    void prepare (int size)
    {
        n = size;
        bits = 0;
        while ((1 << bits) < n) ++bits;

        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }

        twiddle.resize ((size_t) n / 2);
        const double pi = 3.14159265358979323846;
        for (int k = 0; k < n / 2; ++k)
            twiddle[(size_t) k] = std::polar (1.0f, (float) (-2.0 * pi * k / n));
    }

    int size() const noexcept { return n; }

    // Transformada en el sitio. inverse=true no normaliza (divide tú entre n).
    void perform (std::complex<float>* data, bool inverse) const noexcept
    {
        for (int i = 0; i < n; ++i)
            if (i < rev[(size_t) i])
                std::swap (data[i], data[rev[(size_t) i]]);

        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int start = 0; start < n; start += len)
                for (int k = 0; k < half; ++k)
                {
                    auto w = twiddle[(size_t) (k * step)];
                    if (inverse) w = std::conj (w);
                    const auto a = data[start + k];
                    const auto b = data[start + k + half] * w;
                    data[start + k] = a + b;
                    data[start + k + half] = a - b;
                }
        }
    }

private:
    int n = 0, bits = 0;
    std::vector<int> rev;
    std::vector<std::complex<float>> twiddle;
};

} // namespace debreath
