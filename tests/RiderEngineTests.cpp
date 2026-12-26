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
static std::vector<float> sine (double rms, double seconds, double freq = 1000.0, double fs = 48000.0)
{
    const double amp = std::pow (10.0, rms / 20.0) * std::sqrt (2.0);
    std::vector<float> v (size_t (seconds * fs));
    for (size_t i = 0; i < v.size(); ++i) v[i] = float (amp * std::sin (2.0 * M_PI * freq * double (i) / fs));
    return v;
}

// Señal "tipo voz": sílabas de 250 ms con huecos de 60 ms (solo ruido) sobre un
// ruido de fondo estable (tono de 3 kHz) a noiseDb. RMS de las sílabas = rms.
static std::vector<float> voice (double rms, double seconds, double noiseDb = -90.0, double fs = 48000.0)
{
    const double amp = std::pow (10.0, rms / 20.0) * std::sqrt (2.0);
    const double namp = std::pow (10.0, noiseDb / 20.0) * std::sqrt (2.0);
    std::vector<float> v (size_t (seconds * fs));
    for (size_t i = 0; i < v.size(); ++i)
    {
        const double t = double (i) / fs;
        const bool on = std::fmod (t, 0.31) < 0.25;
        v[i] = float ((on ? amp * std::sin (2.0 * M_PI * 1000.0 * t) : 0.0) + namp * std::sin (2.0 * M_PI * 3000.0 * t));
    }
    return v;
}

