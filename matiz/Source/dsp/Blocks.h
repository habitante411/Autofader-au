#pragma once
#include <array>
#include <cstring>
#include "Fft.h"
#include "Filters.h"

namespace matiz
{
// FIR sin latencia: la cabeza va directa y el resto por FFT en particiones.
struct FirFilter
{
    std::vector<float> head, pr, pi; bool flat = true;
    void prepare (int H, int P) { head.assign ((size_t) H, 0); pr.assign ((size_t) (P * (H + 1)), 0); pi = pr; flat = true; }
};

class FirStream
{
public:
    void prepare (int blockSize, int partitions)
    {
        H = blockSize; P = partitions; fft.prepare (2 * H);
        conv.assign ((size_t) (2 * H - 1), 0); past.assign ((size_t) (2 * H), 0);
        xr.assign ((size_t) (P * (H + 1)), 0); xi = xr;
        tailA.assign ((size_t) (2 * H), 0); tailB = tailA;
        re.assign ((size_t) (H + 1), 0); im = re; pos = 0; slot = 0;
    }
    void clear() noexcept
    {
        for (auto* v : { &conv, &past, &xr, &xi, &tailA, &tailB }) std::fill (v->begin(), v->end(), 0.0f);
        pos = 0; slot = 0;
    }

    // from y to: filtro al empezar y al terminar el bloque de H muestras (fundido entre los dos).
    void process (float* x, int n, const FirFilter& from, const FirFilter& to, bool same) noexcept
    {
        std::memcpy (conv.data() + H - 1 + pos, x, sizeof (float) * (size_t) n);
        std::memcpy (past.data() + H + pos, x, sizeof (float) * (size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const float* c = conv.data() + pos + i; const int at = H + pos + i;
            const float b = to.flat ? x[i] : dot (c, to.head.data()) + tailB[(size_t) at];
            if (same) { x[i] = b; continue; }
            const float a = from.flat ? x[i] : dot (c, from.head.data()) + tailA[(size_t) at];
            const float t = (float) (pos + i + 1) / (float) H;
            x[i] = a + t * (b - a);
        }
        pos += n;
    }

    // Al completar el bloque: guarda su espectro.
    void push() noexcept
    {
        slot = (slot + P - 1) % P;
        fft.forward (past.data(), xr.data() + slot * (H + 1), xi.data() + slot * (H + 1));
        std::memmove (past.data(), past.data() + H, sizeof (float) * (size_t) H);
        std::memmove (conv.data(), conv.data() + H, sizeof (float) * (size_t) (H - 1));
        pos = 0;
    }
    void prepareTails (const FirFilter& from, const FirFilter& to, bool same) noexcept { tail (to, tailB); if (! same) tail (from, tailA); }

private:
    float dot (const float* a, const float* b) const noexcept
    {
        float s[8] = {}; int i = 0;
        for (; i + 8 <= H; i += 8) for (int k = 0; k < 8; ++k) s[k] += a[i + k] * b[i + k];
        return s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + s[7];
    }
    void tail (const FirFilter& f, std::vector<float>& out) noexcept
    {
        if (f.flat) return;
        std::fill (re.begin(), re.end(), 0.0f); std::fill (im.begin(), im.end(), 0.0f);
        float* yr = re.data(); float* yi = im.data();
        for (int p = 1; p < P; ++p)
        {
            const int s = (slot + p - 1) % P;
            const float *a = xr.data() + s * (H + 1), *b = xi.data() + s * (H + 1), *c = f.pr.data() + p * (H + 1), *d = f.pi.data() + p * (H + 1);
            for (int k = 0; k <= H; ++k) { yr[k] += a[k] * c[k] - b[k] * d[k]; yi[k] += a[k] * d[k] + b[k] * c[k]; }
        }
        fft.inverse (yr, yi, out.data());
    }
    int H = 0, P = 0, pos = 0, slot = 0;
    RealFft fft;
    std::vector<float> conv, past, xr, xi, tailA, tailB, re, im;
};

// Curva en dB -> FIR de fase mínima (por cepstrum).
class MinPhaseDesigner
{
public:
    void prepare (int fftSize, int blockSize, int partitions)
    {
        N = fftSize; H = blockSize; P = partitions; fft.prepare (N); part.prepare (2 * H);
        lm.assign ((size_t) (N / 2 + 1), 0); re = lm; im = lm; cep.assign ((size_t) N, 0); h = cep;
    }
    void design (const float* db, FirFilter& f) noexcept
    {
        const int h2 = N / 2; float mx = 0;
        for (int k = 0; k <= h2; ++k) { mx = std::max (mx, std::abs (db[k])); lm[(size_t) k] = 0.11512925f * db[k]; }
        f.flat = mx < 0.01f; if (f.flat) return;
        std::fill (im.begin(), im.end(), 0.0f);
        fft.inverse (lm.data(), im.data(), cep.data());
        for (int i = 1; i < h2; ++i) cep[(size_t) i] *= 2;
        std::fill (cep.begin() + h2 + 1, cep.end(), 0.0f);
        fft.forward (cep.data(), re.data(), im.data());
        for (int k = 0; k <= h2; ++k) { const float e = std::exp (re[(size_t) k]), a = im[(size_t) k]; re[(size_t) k] = e * std::cos (a); im[(size_t) k] = e * std::sin (a); }
        fft.inverse (re.data(), im.data(), h.data());
        const int T = H * P, fade = T / 4;
        for (int i = 0; i < fade; ++i) h[(size_t) (T - fade + i)] *= 0.5f + 0.5f * std::cos ((float) kPi * (float) (i + 1) / (float) fade);
        for (int i = 0; i < H; ++i) f.head[(size_t) (H - 1 - i)] = h[(size_t) i];
        std::fill (cep.begin(), cep.begin() + 2 * H, 0.0f);
        for (int p = 1; p < P; ++p)
        {
            std::memcpy (cep.data(), h.data() + p * H, sizeof (float) * (size_t) H);
            part.forward (cep.data(), f.pr.data() + p * (H + 1), f.pi.data() + p * (H + 1));
        }
    }
private:
    int N = 0, H = 0, P = 0;
    RealFft fft, part;
    std::vector<float> lm, re, im, cep, h;
};

// Sobremuestreo x2 con pasa-todos polifásicos (elíptico de media banda, sin latencia de bloque).
template <int NC> struct HalfBand
{
    double c[NC] {}, x1[2][NC] {}, y1[2][NC] {}; // [0] subir, [1] bajar
    explicit HalfBand (double transition)
    {
        double k = std::tan ((1 - transition * 2) * kPi / 4); k *= k;
        const double kk = std::pow (1 - k * k, 0.25), e = 0.5 * (1 - kk) / (1 + kk), e4 = e * e * e * e;
        const double q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4))); const int order = NC * 2 + 1;
        for (int i = 0; i < NC; ++i)
        {
            const int m = i + 1; double num = 0, den = 0.5, s = 1;
            for (int j = 0; j < 12; ++j) { num += s * std::pow (q, j * (j + 1)) * std::sin ((2 * j + 1) * m * kPi / order); s = -s; }
            s = -1; for (int j = 1; j < 12; ++j) { den += s * std::pow (q, j * j) * std::cos (2 * j * m * kPi / order); s = -s; }
            const double w = num * std::pow (q, 0.25) / den, ww = w * w, x = std::sqrt ((1 - ww * k) * (1 - ww / k)) / (1 + ww);
            c[i] = (1 - x) / (1 + x);
        }
    }
    void clear() noexcept { std::memset (x1, 0, sizeof x1); std::memset (y1, 0, sizeof y1); }
    void run (int d, double& a, double& b) noexcept
    {
        for (int i = 0; i < NC; ++i)
        {
            double& v = (i & 1) ? b : a; const double y = (v - y1[d][i]) * c[i] + x1[d][i];
            x1[d][i] = v; y1[d][i] = y; v = y;
        }
    }
    void up (double x, double* o) noexcept { double a = x, b = x; run (0, a, b); o[0] = a; o[1] = b; }
    double down (const double* i) noexcept { double a = i[1], b = i[0]; run (1, a, b); return 0.5 * (a + b); }
};

