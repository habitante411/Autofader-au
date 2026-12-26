#pragma once
#include <atomic>
#include "Blocks.h"

namespace matiz
{
constexpr int kBands = 24;
constexpr int kChunk = 32;     // cada cuántas muestras se recalculan los filtros
constexpr int kCurve = 1025;   // puntos de las curvas espectrales a 48 kHz

enum class Place { stereo, left, right, mid, side };
enum class Dyn { off, dynamic, spectral };
enum class React { all, attacks, body };
enum class Phase { zero, natural, linear };
enum class Character { clean, subtle, warm };

struct Band
{
    bool on = false;
    Shape shape = Shape::bell; float freq = 1000, gain = 0, q = 1, slope = 12; Place place = Place::stereo;
    Dyn dyn = Dyn::off;
    float range = 0, threshold = -30, attack = 15, release = 150;
    bool relative = false, below = false; React react = React::all;
    bool external = false, freeSc = false; float scLow = 200, scHigh = 5000, density = 50;
    bool isDynamic() const noexcept { return on && dyn != Dyn::off && canBeDynamic (shape) && std::abs (range) > 0.01f; }
};

struct Settings
{
    std::array<Band, kBands> bands;
    Phase phase = Phase::zero; int resolution = 1; // lineal: 0 baja ... 3 máxima
    Character character = Character::clean; float drive = 6;
    float scale = 100, output = 0, balance = 0; bool autoGain = false, invert = false, bypass = false, qLink = false;
    int soloBand = -1; bool soloDelta = false; // solo zona / solo lo que cambia
};

inline double toDb (double power) noexcept { return 10 * std::log10 (power + 1e-12); }

// Q efectivo: con "Q analógico" la campana se estrecha al subir la ganancia.
inline double effectiveQ (const Band& b, double db, bool link) noexcept
{
    return link && b.shape == Shape::bell ? b.q * (0.55 + 0.45 * std::min (1.0, std::abs (db) / 12)) : b.q;
}

class Engine
{
public:
    // Para la interfaz
    std::array<std::atomic<float>, kBands> uiDyn {}, uiLevel {}, uiTypical {};
    std::array<std::array<std::atomic<float>, 256>, 2> uiSpectral {}; // dB por canal, de 20 Hz a 20 kHz
    std::atomic<float> uiPeak[2] {}, lossDb { 0 }, uiAutoGain { 0 };
    std::atomic<bool> scActive { false };

