#pragma once

// Motor del atenuador de respiraciones, independiente de JUCE para poder
// probarlo en cualquier plataforma.
//
// Cómo trabaja:
//  1. Analiza la voz (suma mono) en tramas de ~21 ms cada ~5 ms y mide energía,
//     periodicidad (¿hay nota cantada?), planitud espectral (¿suena a aire?) y
//     relación de agudos (¿es una "s"?).
//  2. Una trama es candidata a respiración si es ruidosa, sin tono, claramente
//     más baja que la voz cantada, por encima del ruido de fondo, no es sibilante
//     y no está justo detrás del final de una nota (protección de consonantes).
//  3. Solo se confirma una respiración cuando hay al menos 40 ms seguidos de
//     tramas candidatas; así las consonantes cortas no se tocan.
//  4. El audio se retrasa (lookahead) para poder bajar la ganancia justo antes
//     de que empiece la respiración. El plugin informa a Logic de ese retardo.
//
// La "separación en dos componentes" es una máscara temporal m(t) entre 0 y 1:
// voz = x * (1 - m), respiración = x * m. La salida normal es
// voz + respiración * 10^(-Reducción/20); el modo Escucha saca solo la respiración.

#include "Fft.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace debreath
{

struct Settings
{
    float sensitivity = 50.0f; // 0..100 %: cuánto se considera respiración
    float reductionDb = 9.0f;  // 0..24 dB de atenuación de cada respiración
    bool  listenBreaths = false; // true: solo suenan las respiraciones detectadas
    float releaseMs = 40.0f;   // vuelta a ganancia normal tras la respiración
};

struct FrameFeatures
{
    float levelDb = -120.0f;
    float periodicity = 0.0f;  // 0 ruido .. 1 tono puro
    float flatness = 0.0f;     // 0 tonal .. ~0.56 ruido blanco
    float sibilanceDb = -60.0f; // energía >5 kHz frente a 200 Hz..5 kHz
    bool  voiced = false;
    bool  candidate = false;
};

class BreathEngine
{
public:
    static constexpr int maxChannels = 8;

    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate > 0.0 ? sampleRate : 44100.0;
        channels = std::clamp (numChannels, 1, maxChannels);

        // Trama: potencia de 2 más cercana a 30 ms (1024 a 44,1/48 kHz, 2048 a 88,2/96 kHz).
        frameSize = 256;
        while (frameSize * 2 <= 8192 && std::abs (frameSize * 2 - fs * 0.030) < std::abs (frameSize - fs * 0.030))
            frameSize *= 2;
        hop = frameSize / 4;

        confirmHops = (int) std::ceil (0.040 * fs / hop);
        attackSamples = (int) std::round (0.008 * fs);

        // Retardo total: centro de la trama + confirmación + ataque + margen de un salto.
        delaySamples = frameSize / 2 + confirmHops * hop + attackSamples + hop;

        fft.prepare (frameSize * 2);
        spectrum.assign ((size_t) frameSize * 2, {});
        window.resize ((size_t) frameSize);
        windowPower = 0.0;
        const double pi = 3.14159265358979323846;
        for (int i = 0; i < frameSize; ++i)
        {
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / frameSize));
            windowPower += (double) window[(size_t) i] * window[(size_t) i];
        }

        // Autocorrelación de la ventana, para corregir la periodicidad (método de Boersma).
        windowAc.assign ((size_t) frameSize, 0.0f);
        for (int lag = 0; lag < frameSize; ++lag)
        {
            double acc = 0.0;
            for (int i = 0; i + lag < frameSize; ++i)
                acc += (double) window[(size_t) i] * window[(size_t) (i + lag)];
            windowAc[(size_t) lag] = (float) acc;
        }

        analysisRing.assign ((size_t) frameSize, 0.0f);
        delayRing.assign ((size_t) channels * (size_t) delaySamples, 0.0f);
        maskRing.assign (maskRingSize, 0);

        reset();
    }

    void reset()
    {
        std::fill (analysisRing.begin(), analysisRing.end(), 0.0f);
        std::fill (delayRing.begin(), delayRing.end(), 0.0f);
        std::fill (maskRing.begin(), maskRing.end(), (unsigned char) 0);
        analysisPos = 0;
        delayPos = 0;
        samplesSeen = 0;
        hopCounter = 0;
        hopsDone = 0;
        candidateRun = 0;
        hopsSinceVoiced = 1 << 20;
        voiceLevelDb = initialVoiceDb;
        floorDb = 0.0f;
        floorInitialised = false;
        mask = 0.0f;
        last = {};
    }

    void setSettings (const Settings& s) { settings = s; }

    // Retardo que el host debe compensar.
    int getLatencySamples() const noexcept { return delaySamples; }

    // Procesa en el sitio. 'data' tiene 'numChannels' punteros con 'numSamples' muestras.
    void process (float* const* data, int numChannels, int numSamples) noexcept
    {
        const int nch = std::min (numChannels, channels);
        const float reductionGain = dbToGain (-std::clamp (settings.reductionDb, 0.0f, 60.0f));
        const float attackStep = 1.0f / (float) std::max (1, attackSamples);
        const float releaseStep = 1.0f / (float) std::max (1.0, settings.releaseMs * 0.001 * fs);
        const int stride = delaySamples; // anillo de D muestras = retardo exacto de D

        for (int n = 0; n < numSamples; ++n)
        {
            // 1. Análisis (sobre la señal sin retrasar).
            float mono = 0.0f;
            for (int ch = 0; ch < nch; ++ch)
                mono += data[ch][n];
            mono /= (float) std::max (1, nch);

            analysisRing[(size_t) analysisPos] = mono;
            analysisPos = (analysisPos + 1) % frameSize;
            ++samplesSeen;

            if (++hopCounter >= hop)
            {
                hopCounter = 0;
                if (samplesSeen >= frameSize)
                    analyseFrame();
                ++hopsDone;
            }

            // 2. Máscara objetivo para la muestra que sale ahora, mirando 'attackSamples' adelante.
            const long long outIndex = samplesSeen - 1 - delaySamples;
            const float target = isBreathAt (outIndex + attackSamples) ? 1.0f : 0.0f;
            if (target > mask) mask = std::min (target, mask + attackStep);
            else               mask = std::max (target, mask - releaseStep);

            // 3. Línea de retardo y aplicación de la máscara.
            const float voiceGain  = 1.0f - mask;
            const float breathGain = mask;
            const float outGain = settings.listenBreaths ? breathGain
                                                         : voiceGain + breathGain * reductionGain;

            for (int ch = 0; ch < nch; ++ch)
            {
                float& slot = delayRing[(size_t) (ch * stride + delayPos)];
                const float delayed = slot;
                slot = data[ch][n];
                data[ch][n] = delayed * outGain;
            }
            delayPos = (delayPos + 1) % stride;
        }

        for (int ch = nch; ch < numChannels; ++ch)
            std::fill (data[ch], data[ch] + numSamples, 0.0f);
    }

    // Lecturas para la interfaz y las pruebas.
    float getMask() const noexcept { return mask; }
    float getGainReductionDb() const noexcept
    {
        return settings.listenBreaths ? 0.0f : -gainToDb ((1.0f - mask) + mask * dbToGain (-settings.reductionDb));
    }
    const FrameFeatures& getLastFeatures() const noexcept { return last; }
    float getVoiceLevelDb() const noexcept { return voiceLevelDb; }
    float getFloorDb() const noexcept { return floorDb; }
    int getFrameSize() const noexcept { return frameSize; }
    int getHopSize() const noexcept { return hop; }

