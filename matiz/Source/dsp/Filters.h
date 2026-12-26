#pragma once
#include <algorithm>
#include <cmath>
#include <complex>

// Diseño de los filtros de Matiz.
//  1. Cada banda se describe como secciones analógicas de segundo orden.
//  2. En latencia cero cada sección pasa a digital conservando sus polos (respuesta
//     al impulso) y ajustando el numerador para que el módulo coincida con el
//     analógico en 0 Hz, en Nyquist y en la frecuencia del polo: sin el
//     estrechamiento en agudos de la transformación bilineal.
//  3. En fase natural y lineal se usa la respuesta analógica directamente.
namespace matiz
{
using cd = std::complex<double>;
constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxSections = 20;

enum class Shape { bell, lowShelf, highShelf, lowCut, highCut, notch, bandPass, tiltShelf, flatTilt, allPass };
constexpr int kNumShapes = 10;
constexpr float kWallSlope = 97.0f; // a partir de aquí, corte "Muro"

inline bool hasGain (Shape s) noexcept   { return s == Shape::bell || s == Shape::lowShelf || s == Shape::highShelf || s == Shape::tiltShelf || s == Shape::flatTilt; }
inline bool canBeDynamic (Shape s) noexcept { return s == Shape::bell || s == Shape::lowShelf || s == Shape::highShelf || s == Shape::tiltShelf; }

// (n2 s^2 + n1 s + n0) / (s^2 + d1 s + d0); primer orden: (n1 s + n0) / (s + d0)
struct Section { double n2 = 0, n1 = 0, n0 = 1, d1 = 0, d0 = 1; bool first = false, allPass = false; };

struct SectionList
{
    Section s[kMaxSections]; int n = 0;
    void add (Section x) noexcept { if (n < kMaxSections) s[n++] = x; }
    void scaleGain (double k) noexcept { if (n > 0) { s[0].n2 *= k; s[0].n1 *= k; s[0].n0 *= k; } }
};

inline cd analogResponse (const Section& s, double w) noexcept
{
    const cd j (0, w);
    return s.first ? (s.n1 * j + s.n0) / (j + s.d0) : cd (s.n0 - s.n2 * w * w, s.n1 * w) / cd (s.d0 - w * w, s.d1 * w);
}
inline cd analogResponse (const SectionList& l, double w) noexcept { cd h (1, 0); for (int i = 0; i < l.n; ++i) h *= analogResponse (l.s[i], w); return h; }

namespace detail
{
    inline double zeta (int i, int order) noexcept { return std::sin ((2 * i + 1) * kPi / (2.0 * order)); }

    // Raíces paso banda de un polo paso bajo p, ordenadas por módulo.
    inline void bandRoots (cd p, double bw, cd& a, cd& b) noexcept
    {
        const cd pb = p * bw, r = std::sqrt (pb * pb - 4.0);
        a = (pb + r) * 0.5; b = (pb - r) * 0.5;
        if (std::abs (std::abs (a) - std::abs (b)) < 1e-12 ? a.imag() < b.imag() : std::abs (a) < std::abs (b)) std::swap (a, b);
    }

    inline void bell (SectionList& l, double db, double q, int n) noexcept
    {
        const double r = std::pow (10.0, db / 40.0 / n), bw = 1.0 / q;
        for (int i = 0; i < n / 2; ++i)
        {
            const double z = zeta (i, n), im = std::sqrt (std::max (0.0, 1 - z * z));
            cd pa, pb, za, zb;
            bandRoots (cd (-z, im) / r, bw, pa, pb); bandRoots (cd (-z, im) * r, bw, za, zb);
            l.add ({ 1, -2 * za.real(), std::norm (za), -2 * pa.real(), std::norm (pa) });
            l.add ({ 1, -2 * zb.real(), std::norm (zb), -2 * pb.real(), std::norm (pb) });
        }
        if (n & 1) l.add ({ 1, bw * r, 1, bw / r, 1 });
    }

    inline void shelf (SectionList& l, double db, double q, int n, bool high) noexcept
    {
        const double r = std::pow (10.0, db / 40.0 / n);
        for (int i = 0; i < n / 2; ++i)
        {
            const double z = zeta (i, n) * (i == 0 ? 0.70710678 / q : 1.0);
            if (high) l.add ({ r * r * r * r, 2 * z * r * r * r, r * r, 2 * z * r, r * r });
            else      l.add ({ 1, 2 * z * r, r * r, 2 * z / r, 1 / (r * r) });
        }
        if (n & 1)
        {
            Section s; s.first = true;
            if (high) { s.n1 = r * r; s.n0 = r; s.d0 = r; } else { s.n1 = 1; s.n0 = r; s.d0 = 1 / r; }
            l.add (s);
        }
    }

