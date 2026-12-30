// Pruebas del motor sin JUCE. Devuelve 0 si todo pasa.

#include "dsp/BreathEngine.h"
#include "TestSignals.h"

#include <cstdio>
#include <random>
#include <string>

static int failures = 0;

static void check (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FALLO", what.c_str());
    if (! ok) ++failures;
}

// Ganancia media (dB) aplicada en [t0, t1], comparando salida compensada con la entrada.
static double gainDb (const std::vector<float>& in, const std::vector<float>& out, int latency,
                      double fs, double t0, double t1)
{
    double ei = 0, eo = 0;
    for (size_t i = (size_t) (t0 * fs); i < (size_t) (t1 * fs) && i + (size_t) latency < out.size(); ++i)
    {
        ei += (double) in[i] * in[i];
        eo += (double) out[i + (size_t) latency] * out[i + (size_t) latency];
    }
    return 10.0 * std::log10 ((eo + 1e-20) / (ei + 1e-20));
}

static std::vector<float> run (const std::vector<float>& in, double fs, debreath::Settings s, int& latency, int block = 512)
{
    debreath::BreathEngine e;
    e.prepare (fs, 1);
    e.setSettings (s);
    latency = e.getLatencySamples();

    std::vector<float> buf = in;
    buf.resize (in.size() + (size_t) latency + block, 0.0f);
    for (size_t pos = 0; pos < buf.size(); pos += (size_t) block)
    {
        float* p = buf.data() + pos;
        e.process (&p, 1, (int) std::min<size_t> ((size_t) block, buf.size() - pos));
    }
    return buf;
}

static void testScene (double fs)
{
    std::printf ("\n== Escena sintética a %.0f Hz ==\n", fs);
    const auto sc = testsig::makeScene (fs);

    debreath::Settings s;
    s.sensitivity = 50.0f;
    s.reductionDb = 9.0f;
    int latency = 0;
    const auto out = run (sc.audio, fs, s, latency);
    std::printf ("Latencia: %d muestras (%.1f ms)\n", latency, 1000.0 * latency / fs);

    for (size_t i = 0; i < sc.breaths.size(); ++i)
    {
        const auto& b = sc.breaths[i];
        const double mid0 = b.start + 0.25 * (b.end - b.start), mid1 = b.end - 0.25 * (b.end - b.start);
        const double g = gainDb (sc.audio, out, latency, fs, mid0, mid1);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Respiración %zu atenuada en el centro: %.1f dB (esperado -9 ±1,5)", i + 1, g);
        check (g < -7.5 && g > -10.5, msg);
    }
    // Respiración entera: atenuada de principio a fin (salvo los fundidos).
    for (size_t i = 0; i < sc.breaths.size(); ++i)
    {
        const auto& b = sc.breaths[i];
        const double g = gainDb (sc.audio, out, latency, fs, b.start + 0.03, b.end - 0.03);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Respiración %zu atenuada entera: %.1f dB (esperado < -7)", i + 1, g);
        check (g < -7.0, msg);
    }
    for (size_t i = 0; i < sc.voice.size(); ++i)
    {
        const auto& v = sc.voice[i];
        const double g = gainDb (sc.audio, out, latency, fs, v.start, v.end);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Voz %zu intacta: %.2f dB (esperado > -0,3)", i + 1, g);
        check (g > -0.3, msg);
    }
    for (size_t i = 0; i < sc.sibilants.size(); ++i)
    {
        const auto& v = sc.sibilants[i];
        const double g = gainDb (sc.audio, out, latency, fs, v.start, v.end);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Consonante sibilante tras la nota intacta: %.2f dB (esperado > -0,5)", g);
        check (g > -0.5, msg);
    }

    for (const auto& fr : sc.fricatives)
    {
        const double g = gainDb (sc.audio, out, latency, fs, fr.start, fr.end);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Consonante suave antes del ataque intacta: %.2f dB (esperado > -0,5)", g);
        check (g > -0.5, msg);
    }
    for (size_t i = 0; i < sc.voice.size(); ++i)
    {
        const auto& v = sc.voice[i];
        const double g = gainDb (sc.audio, out, latency, fs, v.start, v.start + 0.05);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Ataque de la nota %zu intacto (primeros 50 ms): %.2f dB (esperado > -0,1)", i + 1, g);
        check (g > -0.1, msg);
    }

    // Suavidad: la ganancia nunca cambia más de lo que permite un fundido de coseno.
    {
        debreath::BreathEngine e;
        e.prepare (fs, 1);
        debreath::Settings ss = s;
        e.setSettings (ss);
        std::vector<float> buf = sc.audio;
        float prevMask = 0.0f, maxStep = 0.0f;
        for (auto& x : buf)
        {
            float* p = &x;
            e.process (&p, 1, 1);
            maxStep = std::max (maxStep, std::abs (e.getMask() - prevMask));
            prevMask = e.getMask();
        }
        const float allowed = (float) (3.14159265 / 2.0 / (ss.fadeMs * 0.001 * fs)) * 1.05f;
        char msg[160];
        std::snprintf (msg, sizeof msg, "Sin saltos de ganancia: paso máximo %.5f (límite %.5f)", maxStep, allowed);
        check (maxStep <= allowed, msg);
    }

    // Modo escucha: la voz desaparece y la respiración se oye entera.
    s.listenBreaths = true;
    const auto listen = run (sc.audio, fs, s, latency);
    const auto& v = sc.voice[1];
    const double gv = gainDb (sc.audio, listen, latency, fs, v.start, v.end);
    const auto& b = sc.breaths[1];
    const double gb = gainDb (sc.audio, listen, latency, fs, b.start + 0.1, b.end - 0.1);
    char msg[160];
    std::snprintf (msg, sizeof msg, "Escucha: voz silenciada %.1f dB (esperado < -40)", gv);
    check (gv < -40.0, msg);
    std::snprintf (msg, sizeof msg, "Escucha: respiración presente %.2f dB (esperado > -1)", gb);
    check (gb > -1.0, msg);

    // Room tone: con 24 dB de reducción, lo que añade el relleno en la respiración
    // es la potencia de sala que se ha quitado (el fondo no se cae).
    {
        debreath::Settings r = s;
        r.listenBreaths = false;
        r.reductionDb = 24.0f;
        r.roomMode = 0;
        const auto off = run (sc.audio, fs, r, latency);
        r.roomMode = 1;
        const auto on = run (sc.audio, fs, r, latency);
        const auto& br = sc.breaths[2];
        double pOn = 0, pRoom = 0;
        const size_t i0 = (size_t) ((br.start + 0.1) * fs), i1 = (size_t) ((br.end - 0.1) * fs);
        for (size_t i = i0; i < i1; ++i)
        {
            // La única diferencia entre las dos salidas es el relleno: se mide directamente.
            const double d = (double) on[i + (size_t) latency] - (double) off[i + (size_t) latency];
            pOn += d * d;
        }
        const size_t r0 = (size_t) (0.05 * fs), r1 = (size_t) (0.35 * fs); // sala sola al principio
        for (size_t i = r0; i < r1; ++i) pRoom += (double) sc.audio[i] * sc.audio[i];
        const double added = 10.0 * std::log10 (std::max (pOn / (double) (i1 - i0), 1e-20));
        const double room = 10.0 * std::log10 (pRoom / (double) (r1 - r0));
        char msg[160];
        std::snprintf (msg, sizeof msg, "Room tone rellena la sala: %.1f dB añadidos, sala %.1f dB (esperado ±2,5)", added, room);
        check (std::abs (added - room) < 2.5, msg);
    }

    // Reducción 0 dB: la salida es la entrada retrasada, muestra a muestra.
    s.listenBreaths = false;
    s.reductionDb = 0.0f;
    const auto bypass = run (sc.audio, fs, s, latency);
    double maxErr = 0;
    for (size_t i = 0; i < sc.audio.size(); ++i)
        maxErr = std::max (maxErr, (double) std::abs (bypass[i + (size_t) latency] - sc.audio[i]));
    check (maxErr < 1e-6, "Con reducción 0 dB la salida es idéntica a la entrada retrasada");
}