    void prepare (double sampleRate)
    {
        sr = sampleRate; r = sr > 100000 ? 4 : sr > 50000 ? 2 : 1;
        hopS = 256 * r; hopF = 512 * r;
        // Análisis espectral
        nWin = 2048 * r; nBins = nWin / 2 + 1; fftS.prepare (nWin);
        window.resize ((size_t) nWin); double sw = 0;
        for (int i = 0; i < nWin; ++i) { window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2 * kPi * (i + 0.5) / nWin)); sw += window[(size_t) i] * window[(size_t) i]; }
        psdScale = 4.0 / (nWin * sw);
        for (auto& x : anIn) x.assign ((size_t) nWin, 0);
        for (auto& x : anRe) x.assign ((size_t) nBins, 0);
        for (auto& x : anIm) x.assign ((size_t) nBins, 0);
        fbuf.assign ((size_t) nWin, 0); psd.assign ((size_t) nBins + 1, 0); lv = psd; lvSum = psd;
        for (auto& c : curve) c.assign ((size_t) nBins, 0);
        curveSolo.assign ((size_t) nBins, 0);
        for (auto& b : rt) { b.spec[0].assign ((size_t) nBins, 0); b.spec[1] = b.spec[0]; b.weight = b.spec[0]; }
        designer.prepare (nWin, hopS, 4);
        for (auto& st : firs) st.prepare (hopS, 4);
        for (auto& f : filt) { f[0].prepare (hopS, 4); f[1].prepare (hopS, 4); }
        for (auto& f : soloFilt) f.prepare (hopS, 4);
        // FIR de fase natural y lineal
        maxN = 16384 * r;
        for (auto& x : inRing) x.assign ((size_t) (2 * maxN), 0);
        for (auto& x : fOut) x.assign ((size_t) hopF, 0);
        for (auto& v : hop) v.assign ((size_t) hopF, 0);
        for (auto& set2 : H) for (auto& h : set2) { h[0].assign ((size_t) (maxN + 1), 0); h[1] = h[0]; }
        for (auto& v : Xf) { v[0].assign ((size_t) (maxN + 1), 0); v[1] = v[0]; }
        for (auto& v : resp) { v[0].assign ((size_t) (maxN / 2 + 1), 1); v[1].assign ((size_t) (maxN / 2 + 1), 0); }
        for (auto& b : rt) { b.respRe.assign ((size_t) (maxN / 2 + 1), 1); b.respIm.assign ((size_t) (maxN / 2 + 1), 0); }
        work.assign ((size_t) (2 * maxN), 0); work2 = work; wr.assign ((size_t) (maxN + 1), 0); wi = wr;
        for (int i = 0; i < 4; ++i) { fftN[i].prepare (2048 * r << i); fftM[i].prepare (4096 * r << i); }
        for (auto& c : curveHist) for (auto& v : c) v.assign ((size_t) nBins, 0);
        dry[0].assign ((size_t) (2 * maxN), 0); dry[1] = dry[0];
        sat.setRate (sr);
        kw[0] = plainSvf (2 * kPi * 80 / sr, 0.6, 2);
        clear();
    }

    int latencyFor (Phase p, int resolution) const noexcept
    {
        return p == Phase::zero ? 0 : p == Phase::natural ? hopF + hopF / 2 : hopF + (1024 * r << std::clamp (resolution, 0, 3));
    }
    int getLatency() const noexcept { return latencyFor (set.phase, set.resolution); }
    double sampleRate() const noexcept { return sr; }

    void clear() noexcept
    {
        first = true; pos = 0; chunkCount = 0;
        for (auto& b : rt) { b.reset(); b.firKey = -1; b.firMix = -1; b.firPlace = -1; b.firOn = false; }
        for (auto& x : anIn) std::fill (x.begin(), x.end(), 0.0f);
        for (auto& c : curve) std::fill (c.begin(), c.end(), 0.0f);
        for (auto& s : firs) s.clear();
        for (auto& f : filt) { f[0].flat = f[1].flat = true; }
        std::fill (std::begin (filtSame), std::end (filtSame), true); filtIdx = 0; soloSame = true;
        for (auto& x : inRing) std::fill (x.begin(), x.end(), 0.0f);
        for (auto& x : fOut) std::fill (x.begin(), x.end(), 0.0f);
        for (auto& c : curveHist) for (auto& v : c) std::fill (v.begin(), v.end(), 0.0f);
        for (auto& h : dynHist) h.fill (0);
        for (auto& d : dry) std::fill (d.begin(), d.end(), 0.0f);
        dryPos = 0; histPos = 0; sHist = 0; hopFill = 0; firValid = false; sat.clear();
        wideP[0] = wideP[1] = 0; lossIn = lossOut = 0; blkIn = blkOut = 0;
        for (auto& k : kwS) for (auto& s : k) s = {};
        for (auto& l : scPow) l = 0;
    }

    void setSettings (const Settings& s) noexcept
    {
        const bool path = s.phase != set.phase || (s.phase == Phase::linear && s.resolution != set.resolution);
        const bool gains = s.autoGain && (first || changedCurve (s)); // se calcula de los ajustes, no de la música
        set = s;
        if (path) clear();
        if (gains || (s.autoGain && ! autoValid)) { autoDb = computeAutoGain (s); autoValid = true; }
        if (! s.autoGain) { autoDb = 0; autoValid = false; }
        uiAutoGain.store ((float) autoDb, std::memory_order_relaxed);
    }

    // io: 1 o 2 canales; sc: nullptr si no hay cadena lateral.
    void process (float* const* io, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept
    {
        int done = 0;
        if (first) { startUp(); }
        while (done < n)
        {
            const int m = std::min (n - done, kChunk - pos);
            render (io, numCh, sc, scCh, done, m);
            done += m; pos += m;
            if (pos == kChunk) { pos = 0; endChunk (numCh); }
        }
    }

    // Respuesta analógica de una banda en Hz (para la gráfica). extraDb = ganancia dinámica.
    static double bandDb (const Band& b, double hz, double extraDb = 0, float scale = 100, bool qLink = false) noexcept
    {
        SectionList l; const double g = b.gain * scale * 0.01 + extraDb;
        buildSections (l, b.shape, 2 * kPi * b.freq, hasGain (b.shape) ? g : 0, effectiveQ (b, g, qLink), b.slope);
        return 20 * std::log10 (std::abs (analogResponse (l, 2 * kPi * hz)) + 1e-6);
    }

    static double computeAutoGain (const Settings& s) noexcept
    {
        // Rosa con ponderación K: lo que la curva fija sube o baja la sonoridad.
        double in = 0, out = 0; SectionList l[kBands];
        for (int b = 0; b < kBands; ++b)
        {
            const auto& x = s.bands[(size_t) b]; if (! x.on) continue;
            const double g = x.gain * s.scale * 0.01;
            buildSections (l[b], x.shape, 2 * kPi * x.freq, hasGain (x.shape) ? g : 0, effectiveQ (x, g, s.qLink), x.slope);
        }
        for (int i = 0; i < 80; ++i)
        {
            const double f = 30 * std::pow (16000.0 / 30, i / 79.0), w = (f > 1800 ? 2.2 : 1.0) * (f < 60 ? 0.5 : 1.0);
            double h = 1;
            for (int b = 0; b < kBands; ++b)
                if (s.bands[(size_t) b].on)
                {
                    const double v = std::norm (analogResponse (l[b], 2 * kPi * f));
                    h *= s.bands[(size_t) b].place == Place::stereo ? v : 0.5 + 0.5 * v;
                }
            in += w; out += w * h;
        }
        return std::clamp (-10 * std::log10 (out / in + 1e-9), -24.0, 24.0);
    }

private:
    struct Rt
    {
        // Parámetros suavizados
        double f = 1000, g = 0, q = 1, slope = 12, mix = 0;
        Shape shape = Shape::bell; Place place = Place::stereo; int structure = -1;
        double lf = -1, lg = 0, lq = 0, ls = 0, lmix = 0; // con los que se calculó por última vez
        // Filtro
        Svf cur[kMaxDigital], step[kMaxDigital]; SvfState st[2][kMaxDigital], soloSt[2][kMaxDigital];
        int n = 0; bool moving = false; double mixCur = 0, mixStep = 0;
        // Detector
        Svf dA, dB; bool twoStage = false; double df = -1, dq = -1, dl = -1, dh = -1; int dKind = -1;
        SvfState ds[2][2]; double p = 0, cRms = 0.01;
        double dyn = 0, slowDb = -90, level = -120;
        float hist[100] {}; int histTick = 0;
        // Espectral
        std::vector<float> spec[2], weight; double wf = -1, wq = 0, ws = 0; int wshape = -1; bool specActive = false;
        // Fase lineal / natural
        std::vector<float> respRe, respIm; bool respDirty = true; double respDyn = 0;
        SvfState soloZone[2]; Svf zone;
        void reset() noexcept
        {
            structure = -1; mix = 0; mixCur = mixStep = 0; lf = -1; n = 0; moving = false; dyn = 0; slowDb = -90; p = 0; df = -1; wf = -1;
            for (auto& a : st) for (auto& s : a) s = {};
            for (auto& a : soloSt) for (auto& s : a) s = {};
            for (auto& a : ds) for (auto& s : a) s = {};
            for (auto& s : soloZone) s = {};
            for (auto& v : spec) std::fill (v.begin(), v.end(), 0.0f);
            for (auto& v : hist) v = 0;
            respDirty = true; respDyn = 0; specActive = false;
        }
    };

    static bool isMs (Place p) noexcept { return p == Place::mid || p == Place::side; }

    bool changedCurve (const Settings& s) const noexcept
    {
        if (s.scale != set.scale || s.qLink != set.qLink) return true;
        for (size_t i = 0; i < kBands; ++i)
        {
            const auto &a = s.bands[i], &b = set.bands[i];
            if (a.on != b.on || (a.on && (a.shape != b.shape || a.freq != b.freq || a.gain != b.gain || a.q != b.q || a.slope != b.slope || a.place != b.place))) return true;
        }
        return false;
    }

    void startUp() noexcept
    {
        // Primer bloque: todo en su sitio, sin rampas (así el bounce empieza igual que suena).
        for (int b = 0; b < kBands; ++b)
        {
            const auto& s = set.bands[(size_t) b]; auto& x = rt[(size_t) b];
            x.f = s.freq; x.g = s.gain * set.scale * 0.01; x.q = s.q; x.slope = s.slope; x.mix = s.on ? 1 : 0;
            x.shape = s.shape; x.place = s.place; x.structure = structureOf (s.shape, s.slope);
            design (b, 0, true);
            setDetector (b);
        }
        gOut = targetOut(); gBal[0] = gBal[1] = 1; balance (gBal); gByp = set.bypass ? 1 : 0; gSolo = 0; gSat = set.character != Character::clean ? 1 : 0; drive = std::pow (10.0, set.drive / 20);
        warm = set.character == Character::warm;
        first = false;
        if (set.phase != Phase::zero) buildFir (true);
    }

    double targetOut() const noexcept { return std::pow (10.0, (set.output + (set.autoGain ? autoDb : 0)) / 20) * (set.invert ? -1 : 1); }
    void balance (double* g) const noexcept { g[0] = set.balance > 0 ? 1 - set.balance * 0.01 : 1; g[1] = set.balance < 0 ? 1 + set.balance * 0.01 : 1; }

    void setDetector (int b) noexcept
    {
        const auto& s = set.bands[(size_t) b]; auto& x = rt[(size_t) b];
        const double w = 2 * kPi / sr;
        const int kind = s.freeSc ? 3 : s.shape == Shape::lowShelf ? 0 : s.shape == Shape::bell ? 1 : 2;
        if (kind == x.dKind && x.df == s.freq && x.dq == s.q && x.dl == s.scLow && x.dh == s.scHigh) {}
        else
        {
            x.dKind = kind; x.df = s.freq; x.dq = s.q; x.dl = s.scLow; x.dh = s.scHigh;
            x.twoStage = kind == 3;
            if (kind == 3) { x.dA = plainSvf (w * s.scLow, 0.707, 2); x.dB = plainSvf (w * std::max (s.scHigh, s.scLow * 1.05f), 0.707, 0); }
            else x.dA = plainSvf (w * s.freq, kind == 1 ? std::clamp ((double) s.q, 0.3, 12.0) : 0.707, kind);
        }
        const double lowest = kind == 3 ? s.scLow : kind == 0 ? s.freq * 0.5 : s.freq;
        const double tau = std::max (std::min (0.005, s.attack * 0.0005), 0.6 / std::max (30.0, lowest));
        x.cRms = 1 - std::exp (-1 / (tau * sr));
    }

    void design (int b, double dynDb, bool snap) noexcept
    {
        auto& x = rt[(size_t) b]; const auto& s = set.bands[(size_t) b];
        const double g = hasGain (x.shape) ? std::clamp (x.g + dynDb, -48.0, 48.0) : 0;
        x.mixStep = (x.mix - x.mixCur) / kChunk;
        if (snap) { x.mixCur = x.mix; x.mixStep = 0; }
        if (std::abs (x.f - x.lf) < 1e-9 && std::abs (g - x.lg) < 1e-5 && x.q == x.lq && x.slope == x.ls && ! snap) { x.moving = false; return; }
        x.lf = x.f; x.lg = g; x.lq = x.q; x.ls = x.slope; x.respDirty = true;
        SectionList l; Band tmp = s; tmp.shape = x.shape; tmp.q = (float) x.q;
        buildSections (l, x.shape, 2 * kPi * x.f / sr, g, effectiveQ (tmp, g, set.qLink), x.slope);
        Svf t[kMaxDigital]; const int n = toDigital (l, t);
        const bool jump = snap || n != x.n;
        for (int i = 0; i < n; ++i)
        {
            if (jump) { x.cur[i] = t[i]; x.step[i] = { 0, 0, 0, 0, 0, 0 }; }
            else
            {
                const auto& c = x.cur[i]; const double k = 1.0 / kChunk;
                x.step[i] = { (t[i].a1 - c.a1) * k, (t[i].a2 - c.a2) * k, (t[i].a3 - c.a3) * k, (t[i].m0 - c.m0) * k, (t[i].m1 - c.m1) * k, (t[i].m2 - c.m2) * k };
            }
        }
        if (n > x.n) for (auto* a : { x.st, x.soloSt }) for (int c = 0; c < 2; ++c) for (int i = x.n; i < n; ++i) a[c][i] = {};
        x.n = n; x.moving = ! jump;
    }

    static void addStep (Svf& c, const Svf& s) noexcept { c.a1 += s.a1; c.a2 += s.a2; c.a3 += s.a3; c.m0 += s.m0; c.m1 += s.m1; c.m2 += s.m2; }

    static void runBand (const Rt& x, SvfState* st, double* v, int n) noexcept
    {
        double y[kChunk]; std::copy (v, v + n, y);
        for (int k = 0; k < x.n; ++k)
        {
            Svf c = x.cur[k]; SvfState s = st[k];
            if (x.moving) for (int i = 0; i < n; ++i) { addStep (c, x.step[k]); y[i] = s.run (c, y[i]); }
            else for (int i = 0; i < n; ++i) y[i] = s.run (c, y[i]);
            st[k] = s;
        }
        if (x.mixCur == 1 && x.mixStep == 0) { std::copy (y, y + n, v); return; }
        double m = x.mixCur;
        for (int i = 0; i < n; ++i) { m += x.mixStep; v[i] += m * (y[i] - v[i]); }
    }

    // Aplica una banda a un par de señales (I/D o M/S).
    static void applyBand (const Rt& x, SvfState (*st)[kMaxDigital], double (*v)[kChunk], int numCh, int n) noexcept
    {
        if (x.mixCur == 0 && x.mixStep == 0) return;
        const bool a = x.place == Place::stereo || x.place == Place::left || x.place == Place::mid;
        const bool b = numCh > 1 && (x.place == Place::stereo || x.place == Place::right || x.place == Place::side);
        if (a) runBand (x, st[0], v[0], n);
        if (b) runBand (x, st[1], v[1], n);
    }

    static void encode (double (*v)[kChunk], int n) noexcept { for (int i = 0; i < n; ++i) { const double m = 0.5 * (v[0][i] + v[1][i]), s = 0.5 * (v[0][i] - v[1][i]); v[0][i] = m; v[1][i] = s; } }
    static void decode (double (*v)[kChunk], int n) noexcept { for (int i = 0; i < n; ++i) { const double l = v[0][i] + v[1][i], rr = v[0][i] - v[1][i]; v[0][i] = l; v[1][i] = rr; } }

    void spectralPair (int first2, double (*v)[kChunk], int numCh, int n) noexcept
    {
        for (int c = 0; c < numCh; ++c)
        {
            auto& s = firs[(size_t) (first2 + c)]; float t[kChunk];
            for (int i = 0; i < n; ++i) t[i] = (float) v[c][i];
            const auto& A = filt[(size_t) (first2 + c)][(size_t) (1 - filtIdx)]; const auto& B = filt[(size_t) (first2 + c)][(size_t) filtIdx];
            const bool same = filtSame[first2 + c];
            s.process (t, n, A, B, same);
            if (! (B.flat && (same || A.flat))) for (int i = 0; i < n; ++i) v[c][i] = t[i];
        }
    }

    void render (float* const* io, int numCh, const float* const* sc, int scCh, int off, int n) noexcept
    {
        const int nc = std::min (numCh, 2);
        double x[2][kChunk], v[2][kChunk], side[2][kChunk], d[2][kChunk];
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
            {
                float a = io[std::min (c, nc - 1)][off + i]; if (! std::isfinite (a)) a = 0;
                x[c][i] = v[c][i] = a;
                float s = scCh > 0 ? sc[std::min (c, scCh - 1)][off + i] : 0; if (! std::isfinite (s)) s = 0;
                side[c][i] = s;
                scPow[0] += s * s;
            }
        // Analizador espectral: ventana deslizante
        const int at = nWin - hopS + (chunkCount % (hopS / kChunk)) * kChunk + pos;
        for (int i = 0; i < n; ++i) { anIn[0][(size_t) (at + i)] = (float) x[0][i]; anIn[1][(size_t) (at + i)] = (float) x[1][i]; anIn[2][(size_t) (at + i)] = (float) side[0][i]; anIn[3][(size_t) (at + i)] = (float) side[1][i]; }

        detect (x, side, n);

        const int lat = getLatency();
        // Señal original con la misma latencia
        const int mask = (int) dry[0].size() - 1;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { dry[(size_t) c][(size_t) ((dryPos + i) & mask)] = (float) x[c][i]; d[c][i] = dry[(size_t) c][(size_t) ((dryPos + i - lat) & mask)]; }
        dryPos = (dryPos + n) & mask;

        bool anyMs = false;
        if (nc > 1) for (const auto& b : rt) anyMs = anyMs || (isMs (b.place) && (b.mixCur > 0 || b.mixStep > 0 || b.specActive));

        if (set.phase != Phase::linear)
        {
            spectralPair (0, v, nc, n);
            if (anyMs) { encode (v, n); spectralPair (2, v, 2, n); decode (v, n); }
            else { double z[2][kChunk] {}; if (nc > 1) spectralPair (2, z, 2, n); }
        }
        if (set.phase == Phase::zero)
        {
            for (const int g : { 0, 1 })
            {
                if (g == 1) { if (! anyMs) break; encode (v, n); }
                for (auto& b : rt) if ((nc > 1 && isMs (b.place)) == (g == 1) && (nc > 1 || b.place != Place::side)) applyBand (b, b.st, v, nc, n);
                if (g == 1) decode (v, n);
            }
        }
        else
        {
            for (int c = 0; c < nc; ++c)
                for (int i = 0; i < n; ++i)
                {
                    hop[(size_t) c][(size_t) (hopFill + i)] = (float) v[c][i];
                    v[c][i] = fOut[(size_t) c][(size_t) (hopFill + i)];
                }
            hopFill += n;
        }

        // Solo de una banda
        if ((set.soloBand != soloShown || set.soloDelta != soloKind) && gSolo <= 0)
        {
            soloShown = set.soloBand; soloKind = set.soloDelta;
            firs[4].clear(); firs[5].clear();
            if (soloShown >= 0) for (auto& a : rt[(size_t) soloShown].soloSt) for (auto& s : a) s = {};
        }
        const double tSolo = set.soloBand >= 0 && set.soloBand == soloShown && set.soloDelta == soloKind ? 1 : 0;
        double so[2][kChunk] {};
        if (soloShown >= 0)
        {
            auto& b = rt[(size_t) soloShown];
            for (int c = 0; c < 2; ++c) std::copy (d[c], d[c] + n, so[c]);
            const bool ms = nc > 1 && isMs (b.place);
            if (ms) encode (so, n);
            if (! soloKind) for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) so[c][i] = b.soloZone[c].run (b.zone, so[c][i]);
            else
            {
                double was[2][kChunk]; std::memcpy (was, so, sizeof was);
                if (b.specActive || ! soloFilt[0].flat || ! soloFilt[1].flat)
                    for (int c = 0; c < nc; ++c)
                    {
                        float t[kChunk]; for (int i = 0; i < n; ++i) t[i] = (float) so[c][i];
                        firs[(size_t) (4 + c)].process (t, n, soloFilt[1 - filtIdx], soloFilt[filtIdx], soloSame);
                        for (int i = 0; i < n; ++i) so[c][i] = t[i];
                    }
                else for (int c = 0; c < nc; ++c) { float t[kChunk]; for (int i = 0; i < n; ++i) t[i] = (float) so[c][i]; firs[(size_t) (4 + c)].process (t, n, soloFilt[0], soloFilt[0], true); }
                applyBand (b, b.soloSt, so, nc, n);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) so[c][i] -= was[c][i];
            }
            if (nc > 1)
            {
                if (b.place == Place::left || b.place == Place::mid) std::fill (so[1], so[1] + n, 0.0);
                if (b.place == Place::right || b.place == Place::side) std::fill (so[0], so[0] + n, 0.0);
            }
            if (ms) decode (so, n);
        }

        const double cg = 1 - std::exp (-1 / (0.006 * sr)), tOut = targetOut(), tByp = set.bypass ? 1 : 0, tSat = set.character != Character::clean ? 1 : 0, tDrive = std::pow (10.0, set.drive / 20);
        double tb[2]; balance (tb);
        const double lin = 1.0 / (0.012 * sr);
        const auto toward = [lin] (double a, double t) { return a < t ? std::min (t, a + lin) : std::max (t, a - lin); };
        for (int i = 0; i < n; ++i)
        {
            gOut += cg * (tOut - gOut); if (std::abs (tOut - gOut) < 1e-7) gOut = tOut;
            for (int c = 0; c < 2; ++c) { gBal[c] += cg * (tb[c] - gBal[c]); if (std::abs (tb[c] - gBal[c]) < 1e-7) gBal[c] = tb[c]; }
            drive += cg * (tDrive - drive); if (std::abs (tDrive - drive) < 1e-7) drive = tDrive;
            gByp = toward (gByp, tByp); gSolo = toward (gSolo, tSolo);
            gSat = toward (gSat, tSat); if (tSat > 0) warm = set.character == Character::warm;
            for (int c = 0; c < nc; ++c)
            {
                double y = v[c][i];
                if (gSat > 0) y += gSat * (sat.process (c, y, drive, warm) - y);
                y *= gOut * (nc > 1 ? gBal[c] : 1);
                kIn (c, d[c][i], y);
                if (gSolo > 0) y += gSolo * (so[c][i] - y);
                if (gByp > 0) y = gByp >= 1 ? d[c][i] : y + gByp * (d[c][i] - y);
                io[c][off + i] = (float) y;
                peak[c] = std::max (peak[c], (float) std::abs (y));
            }
        }
        // Avanza las rampas de los filtros
        for (auto& b : rt)
        {
            if (b.moving) for (int k = 0; k < b.n; ++k) for (int i = 0; i < n; ++i) addStep (b.cur[k], b.step[k]);
            if (b.mixStep != 0) for (int i = 0; i < n; ++i) b.mixCur += b.mixStep;
        }
    }

    void kIn (int c, double a, double b) noexcept { a = kwS[0][c].run (kw[0], a); b = kwS[1][c].run (kw[0], b); blkIn += a * a; blkOut += b * b; }

    void detect (const double (*x)[kChunk], const double (*side)[kChunk], int n) noexcept
    {
        const double cw = 1 - std::exp (-1 / (0.15 * sr));
        for (int i = 0; i < n; ++i)
        {
            wideP[0] += cw * (0.5 * (x[0][i] * x[0][i] + x[1][i] * x[1][i]) - wideP[0]);
            wideP[1] += cw * (0.5 * (side[0][i] * side[0][i] + side[1][i] * side[1][i]) - wideP[1]);
        }
        for (int b = 0; b < kBands; ++b)
        {
            const auto& s = set.bands[(size_t) b]; auto& t = rt[(size_t) b];
            if (! s.on || s.dyn != Dyn::dynamic || ! canBeDynamic (s.shape)) continue;
            const auto* src = s.external ? side : x;
            double p = t.p; const double c = t.cRms;
            const int chans = s.place == Place::stereo ? 2 : 1;
            for (int ch = 0; ch < chans; ++ch)
            {
                auto s0 = t.ds[ch][0], s1 = t.ds[ch][1];
                for (int i = 0; i < n; ++i)
                {
                    double u = s.place == Place::stereo ? src[ch][i] : s.place == Place::left ? src[0][i] : s.place == Place::right ? src[1][i]
                             : 0.5 * (src[0][i] + (s.place == Place::mid ? 1 : -1) * src[1][i]);
                    u = s0.run (t.dA, u); if (t.twoStage) u = s1.run (t.dB, u);
                    tmpP[i] = (ch == 0 ? 0 : tmpP[i]) + u * u / chans;
                }
                t.ds[ch][0] = s0; t.ds[ch][1] = s1;
            }
            for (int i = 0; i < n; ++i) p += c * (tmpP[i] - p);
            t.p = p;
        }
    }

    // Exceso sobre el umbral -> dB de movimiento, con rodilla y tope suaves.
    static double amount (double over, double range) noexcept
    {
        const double o = over > 30 ? over : 2 * std::log1p (std::exp (over / 2));
        const double a = std::abs (range), d = a * (1 - std::exp (-o / a));
        return range < 0 ? -d : d;
    }

    void endChunk (int numCh) noexcept
    {
        ++chunkCount;
        const double dt = kChunk / sr, cs = 1 - std::exp (-dt / 0.008);
        for (int b = 0; b < kBands; ++b)
        {
            const auto& s = set.bands[(size_t) b]; auto& x = rt[(size_t) b];
            // Cambios de forma o de canal: se funde a cero, se cambia y se vuelve.
            const int st = structureOf (s.shape, s.slope); const double fade = dt / 0.010;
            if ((st != x.structure || s.place != x.place) && x.mixCur <= 0)
            {
                x.structure = st; x.shape = s.shape; x.place = s.place; x.f = s.freq; x.g = s.gain * set.scale * 0.01; x.q = s.q; x.slope = s.slope; x.mix = 0; x.dyn = 0; x.lf = -1; x.n = 0;
            }
            const bool ready = st == x.structure && s.place == x.place;
            x.mix = s.on && ready ? std::min (1.0, x.mix + fade) : std::max (0.0, x.mix - fade);
            if (ready)
            {
                const auto slew = [cs] (double& v, double t, double eps) { v += cs * (t - v); if (std::abs (t - v) < eps) v = t; };
                double lf = std::log (x.f); slew (lf, std::log ((double) s.freq), 1e-6); x.f = std::abs (lf - std::log ((double) s.freq)) < 1e-9 ? s.freq : std::exp (lf);
                slew (x.g, s.gain * set.scale * 0.01, 1e-4); slew (x.q, s.q, 1e-4); slew (x.slope, s.slope, 1e-3);
            }
            if (s.on || x.mixCur > 0) { setDetector (b); dynamics (b, dt); }
            if (x.mixCur > 0 || x.mix > 0) design (b, x.dyn, false);
            else { x.mixStep = 0; x.mixCur = 0; x.moving = false; }
        }
        if (soloShown >= 0)
        {
            const auto& s = set.bands[(size_t) soloShown]; const double w = 2 * kPi * s.freq / sr;
            const bool low = s.shape == Shape::lowShelf || s.shape == Shape::lowCut, high = s.shape == Shape::highShelf || s.shape == Shape::highCut;
            rt[(size_t) soloShown].zone = plainSvf (w, low || high ? 0.707 : std::clamp ((double) s.q, 0.5, 20.0), low ? 0 : high ? 2 : 1);
        }

        if (chunkCount % (hopS / kChunk) == 0) spectralHop (numCh);
        if (set.phase != Phase::zero && hopFill >= hopF) { hopFill = 0; firHop (numCh); }

        const double k = std::exp (-dt / 3.0);
        if (blkIn / kChunk > 1e-7) { lossIn = lossIn * k + blkIn; lossOut = lossOut * k + blkOut; lossDb.store ((float) (10 * std::log10 ((lossOut + 1e-9) / (lossIn + 1e-9))), std::memory_order_relaxed); }
        blkIn = blkOut = 0;
        scPow[1] += 0.002 * (scPow[0] / kChunk - scPow[1]); scPow[0] = 0; scActive.store (scPow[1] > 1e-8, std::memory_order_relaxed);
        for (int c = 0; c < 2; ++c) { uiPeak[c].store (std::max (peak[c], uiPeak[c].load (std::memory_order_relaxed) * 0.9995f), std::memory_order_relaxed); peak[c] = 0; }
    }

    void dynamics (int b, double dt) noexcept
    {
        const auto& s = set.bands[(size_t) b]; auto& x = rt[(size_t) b];
        if (s.dyn != Dyn::dynamic || ! canBeDynamic (s.shape)) { x.dyn += (0 - x.dyn) * (1 - std::exp (-dt / 0.01)); if (std::abs (x.dyn) < 1e-4) x.dyn = 0; if (s.dyn == Dyn::off) uiDyn[(size_t) b].store ((float) x.dyn, std::memory_order_relaxed); return; }
        const double abs = toDb (2 * x.p), wide = toDb (2 * wideP[s.external ? 1 : 0]);
        const double L = s.relative ? abs - wide : abs;
        x.level = L;
        double target = 0;
        const double range = s.range * set.scale * 0.01;
        if (std::abs (range) > 0.01 && ! (s.relative && wide < -75))
        {
            target = amount (s.below ? s.threshold - L : L - s.threshold, range);
            if (s.below && range > 0) target *= std::clamp ((abs + 80) / 15, 0.0, 1.0); // no levantar el silencio
            if (s.react != React::all)
            {
                const double a = std::max (abs, -90.0), tr = std::clamp ((a - x.slowDb - 1) / 8, 0.0, 1.0);
                target *= s.react == React::attacks ? tr : 1 - tr;
            }
        }
        x.slowDb += (std::max (abs, -90.0) - x.slowDb) * (1 - std::exp (-dt / 0.05));
        const double tau = (std::abs (target) > std::abs (x.dyn) ? s.attack : s.release) * 0.001;
        x.dyn += (target - x.dyn) * (1 - std::exp (-dt / tau));
        if (std::abs (target - x.dyn) < 1e-4) x.dyn = target;
        uiDyn[(size_t) b].store ((float) x.dyn, std::memory_order_relaxed);
        uiLevel[(size_t) b].store ((float) L, std::memory_order_relaxed);
        note (x, b, L, abs);
    }

    // Nivel habitual de la banda (lo usa el botón Medir).
    void note (Rt& x, int b, double L, double abs) noexcept
    {
        if (abs > -70) x.hist[(size_t) std::clamp ((int) (L + 80), 0, 99)] += 1;
        if (++x.histTick % 128) return;
        double sum = 0; for (auto& h : x.hist) { h *= 0.99f; sum += h; }
        if (sum < 200) return;
        double acc = 0; int i = 0; while (i < 99 && (acc += x.hist[i]) < sum * 0.55) ++i;
        uiTypical[(size_t) b].store ((float) (i - 80), std::memory_order_relaxed);
    }

    //================================================================== Espectral
    void spectralHop (int numCh) noexcept
    {
        bool any = false, ext = false, in = false;
        for (int b = 0; b < kBands; ++b)
        {
            const auto& s = set.bands[(size_t) b]; auto& x = rt[(size_t) b];
            const bool act = s.isDynamic() && s.dyn == Dyn::spectral;
            if (act) { any = true; (s.external ? ext : in) = true; x.specActive = true; }
            else if (x.specActive) any = true; // termina de soltar
        }
        if (any || curvesLive)
        {
            for (int c = 0; c < 4; ++c)
            {
                if (c < 2 ? ! in : ! ext) continue;
                for (int i = 0; i < nWin; ++i) fbuf[(size_t) i] = anIn[(size_t) c][(size_t) i] * window[(size_t) i];
                fftS.forward (fbuf.data(), anRe[(size_t) c].data(), anIm[(size_t) c].data());
            }
            for (auto& c : curve) std::fill (c.begin(), c.end(), 0.0f);
            std::fill (curveSolo.begin(), curveSolo.end(), 0.0f);
            for (int b = 0; b < kBands; ++b) if (rt[(size_t) b].specActive) spectralBand (b, numCh);
            curvesLive = any;
            const int nx = 1 - filtIdx;
            for (int c = 0; c < 4; ++c)
            {
                smoothCurve (curve[(size_t) c]);
                if (set.phase != Phase::linear) { designer.design (curve[(size_t) c].data(), filt[(size_t) c][(size_t) nx]); filtSame[c] = filt[(size_t) c][0].flat && filt[(size_t) c][1].flat; }
            }
            smoothCurve (curveSolo); designer.design (curveSolo.data(), soloFilt[nx]); soloSame = soloFilt[0].flat && soloFilt[1].flat;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                {
                    const double f = 20 * std::pow (1000.0, i / 255.0), bin = f * nWin / sr; const int k = std::min ((int) bin, nBins - 2); const float t = (float) (bin - k);
                    const auto& a = curve[(size_t) c]; const auto& m = curve[(size_t) (c + 2)];
                    const float v = a[(size_t) k] + t * (a[(size_t) k + 1] - a[(size_t) k]) + (numCh > 1 ? 0.5f * (m[(size_t) k] + (curve[2 + 1 - (size_t) c][(size_t) k])) : 0);
                    uiSpectral[(size_t) c][(size_t) i].store (v, std::memory_order_relaxed);
                }
            filtIdx = nx;
        }
        else if (! filtSame[0] || ! filtSame[1] || ! filtSame[2] || ! filtSame[3]) { for (int c = 0; c < 4; ++c) { filt[(size_t) c][0].flat = filt[(size_t) c][1].flat = true; filtSame[c] = true; } }
        for (int c = 0; c < 4; ++c) { auto& s = firs[(size_t) c]; if (set.phase != Phase::linear) { s.push(); s.prepareTails (filt[(size_t) c][(size_t) (1 - filtIdx)], filt[(size_t) c][(size_t) filtIdx], filtSame[c]); } }
        if (soloShown >= 0 && soloKind) for (int c = 4; c < 6; ++c) { firs[(size_t) c].push(); firs[(size_t) c].prepareTails (soloFilt[1 - filtIdx], soloFilt[filtIdx], soloSame); }
        if (set.phase == Phase::linear)
        {
            sHist = (sHist + 1) % kHist;
            for (int c = 0; c < 4; ++c) curveHist[(size_t) c][(size_t) sHist] = curve[(size_t) c];
        }
        for (auto& x : anIn) std::memmove (x.data(), x.data() + hopS, sizeof (float) * (size_t) (nWin - hopS));
    }

    void smoothCurve (std::vector<float>& c) const noexcept
    {
        float prev = c[0];
        for (int k = 1; k + 1 < nBins; ++k) { const float v = c[(size_t) k]; c[(size_t) k] = std::clamp (0.25f * prev + 0.5f * v + 0.25f * c[(size_t) k + 1], -30.0f, 30.0f); prev = v; }
    }

    void spectralBand (int b, int numCh) noexcept
    {
        const auto& s = set.bands[(size_t) b]; auto& x = rt[(size_t) b];
        const bool active = s.isDynamic() && s.dyn == Dyn::spectral;
        const double hz = sr / nWin;
        if (x.wf != s.freq || x.wq != s.q || x.ws != s.slope || x.wshape != (int) s.shape)
        {
            x.wf = s.freq; x.wq = s.q; x.ws = s.slope; x.wshape = (int) s.shape;
            SectionList l; buildSections (l, s.shape, 2 * kPi * s.freq, 6, s.q, s.slope);
            for (int k = 0; k < nBins; ++k) x.weight[(size_t) k] = (float) std::clamp (20 * std::log10 (std::abs (analogResponse (l, 2 * kPi * std::max (1.0, k * hz)))) / 6, -1.2, 1.2);
        }
        const double range = active ? s.range * set.scale * 0.01 : 0;
        const double dt = hopS / sr, cA = 1 - std::exp (-dt / std::max (0.001, s.attack * 0.001)), cR = 1 - std::exp (-dt / (s.release * 0.001));
        const double oct = 0.5 * std::pow (1.0 / 12, s.density * 0.01), up = std::pow (2.0, oct / 2), dn = 1 / up; // de 1/2 a 1/24 de octava
        float mostMove = 0; double shown = -80, shownAbs = -120;
        const int chans = 1; // estéreo enlazado: la imagen no se mueve
        for (int ch = 0; ch < chans; ++ch)
        {
            const int o = s.external ? 2 : 0; psd[0] = 0;
            for (int k = 0; k < nBins; ++k)
            {
                const float lr = anRe[(size_t) o][(size_t) k], li = anIm[(size_t) o][(size_t) k], rr = anRe[(size_t) o + 1][(size_t) k], ri = anIm[(size_t) o + 1][(size_t) k];
                double p;
                if (numCh < 2 && ! s.external) p = lr * lr + li * li;
                else switch (s.place)
                {
                    case Place::left:  p = lr * lr + li * li; break;
                    case Place::right: p = rr * rr + ri * ri; break;
                    case Place::mid:   p = 0.25 * ((lr + rr) * (lr + rr) + (li + ri) * (li + ri)); break;
                    case Place::side:  p = 0.25 * ((lr - rr) * (lr - rr) + (li - ri) * (li - ri)); break;
                    default:           p = 0.5 * (lr * lr + li * li + rr * rr + ri * ri);
                }
                psd[(size_t) k + 1] = psd[(size_t) k] + p * psdScale;
            }
            auto& g = x.spec[ch];
            const auto lowOf = [&] (int k) { return std::max (1, std::min (k - 2, (int) std::lround (k * dn))); };
            const auto highOf = [&] (int k) { return std::min (nBins - 1, std::max (k + 2, (int) std::lround (k * up))); };
            // Nivel de cada punto y su suma acumulada en dB, para la referencia de alrededor.
            lvSum[0] = lvSum[1] = 0; lv[0] = -120;
            for (int k = 1; k < nBins; ++k)
            {
                const int lo = lowOf (k), hi = highOf (k);
                lv[(size_t) k] = toDb (psd[(size_t) hi + 1] - psd[(size_t) lo]); lvSum[(size_t) k + 1] = lvSum[(size_t) k] + lv[(size_t) k];
            }
            // Media en dB de tres cuartos de octava a cada lado, sin contar el propio punto:
            // un pitido no sube su propia referencia.
            const auto around = [&] (int k)
            {
                const int lo = lowOf (k), hi = highOf (k), l1 = std::max (1, 2 * lo - k - 2), h1 = std::min (nBins - 1, 2 * hi - k + 2);
                const int a = std::max (1, std::min (l1 - 4, (int) (k * 0.595))), z = std::min (nBins - 1, std::max (h1 + 4, (int) (k * 1.68)));
                const int n = std::max (0, l1 - a) + std::max (0, z - h1);
                return n < 1 ? lv[(size_t) k] : ((l1 > a ? lvSum[(size_t) l1] - lvSum[(size_t) a] : 0) + (z > h1 ? lvSum[(size_t) z + 1] - lvSum[(size_t) h1 + 1] : 0)) / n;
            };
            const int kc = std::clamp ((int) std::lround (s.freq / hz), 3, nBins - 4);
            shownAbs = lv[(size_t) kc]; shown = s.relative ? shownAbs - around (kc) : shownAbs;
            for (int k = 1; k < nBins; ++k)
            {
                const float w = x.weight[(size_t) k];
                double target = 0;
                if (range != 0 && std::abs (w) > 0.02f)
                {
                    const double L = lv[(size_t) k];
                    const double over = s.relative ? L - around (k) - s.threshold : L + 3 * std::log2 (std::max (0.02, k * hz / s.freq)) - s.threshold;
                    if (L > -95) target = amount (s.below ? -over : over, range);
                    if (s.below && range > 0) target *= std::clamp ((L + 85) / 15, 0.0, 1.0);
                }
                float& v = g[(size_t) k];
                v += (float) ((target - v) * (std::abs (target) > std::abs (v) ? cA : cR));
                if (std::abs (v) < 0.002f && target == 0) v = 0;
                const float y = v * w * (float) (s.on ? 1 : x.mix);
                if (std::abs (y) > std::abs (mostMove)) mostMove = y;
                const bool ms = numCh > 1 && isMs (s.place);
                if (s.place != Place::right && s.place != Place::side) curve[ms ? 2 : 0][(size_t) k] += y;
                if (s.place != Place::left && s.place != Place::mid) curve[ms ? 3 : 1][(size_t) k] += y;
                if (b == soloShown) curveSolo[(size_t) k] = y;
            }
        }
        uiDyn[(size_t) b].store (mostMove, std::memory_order_relaxed);
        uiLevel[(size_t) b].store ((float) shown, std::memory_order_relaxed);
        for (int i = 0; i < hopS / kChunk; ++i) note (x, b, shown, shownAbs);
        if (! active && mostMove == 0) x.specActive = false;
    }

    //================================================================== Fase natural / lineal
    void buildFir (bool snap) noexcept
    {
        const bool lin = set.phase == Phase::linear;
        const int ri = lin ? std::clamp (set.resolution, 0, 3) : 2, N = 2048 * r << ri, h = N / 2;
        const double w1 = 2 * kPi / N;
        histPos = (histPos + 1) % kHist;
        for (int b = 0; b < kBands; ++b) dynHist[(size_t) histPos][(size_t) b] = (float) rt[(size_t) b].dyn;
        const int back = lin ? h / hopF : 0;
        const auto& dynNow = dynHist[(size_t) ((histPos - back + 2 * kHist) % kHist)];
        bool changed = ! firValid || firN != N;
        if (firN != N) for (auto& x : rt) x.respDirty = true;
        bool ms = false;
        for (int b = 0; b < kBands; ++b)
        {
            auto& x = rt[(size_t) b]; const double dyn = canBeDynamic (x.shape) ? dynNow[(size_t) b] : 0;
            const double key = x.f * 1e3 + x.g * 7.77 + x.q * 0.913 + x.slope * 0.0777 + (int) x.shape * 1e7 + (set.qLink ? 0.123 : 0);
            const bool on = x.mix > 0;
            if (on != x.firOn || x.mix != x.firMix || (int) x.place != x.firPlace) changed = true;
            x.firOn = on; x.firMix = x.mix; x.firPlace = (int) x.place;
            if (! on) continue;
            ms = ms || isMs (x.place);
            if (key == x.firKey && std::abs (dyn - x.respDyn) < 0.003 && firN == N && x.firLin == lin) continue;
            x.firKey = key; x.respDyn = dyn; x.firLin = lin; changed = true;
            SectionList l; Band tmp; tmp.shape = x.shape; tmp.q = (float) x.q; const double g = hasGain (x.shape) ? std::clamp (x.g + dyn, -48.0, 48.0) : 0;
            buildSections (l, x.shape, 2 * kPi * x.f / sr, g, effectiveQ (tmp, g, set.qLink), x.slope);
            evaluate (l, x.respRe.data(), x.respIm.data(), h + 1, w1, lin);
        }
        const auto* cv = lin ? &curveHist : nullptr; bool curveOn = false;
        const int cIdx = (sHist - h / hopS + 4 * kHist) % kHist;
        if (cv != nullptr) for (int c = 0; c < 4; ++c) for (float v : (*cv)[(size_t) c][(size_t) cIdx]) if (v != 0) { curveOn = true; if (c > 1) ms = true; break; }
        if (curveOn || curveWas) changed = true;
        curveWas = curveOn;
        firN = N; firIdx = ri; firD = lin ? h : hopF / 2;
        firSame = ! changed && firValid;
        if (firSame) return;
        cross = ms;
        for (auto& v : resp) { std::fill (v[0].begin(), v[0].begin() + h + 1, 1.0f); std::fill (v[1].begin(), v[1].begin() + h + 1, 0.0f); }
        for (int b = 0; b < kBands; ++b)
        {
            const auto& x = rt[(size_t) b]; if (x.mix <= 0) continue;
            const int base = isMs (x.place) ? 2 : 0; const float m = (float) x.mix;
            for (int c = 0; c < 2; ++c)
            {
                if ((c == 0 && (x.place == Place::right || x.place == Place::side)) || (c == 1 && (x.place == Place::left || x.place == Place::mid))) continue;
                float *a = resp[(size_t) (base + c)][0].data(), *e = resp[(size_t) (base + c)][1].data(); const float *p = x.respRe.data(), *q = x.respIm.data();
                for (int k = 0; k <= h; ++k)
                {
                    const float u = 1 + m * (p[k] - 1), t = m * q[k], A = a[k], E = e[k];
                    a[k] = A * u - E * t; e[k] = A * t + E * u;
                }
            }
        }
        if (curveOn)
            for (int c = 0; c < 4; ++c)
            {
                const auto& v = (*cv)[(size_t) c][(size_t) cIdx]; const double k2 = (double) nWin / N; float* a = resp[(size_t) c][0].data();
                for (int k = 0; k <= h; ++k)
                {
                    const double p = k * k2; const int i = std::min ((int) p, nBins - 2); const float t = (float) (p - i), d = v[(size_t) i] + t * (v[(size_t) i + 1] - v[(size_t) i]);
                    if (d != 0) a[k] *= std::exp (0.11512925f * d);
                }
            }
        const int nx = 1 - hIdx;
        // LL, LR, RL, RR
        for (int j = 0; j < 4; ++j)
        {
            const int out = j >> 1, in = j & 1;
            if (out != in && ! cross) continue;
            const float *gr = resp[(size_t) in][0].data(), *gi = resp[(size_t) in][1].data();
            for (int k = 0; k <= h; ++k)
            {
                float a = gr[k], b = gi[k];
                if (cross)
                {
                    const float mr = resp[2][0][(size_t) k], mi = resp[2][1][(size_t) k], sr2 = resp[3][0][(size_t) k], si = resp[3][1][(size_t) k];
                    const float cr = 0.5f * (out == in ? mr + sr2 : mr - sr2), ci = 0.5f * (out == in ? mi + si : mi - si), a0 = a;
                    a = a0 * cr - b * ci; b = a0 * ci + b * cr;
                }
                wr[(size_t) k] = a; wi[(size_t) k] = b;
            }
            wi[0] = 0; wi[(size_t) h] = 0;
            fftN[ri].inverse (wr.data(), wi.data(), work.data());
            // Se centra (o se adelanta lo justo en fase natural) y se recorta con suavidad.
            const int D = firD, fa = lin ? N / 4 : D, fb = N / 4;
            for (int i = 0; i < N; ++i)
            {
                float v = work[(size_t) ((i - D + N) & (N - 1))];
                if (i < fa) v *= 0.5f - 0.5f * std::cos ((float) kPi * ((float) i + 0.5f) / (float) fa);
                if (i >= N - fb) v *= 0.5f - 0.5f * std::cos ((float) kPi * ((float) (N - i) - 0.5f) / (float) fb);
                work2[(size_t) i] = v;
            }
            std::fill (work2.begin() + N, work2.begin() + 2 * N, 0.0f);
            fftM[ri].forward (work2.data(), H[(size_t) nx][(size_t) j][0].data(), H[(size_t) nx][(size_t) j][1].data());
        }
        hCross[nx] = cross; hIdx = nx;
        if (snap || ! firValid) { H[(size_t) (1 - nx)] = H[(size_t) nx]; hCross[1 - nx] = cross; firSame = true; }
        firValid = true;
    }

    static void evaluate (const SectionList& l, float* re, float* im, int n, double w1, bool magnitude) noexcept
    {
        std::fill (re, re + n, 1.0f); std::fill (im, im + n, 0.0f);
        for (int i = 0; i < l.n; ++i)
        {
            const auto& s = l.s[i];
            for (int k = 0; k < n; ++k)
            {
                const double w = k * w1, w2 = w * w;
                const double a = s.first ? s.n0 : s.n0 - s.n2 * w2, b = s.n1 * w, c = s.first ? s.d0 : s.d0 - w2, d = s.first ? w : s.d1 * w, m = 1 / (c * c + d * d + 1e-300);
                if (magnitude) re[k] *= (float) ((a * a + b * b) * m);
                else
                {
                    const float x = (float) ((a * c + b * d) * m), y = (float) ((b * c - a * d) * m), u = re[k], v = im[k];
                    re[k] = u * x - v * y; im[k] = u * y + v * x;
                }
            }
        }
        if (magnitude) for (int k = 0; k < n; ++k) re[k] = std::sqrt (re[k]);
    }

    void firHop (int numCh) noexcept
    {
        const int nc = std::min (numCh, 2);
        buildFir (false);
        const int M = 2 * firN;
        for (int c = 0; c < nc; ++c)
        {
            auto& x = inRing[(size_t) c]; const int total = (int) x.size();
            std::memmove (x.data(), x.data() + hopF, sizeof (float) * (size_t) (total - hopF));
            std::memcpy (x.data() + total - hopF, hop[(size_t) c].data(), sizeof (float) * (size_t) hopF);
            fftM[firIdx].forward (x.data() + total - M, Xf[(size_t) c][0].data(), Xf[(size_t) c][1].data());
        }
        const auto conv = [&] (int idx, int out, float* dst)
        {
            std::fill (wr.begin(), wr.begin() + firN + 1, 0.0f); std::fill (wi.begin(), wi.begin() + firN + 1, 0.0f);
            for (int in = 0; in < nc; ++in)
            {
                if (in != out && ! hCross[idx]) continue;
                const auto& h = H[(size_t) idx][(size_t) (out * 2 + in)]; const float *a = Xf[(size_t) in][0].data(), *b = Xf[(size_t) in][1].data(), *c = h[0].data(), *d = h[1].data();
                float *yr = wr.data(), *yi = wi.data();
                for (int k = 0; k <= firN; ++k) { yr[k] += a[k] * c[k] - b[k] * d[k]; yi[k] += a[k] * d[k] + b[k] * c[k]; }
            }
            fftM[firIdx].inverse (wr.data(), wi.data(), work.data());
            std::memcpy (dst, work.data() + M - hopF, sizeof (float) * (size_t) hopF);
        };
        for (int c = 0; c < nc; ++c)
        {
            conv (hIdx, c, fOut[(size_t) c].data());
            if (! firSame)
            {
                conv (1 - hIdx, c, work2.data());
                for (int i = 0; i < hopF; ++i) { const float t = (float) (i + 1) / (float) hopF; auto& y = fOut[(size_t) c][(size_t) i]; y = work2[(size_t) i] + t * (y - work2[(size_t) i]); }
            }
        }
    }

    //==================================================================
    struct FirRt : Rt { double firKey = -1, firMix = -1; int firPlace = -1; bool firOn = false, firLin = false; };
    static constexpr int kHist = 40;

    double sr = 48000; int r = 1, hopS = 256, hopF = 512, nWin = 2048, nBins = 1025, maxN = 16384;
    Settings set;
    std::array<FirRt, kBands> rt;
    bool first = true, autoValid = false, warm = false; int pos = 0; long chunkCount = 0;
    double autoDb = 0, gOut = 1, gBal[2] = { 1, 1 }, gByp = 0, gSolo = 0, gSat = 0, drive = 1, wideP[2] {}, tmpP[kChunk] {}, scPow[2] {};
    int soloShown = -1; bool soloKind = false;
    float peak[2] {};
    Svf kw[1]; SvfState kwS[2][2]; double blkIn = 0, blkOut = 0, lossIn = 0, lossOut = 0;
    Saturator sat;
    // Espectral
    RealFft fftS; std::vector<float> window, fbuf; std::vector<double> psd, lv, lvSum; double psdScale = 1;
    std::array<std::vector<float>, 4> anIn, anRe, anIm, curve; std::vector<float> curveSolo;
    MinPhaseDesigner designer; std::array<FirStream, 6> firs; std::array<std::array<FirFilter, 2>, 4> filt; FirFilter soloFilt[2]; bool filtSame[4] = { true, true, true, true }, soloSame = true, curvesLive = false; int filtIdx = 0;
    std::array<std::array<std::vector<float>, kHist>, 4> curveHist; int sHist = 0;
    // FIR
    RealFft fftN[4], fftM[4];
    std::array<std::vector<float>, 2> inRing, fOut, hop, dry; std::vector<float> work, work2, wr, wi;
    std::array<std::array<std::array<std::vector<float>, 2>, 4>, 2> H; std::array<std::array<std::vector<float>, 2>, 2> Xf; std::array<std::array<std::vector<float>, 2>, 4> resp;
    std::array<std::array<float, kBands>, kHist> dynHist {};
    int firN = 0, firIdx = 0, firD = 0, hIdx = 0, hopFill = 0, histPos = 0, dryPos = 0; bool firValid = false, firSame = true, cross = false, hCross[2] {}, curveWas = false;
};
} // namespace matiz
