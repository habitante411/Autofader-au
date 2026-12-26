#pragma once
#include <cmath>
#include <utility>
#include <vector>

// FFT real de tamaño potencia de 2 (Stockham radix-4/2 sobre N/2 complejos).
// Sin dependencias, para que el motor se pueda probar en cualquier sistema.
namespace terso
{
class RealFft
{
public:
    explicit RealFft (int size = 0) { if (size > 0) prepare (size); }

    void prepare (int size)
    {
        n = size;
        m = size / 2;
        const double pi = 3.14159265358979323846;
        ar.assign ((size_t) m, 0.0f); ai = ar; br = ar; bi = ar;
        twr.resize ((size_t) m); twi.resize ((size_t) m);
        for (int i = 0; i < m; ++i)
        {
            twr[(size_t) i] = (float) std::cos (-2.0 * pi * i / m);
            twi[(size_t) i] = (float) std::sin (-2.0 * pi * i / m);
        }
        rr.resize ((size_t) (m + 1)); ri.resize ((size_t) (m + 1));
        for (int i = 0; i <= m; ++i)
        {
            rr[(size_t) i] = (float) std::cos (-2.0 * pi * i / n);
            ri[(size_t) i] = (float) std::sin (-2.0 * pi * i / n);
        }
    }

    int size() const noexcept { return n; }

    // x: n reales. re, im: n/2 + 1 valores.
    void forward (const float* x, float* re, float* im) noexcept
    {
        for (int i = 0; i < m; ++i) { ar[(size_t) i] = x[2 * i]; ai[(size_t) i] = x[2 * i + 1]; }
        complexFft();
        re[0] = zr[0] + zi[0]; im[0] = 0.0f;
        re[m] = zr[0] - zi[0]; im[m] = 0.0f;
        for (int k = 1; k < m; ++k)
        {
            const float er = 0.5f * (zr[k] + zr[m - k]), ei = 0.5f * (zi[k] - zi[m - k]);
            const float dr = 0.5f * (zi[k] + zi[m - k]), di = 0.5f * (zr[m - k] - zr[k]);
            const float c = rr[(size_t) k], s = ri[(size_t) k];
            re[k] = er + dr * c - di * s;
            im[k] = ei + dr * s + di * c;
        }
    }

    // Inversa normalizada (forward + inverse = identidad).
    void inverse (const float* re, const float* im, float* x) noexcept
    {
        // Se calcula como conj(FFT(conj(Z))).
        const float g = 1.0f / (float) m;
        for (int k = 0; k < m; ++k)
        {
            const float er = 0.5f * (re[k] + re[m - k]), ei = 0.5f * (im[k] - im[m - k]);
            const float dr = 0.5f * (re[k] - re[m - k]), di = 0.5f * (im[k] + im[m - k]);
            const float c = rr[(size_t) k], s = -ri[(size_t) k];
            const float odr = dr * c - di * s, odi = dr * s + di * c;
            ar[(size_t) k] = er - odi;
            ai[(size_t) k] = -(ei + odr);
        }
        complexFft();
        for (int i = 0; i < m; ++i) { x[2 * i] = zr[i] * g; x[2 * i + 1] = -zi[i] * g; }
    }

private:
    void complexFft() noexcept
    {
        float *xr = ar.data(), *xi = ai.data(), *yr = br.data(), *yi = bi.data();
        int len = m, s = 1;
        while (len >= 4)
        {
            const int q1 = len / 4;
            for (int p = 0; p < q1; ++p)
            {
                const float w1r = twr[(size_t) (p * s)],     w1i = twi[(size_t) (p * s)];
                const float w2r = twr[(size_t) (2 * p * s)], w2i = twi[(size_t) (2 * p * s)];
                const float w3r = w1r * w2r - w1i * w2i,     w3i = w1r * w2i + w1i * w2r;
                const float *r0 = xr + s * p, *r1 = r0 + s * q1, *r2 = r1 + s * q1, *r3 = r2 + s * q1;
                const float *i0 = xi + s * p, *i1 = i0 + s * q1, *i2 = i1 + s * q1, *i3 = i2 + s * q1;
                float *o0r = yr + 4 * s * p, *o1r = o0r + s, *o2r = o1r + s, *o3r = o2r + s;
                float *o0i = yi + 4 * s * p, *o1i = o0i + s, *o2i = o1i + s, *o3i = o2i + s;
#if defined(__clang__)
 #pragma clang loop vectorize(assume_safety)
#elif defined(__GNUC__)
 #pragma GCC ivdep
#endif
                for (int q = 0; q < s; ++q)
                {
                    const float apcr = r0[q] + r2[q], apci = i0[q] + i2[q];
                    const float amcr = r0[q] - r2[q], amci = i0[q] - i2[q];
                    const float bpdr = r1[q] + r3[q], bpdi = i1[q] + i3[q];
                    const float jr = i1[q] - i3[q],   ji = -(r1[q] - r3[q]); // -j (b - d)
                    o0r[q] = apcr + bpdr;             o0i[q] = apci + bpdi;
                    const float t1r = amcr + jr, t1i = amci + ji;
                    const float t2r = apcr - bpdr, t2i = apci - bpdi;
                    const float t3r = amcr - jr, t3i = amci - ji;
                    o1r[q] = t1r * w1r - t1i * w1i;   o1i[q] = t1r * w1i + t1i * w1r;
                    o2r[q] = t2r * w2r - t2i * w2i;   o2i[q] = t2r * w2i + t2i * w2r;
                    o3r[q] = t3r * w3r - t3i * w3i;   o3i[q] = t3r * w3i + t3i * w3r;
                }
            }
            std::swap (xr, yr); std::swap (xi, yi);
            len /= 4; s *= 4;
        }
        if (len == 2)
        {
            for (int q = 0; q < s; ++q)
            {
                yr[q] = xr[q] + xr[q + s];     yi[q] = xi[q] + xi[q + s];
                yr[q + s] = xr[q] - xr[q + s]; yi[q + s] = xi[q] - xi[q + s];
            }
            std::swap (xr, yr); std::swap (xi, yi);
        }
        zr = xr; zi = xi;
    }

    int n = 0, m = 0;
    std::vector<float> ar, ai, br, bi, twr, twi, rr, ri;
    const float* zr = nullptr;
    const float* zi = nullptr;
};
} // namespace terso
