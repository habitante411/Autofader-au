#pragma once
// Motor en tiempo real (sin JUCE, sin reservar memoria en process). Baja cada
// pico analizado con una ganancia fija, como un fader: dentro del pico no sigue
// el nivel ni filtra. Antes de aplicar cada pico comprueba que lo que suena es
// lo que se analizó; si no coincide, no lo toca.

#include "Align.h"
#include <array>
#include <atomic>
#include <memory>

namespace cresta
{
struct Plan
{
    Envelope env;
    std::vector<Peak> peaks;
    float referenceDb = -18.0f;
    bool placed = true;        // false: analizado desde un archivo, aún sin sitio en la línea de tiempo
};

struct EngineSettings
{
    float amount = 1.0f;       // escala de la reducción recomendada
    float fadeMs = 20.0f;
    float outputDb = 0.0f;
    bool  listenRemoved = false;
    bool  bypassed = false;
};

class PeakEngine
{
public:
    static constexpr int lookaheadMs = 250, tolerance = 50, historyMs = 100;
    static constexpr std::int64_t captureLimitMs = 90 * 60000;

    ~PeakEngine()
    {
        delete pending.exchange (nullptr);
        delete retired.exchange (nullptr);
        delete active;
    }

    void prepare (double sampleRate, int numChannels)
    {
        fs = std::max (1, (int) std::lround (sampleRate));
        channels = std::max (1, numChannels);
        latency = (int) ((std::int64_t) fs * lookaheadMs / 1000);
        size = latency + 1;
        delay.assign ((size_t) size * (size_t) channels, 0.0f);
        frames.assign (ringSize, {});
        write = 0; counter = 0; framesMade = 0; frameRead = 0;
        cur = {}; curOpen = false; havePosition = false; expected = 0;
        gainDb = 0.0f; gainLin = goalLin = 1.0f; gainStep = 0.0f; gainLeft = 0;
        smoothAmount = -1.0f; outGain = -1.0f; mix = -1.0f; remMix = -1.0f;
        resetDecisions();
    }

    int getLatencySamples() const noexcept { return latency; }

    // --- Hilo de la interfaz ---
    void publish (std::unique_ptr<Plan> p)
    {
        collect();
        delete pending.exchange (p.release());
    }
    void collect() { delete retired.exchange (nullptr); }

    void startCapture()
    {
        capturing.store (false);
        while (writing.load()) {}
        captureHeard.store (false);
        captureMin.store (captureLimitMs); captureMax.store (-1);
        capPos.assign ((size_t) captureLimitMs, 0); capNeg.assign ((size_t) captureLimitMs, 0);
        capturing.store (true);
    }
    // Espera a que termine el bloque en curso (menos de un milisegundo).
    Envelope finishCapture()
    {
        capturing.store (false);
        while (writing.load()) {}
        Envelope e;
        const auto a = captureMin.load(), b = captureMax.load();
        if (b >= a && b >= 0)
        {
            e.startMs = a;
            e.pos.assign (capPos.begin() + a, capPos.begin() + b + 1);
            e.neg.assign (capNeg.begin() + a, capNeg.begin() + b + 1);
            e.combine();
        }
        std::vector<std::uint8_t>().swap (capPos); std::vector<std::uint8_t>().swap (capNeg);
        return e;
    }
    void cancelCapture() { (void) finishCapture(); }
    bool isCapturing() const noexcept { return capturing.load(); }
    bool hasCaptured() const noexcept { return captureHeard.load(); }
    std::int64_t capturedFrom() const noexcept { return captureMin.load(); }
    std::int64_t capturedTo() const noexcept { return captureMax.load(); }