static void testDeEsser (double fs)
{
    std::printf ("\n== De-esser a %.0f Hz ==\n", fs);
    const auto sc = testsig::makeScene (fs);
    debreath::Settings s;
    s.breathsOn = false;
    s.essOn = true;
    s.essReductionDb = 6.0f;
    int latency = 0;
    const auto out = run (sc.audio, fs, s, latency);
    for (const auto& seg : sc.sibilants)
    {
        const double g = gainDb (sc.audio, out, latency, fs, seg.start + 0.015, seg.end - 0.015);
        char msg[160];
        std::snprintf (msg, sizeof msg, "\"s\" %.2f-%.2f s: baja entera %.1f dB (esperado -6)", seg.start, seg.end, g);
        check (g < -5.0 && g > -7.0, msg);
        // Desde su primer milisegundo, sin "tic" a volumen completo.
        const double g0 = gainDb (sc.audio, out, latency, fs, seg.start, seg.start + 0.002);
        std::snprintf (msg, sizeof msg, "\"s\" %.2f s: primeros 2 ms a %.1f dB (esperado -6 +-0,5)", seg.start, g0);
        check (g0 < -5.5 && g0 > -6.5, msg);
        const double gv = gainDb (sc.audio, out, latency, fs, seg.start - 0.040, seg.start - 0.006);
        std::snprintf (msg, sizeof msg, "La vocal antes de la \"s\" no se toca (%.2f dB)", gv);
        check (gv > -0.1, msg);
    }
    double worst = 0.0;
    for (const auto& seg : sc.voice)
        worst = std::min (worst, gainDb (sc.audio, out, latency, fs, seg.start + 0.05, seg.end - 0.05));
    char msg[160];
    std::snprintf (msg, sizeof msg, "Las notas no se tocan (peor %.2f dB)", worst);
    check (worst > -0.1, msg);

    // Con los dos botones apagados la salida es la entrada retrasada.
    s.essOn = false;
    const auto off = run (sc.audio, fs, s, latency);
    double maxErr = 0;
    for (size_t i = 0; i < sc.audio.size(); ++i)
        maxErr = std::max (maxErr, (double) std::abs (off[i + (size_t) latency] - sc.audio[i]));
    check (maxErr < 1e-6, "Respiraciones y Eses apagados: salida idéntica");
}

