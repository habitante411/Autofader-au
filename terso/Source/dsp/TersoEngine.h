#pragma once
#include "Fft.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

// Motor de Terso: supresor dinámico de resonancias para voz, instrumentos y mezcla. Sin JUCE.
//
//  1. Análisis con dos ventanas (larga para graves y medios, corta para agudos).
//  2. Seguimiento del tono de la voz o del instrumento. La envolvente se mide de armónico en
//     armónico, así un armónico normal no se confunde con una resonancia.
//  3. Referencia: nivel que tendría cada zona según sus vecinas. Lo que
//     sobresale por encima del umbral es resonancia y se recorta.
//  4. Los recortes se aplican con un filtro FIR de fase mínima que se renueva
//     en cada bloque, con convolución por particiones sin latencia propia.
//
// El proceso va siempre en bloques internos fijos, por lo que el resultado no
// depende del tamaño de buffer: en tiempo real y en bounce sale lo mismo.
namespace terso
{
constexpr int kNodes = 4;

struct Node
{
    bool  on = false;
    float freq = 1000.0f;
    float weightDb = 0.0f;  // -12..+12: menos o más supresión en esa zona
    float octaves = 1.0f;   // ancho
};

struct Settings
{
    float amount = 30.0f;       // 0..100
    float sensitivity = 60.0f;  // 0..100
    float detail = 50.0f;       // 0..100
    float attackMs = 15.0f;
    float releaseMs = 150.0f;
    float maxCutDb = 9.0f;     // tope de recorte
    float maxCutTilt = 0.0f;    // -100 (más tope en graves) .. +100 (más en agudos)
    float sibilance = 0.0f;     // 0..100
    float lowHz = 100.0f, highHz = 18000.0f;
    std::array<Node, kNodes> nodes {};
    bool  firm = false;         // Natural / Firme
    bool  live = false;         // latencia 0
    bool  midSide = false;
    float link = 100.0f;        // 0..100
    bool  delta = false;        // escuchar lo que quita
    bool  bypass = false;
    float mix = 100.0f;
    float outDb = 0.0f;
    bool  sidechain = false;    // detectar en la entrada lateral
    int   soloNode = -1;
};

class Engine
{
public:
    static constexpr int kBandsPerOct = 24;
    static constexpr int kMaxBands = 232;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        r = sr <= 50000.0 ? 1 : (sr <= 100000.0 ? 2 : 4);
        H = 128 * r;
        nWin = 2048 * r;
        nFft = 4096 * r;
        nWinHi = 1024 * r;
        nFftHi = 2048 * r;
        T = 2048 * r;
        P = T / H;
        latency = nWin / 2 + H + 256 * r;

        fftLong.prepare (nFft); fftHi.prepare (nFftHi); fftPart.prepare (2 * H); fftAcf.prepare (kAcf);
        makeWindows();

        numBands = 0;
        const double fTop = std::min (20000.0, sr * 0.45);
        while (numBands < kMaxBands && bandHz (numBands) <= fTop) ++numBands;

        tmpA.assign ((size_t) nFft, 0.0f); re.assign ((size_t) (nFft / 2 + 1), 0.0f); im = re;
        logMag = re; cep.assign ((size_t) nFft, 0.0f);
        maxed = re; prefix.assign ((size_t) (nFft / 2 + 2), 0.0);
        dequeIdx.assign ((size_t) (nFft / 2 + 1), 0);

        // Interpolación de bandas a bins.
        binBand.resize ((size_t) (nFft / 2 + 1)); binFrac.resize ((size_t) (nFft / 2 + 1));
        for (int k = 0; k <= nFft / 2; ++k)
        {
            const double f = std::max (1.0, k * sr / nFft);
            const double p = std::clamp (kBandsPerOct * std::log2 (f / kFMin), 0.0, (double) numBands - 1.001);
            binBand[(size_t) k] = (int) p;
            binFrac[(size_t) k] = (float) (p - (int) p);
        }

        clear();
    }

    // Vuelve al estado inicial sin reservar memoria (parada y arranque del transporte).
    void clear() noexcept
    {
        for (auto& c : ch) c.prepare (*this);
        for (auto& f : filters) f.prepare (T, H, P);
        for (auto& d : det) d.reset();
        gMix = 1.0f; gOut = 1.0f; gBypass = 0.0f; gDelta = 0.0f; gSolo = 0.0f;
        first = true;
        fill = 0;
        prevIdx[0] = prevIdx[1] = 0;
        blkIn = blkOut = 0.0;
        voiceRefDb = -30.0f; voiceRefInit = false;
        lossIn = lossOut = 0.0;
        f0 = 0.0f; voicing = 0.0f; widthHz = kUnvoicedWidth;
        for (auto& v : uiCut)   v.store (0.0f);
        for (auto& v : uiLevel) v.store (-120.0f);
        lossDb.store (0.0f); uiMaxCut.store (0.0f);
    }

    void setSettings (const Settings& s) noexcept { set = s; }
    int  getLatency (bool live) const noexcept { return live ? 0 : latency; }
    int  getNumBands() const noexcept { return numBands; }
    static double bandHz (int b) noexcept { return kFMin * std::pow (2.0, (double) b / kBandsPerOct); }