    // --- Hilo de audio --- position: muestra de la línea de tiempo, o < 0 si está parado.
    void process (float* const* io, int numCh, int n, std::int64_t position, const EngineSettings& s) noexcept
    {
        writing.store (true);
        adoptPlan();
        const bool capt = capturing.load();

        if (position < 0) havePosition = false;
        else if (! havePosition || std::abs (position - expected) > 32)
        {
            closeFrame (capt);
            if (! havePosition || std::abs (position - expected) > fs / 100) ++pass;
            havePosition = true; expected = position;
        }
        if (! havePosition && curOpen && cur.ms >= 0) closeFrame (capt);

        const float outTarget = std::pow (10.0f, s.outputDb * 0.05f);
        const float mixTarget = s.bypassed ? 0.0f : 1.0f, remTarget = s.listenRemoved ? 1.0f : 0.0f;
        if (outGain < 0.0f) { outGain = outTarget; mix = mixTarget; remMix = remTarget; smoothAmount = s.amount; }
        const float k = 1.0f - std::exp (-1.0f / (0.01f * (float) fs));
        settings = s;
        const int chs = std::min (numCh, channels);
        float blockMin = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            // Envolvente de entrada, un cuadro por milisegundo de la línea de tiempo.
            if (! curOpen) openFrame();
            for (int c = 0; c < chs; ++c) { cur.hi = std::max (cur.hi, io[c][i]); cur.lo = std::min (cur.lo, io[c][i]); }
            if (havePosition) ++expected;

            // Lectura retrasada y ganancia.
            if (counter >= latency)
            {
                const std::int64_t rd = counter - latency;
                while (frameRead < framesMade && frames[(size_t) (frameRead & ringMask)].begin <= rd)
                {
                    smoothAmount += (settings.amount - smoothAmount) * 0.05f;
                    nextGain (frames[(size_t) (frameRead & ringMask)]);
                    ++frameRead;
                }
            }
            if (gainLeft > 0) { gainLin += gainStep; if (--gainLeft == 0) gainLin = goalLin; }
            outGain += (outTarget - outGain) * k;
            mix     += (mixTarget - mix) * k;
            remMix  += (remTarget - remMix) * k;

            const float g = (1.0f + mix * (gainLin - 1.0f));
            // Normal: x·g·salida. Escuchar lo que quita: x·(1−g).
            const float wet = g * (1.0f + mix * (outGain - 1.0f));
            const float total = wet + remMix * ((1.0f - g) - wet);
            const int rdIdx = write + 1 == size ? 0 : write + 1;
            for (int c = 0; c < chs; ++c)
            {
                float* d = delay.data() + (size_t) c * (size_t) size;
                d[write] = io[c][i];
                io[c][i] = d[rdIdx] * total;
            }
            write = rdIdx;
            ++counter;
            blockMin = std::min (blockMin, gainDb);

            if (--frameLeft <= 0) closeFrame (capt);
        }
        reductionNow.store (s.bypassed ? 0.0f : -blockMin);
        writing.store (false);
    }

    // Lo último que ha sonado seguido (hasta maxMs), para reconocer la toma.
    std::vector<Live> recent (int maxMs) const
    {
        const auto end = heardCount.load(); std::vector<Live> out;
        for (auto i = end - 1; i >= 0 && i > end - heardSize + 64 && (int) out.size() < maxMs; --i)
        {
            const auto v = heard[(size_t) (i % heardSize)].load(); const Live l { v >> 8, (std::uint8_t) (v & 255) };
            if (v < 0 || (! out.empty() && l.ms != out.back().ms - 1)) break;
            out.push_back (l);
        }
        std::reverse (out.begin(), out.end()); return out;
    }

    float getReductionDb() const noexcept { return reductionNow.load(); }
    std::int64_t getPlayMs() const noexcept { return playMs.load(); }
    int getMatched() const noexcept { return matched.load(); }
    int getMismatched() const noexcept { return mismatched.load(); }

private:
    struct Frame { std::int64_t ms = -1, begin = 0; float hi = 0.0f, lo = 0.0f; std::uint8_t q = 0; std::uint32_t pass = 0; };
    static constexpr int ringSize = 2048, ringMask = ringSize - 1;

    void adoptPlan() noexcept
    {
        if (pending.load() == nullptr || retired.load() != nullptr) return;
        if (auto* p = pending.exchange (nullptr))
        {
            auto* old = active;
            active = p;
            resetDecisions(); matched.store (0); mismatched.store (0);
            retired.store (old);
        }
    }

    void openFrame() noexcept
    {
        cur = {};
        cur.begin = counter; cur.pass = pass;
        if (havePosition)
        {
            cur.ms = expected * 1000 / fs;
            const std::int64_t nextStart = ((cur.ms + 1) * fs + 999) / 1000;
            frameLeft = (int) std::max<std::int64_t> (1, nextStart - expected);
        }
        else frameLeft = std::max (1, fs / 1000);
        curOpen = true;
    }

    void closeFrame (bool capt) noexcept
    {
        if (! curOpen) return;
        curOpen = false;
        if (cur.begin == counter) return;
        const auto up = quantise (cur.hi), down = quantise (-cur.lo);
        cur.q = std::max (up, down);
        frames[(size_t) (framesMade++ & ringMask)] = cur;
        { const auto i = heardCount.load(); heard[(size_t) (i % heardSize)].store (cur.ms < 0 ? -1 : (cur.ms << 8) | cur.q); heardCount.store (i + 1); }
        if (capt && cur.ms >= 0 && cur.ms < captureLimitMs)
        {
            capPos[(size_t) cur.ms] = up; capNeg[(size_t) cur.ms] = down;
            captureMin.store (std::min (captureMin.load(), cur.ms));
            captureMax.store (std::max (captureMax.load(), cur.ms));
            captureHeard.store (true);
        }
    }

    void resetDecisions() noexcept { for (auto& d : decisions) d.index = -1; }