    // Pendiente fraccionaria (|H| ~ w^alpha por debajo de 1): pares polo-cero repartidos en octavas.
    inline void fractional (SectionList& l, double alpha, bool highCut) noexcept
    {
        constexpr int pairs = 6; const double R = std::pow (1000.0, 1.0 / pairs);
        double p[pairs], z[pairs];
        for (int k = 0; k < pairs; ++k)
        {
            p[k] = std::pow (R, -(k + 0.5) + alpha * 0.5); z[k] = std::pow (R, -(k + 0.5) - alpha * 0.5);
            if (highCut) { p[k] = 1 / p[k]; z[k] = 1 / z[k]; }
        }
        for (int k = 0; k < pairs; k += 2)
        {
            const double g = highCut ? p[k] * p[k + 1] / (z[k] * z[k + 1]) : 1.0;
            l.add ({ g, g * (z[k] + z[k + 1]), g * z[k] * z[k + 1], p[k] + p[k + 1], p[k] * p[k + 1] });
        }
    }

    inline void cut (SectionList& l, double slope, double q, bool highCut) noexcept
    {
        const double order = slope >= kWallSlope ? 32.0 : slope / 6.0;
        int n = (int) std::floor (order + 1e-6); const double frac = order - n;
        for (int i = 0; i < n / 2; ++i)
        {
            const double z = zeta (i, n) * (i == 0 ? 0.70710678 / q : 1.0);
            l.add ({ highCut ? 0.0 : 1.0, 0, highCut ? 1.0 : 0.0, 2 * z, 1 });
        }
        if (n & 1) { Section s; s.first = true; s.n1 = highCut ? 0 : 1; s.n0 = highCut ? 1 : 0; s.d0 = 1; l.add (s); }
        if (frac > 1e-3) fractional (l, frac, highCut);
    }