    // Peso de la zona (0..4) en una frecuencia: lo usan el motor y la interfaz.
    static float zoneWeight (const Settings& s, double f) noexcept
    {
        const auto edge = [] (double oct) { return 1.0 / (1.0 + std::exp (-oct * 14.0)); };
        double w = edge (std::log2 (f / s.lowHz) + 0.12) * edge (std::log2 (s.highHz / f) + 0.12);
        double db = 0.0;
        for (const auto& n : s.nodes)
            if (n.on)
            {
                const double d = std::log2 (f / n.freq) / std::max (0.05f, n.octaves * 0.5f);
                db += n.weightDb * std::exp (-0.6931 * d * d);
            }
        // Por debajo de -9 dB el nodo protege la zona del todo.
        const double protect = std::clamp ((db + 12.0) / 3.0, 0.0, 1.0);
        return (float) (w * protect * std::pow (10.0, std::min (db, 12.0) / 20.0));
    }

    // Procesa en el sitio. sc puede ser nullptr.
    void process (float* const* io, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept
    {
        numCh = std::min (numCh, 2);
        int pos = 0;
        while (pos < n)
        {
            const int c = std::min (n - pos, H - fill);
            for (int i = 0; i < numCh; ++i)
            {
                for (int k = 0; k < c; ++k) // una muestra corrupta (NaN/inf) no debe envenenar los filtros
                    if (! (std::abs (io[i][pos + k]) < 1.0e6f)) io[i][pos + k] = 0.0f;
                std::memcpy (ch[(size_t) i].in.data() + fill, io[i] + pos, sizeof (float) * (size_t) c);
                auto* s = ch[(size_t) i].scIn.data() + fill;
                if (sc != nullptr && scCh > 0) std::memcpy (s, sc[std::min (i, scCh - 1)] + pos, sizeof (float) * (size_t) c);
                else std::fill (s, s + c, 0.0f);
                for (int k = 0; k < c; ++k) if (! (std::abs (s[k]) < 1.0e6f)) s[k] = 0.0f;
            }
            render (io, numCh, pos, c);
            fill += c; pos += c;
            if (fill == H) { endBlock (numCh); fill = 0; }
        }
    }

    // Lecturas para la interfaz.
    std::array<std::atomic<float>, kMaxBands> uiCut {};
    std::array<std::atomic<float>, kMaxBands> uiLevel {};
    std::atomic<float> uiMaxCut { 0.0f }, uiF0 { 0.0f }, uiSib { 0.0f };
    std::atomic<float> lossDb { 0.0f };       // volumen medio perdido (para igualar a mano)
    std::atomic<bool>  scActive { false };

private:
        static constexpr float kHarm = 0.16f;
    static constexpr float kFundamental = 18.0f;
    static constexpr double kBothSides = 0.85;
    static constexpr double kFMin = 40.0;
    static constexpr int    kAcf = 1024;
    static constexpr float  kUnvoicedWidth = 140.0f;

    struct Channel
    {
        std::vector<float> in, scIn, out;         // bloque actual
        std::vector<float> hist, delay;           // historia para análisis y retardo de audio
        std::vector<float> conv;                  // H-1 + H muestras para la cabeza del FIR
        std::vector<float> xr, xi;                // espectros de los bloques pasados (P x (H+1))
        std::vector<float> tailA, tailB, lastBlk, cur;
        int xPos = 0, dPos = 0;
        float svf1 = 0, svf2 = 0;
        void prepare (const Engine& e)
        {
            const auto z = [] (std::vector<float>& v, int n) { v.assign ((size_t) n, 0.0f); };
            z (in, e.H); z (scIn, e.H); z (out, e.H); z (hist, e.nWin); z (delay, e.latency + 2 * e.H);
            z (conv, 2 * e.H); z (xr, e.P * (e.H + 1)); z (xi, e.P * (e.H + 1));
            z (tailA, 2 * e.H); z (tailB, 2 * e.H); z (lastBlk, e.H); z (cur, e.H);
            xPos = dPos = 0; svf1 = svf2 = 0;
        }
    };

    struct Filter
    {
        std::vector<float> head, pr, pi; // cabeza invertida + espectros de las particiones
        bool flat = true;
        void prepare (int, int H, int P)
        {
            head.assign ((size_t) H, 0.0f); head[(size_t) H - 1] = 1.0f;
            pr.assign ((size_t) (P * (H + 1)), 0.0f); pi = pr; flat = true;
        }
    };

    struct Detector
    {
        std::array<float, kMaxBands> cut {}, slowRef {};
        double slowN = 0;
        void reset() { cut.fill (0.0f); slowRef.fill (-60.0f); slowN = 0; }
    };

    //==========================================================================
    static float dot (const float* a, const float* b, int n) noexcept
    {
        float s[16] = {};
        for (int i = 0; i < n; i += 16)
            for (int j = 0; j < 16; ++j) s[j] += a[i + j] * b[i + j];
        float t = 0; for (float v : s) t += v;
        return t;
    }

    static float dB (float p) noexcept { return 10.0f * std::log10 (p + 1.0e-12f); }

    void makeWindows()
    {
        const double pi = 3.14159265358979323846;
        const auto build = [pi] (std::vector<float>& w, int n, double peak)
        {
            // Hann con el máximo en la fracción "peak" (0,5 = simétrica).
            w.resize ((size_t) n);
            double sum = 0;
            const double a = n * peak, b = n - a;
            for (int i = 0; i < n; ++i)
            {
                const double x = i < a ? 0.5 * i / a : 0.5 + 0.5 * (i - a) / b;
                w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * pi * x));
                sum += w[(size_t) i];
            }
            // Escala: senoide a fondo de escala = 0 dB.
            for (auto& v : w) v = (float) (v * 2.0 / sum);
        };
        build (winLong[0], nWin, 0.5);   build (winLong[1], nWin, 0.86);
        build (winHi[0], nWinHi, 0.5);   build (winHi[1], nWinHi, 0.80);