// Carácter: saturación sin memoria a x4. Las señales bajas pasan con ganancia 1.
class Saturator
{
public:
    void clear() noexcept { for (auto& s : a) s.clear(); for (auto& s : b) s.clear(); dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0; }
    void setRate (double sr) noexcept { dcR = std::exp (-2 * kPi * 3.0 / sr); }
    double process (int ch, double x, double drive, bool warm) noexcept
    {
        double u[2]; a[ch].up (x, u);
        for (auto& v : u)
        {
            double w[2]; b[ch].up (v, w);
            for (auto& z : w) z = warm ? (std::tanh (drive * z + bias) - tb) / ((1 - tb * tb) * drive) : std::tanh (drive * z) / drive;
            v = b[ch].down (w);
        }
        double y = a[ch].down (u);
        if (warm) { const double o = y - dcX[ch] + dcR * dcY[ch]; dcX[ch] = y; dcY[ch] = o; y = o; }
        return y;
    }
private:
    static constexpr double bias = 0.25; const double tb = std::tanh (0.25);
    HalfBand<8> a[2] { HalfBand<8> (0.04), HalfBand<8> (0.04) };
    HalfBand<4> b[2] { HalfBand<4> (0.2), HalfBand<4> (0.2) };
    double dcX[2] {}, dcY[2] {}, dcR = 0.9996;
};
} // namespace matiz