private:
    static float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
    static float gainToDb (float g) noexcept { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

    // ¿La muestra absoluta 'index' está dentro de una respiración confirmada?
    bool isBreathAt (long long index) const noexcept
    {
        if (index < 0) return false;
        // La trama analizada tras el salto h (h empieza en 0) termina en la muestra
        // (h+1)*hop - 1, así que su centro es (h+1)*hop - frameSize/2.
        const long long h = (long long) std::llround ((double) (index + frameSize / 2) / hop) - 1;
        if (h < 0 || h >= hopsDone) return false;
        if (hopsDone - h > maskRingSize - 1) return false;
        return maskRing[(size_t) (h % maskRingSize)] != 0;
    }

    void analyseFrame() noexcept
    {
        const long long h = hopsDone;
        maskRing[(size_t) (h % maskRingSize)] = 0;

        // Trama con ventana, rellenada con ceros hasta 2N para autocorrelación lineal.
        double energy = 0.0;
        for (int i = 0; i < frameSize; ++i)
        {
            const float x = analysisRing[(size_t) ((analysisPos + i) % frameSize)] * window[(size_t) i];
            energy += (double) x * x;
            spectrum[(size_t) i] = { x, 0.0f };
        }
        for (int i = frameSize; i < frameSize * 2; ++i)
            spectrum[(size_t) i] = {};

        FrameFeatures f;
        f.levelDb = 10.0f * (float) std::log10 (std::max (energy / windowPower, 1.0e-12));

        fft.perform (spectrum.data(), false);

        // Planitud espectral (200 Hz..8 kHz) y relación de sibilancia.
        const int fftSize = frameSize * 2;
        const double binHz = fs / fftSize;
        const int lo = std::max (1, (int) (200.0 / binHz));
        const int hi = std::min (fftSize / 2 - 1, (int) (8000.0 / binHz));
        const int sibSplit = std::min (fftSize / 2 - 1, (int) (5000.0 / binHz));
        const int sibTop = std::min (fftSize / 2 - 1, (int) (12000.0 / binHz));

        double logSum = 0.0, linSum = 0.0, lowBand = 0.0, highBand = 0.0;
        for (int k = 1; k < fftSize / 2; ++k)
        {
            const double p = (double) std::norm (spectrum[(size_t) k]) + 1.0e-20;
            if (k >= lo && k <= hi) { logSum += std::log (p); linSum += p; }
            if (k >= lo && k < sibSplit) lowBand += p;
            else if (k >= sibSplit && k <= sibTop) highBand += p;
        }
        const int bands = hi - lo + 1;
        f.flatness = bands > 0 ? (float) (std::exp (logSum / bands) / (linSum / bands)) : 0.0f;
        f.sibilanceDb = 10.0f * (float) std::log10 ((highBand + 1.0e-20) / (lowBand + 1.0e-20));

        // Periodicidad: autocorrelación normalizada = IFFT(|X|^2), corregida por la ventana.
        for (int k = 0; k < fftSize; ++k)
            spectrum[(size_t) k] = { std::norm (spectrum[(size_t) k]), 0.0f };
        fft.perform (spectrum.data(), true);

        const float r0 = spectrum[0].real();
        float bestR = 0.0f;
        if (r0 > 1.0e-12f)
        {
            const int minLag = std::max (2, (int) (fs / 1000.0));
            const int maxLag = frameSize / 2;
            bool pastFirstDip = false;
            float prev = 1.0f;
            for (int lag = 1; lag <= maxLag; ++lag)
            {
                const float r = (spectrum[(size_t) lag].real() / r0) / (windowAc[(size_t) lag] / windowAc[0]);
                if (! pastFirstDip)
                {
                    if (r < 0.0f || r > prev) pastFirstDip = true; // dejamos atrás el lóbulo de lag 0
                    prev = r;
                    continue;
                }
                if (lag >= minLag)
                    bestR = std::max (bestR, r);
            }
        }
        f.periodicity = std::clamp (bestR, 0.0f, 1.0f);

        // Seguimiento del ruido de fondo: baja rápido, sube despacio (3 dB/s).
        const float hopSeconds = (float) (hop / fs);
        if (! floorInitialised) { floorDb = f.levelDb; floorInitialised = true; }
        else if (f.levelDb < floorDb) floorDb = f.levelDb;
        else floorDb += 3.0f * hopSeconds;

        f.voiced = f.periodicity > 0.6f && f.levelDb > floorDb + 10.0f;

        // Nivel de referencia de la voz cantada: sube al instante, cae 1,5 dB/s, nunca por debajo de -45 dBFS.
        if (f.voiced && f.levelDb > voiceLevelDb) voiceLevelDb = f.levelDb;
        else voiceLevelDb = std::max (-45.0f, voiceLevelDb - 1.5f * hopSeconds);

        if (f.voiced) hopsSinceVoiced = 0;
        else if (hopsSinceVoiced < (1 << 20)) ++hopsSinceVoiced;

        // Umbrales a partir de la sensibilidad.
        const float s = std::clamp (settings.sensitivity, 0.0f, 100.0f) / 100.0f;
        const float dropDb       = 20.0f - 14.0f * s;   // cuánto más baja que la voz debe estar
        const float maxPeriod    = 0.35f + 0.30f * s;   // tolerancia a algo de tono
        const float minFlatness  = 0.10f - 0.07f * s;   // cuánto debe sonar a ruido
        const float floorMargin  = 6.0f - 3.0f * s;     // por encima del ruido de fondo
        const float maxSibDb     = 3.0f + 6.0f * s;     // más agudo que esto es una "s"
        const float protectMs    = 80.0f - 50.0f * s;   // tras el final de una nota
        const int   protectHops  = (int) std::ceil (protectMs * 0.001f / hopSeconds);

        f.candidate = ! f.voiced
                   && f.levelDb > -80.0f
                   && f.levelDb > floorDb + floorMargin
                   && f.levelDb < voiceLevelDb - dropDb
                   && f.periodicity < maxPeriod
                   && f.flatness > minFlatness
                   && f.sibilanceDb < maxSibDb
                   && hopsSinceVoiced > protectHops;

        if (f.candidate)
        {
            ++candidateRun;
            if (candidateRun == confirmHops)
            {
                for (int k = 0; k < confirmHops; ++k)
                    maskRing[(size_t) ((h - k) % maskRingSize)] = 1;
            }
            else if (candidateRun > confirmHops)
            {
                maskRing[(size_t) (h % maskRingSize)] = 1;
            }
        }
        else
        {
            candidateRun = 0;
        }

        last = f;
    }

    static constexpr int maskRingSize = 256;
    // Referencia de voz antes de oír la primera nota: alta, para no perder la
    // respiración inicial de la toma.
    static constexpr float initialVoiceDb = -12.0f;

    Settings settings;
    Fft fft;

    double fs = 44100.0;
    int channels = 2;
    int frameSize = 1024, hop = 256;
    int confirmHops = 8, attackSamples = 384, delaySamples = 0;

    std::vector<float> window, windowAc, analysisRing, delayRing;
    std::vector<std::complex<float>> spectrum;
    std::vector<unsigned char> maskRing;
    double windowPower = 1.0;

    int analysisPos = 0, delayPos = 0, hopCounter = 0;
    long long samplesSeen = 0, hopsDone = 0;
    int candidateRun = 0, hopsSinceVoiced = 0;
    float voiceLevelDb = -18.0f, floorDb = 0.0f;
    bool floorInitialised = false;
    float mask = 0.0f;
    FrameFeatures last;
};

} // namespace debreath
