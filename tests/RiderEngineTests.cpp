// Pruebas del motor sin JUCE: g++ -std=c++17 -I../Source tests/RiderEngineTests.cpp
#include "dsp/RiderEngine.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace autofader;

static int failures = 0;

static void check (bool cond, const char* what, double value)
{
    std::printf ("%s %-55s %.3f\n", cond ? "OK  " : "FAIL", what, value);
    if (! cond) ++failures;
}

static double rmsDb (const std::vector<float>& x, size_t from)
{
    double s = 0.0;
    for (size_t i = from; i < x.size(); ++i) s += double (x[i]) * x[i];
    return 10.0 * std::log10 (s / double (x.size() - from) + 1e-20);
}

// Seno con RMS dado en dBFS.
static std::vector<float> sine (double rms, double seconds, double fs = 48000.0)
{
    const double amp = std::pow (10.0, rms / 20.0) * std::sqrt (2.0);
    std::vector<float> v (size_t (seconds * fs));
    for (size_t i = 0; i < v.size(); ++i) v[i] = float (amp * std::sin (2.0 * M_PI * 220.0 * double (i) / fs));
    return v;
}

static void run (RiderEngine& e, std::vector<float>& x, int block = 256)
{
    for (size_t i = 0; i < x.size(); i += block)
    {
        float* ch[1] = { x.data() + i };
        e.process (ch, 1, int (std::min<size_t> (block, x.size() - i)));
    }
}

int main()
{
    RiderSettings s; // target -18, rango ±6, Slow

    {   // Una voz 4 dB por debajo del objetivo sube hasta el objetivo.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = sine (-22.0, 6.0); run (e, x);
        check (std::abs (e.getGainDb() - 4.0f) < 0.3f, "voz -22 dB -> fader ~ +4 dB", e.getGainDb());
        check (std::abs (rmsDb (x, x.size() / 2) + 18.0) < 0.3, "salida ~ -18 dB RMS", rmsDb (x, x.size() / 2));
    }
    {   // Una voz muy baja no pasa del límite del Range.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = sine (-35.0, 6.0); run (e, x);
        check (std::abs (e.getGainDb() - 6.0f) < 0.05f, "voz -35 dB -> fader limitado a +6 dB", e.getGainDb());
    }
    {   // Una voz fuerte baja, limitada por rangeDown.
        RiderEngine e; e.prepare (48000); s.rangeDownDb = 3.0f; e.setSettings (s);
        auto x = sine (-10.0, 6.0); run (e, x);
        check (std::abs (e.getGainDb() + 3.0f) < 0.05f, "voz -10 dB, rango -3 -> fader -3 dB", e.getGainDb());
        s.rangeDownDb = 6.0f;
    }
    {   // En silencio el fader se congela, no sube el ruido.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = sine (-21.0, 4.0); run (e, x);
        const float before = e.getGainDb();
        auto noise = sine (-70.0, 4.0); run (e, noise);
        check (std::abs (e.getGainDb() - before) < 0.1f, "silencio -> el fader no se mueve", e.getGainDb() - before);
    }
    {   // Transparencia: la ganancia cambia muy despacio entre muestras.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = sine (-30.0, 0.5);
        auto y = sine (-10.0, 0.5);
        x.insert (x.end(), y.begin(), y.end());
        double maxStep = 0.0, prev = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            float* ch[1] = { x.data() + i };
            e.process (ch, 1, 1);
            maxStep = std::max (maxStep, std::abs (e.getGainDb() - prev));
            prev = e.getGainDb();
        }
        check (maxStep < 0.01, "salto de +20 dB: cambio max por muestra < 0.01 dB", maxStep);
    }
    {   // Fast reacciona antes que Slow.
        auto timeTo = [&] (Speed sp)
        {
            RiderEngine e; e.prepare (48000); s.speed = sp; e.setSettings (s);
            auto x = sine (-22.0, 5.0);
            for (size_t i = 0; i < x.size(); i += 48)
            {
                float* ch[1] = { x.data() + i }; e.process (ch, 1, 48);
                if (e.getGainDb() > 3.0f) return double (i) / 48000.0;
            }
            return 99.0;
        };
        const double fast = timeTo (Speed::Fast), slow = timeTo (Speed::Slow);
        check (fast < slow && fast < 1.0, "Fast llega a +3 dB antes que Slow (s)", fast);
        s.speed = Speed::Slow;
    }

    std::printf ("\n%s (%d fallos)\n", failures == 0 ? "TODO OK" : "HAY FALLOS", failures);
    return failures == 0 ? 0 : 1;
}