static void testTk (double fs)
{
    std::printf ("\n== T, K, CH a %.0f Hz ==\n", fs);
    // vocal 0,6 s, oclusión 60 ms, golpe de ruido agudo 15 ms, vocal 0,5 s (x3)
    std::vector<float> in;
    std::mt19937 rng (7);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    testsig::OnePole hp; hp.setLowpass (2500, fs);
    std::vector<testsig::Segment> bursts, vowels;
    double ph = 0.0;
    auto vowel = [&] (double dur)
    {
        const double t0 = (double) in.size() / fs;
        for (size_t i = 0; i < (size_t) (dur * fs); ++i)
        {
            ph += 2.0 * 3.14159265358979 * 220.0 / fs;
            float v = 0.0f;
            for (int k = 1; k <= 12; ++k) v += (float) std::sin (ph * k) / (float) k;
            in.push_back (0.12f * v);
        }
        vowels.push_back ({ t0, t0 + dur });
    };
    for (int r = 0; r < 3; ++r)
    {
        vowel (0.6);
        for (size_t i = 0; i < (size_t) (0.06 * fs); ++i) in.push_back (0.0005f * gauss (rng));
        const double t0 = (double) in.size() / fs;
        for (size_t i = 0; i < (size_t) (0.015 * fs); ++i) in.push_back (0.25f * hp.hp (gauss (rng)));
        bursts.push_back ({ t0, t0 + 0.015 });
    }
    vowel (0.5);

    debreath::Settings s;
    s.breathsOn = false;
    s.tkOn = true;
    s.tkReductionDb = 6.0f;
    int latency = 0;
    const auto out = run (in, fs, s, latency);
    for (const auto& b : bursts)
    {
        const double g = gainDb (in, out, latency, fs, b.start + 0.002, b.end - 0.002);
        char msg[160];
        std::snprintf (msg, sizeof msg, "Golpe %.3f s: baja %.1f dB (esperado -6)", b.start, g);
        check (g < -4.5 && g > -7.0, msg);
    }
    double worst = 0.0;
    for (size_t v = 1; v < vowels.size(); ++v)
        worst = std::min (worst, gainDb (in, out, latency, fs, vowels[v].start + 0.006, vowels[v].start + 0.036));
    char msg[160];
    std::snprintf (msg, sizeof msg, "La vocal que sigue al golpe no se toca (peor %.2f dB)", worst);
    check (worst > -0.2, msg);

    // Con Respiraciones y T·K·CH activos, una respiración baja solo lo suyo (no se suman).
    const auto sc = testsig::makeScene (fs);
    debreath::Settings both;
    both.reductionDb = 9.0f;
    both.tkOn = true;
    both.roomMode = 0;
    const auto o2 = run (sc.audio, fs, both, latency);
    double deepest = 0.0;
    for (const auto& br : sc.breaths)
        deepest = std::min (deepest, gainDb (sc.audio, o2, latency, fs, br.start + 0.03, br.start + 0.12));
    std::snprintf (msg, sizeof msg, "Respiraciones + T·K·CH: el arranque de la respiración no pasa de -9 dB (%.1f)", deepest);
    check (deepest > -10.0, msg);
}

static void testBlockSizeIndependence()
{
    std::printf ("\n== Independencia del tamaño de bloque ==\n");
    const double fs = 48000;
    const auto sc = testsig::makeScene (fs, 99);
    debreath::Settings s;
    int l1 = 0, l2 = 0;
    const auto a = run (sc.audio, fs, s, l1, 64);
    const auto b = run (sc.audio, fs, s, l2, 1013);
    double maxErr = 0;
    for (size_t i = 0; i < sc.audio.size(); ++i)
        maxErr = std::max (maxErr, (double) std::abs (a[i] - b[i]));
    check (l1 == l2 && maxErr < 1e-7, "Mismo resultado con bloques de 64 y 1013 muestras");
}

int main()
{
    testScene (44100.0);
    testScene (48000.0);
    testScene (96000.0);
    testDeEsser (44100.0);
    testDeEsser (48000.0);
    testDeEsser (96000.0);
    testTk (44100.0);
    testTk (48000.0);
    testTk (96000.0);
    testBlockSizeIndependence();
    std::printf ("\n%s (%d fallos)\n", failures == 0 ? "TODO OK" : "HAY FALLOS", failures);
    return failures == 0 ? 0 : 1;
}