    void nextGain (const Frame& f) noexcept
    {
        if (f.ms >= 0) playMs.store (f.ms);
        float db = 0.0f;
        if (active != nullptr && active->placed && ! active->peaks.empty() && f.ms >= 0 && ! capturing.load())
        {
            if (f.pass != seenPass) { resetDecisions(); seenPass = f.pass; matched.store (0); mismatched.store (0); } // cada reproducción se juzga sola
            db = -planGain (f);
        }
        gainDb = db;
        goalLin = std::pow (10.0f, db * 0.05f);
        gainLeft = std::max (1, fs / 1000);
        gainStep = (goalLin - gainLin) / (float) gainLeft;
    }

    float planGain (const Frame& f) noexcept
    {
        const auto& pk = active->peaks;
        // Primer pico que todavía no ha terminado (con su fundido) en este instante.
        const std::int64_t margin = (std::int64_t) (maxFadeFactor * settings.fadeMs) + tolerance;
        const auto it = std::partition_point (pk.begin(), pk.end(),
                                              [&] (const Peak& k) { return k.end + margin < f.ms; });
        float g = 0.0f;
        for (auto i = it; i != pk.end() && f.ms >= i->start - margin; ++i)
        {
            const int idx = (int) (i - pk.begin());
            int shift;
            if (! i->active || ! decisionFor (idx, f, shift)) continue;
            g = std::max (g, peakGain (*i, f.ms - shift, smoothAmount, settings.fadeMs));
        }
        return g;
    }

    bool decisionFor (int idx, const Frame& f, int& shift) noexcept
    {
        // Como mucho hay tres picos vecinos activos a la vez.
        auto& d = decisions[(size_t) idx % decisions.size()];
        if (d.index != idx || d.pass != seenPass)
        {
            d.index = idx; d.pass = seenPass;
            d.ok = verify (f, d.shift);
            (d.ok ? matched : mismatched).fetch_add (1);
        }
        shift = d.shift;
        return d.ok;
    }

    // Compara lo que está sonando con lo analizado alrededor de este punto.
    bool verify (const Frame& f, int& shift) noexcept
    {
        shift = 0;
        const auto& env = active->env;
        const float low = std::max (floorDb, active->referenceDb - 25.0f);
        const std::int64_t first = std::max<std::int64_t> ({ 0, frameRead - historyMs, framesMade - ringSize + 1 });
        int count = 0;
        for (auto i = first; i < framesMade; ++i)
        {
            const auto& r = frames[(size_t) (i & ringMask)];
            if (r.pass != f.pass || r.ms < 0) continue;
            live[(size_t) count] = { r.ms, std::max (low, toDb (r.q)) };
            if (++count >= (int) live.size()) break;
        }
        if (count < 30) return true;    // se ha empezado a reproducir aquí mismo: sin datos para dudar

        auto error = [&] (int d, int step)
        {
            float e = 0.0f; int m = 0;
            for (int i = 0; i < count; i += step)
            { e += std::abs (live[(size_t) i].db - std::max (low, toDb (env.at (live[(size_t) i].ms - d)))); ++m; }
            return e / (float) m;
        };
        float best = error (0, 1);
        if (best < 0.75f) return true;
        for (int d = -tolerance; d <= tolerance; ++d)
            if (const float e = error (d, 2); e < best - 0.05f) { best = e; shift = d; }
        return best < 3.0f;
    }

    struct Level { std::int64_t ms; float db; };
    struct Decision { int index = -1; std::uint32_t pass = 0; bool ok = false; int shift = 0; };

    int fs = 48000, channels = 1, latency = 0, size = 1, write = 0;
    std::vector<float> delay;
    std::vector<Frame> frames;
    std::array<Level, 512> live {};
    static constexpr int heardSize = 16384;
    std::array<std::atomic<std::int64_t>, heardSize> heard {};
    std::atomic<std::int64_t> heardCount { 0 };
    std::array<Decision, 16> decisions {};
    std::int64_t counter = 0, framesMade = 0, frameRead = 0, expected = 0;
    Frame cur; bool curOpen = false, havePosition = false; int frameLeft = 0;
    std::uint32_t pass = 1, seenPass = 0;
    float gainDb = 0.0f, gainLin = 1.0f, goalLin = 1.0f, gainStep = 0.0f; int gainLeft = 0;
    float smoothAmount = -1.0f, outGain = -1.0f, mix = -1.0f, remMix = -1.0f;
    EngineSettings settings;

    Plan* active = nullptr;
    std::atomic<Plan*> pending { nullptr }, retired { nullptr };
    std::atomic<bool> capturing { false }, captureHeard { false }, writing { false };
    std::atomic<std::int64_t> captureMin { 0 }, captureMax { -1 }, playMs { -1 };
    std::vector<std::uint8_t> capPos, capNeg;
    std::atomic<float> reductionNow { 0.0f };
    std::atomic<int> matched { 0 }, mismatched { 0 };
};
} // namespace cresta