    inline void bandPassOrNotch (SectionList& l, double q, int n, bool notch) noexcept
    {
        const double bw = 1.0 / q; const int start = l.n;
        // Paso banda: las secciones graves se quedan con los ceros en 0 Hz y las agudas sin ninguno.
        const auto put = [&] (double d1, double d0, int zeros) { l.add (notch ? Section { 1, 0, 1, d1, d0 } : Section { zeros == 2 ? 1.0 : 0.0, zeros == 1 ? d1 : 0.0, zeros == 0 ? 1.0 : 0.0, d1, d0 }); };
        for (int i = 0; i < n / 2; ++i)
        {
            const double z = zeta (i, n); cd a, b;
            bandRoots (cd (-z, std::sqrt (1 - z * z)), bw, a, b);
            put (-2 * a.real(), std::norm (a), 0); put (-2 * b.real(), std::norm (b), 2);
        }
        if (n & 1) put (bw, 1, 1);
        if (! notch)
        {
            cd h (1, 0); for (int i = start; i < l.n; ++i) h *= analogResponse (l.s[i], 1.0);
            const double k = std::pow (std::abs (h), -1.0 / n);
            for (int i = start; i < l.n; ++i) { l.s[i].n2 *= k; l.s[i].n1 *= k; l.s[i].n0 *= k; }
        }
    }
}

// Número entero que cambia cuando cambia la estructura (cantidad de secciones).
inline int structureOf (Shape t, float slope) noexcept
{
    return (int) t * 100 + (slope >= kWallSlope ? 99 : (int) std::ceil (slope / (hasGain (t) && t != Shape::bell ? 6.0f : t == Shape::lowCut || t == Shape::highCut ? 6.0f : 12.0f) - 1e-4f));
}

// w0 en radianes por muestra. db es la ganancia total (fija + dinámica).
inline void buildSections (SectionList& l, Shape t, double w0, double db, double q, double slope) noexcept
{
    l.n = 0;
    slope = std::clamp (slope, 3.0, 200.0); q = std::clamp (q, 0.02, 60.0);
    const auto blended = [&] (double order, int maxOrder, auto&& fn)
    {
        order = std::clamp (order, 1.0, (double) maxOrder);
        const int n = (int) std::floor (order + 1e-6); const double a = order - n;
        fn (db * (1 - a), n);
        if (n < maxOrder && a > 1e-3) fn (db * a, n + 1);
    };
    switch (t)
    {
        case Shape::bell:      blended (std::min (slope, 96.0) / 12, 8, [&] (double g, int n) { detail::bell (l, g, q, n); }); break;
        case Shape::lowShelf:  blended (std::min (slope, 96.0) / 6, 16, [&] (double g, int n) { detail::shelf (l, g, q, n, false); }); break;
        case Shape::highShelf: blended (std::min (slope, 96.0) / 6, 16, [&] (double g, int n) { detail::shelf (l, g, q, n, true); }); break;
        case Shape::tiltShelf:
            blended (std::min (slope, 96.0) / 6, 16, [&] (double g, int n) { detail::shelf (l, 2 * g, q, n, true); });
            l.scaleGain (std::pow (10.0, -db / 20)); break;
        case Shape::lowCut:    detail::cut (l, slope, q, false); break;
        case Shape::highCut:   detail::cut (l, slope, q, true); break;
        case Shape::notch:     detail::bandPassOrNotch (l, q, std::clamp ((int) std::lround (slope / 12), 1, 8), true); break;
        case Shape::bandPass:  detail::bandPassOrNotch (l, q, std::clamp ((int) std::lround (slope / 12), 1, 8), false); break;
        case Shape::allPass:
        {
            const int n = std::clamp ((int) std::lround (slope / 6), 1, 16);
            for (int i = 0; i < n / 2; ++i) { const double z = detail::zeta (i, n) * (i == 0 ? 0.70710678 / q : 1.0); Section s { 1, -2 * z, 1, 2 * z, 1 }; s.allPass = true; l.add (s); }
            if (n & 1) { Section s; s.first = s.allPass = true; s.n1 = -1; s.n0 = 1; s.d0 = 1; l.add (s); }
            break;
        }
        case Shape::flatTilt:
        {
            // db = lo que sube a 5 octavas por encima del pivote (y baja a 5 por debajo).
            // Los pares se fijan respecto al pivote y cubren de sobra la zona audible.
            constexpr int pairs = 12; const double R = 3.2, alpha = db / 5 / 6.0206;
            double g = 1;
            for (int k = 0; k < pairs; k += 2)
            {
                double p[2], z[2];
                for (int m = 0; m < 2; ++m) { const double c = std::pow (R, k + m - (pairs - 1) * 0.5); p[m] = c * std::pow (R, alpha * 0.5); z[m] = c * std::pow (R, -alpha * 0.5); }
                l.add ({ 1, z[0] + z[1], z[0] * z[1], p[0] + p[1], p[0] * p[1] });
                g *= std::abs (analogResponse (l.s[l.n - 1], 1.0));
            }
            l.scaleGain (1 / g);
            break;
        }
    }
    for (int i = 0; i < l.n; ++i)
    {
        auto& s = l.s[i];
        if (s.first) { s.n0 *= w0; s.d0 *= w0; }
        else { s.n1 *= w0; s.n0 *= w0 * w0; s.d1 *= w0; s.d0 *= w0 * w0; }
    }
}

// Coeficientes en forma de variables de estado: se pueden mover en tiempo real sin chasquidos.
struct Svf { double a1 = 1, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0; };

struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

inline Biquad matched (const Section& s) noexcept
{
    Biquad q;
    if (s.first) { q.a1 = -std::exp (-s.d0); q.a2 = 0; }
    else
    {
        const double h = s.d1 * 0.5, disc = s.d0 - h * h;
        q.a2 = std::exp (-s.d1);
        if (disc >= 0) q.a1 = -2 * std::exp (-h) * std::cos (std::min (std::sqrt (disc), kPi));
        else { const double r = std::sqrt (-disc); q.a1 = -(std::exp (-(h - r)) + std::exp (-(h + r))); }
    }
    const double sum = 1 + q.a1 + q.a2, alt = 1 - q.a1 + q.a2;
    if (s.allPass)
    {
        if (s.first) { q.b0 = q.a1; q.b1 = 1; q.b2 = 0; } else { q.b0 = q.a2; q.b1 = q.a1; q.b2 = 1; }
        return q;
    }
    const double wr = std::clamp (s.first ? s.d0 : std::sqrt (s.d0), 1e-5, 0.6 * kPi);
    const double p1 = std::sin (wr / 2) * std::sin (wr / 2), p0 = 1 - p1, p2 = 4 * p0 * p1;
    const double target = std::norm (analogResponse (s, wr)) * (sum * sum * p0 + alt * alt * p1 - 4 * q.a2 * p2);
    if (! s.first && s.n1 == 0 && s.n0 == 0) { q.b0 = std::sqrt (target) / (4 * p1); q.b1 = -2 * q.b0; q.b2 = q.b0; } // corte de graves: doble cero en 0 Hz
    else
    {
        const double r0 = s.n0 / s.d0 * sum, r1 = std::abs (analogResponse (s, kPi)) * alt;
        const double B2 = (target - r0 * r0 * p0 - r1 * r1 * p1) / p2, W = 0.5 * (r0 + r1);
        q.b0 = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
        q.b1 = 0.5 * (r0 - r1);
        q.b2 = q.b0 > 1e-30 ? -B2 / (4 * q.b0) : 0;
    }
    return q;
}

inline Svf toSvf (const Biquad& q) noexcept
{
    const double sum = 1 + q.a1 + q.a2, alt = 1 - q.a1 + q.a2;
    const double g = std::sqrt (std::max (1e-18, sum / alt)), D = 4 / alt, k = (1 - q.a2) * D / (2 * g);
    Svf c;
    c.m0 = (q.b0 - q.b1 + q.b2) / alt; c.m2 = (q.b0 + q.b1 + q.b2) / sum - c.m0;
    c.m1 = (q.b0 - q.b2 - c.m0 * (1 - q.a2)) * D / (2 * g);
    c.a1 = 1 / (1 + g * (g + k)); c.a2 = g * c.a1; c.a3 = g * c.a2;
    return c;
}

constexpr int kMaxDigital = 2 * kMaxSections;

// Polinomio de fase mínima c0 + c1 z^-1 + c2 z^-2 con el módulo pedido en 0, wm y Nyquist.
inline void minPhaseQuadratic (double at0, double atM, double atPi, double wm, double* c) noexcept
{
    const double p1 = std::sin (wm / 2) * std::sin (wm / 2), p0 = 1 - p1, p2 = 4 * p0 * p1;
    const double B2 = (atM * atM - at0 * at0 * p0 - atPi * atPi * p1) / p2, W = 0.5 * (at0 + atPi);
    c[0] = 0.5 * (W + std::sqrt (std::max (0.0, W * W + B2)));
    c[1] = 0.5 * (at0 - atPi); c[2] = -B2 / (4 * c[0]);
}

// Una sección analógica da una o dos digitales. Las que tienen polos y ceros
// se calculan como cociente de dos filtros sin ceros: N/D = (1/D) / (1/N).
// Cada uno se ajusta por separado y el poco error que queda cerca de Nyquist se cancela.
inline int toDigital (const Section& s, Svf* out) noexcept
{
    const bool both = ! s.allPass && ! s.first && s.n2 > 0 && s.n1 > 0 && s.n0 > 0;
    if (both && std::max (s.d0, s.n0 / s.n2) < 0.0004)
    {
        const double a0 = 4 + 2 * s.d1 + s.d0; // muy por debajo de Nyquist la bilineal ya es exacta
        out[0] = toSvf ({ (4 * s.n2 + 2 * s.n1 + s.n0) / a0, (2 * s.n0 - 8 * s.n2) / a0, (4 * s.n2 - 2 * s.n1 + s.n0) / a0, (2 * s.d0 - 8) / a0, (4 - 2 * s.d1 + s.d0) / a0 });
        return 1;
    }
    if (! s.first && ! s.allPass && ! both && (s.n2 > 0 || s.n1 > 0))
    {
        // Ceros en el eje: 0 Hz (corte de graves, paso banda) o la frecuencia de la muesca.
        // Van exactos en su sitio y c(z) corrige lo que el conjunto se aparta del analógico.
        const auto p = matched ({ 0, 0, s.d0, s.d1, s.d0 });
        const double wz = s.n2 > 0 ? std::sqrt (s.n0 / s.n2) : 0, wm = 0.6 * kPi;
        if (wz < 0.6 * kPi)
        {
            const double cz = std::cos (wz); double z[3], c[3];
            const auto ratio = [&] (double w) // |ceros digitales| / |ceros analógicos|
            {
                if (s.n2 <= 0) return w <= 0 ? 1 / s.n1 : 2 * std::sin (w / 2) / (w * s.n1);
                if (std::abs (w - wz) < 1e-4) return (wz <= 1e-4 ? 1.0 : std::sin (wz) / wz) / s.n2;
                return std::abs (2 * std::cos (w) - 2 * cz) / (std::abs (wz * wz - w * w) * s.n2);
            };
            if (s.n2 > 0) { z[0] = z[2] = 1; z[1] = -2 * cz; } else { z[0] = 1; z[1] = -1; z[2] = 0; }
            const auto need = [&] (double w)
            {
                const cd e = std::polar (1.0, -w);
                return std::abs (1.0 + p.a1 * e + p.a2 * e * e) / std::abs (cd (s.d0 - w * w, s.d1 * w)) / ratio (w);
            };
            minPhaseQuadratic (need (0), need (wm), need (kPi), wm, c);
            out[0] = toSvf ({ z[0], z[1], z[2], p.a1, p.a2 });
            out[1] = toSvf ({ c[0], c[1], c[2], 0, 0 });
            return 2;
        }
        // Muesca muy aguda: bilineal centrada en el cero, con el ancho compensado.
        const double w = std::min (wz, 0.97 * kPi), c = w / std::tan (w / 2);
        const double d1 = s.d1 * std::min (w / std::sin (w), 4.0) * c, a0 = c * c + d1 + s.d0;
        out[0] = toSvf ({ s.n2 * (c * c + w * w) / a0, 2 * s.n2 * (w * w - c * c) / a0, s.n2 * (c * c + w * w) / a0, 2 * (s.d0 - c * c) / a0, (c * c - d1 + s.d0) / a0 });
        return 1;
    }
    if (both)
    {
        const auto p = matched ({ 0, 0, s.d0, s.d1, s.d0 });
        const double zd1 = s.n1 / s.n2, zd0 = s.n0 / s.n2;
        const auto z = matched ({ 0, 0, zd0, zd1, zd0 });
        const double dc = s.n0 / s.d0; // ganancia en 0 Hz
        const double zs = 1 + z.a1 + z.a2, ps = 1 + p.a1 + p.a2;
        const double kr = ps / zs * dc;                         // A_z/A_p con la ganancia de 0 Hz
        const double bs = (z.b0 + z.b1 + z.b2) / (p.b0 + p.b1 + p.b2) / z.b0;
        out[0] = toSvf ({ kr, kr * z.a1, kr * z.a2, p.a1, p.a2 });
        out[1] = toSvf ({ p.b0 * bs, p.b1 * bs, p.b2 * bs, z.b1 / z.b0, z.b2 / z.b0 });
        return 2;
    }
    if (s.first && ! s.allPass && s.n1 > 0 && s.n0 > 0 && s.n0 / s.n1 < s.d0)
    {
        Section inv; inv.first = true; inv.n1 = 1 / s.n1; inv.n0 = s.d0 / s.n1; inv.d0 = s.n0 / s.n1;
        const auto i = matched (inv);
        out[0] = toSvf ({ 1 / i.b0, i.a1 / i.b0, i.a2 / i.b0, i.b1 / i.b0, i.b2 / i.b0 });
        return 1;
    }
    out[0] = toSvf (matched (s));
    return 1;
}

inline int toDigital (const SectionList& l, Svf* out) noexcept
{
    int n = 0; for (int i = 0; i < l.n; ++i) n += toDigital (l.s[i], out + n);
    return n;
}

struct SvfState
{
    double s1 = 0, s2 = 0;
    inline double run (const Svf& c, double x) noexcept
    {
        const double v3 = x - s2, v1 = c.a1 * s1 + c.a2 * v3, v2 = s2 + c.a2 * s1 + c.a3 * v3;
        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        return c.m0 * x + c.m1 * v1 + c.m2 * v2;
    }
};

inline Svf plainSvf (double w0, double q, int kind) noexcept // 0 paso bajo, 1 paso banda (0 dB en el centro), 2 paso alto
{
    const double g = std::tan (std::min (w0, 0.98 * kPi) / 2), k = 1 / q; Svf c;
    c.a1 = 1 / (1 + g * (g + k)); c.a2 = g * c.a1; c.a3 = g * c.a2;
    c.m0 = kind == 2 ? 1 : 0; c.m1 = kind == 1 ? k : kind == 2 ? -k : 0; c.m2 = kind == 0 ? 1 : kind == 2 ? -1 : 0;
    return c;
}

// Respuesta digital exacta de un Svf (para pruebas y para la gráfica).
inline cd digitalResponse (const Svf& c, double w) noexcept
{
    const double g = c.a2 / c.a1, k = (1 / c.a1 - 1) / g - g;
    const cd s = cd (0, std::tan (std::min (w, kPi - 1e-9) / 2)) / g;
    return c.m0 + (c.m1 * s + c.m2) / (s * s + k * s + 1.0);
}
} // namespace matiz