        // Autocorrelación de la propia ventana, para no penalizar los tonos graves.
        for (int m = 0; m < 2; ++m)
        {
            std::vector<float> x ((size_t) nFft, 0.0f), wr ((size_t) (nFft / 2 + 1)), wi (wr);
            std::copy (winLong[(size_t) m].begin(), winLong[(size_t) m].end(), x.begin());
            fftLong.forward (x.data(), wr.data(), wi.data());
            std::array<float, kAcf / 2 + 1> a {}, z {};
            for (int k = 0; k <= kAcf / 2; ++k)
                a[(size_t) k] = std::sqrt (wr[(size_t) k] * wr[(size_t) k] + wi[(size_t) k] * wi[(size_t) k]);
            std::array<float, kAcf> t {};
            fftAcf.inverse (a.data(), z.data(), t.data());
            for (int i = 0; i < kAcf / 2; ++i) winAcf[(size_t) m][(size_t) i] = std::max (0.1f, t[(size_t) i] / t[0]);
        }
    }

    //==========================================================================
    // Audio: cabeza directa + colas ya calculadas, con fundido entre el filtro
    // anterior y el nuevo a lo largo del bloque.
    void render (float* const* io, int numCh, int pos, int n) noexcept
    {
        const bool ms = set.midSide && numCh == 2;
        const float inv = 1.0f / (float) H;
        const float tMix = set.mix * 0.01f, tOut = std::pow (10.0f, set.outDb / 20.0f);
        const float tByp = set.bypass ? 1.0f : 0.0f, tDel = set.delta ? 1.0f : 0.0f;
        const float tSolo = set.soloNode >= 0 && set.soloNode < kNodes ? 1.0f : 0.0f;
        const float k = 1.0f - std::exp (-1.0f / (float) (0.006 * sr));
        if (first) { gMix = tMix; gOut = tOut; gBypass = tByp; gDelta = tDel; gSolo = 0; first = false; }

        float g = 0, a1 = 0, a2 = 0, a3 = 0, kq = 1;
        if (tSolo > 0) soloIdx = set.soloNode;
        {
            const auto& nd = set.nodes[(size_t) soloIdx];
            const double fc = std::clamp ((double) nd.freq, 30.0, sr * 0.45);
            g = (float) std::tan (3.14159265358979 * fc / sr);
            kq = (float) (2.0 * std::sinh (0.34657 * std::max (0.2f, nd.octaves)));
            a1 = 1.0f / (1.0f + g * (g + kq)); a2 = g * a1; a3 = g * a2;
        }

        // Retardo de audio (y paso a medio/lado) de este tramo.
        const int D = set.live ? 0 : latency;
        const int dl = (int) ch[0].delay.size();
        for (int i = 0; i < n; ++i)
        {
            float x[2] = { io[0][pos + i], numCh > 1 ? io[1][pos + i] : 0.0f };
            if (ms) { const float m = 0.5f * (x[0] + x[1]), s = 0.5f * (x[0] - x[1]); x[0] = m; x[1] = s; }
            for (int c = 0; c < numCh; ++c)
            {
                auto& cc = ch[(size_t) c];
                cc.delay[(size_t) cc.dPos] = x[c];
                int rp = cc.dPos - D; if (rp < 0) rp += dl;
                cc.cur[(size_t) (fill + i)] = cc.delay[(size_t) rp];
                if (++cc.dPos == dl) cc.dPos = 0;
            }
        }

        for (int i = 0; i < n; ++i)
        {
            const int j = fill + i;
            const float t = (float) (j + 1) * inv;
            gMix += k * (tMix - gMix); gOut += k * (tOut - gOut);
            gBypass += k * (tByp - gBypass); gDelta += k * (tDel - gDelta); gSolo += k * (tSolo - gSolo);

            float dry[2] {}, wet[2] {};
            for (int c = 0; c < numCh; ++c)
            {
                auto& cc = ch[(size_t) c];
                const float d = cc.cur[(size_t) j];
                cc.conv[(size_t) (H + j)] = d;
                const auto& fo = filters[(size_t) (c * 2 + prevIdx[c])];
                const auto& fn = filters[(size_t) (c * 2 + 1 - prevIdx[c])];
                const float* x = cc.conv.data() + j + 1; // H muestras que acaban en la actual
                const float yo = fo.flat ? d : dot (fo.head.data(), x, H) + cc.tailA[(size_t) (H + j)];
                const float yn = fn.flat ? d : dot (fn.head.data(), x, H) + cc.tailB[(size_t) (H + j)];
                dry[c] = d;
                wet[c] = yo == yn ? yn : yo + t * (yn - yo);
            }
            for (int c = 0; c < numCh; ++c)
            {
                auto& cc = ch[(size_t) c];
                const float removed = gMix * (dry[c] - wet[c]);
                float y = (1.0f - gDelta) * (dry[c] - removed) + gDelta * removed;
                if (gSolo > 1.0e-4f)
                {
                    const float v0 = gDelta > 0.5f ? removed : dry[c];
                    const float v3 = v0 - cc.svf2;
                    const float v1 = a1 * cc.svf1 + a2 * v3, v2 = cc.svf2 + a2 * cc.svf1 + a3 * v3;
                    cc.svf1 = 2 * v1 - cc.svf1; cc.svf2 = 2 * v2 - cc.svf2;
                    y += gSolo * (kq * v1 - y);
                }
                else cc.svf1 = cc.svf2 = 0.0f;
                blkIn += (double) dry[c] * dry[c];
                blkOut += (double) (dry[c] - removed) * (dry[c] - removed);
                y *= gOut;
                y = gBypass > 0.99999f ? dry[c] : y + gBypass * (dry[c] - y);
                wet[c] = y;
            }
            if (ms) { const float l = wet[0] + wet[1], rr2 = wet[0] - wet[1]; wet[0] = l; wet[1] = rr2; }
            for (int c = 0; c < numCh; ++c) io[c][pos + i] = wet[c];
        }
    }

    //==========================================================================
    void endBlock (int numCh) noexcept
    {
        const bool ms = set.midSide && numCh == 2;

        // Volumen perdido (integración de unos 3 s, solo con señal).
        if (blkIn > 1.0e-6 * H)
        {
            const double a = std::exp (-(double) H / (3.0 * sr));
            lossIn = lossIn * a + blkIn; lossOut = lossOut * a + blkOut;
            lossDb.store ((float) (10.0 * std::log10 ((lossOut + 1e-12) / (lossIn + 1e-12))));
        }
        blkIn = blkOut = 0.0;

        // Historia de análisis.
        bool scSignal = false;
        for (int c = 0; c < numCh; ++c)
        {
            auto& cc = ch[(size_t) c];
            if (set.sidechain) for (float v : cc.scIn) if (std::abs (v) > 1.0e-5f) { scSignal = true; break; }
        }
        scActive.store (scSignal);
        for (int c = 0; c < numCh; ++c)
        {
            auto& cc = ch[(size_t) c];
            std::memmove (cc.hist.data(), cc.hist.data() + H, sizeof (float) * (size_t) (nWin - H));
            float* dst = cc.hist.data() + nWin - H;
            const auto& src0 = set.sidechain ? ch[0].scIn : ch[0].in;
            const auto& src1 = set.sidechain ? ch[1].scIn : ch[1].in;
            if (! ms) std::memcpy (dst, (c == 0 ? src0 : src1).data(), sizeof (float) * (size_t) H);
            else for (int i = 0; i < H; ++i)
                dst[i] = 0.5f * (c == 0 ? src0[(size_t) i] + src1[(size_t) i] : src0[(size_t) i] - src1[(size_t) i]);
        }

        // Filtros nuevos.
        const float link = numCh == 2 ? std::clamp (set.link * 0.01f, 0.0f, 1.0f) : 0.0f;
        const bool shared = numCh == 2 && link > 0.999f;
        for (int c = 0; c < numCh; ++c) spectrum (c);
        if (numCh == 2 && link > 0.0f)
            for (int s = 0; s < 2; ++s)
            {
                auto& a = pw[0][(size_t) s]; auto& b = pw[1][(size_t) s];
                for (size_t i = 0; i < a.size(); ++i)
                {
                    const float m = 0.5f * (a[i] + b[i]);
                    a[i] += link * (m - a[i]); b[i] += link * (m - b[i]);
                }
            }
        prepareZone();
        float mx = 0;
        for (int c = 0; c < numCh; ++c)
        {
            auto& cc = ch[(size_t) c];
            prevIdx[c] = 1 - prevIdx[c];               // el que era nuevo pasa a ser el anterior
            auto& fn = filters[(size_t) (c * 2 + 1 - prevIdx[c])];
            if (c == 1 && shared) { det[1] = det[0]; fn = filters[(size_t) (1 - prevIdx[0])]; }
            else { detect (c); design (det[(size_t) c].cut, fn); }

            for (int b = 0; b < numBands; ++b) mx = std::max (mx, det[(size_t) c].cut[(size_t) b]);

            // Convolución: guarda el bloque recién terminado y calcula las colas del siguiente.
            std::memcpy (tmpA.data(), cc.lastBlk.data(), sizeof (float) * (size_t) H);
            std::memcpy (tmpA.data() + H, cc.cur.data(), sizeof (float) * (size_t) H);
            std::memcpy (cc.lastBlk.data(), cc.cur.data(), sizeof (float) * (size_t) H);
            cc.xPos = (cc.xPos + P - 1) % P;
            fftPart.forward (tmpA.data(), cc.xr.data() + cc.xPos * (H + 1), cc.xi.data() + cc.xPos * (H + 1));
            tail (cc, filters[(size_t) (c * 2 + prevIdx[c])], cc.tailA);
            tail (cc, fn, cc.tailB);
            std::memcpy (cc.conv.data(), cc.conv.data() + H, sizeof (float) * (size_t) H);
        }

        for (int b = 0; b < numBands; ++b)
        {
            float v = det[0].cut[(size_t) b];
            if (numCh == 2) v = std::max (v, det[1].cut[(size_t) b]);
            uiCut[(size_t) b].store (v * set.mix * 0.01f, std::memory_order_relaxed);
        }
        uiMaxCut.store (mx * set.mix * 0.01f);
    }

    void tail (Channel& c, const Filter& f, std::vector<float>& out) noexcept
    {
        if (f.flat) return;
        std::fill (re.begin(), re.begin() + H + 1, 0.0f); std::fill (im.begin(), im.begin() + H + 1, 0.0f);
        float* yr = re.data(); float* yi = im.data();
        for (int p = 1; p < P; ++p)
        {
            const int s = (c.xPos + p - 1) % P;
            const float* a = c.xr.data() + s * (H + 1); const float* b = c.xi.data() + s * (H + 1);
            const float* d = f.pr.data() + p * (H + 1); const float* e = f.pi.data() + p * (H + 1);
#if defined(__clang__)
 #pragma clang loop vectorize(assume_safety)
#elif defined(__GNUC__)
 #pragma GCC ivdep
#endif
            for (int k = 0; k <= H; ++k) { yr[k] += a[k] * d[k] - b[k] * e[k]; yi[k] += a[k] * e[k] + b[k] * d[k]; }
        }
        fftPart.inverse (yr, yi, out.data());
    }

    //==========================================================================
    void spectrum (int c) noexcept
    {
        const auto& cc = ch[(size_t) c];
        const size_t m = set.live ? 1 : 0;
        const auto run = [&] (RealFft& f, const std::vector<float>& w, int nw, int nf, int offset, std::vector<float>& p)
        {
            const float* h = cc.hist.data() + offset;
            for (int i = 0; i < nw; ++i) tmpA[(size_t) i] = h[i] * w[(size_t) i];
            std::fill (tmpA.begin() + nw, tmpA.begin() + nf, 0.0f);
            f.forward (tmpA.data(), re.data(), im.data());
            p.resize ((size_t) (nf / 2 + 1));
            for (int k = 0; k <= nf / 2; ++k) p[(size_t) k] = re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k];
        };
        run (fftLong, winLong[m], nWin, nFft, 0, pw[(size_t) c][0]);
        run (fftHi, winHi[m], nWinHi, nFftHi, set.live ? nWin - nWinHi : (nWin - nWinHi) / 2, pw[(size_t) c][1]);
    }

    void prepareZone() noexcept
    {
        for (int b = 0; b < numBands; ++b)
        {
            const double f = bandF (b);
            zone[(size_t) b] = zoneWeight (set, f);
            const double t = std::clamp (std::log2 (f / 1000.0) / 3.0, -1.0, 1.0) * set.maxCutTilt * 0.01;
            cap[(size_t) b] = (float) std::clamp (set.maxCutDb * (1.0 + t), 0.0, 40.0);
        }
    }

    double bandF (int b) const noexcept
    {
        if (! bandInit) { for (int i = 0; i < kMaxBands; ++i) bandTab[(size_t) i] = bandHz (i); bandInit = true; }
        return bandTab[(size_t) b];
    }

    void trackPitch (const std::vector<float>& p) noexcept
    {
        // Autocorrelación del espectro comprimido hasta 3 kHz.
        const float binHz = (float) (sr / nFft);
        std::array<float, kAcf / 2 + 1> a {}, z {};
        const int top = std::min (kAcf / 2, (int) (3000.0f / binHz));
        for (int k = (int) (60.0f / binHz); k <= top; ++k)
        {
            const float w = k * binHz > 2000.0f ? 1.0f - (k * binHz - 2000.0f) / 1000.0f : 1.0f;
            a[(size_t) k] = w * std::sqrt (p[(size_t) k]);
        }
        std::array<float, kAcf> t {};
        fftAcf.inverse (a.data(), z.data(), t.data());
        const float fsL = binHz * kAcf;
        const int lo = std::max (3, (int) (fsL / 1500.0f)), hi = std::min (kAcf / 2 - 2, (int) (fsL / 70.0f));
        float best = 0; int bi = 0;
        const auto val = [&] (int i) { return t[(size_t) i] / (t[0] + 1.0e-9f) / winAcf[set.live ? 1 : 0][(size_t) i]; };
        std::array<float, kAcf / 2> v {};
        for (int i = lo - 1; i <= hi + 1; ++i) v[(size_t) i] = val (i);
        for (int i = lo; i <= hi; ++i)
            if (v[(size_t) i] > v[(size_t) i - 1] && v[(size_t) i] >= v[(size_t) i + 1] && v[(size_t) i] > best) { best = v[(size_t) i]; bi = i; }
        for (int i = lo; i < bi; ++i) // el periodo más corto que explica casi lo mismo
            if (v[(size_t) i] > v[(size_t) i - 1] && v[(size_t) i] >= v[(size_t) i + 1] && v[(size_t) i] > 0.86f * best) { bi = i; break; }

        voicing = bi > 0 ? std::clamp ((best - 0.35f) / 0.25f, 0.0f, 1.0f) : 0.0f;
        if (bi > 0 && voicing > 0.3f)
        {
            const float y0 = v[(size_t) bi - 1], y1 = v[(size_t) bi], y2 = v[(size_t) bi + 1];
            const float den = y0 - 2 * y1 + y2;
            f0 = fsL / ((float) bi + (std::abs (den) > 1.0e-9f ? 0.5f * (y0 - y2) / den : 0.0f));
        }
        const float target = voicing > 0.3f ? std::max (90.0f, f0) : kUnvoicedWidth;
        widthHz += 0.35f * (target - widthHz);
        uiF0.store (voicing > 0.5f ? f0 : 0.0f);
    }

    // Nivel por bandas de la envolvente superior: máximo en una ventana del
    // ancho de un armónico y media en el ancho de la banda.
    void envelopeBands (const std::vector<float>& p, int nf, float width, std::array<float, kMaxBands>& out) noexcept
    {
        const float binHz = (float) (sr / nf);
        const int K = std::min (nf / 2, (int) (21000.0f / binHz));
        const int hw = std::max (1, (int) std::lround (0.5f * width / binHz));
        int h = 0, t = 0;
        prefix[0] = 0;
        for (int k = 0, add = 0; k <= K; ++k)
        {
            for (; add <= std::min (K, k + hw); ++add)
            {
                while (t > h && p[(size_t) dequeIdx[(size_t) t - 1]] <= p[(size_t) add]) --t;
                dequeIdx[(size_t) t++] = add;
            }
            while (dequeIdx[(size_t) h] < k - hw) ++h;
            maxed[(size_t) k] = p[(size_t) dequeIdx[(size_t) h]];
            prefix[(size_t) k + 1] = prefix[(size_t) k] + maxed[(size_t) k];
        }
        const auto integral = [&] (double x) // área hasta la posición x (en bins, centros en k)
        {
            x = std::clamp (x + 0.5, 0.0, (double) K);
            const int i = (int) x;
            return prefix[(size_t) i] + (x - i) * maxed[(size_t) i];
        };
        const double e = std::pow (2.0, 0.5 / kBandsPerOct);
        for (int b = 0; b < numBands; ++b)
        {
            const double c = bandF (b) / binHz;
            double a = c / e, z = c * e;
            if (z - a < 1.0) { a = c - 0.5; z = c + 0.5; }
            out[(size_t) b] = (float) ((integral (z) - integral (a)) / (z - a));
        }
    }

    // Media móvil doble (casi gaussiana) de ancho variable, en bandas.
    void smooth (const std::array<float, kMaxBands>& in, std::array<float, kMaxBands>& out,
                 const std::array<float, kMaxBands>& halfWidth) noexcept
    {
        std::array<float, kMaxBands> tmp {};
        const auto pass = [&] (const std::array<float, kMaxBands>& s, std::array<float, kMaxBands>& d)
        {
            std::array<double, kMaxBands + 1> pre {};
            for (int b = 0; b < numBands; ++b) pre[(size_t) b + 1] = pre[(size_t) b] + s[(size_t) b];
            const auto at = [&] (double x) { const int i = std::min ((int) x, numBands - 1); return pre[(size_t) i] + (x - i) * s[(size_t) i]; };
            for (int b = 0; b < numBands; ++b)
            {
                // Cerca de los bordes la ventana se estrecha para no inclinar la referencia.
                const double c = b + 0.5;
                const double w = std::min ({ (double) halfWidth[(size_t) b] + 0.5, c, (double) numBands - c });
                d[(size_t) b] = (float) ((at (c + w) - at (c - w)) / (2.0 * w));
            }
        };
        pass (in, tmp); pass (tmp, out);
    }

    // Nivel esperado en cada banda según sus vecinas. Una resonancia sobresale
    // por los dos lados; el borde de una meseta (el final del brillo de la voz, o
    // el primer armónico) solo por uno, y ese no hay que recortarlo.
    void reference (const std::array<float, kMaxBands>& L, std::array<float, kMaxBands>& R,
                    const std::array<float, kMaxBands>& gap, const std::array<float, kMaxBands>& width) noexcept
    {
        std::array<double, kMaxBands + 1> pre {};
        for (int b = 0; b < numBands; ++b) pre[(size_t) b + 1] = pre[(size_t) b] + L[(size_t) b];
        const double N = numBands;
        const auto at = [&] (double x) // fuera de los límites se prolonga el último valor
        {
            if (x < 0) return x * L[0];
            if (x >= N) return pre[(size_t) numBands] + (x - N) * L[(size_t) numBands - 1];
            const int i = (int) x; return pre[(size_t) i] + (x - i) * L[(size_t) i];
        };
        for (int b = 0; b < numBands; ++b)
        {
            const double c = b + 0.5, g = gap[(size_t) b] + 0.5, w = width[(size_t) b];
            const double left = (at (c - g) - at (c - g - w)) / w, right = (at (c + g + w) - at (c + g)) / w;
            R[(size_t) b] = (float) (0.5 * (left + right) + 0.5 * kBothSides * std::abs (left - right));
        }
    }

    //==========================================================================
    void detect (int c) noexcept
    {
        auto& d = det[(size_t) c];
        const auto& pl = pw[(size_t) c][0];
        const auto& ph = pw[(size_t) c][1];

        if (c == 0) trackPitch (pl);

        std::array<float, kMaxBands> lo {}, hi {}, L {}, F {}, R {}, hwF {}, hwR {};
        envelopeBands (pl, nFft, widthHz, lo);
        envelopeBands (ph, nFftHi, std::max (widthHz, 100.0f), hi);
        double total = 0, sib = 0;
        for (int b = 0; b < numBands; ++b)
        {
            const float x = std::clamp ((float) std::log2 (bandF (b) / 3200.0), 0.0f, 1.0f); // 3,2 a 6,4 kHz
            L[(size_t) b] = dB (lo[(size_t) b] + x * (1.4f * hi[(size_t) b] - lo[(size_t) b]));
        }
        {
            const float bl = (float) (sr / nFft);
            for (int k = (int) (100 / bl); k < (int) (4000 / bl); ++k) total += pl[(size_t) k];
            const float bh = (float) (sr / nFftHi);
            for (int k = (int) (4500 / bh); k < std::min (nFftHi / 2, (int) (12500 / bh)); ++k) sib += 2.0 * ph[(size_t) k];
        }
        if (c == 0)
            for (int b = 0; b < numBands; ++b) uiLevel[(size_t) b].store (L[(size_t) b], std::memory_order_relaxed);

        // El primer parcial de la música (de una nota o de un acorde) destaca siempre,
        // porque por debajo solo hay ruido. Se rellena ese hueco con su mismo nivel
        // para que no parezca una resonancia.
        {
            float top = -200.0f; int bf = 0;
            for (int b = 0; b < numBands; ++b) top = std::max (top, L[(size_t) b]);
            while (bf < numBands - 1 && L[(size_t) bf] < top - kFundamental) ++bf;
            while (bf < numBands - 1 && L[(size_t) bf + 1] > L[(size_t) bf]) ++bf; // hasta su cima
            for (int b = 0; b < bf; ++b) L[(size_t) b] = std::max (L[(size_t) b], L[(size_t) bf]);
        }

        const float det01 = std::clamp (set.detail * 0.01f, 0.0f, 1.0f);
        const float octF = 0.14f * std::pow (0.10f, det01);               // 1/7 a 1/70 de octava
        const float octR = 0.85f * std::pow (0.40f, det01);               // 0,85 a 0,34 octavas a cada lado
        for (int b = 0; b < numBands; ++b)
        {
            const float f = (float) bandF (b);
            hwF[(size_t) b] = kBandsPerOct * std::max (octF, std::log2 (1.0f + kHarm * widthHz / f));
            hwR[(size_t) b] = kBandsPerOct * std::max (octR, std::min (1.6f, std::log2 (1.0f + 1.6f * widthHz / f)));
        }
        smooth (L, F, hwF);
        reference (L, R, hwF, hwR);

        const float levelDb = dB ((float) (total + sib));
        const float gate = std::clamp ((levelDb + 72.0f) / 12.0f, 0.0f, 1.0f);

        // Firme: la referencia es la media de los últimos segundos, así las notas
        // que se disparan reciben más control que las suaves.
        if (gate > 0.5f)
        {
            const double blk = (double) H / sr;
            d.slowN = std::min (d.slowN + blk, 3.0);
            const float a = (float) (blk / d.slowN);
            for (int b = 0; b < numBands; ++b) d.slowRef[(size_t) b] += a * (R[(size_t) b] - d.slowRef[(size_t) b]);
        }

        const float s01 = std::clamp (set.sensitivity * 0.01f, 0.0f, 1.0f);
        const float thr = 0.4f + 9.6f * std::pow (1.0f - s01, 1.5f);
        const float ratio = 2.6f * std::pow (std::clamp (set.amount * 0.01f, 0.0f, 1.0f), 1.5f);
        const float knee = 3.0f;

        // Eses: energía aguda que domina sobre el cuerpo de la voz.
        float sibCut = 0.0f, sibPeak = -120.0f;
        if (c == 0)
        {
            const float vDb = dB ((float) total);
            if (gate > 0.5f && voicing > 0.6f)
            {
                if (! voiceRefInit) { voiceRefDb = vDb; voiceRefInit = true; }
                const float a = (float) (1.0 - std::exp (-(double) H / ((vDb > voiceRefDb ? 0.05 : 2.0) * sr)));
                voiceRefDb += a * (vDb - voiceRefDb);
            }
        }
        if (set.sibilance > 0.0f)
        {
            const float sDb = dB ((float) sib), vDb = dB ((float) total);
            const float is = std::clamp ((sDb - vDb + 9.0f) / 9.0f, 0.0f, 1.0f);
            const float over = sDb - (voiceRefDb - 22.0f);
            sibCut = is * set.sibilance * 0.01f * std::clamp (over * 0.8f, 0.0f, 14.0f);
            for (int b = 0; b < numBands; ++b) if (bandF (b) > 3500.0) sibPeak = std::max (sibPeak, F[(size_t) b]);
        }
        if (c == 0) uiSib.store (sibCut);

        const float blk = (float) (H / sr) * 1000.0f;
        for (int b = 0; b < numBands; ++b)
        {
            const float f = (float) bandF (b);
            float ref = R[(size_t) b];
            if (set.firm) ref = std::max (std::min (ref, d.slowRef[(size_t) b] + 1.0f), ref - 5.0f);
            const float x = F[(size_t) b] - ref - thr;
            float over = x <= -knee ? 0.0f : (x >= knee ? x : (x + knee) * (x + knee) / (4.0f * knee));
            float cut = over * ratio * gate * zone[(size_t) b];
            // El ruido del aire y de la sala no se toca.
            cut *= std::clamp ((F[(size_t) b] + 96.0f) / 10.0f, 0.0f, 1.0f);

            if (sibCut > 0.0f && f > 3000.0f)
            {
                const float rise = std::clamp ((float) std::log2 (f / 3200.0f) / 0.5f, 0.0f, 1.0f);
                const float shape = std::clamp (1.0f + (F[(size_t) b] - sibPeak + 4.0f) / 14.0f, 0.25f, 1.0f);
                cut = std::max (cut, sibCut * rise * shape * std::min (1.0f, zone[(size_t) b]));
            }
            // Tope con entrada suave.
            const float m = cap[(size_t) b];
            cut = m <= 0.01f ? 0.0f : (cut < 0.7f * m ? cut : m - 0.3f * m * std::exp (-(cut - 0.7f * m) / (0.3f * m)));

            const float scale = std::clamp (std::pow (1000.0f / f, 0.35f), 0.4f, 2.5f);
            float& y = d.cut[(size_t) b];
            const float tau = (cut > y ? set.attackMs : set.releaseMs) * scale;
            y += (1.0f - std::exp (-blk / std::max (0.5f, tau))) * (cut - y);
            if (y < 0.004f && cut <= 0.0f) y = 0.0f;
        }
    }

    //==========================================================================
    void design (const std::array<float, kMaxBands>& cut, Filter& f) noexcept
    {
        float mx = 0; for (int b = 0; b < numBands; ++b) mx = std::max (mx, cut[(size_t) b]);
        if (mx < 0.01f) { f.flat = true; return; }
        f.flat = false;

        const int N = nFft, h2 = N / 2;
        for (int k = 0; k <= h2; ++k)
        {
            const int b = binBand[(size_t) k]; const float t = binFrac[(size_t) k];
            logMag[(size_t) k] = -0.11512925f * (cut[(size_t) b] + t * (cut[(size_t) b + 1] - cut[(size_t) b]));
        }
        std::fill (im.begin(), im.end(), 0.0f);
        fftLong.inverse (logMag.data(), im.data(), cep.data());
        for (int i = 1; i < h2; ++i) cep[(size_t) i] *= 2.0f;
        std::fill (cep.begin() + h2 + 1, cep.end(), 0.0f);
        fftLong.forward (cep.data(), re.data(), im.data());
        for (int k = 0; k <= h2; ++k)
        {
            const float e = std::exp (re[(size_t) k]), a = im[(size_t) k];
            re[(size_t) k] = e * std::cos (a); im[(size_t) k] = e * std::sin (a);
        }
        fftLong.inverse (re.data(), im.data(), tmpA.data());

        const int fade = T / 4;
        for (int i = 0; i < fade; ++i)
        {
            const float x = (float) (i + 1) / (float) fade;
            tmpA[(size_t) (T - fade + i)] *= 0.5f + 0.5f * std::cos (3.14159265f * x);
        }
        for (int i = 0; i < H; ++i) f.head[(size_t) (H - 1 - i)] = tmpA[(size_t) i];
        std::fill (tmpA.begin() + T, tmpA.end(), 0.0f);
        // Particiones 1..P-1 con ceros por delante (overlap-save).
        std::vector<float>& t = cep;
        std::fill (t.begin(), t.begin() + 2 * H, 0.0f);
        for (int p = 1; p < P; ++p)
        {
            std::memcpy (t.data(), tmpA.data() + p * H, sizeof (float) * (size_t) H);
            fftPart.forward (t.data(), f.pr.data() + p * (H + 1), f.pi.data() + p * (H + 1));
        }
    }

    //==========================================================================
    double sr = 48000.0;
    int r = 1, H = 128, nWin = 2048, nFft = 4096, nWinHi = 1024, nFftHi = 2048, T = 2048, P = 16, latency = 0;
    int numBands = 0, fill = 0;
    int prevIdx[2] = { 0, 0 };
    Settings set;
    RealFft fftLong, fftHi, fftPart, fftAcf;
    std::array<std::vector<float>, 2> winLong, winHi;
    std::array<std::array<float, kAcf / 2>, 2> winAcf {};
    std::array<std::array<std::vector<float>, 2>, 2> pw;
    std::vector<float> tmpA, re, im, logMag, cep, maxed, binFrac;
    std::vector<double> prefix;
    std::vector<int> dequeIdx, binBand;
    std::array<Channel, 2> ch;
    std::array<Filter, 4> filters;
    std::array<Detector, 2> det;
    std::array<float, kMaxBands> zone {}, cap {};
    mutable std::array<double, kMaxBands> bandTab {};
    mutable bool bandInit = false;
    float f0 = 0, voicing = 0, widthHz = kUnvoicedWidth;
    float voiceRefDb = -30; bool voiceRefInit = false;
    float gMix = 1, gOut = 1, gBypass = 0, gDelta = 0, gSolo = 0;
    int soloIdx = 0;
    bool first = true;
    double blkIn = 0, blkOut = 0, lossIn = 0, lossOut = 0;
};
} // namespace terso