static void append (std::vector<float>& a, const std::vector<float>& b) { a.insert (a.end(), b.begin(), b.end()); }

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
    s.studio = false; s.peakGuard = PeakGuard::Off; s.detection = Detection::Rms; s.autoGain = false; // las pruebas de nivel miden solo el fader

    {   // Una voz 4 dB por debajo del objetivo sube hasta el objetivo.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = voice (-22.0, 6.0); run (e, x);
        check (std::abs (e.getGainDb() - 4.0f) < 0.3f, "voz -22 dB -> fader ~ +4 dB", e.getGainDb());
        auto y = sine (-22.0, 0.5); { float* ch[1] = { y.data() }; RiderEngine copy = e; copy.process (ch, 1, int (y.size())); }
        check (std::abs (rmsDb (y, 0) + 18.0) < 0.3, "salida ~ -18 dB RMS", rmsDb (y, 0));
    }
    {   // Una voz muy baja no pasa del límite del Range.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = voice (-35.0, 6.0); run (e, x);
        check (std::abs (e.getGainDb() - 6.0f) < 0.05f, "voz -35 dB -> fader limitado a +6 dB", e.getGainDb());
    }
    {   // Una voz fuerte baja, limitada por rangeDown.
        RiderEngine e; e.prepare (48000); s.rangeDownDb = 3.0f; e.setSettings (s);
        auto x = voice (-10.0, 6.0); run (e, x);
        check (std::abs (e.getGainDb() + 3.0f) < 0.05f, "voz -10 dB, rango -3 -> fader -3 dB", e.getGainDb());
        s.rangeDownDb = 6.0f;
    }
    {   // En silencio el fader no sube el ruido (con la voz fuerte se queda donde estaba).
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = voice (-15.0, 4.0); run (e, x);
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
            auto x = voice (-22.0, 5.0);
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

    {   // Retumbe grave (40 Hz) fuerte no se toma por voz: el fader no se mueve.
        RiderEngine e; e.prepare (48000); s.vocalThreshDb = -45.0f; e.setSettings (s);
        auto x = sine (-30.0, 3.0, 40.0); run (e, x);
        check (std::abs (e.getGainDb()) < 0.01f && ! e.isVoiced(), "retumbe 40 Hz a -30 dB (umbral -45) -> fader quieto", e.getGainDb());
        s.vocalThreshDb = -50.0f;
    }
    {   // Respiraciones/sangrado por debajo del umbral no mueven el fader.
        RiderEngine e; e.prepare (48000); s.vocalThreshDb = -40.0f; e.setSettings (s);
        auto x = sine (-48.0, 3.0, 1000.0); run (e, x);
        check (std::abs (e.getGainDb()) < 0.01f, "ruido a -48 dB (umbral -40) -> fader quieto", e.getGainDb());
        s.vocalThreshDb = -50.0f;
    }
    {   // Huecos cortos entre sílabas (80 ms) no cierran la puerta.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        std::vector<float> x;
        for (int k = 0; k < 10; ++k) { append (x, sine (-22.0, 0.25)); append (x, sine (-90.0, 0.08)); }
        bool everClosed = false, opened = false;
        for (size_t i = 0; i < x.size(); i += 48)
        {
            float* ch[1] = { x.data() + i }; e.process (ch, 1, 48);
            if (e.isVoiced()) opened = true; else if (opened) everClosed = true;
        }
        check (opened && ! everClosed, "huecos de 80 ms entre silabas -> la voz sigue detectada", everClosed ? 1.0 : 0.0);
    }
    {   // Al volver a cantar tras un silencio, el fader no salta.
        RiderEngine e; e.prepare (48000); e.setSettings (s);
        auto x = voice (-14.0, 5.0); run (e, x);
        const float before = e.getGainDb();
        auto gap = sine (-90.0, 2.0); run (e, gap);
        auto again = voice (-14.0, 0.3); run (e, again);
        check (std::abs (e.getGainDb() - before) < 0.3f, "voz -> 2 s silencio -> voz: el fader no salta (dB)", e.getGainDb() - before);
    }

    {   // Silencio con ruido residual por ENCIMA del umbral Vocal: el fader no sube.
        RiderEngine e; e.prepare (48000); s.vocalThreshDb = -50.0f; e.setSettings (s);
        auto x = voice (-24.0, 6.0, -40.0); run (e, x);
        const float before = e.getGainDb();
        auto rest = sine (-40.0, 5.0, 3000.0);
        // continuar la fase del tono de ruido no importa para el detector
        run (e, rest);
        check (e.getGainDb() - before < 0.3f, "silencio con ruido a -40 dB (umbral -50): no sube", e.getGainDb() - before);
        check (! e.isVoiced(), "  ...y la voz se da por terminada", e.isVoiced() ? 1.0 : 0.0);
        s.vocalThreshDb = -45.0f;
    }
    {   // Read: el fader sigue la automatización, no el análisis.
        RiderEngine e; e.prepare (48000); s.readMode = true; s.externalGainDb = -4.5f; e.setSettings (s);
        auto x = voice (-35.0, 1.0); run (e, x);
        check (std::abs (e.getGainDb() + 4.5f) < 0.01f, "Read: fader = automatizacion (-4.5 dB)", e.getGainDb());
        s.readMode = false;
    }

    {   // Control de picos con anticipación: una explosiva 16 dB por encima de la
        // voz sale bastante más baja que sin control, y el resto no cambia.
        auto peakOut = [&] (bool studio, PeakGuard pg)
        {
            RiderSettings t = s; t.studio = studio; t.peakGuard = pg; t.targetDb = -20.0f;
            RiderEngine e; e.prepare (48000); e.setSettings (t);
            auto x = voice (-20.0, 3.0);
            auto burst = sine (-4.0, 0.02, 150.0);
            std::copy (burst.begin(), burst.end(), x.begin() + 2 * 48000);
            run (e, x);
            float pk = 0.0f;
            for (size_t i = size_t (1.9 * 48000); i < size_t (2.2 * 48000); ++i) pk = std::max (pk, std::abs (x[i]));
            return 20.0 * std::log10 (pk);
        };
        const double off = peakOut (false, PeakGuard::Off), soft = peakOut (true, PeakGuard::Soft);
        check (off - soft > 4.0, "explosiva: Studio + picos Suave la baja > 4 dB", off - soft);
    }

    {   // Voz muy por debajo del Target: sin Gain el rider se clava en el tope;
        // con LEARN + Gain el rider trabaja alrededor de 0 dB.
        RiderEngine e; e.prepare (48000); RiderSettings t = s; t.targetDb = -12.0f; e.setSettings (t);
        auto x = voice (-29.0, 4.0); run (e, x);
        check (e.getGainDb() > 5.9f, "voz -29, Target -12, sin Gain: rider en el tope", e.getGainDb());

        RiderEngine l; l.prepare (48000); l.setSettings (t); l.startLearning();
        auto y = voice (-29.0, 4.0); run (l, y); l.stopLearning();
        const double learned = l.getLearnedLevelDb();
        check (std::abs (learned + 29.0) < 0.5, "LEARN mide la voz (~ -29 dB)", learned);
        t.gainOffsetDb = float (t.targetDb - learned); l.setSettings (t);
        auto z = voice (-29.0, 4.0); run (l, z);
        check (std::abs (l.getGainDb()) < 0.5f, "con Gain aprendido el rider queda ~0 dB", l.getGainDb());
    }

    {   // Detección RMS+Picos: una frase con picos muy altos (RMS igual) baja más.
        auto run2 = [&] (Detection d, bool spiky)
        {
            RiderSettings t = s; t.detection = d; RiderEngine e; e.prepare (48000); e.setSettings (t);
            auto x = voice (-20.0, 4.0);
            if (spiky) for (size_t i = 0; i < x.size(); i += 4800) x[i] = 0.7f; // picos de -3 dBFS cada 100 ms
            run (e, x); return e.getGainDb();
        };
        const float rms = run2 (Detection::Rms, true), mix = run2 (Detection::RmsPeak, true), clean = run2 (Detection::RmsPeak, false);
        check (mix < rms - 1.5f && mix > -0.1f, "RMS+Picos: los picos frenan la subida (sin bajar de 0)", rms - mix);
        check (std::abs (clean - run2 (Detection::Rms, false)) < 0.6f, "  ...y sin picos se comporta como RMS", clean);
    }

    {   // Freno de picos: una voz fuerte (por encima del Target) baja igual que con RMS.
        auto loud = [&] (Detection d)
        {
            RiderSettings t = s; t.detection = d; RiderEngine e; e.prepare (48000); e.setSettings (t);
            auto x = voice (-12.0, 4.0); for (size_t i = 0; i < x.size(); i += 4800) x[i] = 0.9f;
            run (e, x); return e.getGainDb();
        };
        const float a = loud (Detection::RmsPeak), b = loud (Detection::Rms);
        check (a < -5.0f && std::abs (a - b) < 0.05f, "voz fuerte con picos: baja igual que con RMS", a);
    }

    {   // Sidechain: la base sube 8 dB en el estribillo -> la voz sube; baja -> la voz baja.
        auto runMusic = [&] (float sens, double chorusDb)
        {
            RiderSettings t = s; t.musicSens = sens; t.rangeUpDb = 12.0f; t.rangeDownDb = 12.0f;
            RiderEngine e; e.prepare (48000); e.setSettings (t);
            auto v = voice (-18.0, 25.0);
            auto m = sine (-30.0, 20.0, 400.0); append (m, sine (chorusDb, 5.0, 400.0));
            float before = 0.0f;
            for (size_t i = 0; i < v.size(); i += 256)
            {
                const int n = int (std::min<size_t> (256, v.size() - i));
                const float* sc[1] = { m.data() + i };
                float* ch[1] = { v.data() + i };
                e.setSidechain (sc, 1); e.process (ch, 1, n);
                if (i < size_t (20 * 48000)) before = e.getGainDb();
            }
            return e.getGainDb() - before;
        };
        const double up = runMusic (1.0f, -22.0), down = runMusic (1.0f, -38.0), off = runMusic (0.0f, -22.0);
        check (up > 3.0, "estribillo (+8 dB en la base): la voz sube > 3 dB", up);
        check (down < -3.0, "estrofa intima (-8 dB): la voz baja > 3 dB", down);
        check (std::abs (off) < 0.3, "Music 0 %: la base no influye", off);
    }

    // --- Auto Gain: el rider se mueve alrededor de 0 dB sin pasos previos ---
    auto riderStats = [] (RiderEngine& e, std::vector<float> x, double& mean, double& maxAbs, double fromSec)
    {
        mean = 0.0; maxAbs = 0.0; long n = 0;
        for (size_t i = 0; i < x.size(); i += 64)
        {
            float* ch[1] = { x.data() + i };
            e.process (ch, 1, int (std::min<size_t> (64, x.size() - i)));
            if (double (i) / 48000.0 >= fromSec && e.isVoiced())
            { mean += e.getGainDb(); maxAbs = std::max (maxAbs, (double) std::abs (e.getGainDb())); ++n; }
        }
        mean /= std::max (1L, n);
    };
    {   // Voz 15 dB por debajo del Target (caso real: -39 dB con Target -24).
        RiderSettings a = s; a.autoGain = true; a.targetDb = -24.0f; a.speed = Speed::Fast;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        double mean, maxAbs; riderStats (e, voice (-39.0, 8.0, -80.0), mean, maxAbs, 2.0);
        check (std::abs (mean) < 1.0 && maxAbs < 3.0, "auto: voz -39 / Target -24 -> rider ~0 dB", mean);
        check (std::abs (e.getAppliedOffsetDb() - 15.0f) < 1.0f, "auto: ganancia fija ~ +15 dB", e.getAppliedOffsetDb());
    }
    {   // Con detección Picos y control de picos, igual de centrado.
        RiderSettings a = s; a.autoGain = true; a.targetDb = -24.0f; a.detection = Detection::Peak;
        a.peakGuard = PeakGuard::Strong; a.studio = true; a.speed = Speed::Fast;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        double mean, maxAbs; riderStats (e, voice (-39.0, 8.0, -80.0), mean, maxAbs, 2.0);
        check (std::abs (mean) < 1.5, "auto + Picos/Fuerte: rider ~0 dB", mean);
    }
    {   // Una frase 4 dB más baja que el resto: el rider la sube (no la absorbe la ganancia fija).
        RiderSettings a = s; a.autoGain = true; a.speed = Speed::Fast;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        auto x = voice (-30.0, 6.0, -80.0); append (x, voice (-34.0, 1.0, -80.0)); run (e, x);
        check (e.getGainDb() > 2.5f, "auto: frase 4 dB baja -> rider sube", e.getGainDb());
    }
    {   // En silencio el rider vuelve a 0 dB en vez de quedarse arriba.
        RiderSettings a = s; a.autoGain = false; a.speed = Speed::Fast;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        auto x = voice (-35.0, 3.0, -80.0); append (x, sine (-80.0, 3.0, 3000.0)); run (e, x);
        check (std::abs (e.getGainDb()) < 0.5f, "silencio: rider vuelve a ~0 dB", e.getGainDb());
    }
    {   // Sidechain que es copia de la pista (Logic con "Cadena lateral: No"): se ignora.
        RiderSettings a = s; a.musicSens = 1.0f;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        auto x = voice (-18.0, 3.0); append (x, voice (-12.0, 3.0));
        for (size_t i = 0; i < x.size(); i += 64)
        {
            const int n = int (std::min<size_t> (64, x.size() - i));
            std::vector<float> copy (x.begin() + long (i), x.begin() + long (i) + n);
            const float* sc[1] = { copy.data() }; float* ch[1] = { x.data() + i };
            e.setSidechain (sc, 1); e.process (ch, 1, n);
        }
        check (! e.hasMusic() && std::abs (e.getMusicOffsetDb()) < 0.1f, "sidechain = copia de la pista -> ignorado", e.getMusicOffsetDb());
    }

    {   // Proyecto guardado con AUTO y reabierto en Read: misma ganancia, sin volver a medir.
        RiderSettings a = s; a.autoGain = true; a.targetDb = -24.0f;
        RiderEngine w; w.prepare (48000); w.setSettings (a);
        auto x = voice (-39.0, 8.0, -80.0); run (w, x);
        const double saved = w.getAutoLevelDb(); const float written = w.getAppliedOffsetDb();
        RiderSettings r = a; r.readMode = true;
        RiderEngine e; e.prepare (48000); e.setSettings (r); e.setAutoLevelDb (saved);
        auto y = voice (-33.0, 4.0, -80.0); run (e, y); // en Read no cambia aunque la voz sea otra
        check (std::abs (e.getAppliedOffsetDb() - written) < 0.05f, "Read + nivel guardado: misma ganancia AUTO", e.getAppliedOffsetDb() - written);
    }
    {   // Read sin nivel guardado (proyecto antiguo): lo mide en vez de quedarse en 0 dB.
        RiderSettings r = s; r.autoGain = true; r.targetDb = -24.0f; r.readMode = true;
        RiderEngine e; e.prepare (48000); e.setSettings (r);
        auto y = voice (-39.0, 6.0, -80.0); run (e, y);
        check (std::abs (e.getAppliedOffsetDb() - 15.0f) < 1.5f, "Read sin nivel guardado: mide (~ +15 dB)", e.getAppliedOffsetDb());
    }

    {   // AUTO mide una vez y queda fijo: si la voz baja 4 dB más tarde, la ganancia fija no cambia (lo corrige el rider).
        RiderSettings a = s; a.autoGain = true; a.targetDb = -24.0f; a.speed = Speed::Fast;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        auto x = voice (-39.0, 4.0, -80.0); run (e, x);
        const float fixed = e.getAppliedOffsetDb();
        auto y = voice (-43.0, 4.0, -80.0); run (e, y);
        check (std::abs (e.getAppliedOffsetDb() - fixed) < 0.05f && e.getGainDb() > 3.0f, "AUTO fijo tras medir; el rider sube la parte baja", e.getAppliedOffsetDb() - fixed);
    }
    {   // Instancia nueva en Studio (bounce desde el segundo 0): la primera frase sale al nivel del resto.
        RiderSettings a = s; a.autoGain = true; a.targetDb = -24.0f; a.studio = true; a.speed = Speed::Fast;
        RiderEngine e; e.prepare (48000); e.setSettings (a);
        auto x = sine (-90.0, 0.3); append (x, voice (-39.0, 6.0, -80.0));
        run (e, x);
        const size_t L = (size_t) e.getLookaheadSamples();
        auto lvl = [&] (double t0, double t1) { std::vector<float> w (x.begin() + long (L + t0 * 48000), x.begin() + long (L + t1 * 48000)); return rmsDb (w, 0); };
        const double first = lvl (0.3, 0.8), later = lvl (4.0, 6.0);
        check (std::abs (first - later) < 1.5, "Studio, instancia nueva: 1a frase vs resto (dB)", first - later);
    }

    std::printf ("\n%s (%d fallos)\n", failures == 0 ? "TODO OK" : "HAY FALLOS", failures);
    return failures == 0 ? 0 : 1;
}
