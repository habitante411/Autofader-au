#pragma once

// Motor del atenuador de respiraciones, independiente de JUCE para poder
// probarlo en cualquier plataforma.
//
// Cómo trabaja:
//  1. Analiza la voz (suma mono) en tramas de ~21 ms cada ~5 ms y mide energía,
//     periodicidad (¿hay nota cantada?), planitud espectral (¿suena a aire?) y
//     relación de agudos (¿es una "s"?). Periodicidad y planitud se suavizan
//     sobre varias tramas para que un pico suelto no corte una respiración.
//  2. Una trama es candidata a respiración si es ruidosa, sin tono, claramente
//     más baja que la voz cantada, por encima del ruido de fondo, no es sibilante
//     y no está justo detrás del final de una nota (consonantes finales).
//  3. Una racha de 150 ms o más es respiración; una de 40 a 150 ms solo si acaba
//     en silencio. Si desemboca directamente en una nota es la consonante que
//     abre la sílaba y no se toca. La respiración termina al caer al silencio.
//  4. Protección de ataques: nunca se atenúan los 80 ms anteriores al comienzo
//     de una nota, donde suelen ir las consonantes que abren la sílaba.
//  5. La atenuación entra y sale con fundidos de coseno que caben DENTRO de la
//     respiración, así que la voz de alrededor no se toca y no hay saltos.
//     Para poder ver el final de la respiración y el siguiente ataque, el audio
//     se retrasa (lookahead); el plugin informa a Logic de ese retardo.
//
// La "separación en dos componentes" es una máscara temporal m(t) entre 0 y 1:
// voz = x * (1 - m), respiración = x * m. La salida normal es
// voz + respiración * 10^(-Reducción/20); el modo Escucha saca solo la respiración.

#include "Fft.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>
#include <cstdio>
#include <cstdlib>

namespace debreath
{

struct Settings
{
    float sensitivity = 50.0f;   // 0..100 %: cuánto se considera respiración
    float reductionDb = 9.0f;    // 0..24 dB de atenuación de cada respiración
    bool  listenBreaths = false; // true: solo suenan las respiraciones detectadas
    float fadeMs = 20.0f;        // 5..40 ms: duración de los fundidos de entrada y salida
    int   roomMode = 1;          // 0 = sin room tone, 1 = Auto (aprende solo), 2 = perfil aprendido
    float roomLevelDb = 0.0f;    // -12..+6 dB sobre el nivel de la sala
    bool  breathsOn = true;      // atenuar respiraciones
    bool  essOn = false;         // de-esser: atenuar los agudos de las eses
    float essReductionDb = 6.0f; // 0..12 dB que bajan los agudos de cada "s"
    float essSensitivity = 50.0f;// 0..100 %: cuánto se considera "s"
    bool  tkOn = false;          // atenuar los golpes de t, k y ch
    float tkReductionDb = 4.0f;  // 0..12 dB que bajan sus agudos (desde ~1,5 kHz)
    float tkSensitivity = 50.0f; // 0..100 %
};

// Un punto de la gráfica de la interfaz: ~10 ms de audio ya alineado con la salida.
struct DisplayPoint
{
    float inputPeak = 0.0f;  // pico de la entrada (retrasada, sin procesar)
    float outputPeak = 0.0f; // pico de la salida
    float mask = 0.0f;       // máscara de respiración máxima en el tramo (0..1)
    float essMask = 0.0f;    // máscara de eses máxima en el tramo (0..1)
    float tkMask = 0.0f;     // máscara de t/k/ch máxima en el tramo (0..1)
};

struct FrameFeatures
{
    float levelDb = -120.0f;
    float periodicity = 0.0f;   // 0 ruido .. 1 tono puro (suavizada)
    float flatness = 0.0f;      // 0 tonal .. ~0.56 ruido blanco (suavizada)
    float sibilanceDb = -60.0f; // energía >5 kHz frente a 200 Hz..5 kHz
    bool  voiced = false;
    bool  candidate = false;
};

class BreathEngine
{
public:
    static constexpr int maxChannels = 8;
    static constexpr float maxFadeMs = 30.0f;
    static constexpr float onsetGuardMs = 40.0f;
    static constexpr float extendBackMs = 20.0f;
    static constexpr float confirmMs = 40.0f;

    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate > 0.0 ? sampleRate : 44100.0;
        channels = std::clamp (numChannels, 1, maxChannels);

        // Trama: potencia de 2 más cercana a 30 ms (1024 a 44,1/48 kHz, 2048 a 88,2/96 kHz).
        frameSize = 256;
        while (frameSize * 2 <= 8192 && std::abs (frameSize * 2 - fs * 0.030) < std::abs (frameSize - fs * 0.030))
            frameSize *= 2;
        hop = frameSize / 4;

        confirmHops = (int) std::ceil (confirmMs * 0.001 * fs / hop);
        guardHops   = (int) std::ceil (onsetGuardMs * 0.001 * fs / hop);
        fadeHops    = (int) std::ceil (maxFadeMs * 0.001 * fs / hop);
        longRunHops = (int) std::ceil (0.080 * fs / hop);
        shortRunHops = (int) std::ceil (0.150 * fs / hop);
        backHops    = (int) std::ceil (extendBackMs * 0.001 * fs / hop);
        bridgeHops  = (int) std::ceil (0.080 * fs / hop); // huecos de hasta 80 ms
        displayStride = std::max (1, (int) std::round (0.010 * fs));
        minRegionHops = std::min (fadeHops, (int) std::ceil (0.060 * fs / hop)); // 60 ms

        // Retardo: centro de la trama + lo que hay que ver por delante de cada muestra
        // (decisión confirmada, ataque siguiente y final del fundido) + margen.
        // Una respiración larga se confirma 150 ms después de empezar y luego se
        // alarga hacia atrás hasta su comienzo suave: todo eso tiene que estar
        // decidido antes de que suene, para no dejarla a medias.
        delaySamples = frameSize / 2
                     + (std::max (longRunHops + maxGap + 1, guardHops + 1) + backHops + fadeHops + 1) * hop;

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
        windowAcInv.assign ((size_t) frameSize, 0.0f);
        for (int lag = 0; lag < frameSize; ++lag)
            windowAcInv[(size_t) lag] = windowAc[(size_t) lag] > 1.0e-9f ? windowAc[0] / windowAc[(size_t) lag] : 0.0f;

        essRampSamples = 0.003 * fs;
        sibRing.assign (ringSize, 0.0f);

        // T, K, CH: paso alto de fase lineal más bajo (~1,5 kHz) y detector rápido
        // propio (envolventes de ~2 ms evaluadas cada milisegundo).
        tkLen = 2 * (int) std::round (0.0025 * fs) + 1;
        tkHalf = tkLen / 2;
        tkFir.assign ((size_t) tkLen, 0.0f);
        {
            const double fc = 1500.0 / fs;
            double sum = 0.0;
            for (int i = 0; i < tkLen; ++i)
            {
                const double t = i - tkHalf;
                const double sinc = t == 0.0 ? 2.0 * fc : std::sin (2.0 * pi * fc * t) / (pi * t);
                const double w = 0.42 - 0.5 * std::cos (2.0 * pi * i / (tkLen - 1)) + 0.08 * std::cos (4.0 * pi * i / (tkLen - 1));
                tkFir[(size_t) i] = (float) (sinc * w);
                sum += sinc * w;
            }
            for (auto& c : tkFir) c = (float) (-c / sum);
            tkFir[(size_t) tkHalf] += 1.0f;
        }
        tkHist.assign ((size_t) channels * (size_t) tkLen * 2, 0.0f);
        tkDelay = std::max (1, delaySamples - tkHalf);
        tkRing.assign ((size_t) channels * (size_t) tkDelay, 0.0f);
        msSamples = std::max (1, (int) std::round (fs * 0.001));
        tkMarks.assign (tkMarkSize, 0);
        hfDom.assign (tkMarkSize, 0);
        tkEnvCoef = (float) std::exp (-1.0 / (0.002 * fs));
        setBiquad (detHp, 1500.0, true);
        setBiquad (detLp, 1200.0, false);
        minEssHops = (int) std::ceil (0.030 * fs / hop);

        analysisRing.assign ((size_t) frameSize, 0.0f);
        delayRing.assign ((size_t) channels * (size_t) delaySamples, 0.0f);
        breathRing.assign (ringSize, 0);
        voicedRing.assign (ringSize, 0);
        softRing.assign (ringSize, 0);
        levelRing.assign (ringSize, -120.0f);

        // Room tone: perfil de potencia de la sala por bin y síntesis por solapamiento.
        roomBins = frameSize + 1; // bins 0..N de la FFT de 2N
        if ((int) roomProfile.size() != roomBins) { roomProfile.assign ((size_t) roomBins, 0.0f); learnedValid = false; }
        autoProfile.assign ((size_t) roomBins, 0.0f);
        framePower.assign ((size_t) roomBins, 0.0f);
        learnProfile.assign ((size_t) roomBins, 0.0f);
        roomSpectrum.assign ((size_t) frameSize * 2, {});
        synthAcc.assign ((size_t) frameSize, 0.0f);
        roomMag.assign ((size_t) frameSize, 0.0f);
        magSource = nullptr;
        phasors.resize (phasorCount);
        for (int i = 0; i < phasorCount; ++i)
            phasors[(size_t) i] = std::polar (1.0f, 6.28318530718f * (float) i / (float) phasorCount);
        synthFifo.assign ((size_t) frameSize * 2, 0.0f);
        // Escala para que el ruido sintetizado tenga la misma potencia que la sala.
        synthScale = (float) (std::sqrt (2.0 * frameSize * hop) / windowPower);

        reset();
    }

    void reset()
    {
        std::fill (analysisRing.begin(), analysisRing.end(), 0.0f);
        std::fill (delayRing.begin(), delayRing.end(), 0.0f);
        std::fill (sibRing.begin(), sibRing.end(), 0.0f);
        resetTk();
        essMask = 0.0f; essSmooth = 0.0f; essCacheHop = -1; essCacheDone = -1; essEdgeFirst = essEdgeLast = essEdgeDone = -1; sibRunHops = 0; sibActive = false;
        breathEnable = settings.breathsOn ? 1.0f : 0.0f; essEnable = settings.essOn ? 1.0f : 0.0f;
        std::fill (breathRing.begin(), breathRing.end(), (unsigned char) 0);
        std::fill (voicedRing.begin(), voicedRing.end(), (unsigned char) 0);
        std::fill (softRing.begin(), softRing.end(), (unsigned char) 0);
        std::fill (synthAcc.begin(), synthAcc.end(), 0.0f);
        std::fill (synthFifo.begin(), synthFifo.end(), 0.0f);
        synthRead = 0;
        synthWrite = hop; // la primera muestra lista llega tras un salto
        if (! learnedValid) { std::fill (roomProfile.begin(), roomProfile.end(), 0.0f); roomFrames = 0; }
        autoFrames = 0;
        autoLevelDb = -120.0f;
        std::fill (autoProfile.begin(), autoProfile.end(), 0.0f);
        tailActive = false;
        hopsSinceSibilant = 1 << 20;
        runAfterSibilant = false;
        lastMarkedHop = -1000000;
        magSource = nullptr;
        analysisPos = 0;
        delayPos = 0;
        samplesSeen = 0;
        hopCounter = 0;
        hopsDone = 0;
        runHops = 0;
        gapHops = 0;
        runStart = 0;
        runConfirmed = false;
        hopsSinceVoiced = 1 << 20;
        voiceLevelDb = initialVoiceDb;
        floorDb = 0.0f;
        floorInitialised = false;
        for (auto& v : periodHistory) v = 0.0f;
        for (auto& v : flatHistory) v = 0.0f;
        historyPos = 0;
        inRegion = false;
        skipRegion = false;
        cacheHop = -1;
        cacheHopsDone = -1;
        regionStart = 0;
        mask = 0.0f;
        last = {};
        pending = {};
        pendingCount = 0;
    }

    void setSettings (const Settings& s) { settings = s; }

    // Retardo que el host debe compensar.
    int getLatencySamples() const noexcept { return delaySamples; }

    // --- Room tone -----------------------------------------------------------
    // Aprender: mientras está activo, se promedia el ruido de la sala de los
    // tramos sin voz ni respiración. Al pararlo, ese perfil queda fijo (modo Aprendido).
    void setLearning (bool on) noexcept
    {
        if (on && ! learning) { std::fill (learnProfile.begin(), learnProfile.end(), 0.0f); learnFrames = 0; }
        if (! on && learning && learnFrames >= minRoomFrames())
        {
            roomProfile = learnProfile;
            roomFrames = learnFrames;
            learnedValid = true;
        }
        learning = on;
    }
    bool isLearning() const noexcept { return learning; }
    bool hasLearnedProfile() const noexcept { return learnedValid; }
    // Perfil aprendido para guardarlo con el proyecto (potencia por bin).
    std::vector<float> getLearnedProfile() const { return learnedValid ? roomProfile : std::vector<float> {}; }
    const std::vector<float>& getLearnedProfileRef() const noexcept { return roomProfile; }
    void setLearnedProfile (const std::vector<float>& p)
    {
        if ((int) p.size() == roomBins) { roomProfile = p; learnedValid = true; roomFrames = minRoomFrames(); }
    }
    // Nivel (dBFS) del room tone que se está usando, o -120 si aún no hay perfil.
    float getRoomLevelDb() const noexcept { return roomLevelDb.load (std::memory_order_relaxed); }
    float getLearnProgress() const noexcept { return std::min (1.0f, (float) learnFrames / (float) std::max (1, minRoomFrames())); }

    // Procesa en el sitio. 'data' tiene 'numChannels' punteros con 'numSamples' muestras.
    void process (float* const* data, int numChannels, int numSamples) noexcept
    {
        const int nch = std::min (numChannels, channels);
        const float reductionDb = std::clamp (settings.reductionDb, 0.0f, 60.0f);
        const double fadeSamples = std::max (1.0, std::clamp ((double) settings.fadeMs, 5.0, (double) maxFadeMs) * 0.001 * fs);
        const int stride = delaySamples; // anillo de D muestras = retardo exacto de D
        const bool breaths = settings.breathsOn;
        const bool ess = settings.essOn;   // el filtro de agudos corre siempre: al activar no quedan restos viejos
        const float essDb = std::clamp (settings.essReductionDb, 0.0f, 24.0f);
        const bool listen = settings.listenBreaths;
        // Los botones Respiraciones / Eses entran y salen en 20 ms (sin clics).
        const float enStep = (float) (1.0 / (0.020 * fs));
        const bool tk = settings.tkOn;
        const float tkDb = std::clamp (settings.tkReductionDb, 0.0f, 24.0f);
        if (tk && ! tkWasOn) { std::fill (tkHist.begin(), tkHist.end(), 0.0f); std::fill (tkRing.begin(), tkRing.end(), 0.0f); }
        tkWasOn = tk;

        for (int n = 0; n < numSamples; ++n)
        {
            // 1. Análisis (sobre la señal sin retrasar).
            float mono = 0.0f;
            for (int ch = 0; ch < nch; ++ch)
                mono += data[ch][n];
            mono /= (float) std::max (1, nch);

            analysisRing[(size_t) analysisPos] = mono;
            detectTk (mono);
            analysisPos = (analysisPos + 1) % frameSize;
            ++samplesSeen;

            // El room tone se genera a mitad de salto para repartir el trabajo.
            if (hopCounter == hop / 2 - 1 && samplesSeen > frameSize)
                synthesiseRoomFrame();
            if (++hopCounter >= hop)
            {
                hopCounter = 0;
                if (samplesSeen >= frameSize)
                    analyseFrame();
                ++hopsDone;
            }

            // 2. Máscaras para la muestra que sale ahora.
            const long long playIndex = samplesSeen - 1 - delaySamples;
            breathEnable = breaths ? std::min (1.0f, breathEnable + enStep) : std::max (0.0f, breathEnable - enStep);
            essEnable = ess ? std::min (1.0f, essEnable + enStep) : std::max (0.0f, essEnable - enStep);
            // La máscara de respiración se calcula siempre: el botón T·K·CH la usa para no
            // tomar el arranque de una respiración por un golpe.
            const float breathRaw = maskFor (playIndex, fadeSamples);
            mask = breathRaw * breathEnable;
            tkEnable = tk ? std::min (1.0f, tkEnable + enStep) : std::max (0.0f, tkEnable - enStep);
            const float essRaw = (essEnable > 0.0f || tkEnable > 0.0f) ? essMaskFor (playIndex) : 0.0f;
            const float essTarget = essRaw * essEnable;
            // Una "s" larga es cosa del botón Eses: el de t/k/ch no la toca. Una corta (30-40 ms,
            // a menudo una ch o una t con aire) la baja Eses si está activo y si no, T·K·CH.
            const float essOwn = std::max (essRaw * essEnable, essRunLong ? essRaw : 0.0f);
            tkMask = tkEnable > 0.0f ? tkMaskFor (playIndex) * tkEnable * (1.0f - essOwn) * (1.0f - breathRaw) : 0.0f;
            essMask = essTarget;

            // 3. Línea de retardo y ganancia.
            const float outGain = listen ? mask
                                         : (mask > 0.0f ? dbToGain (-reductionDb * mask) : 1.0f);
            // De-esser: los agudos de la "s" bajan exactamente essDb (sin compresión).
            // La ese baja entera (todas las frecuencias), sin cambiar su timbre.
            const float essGain = listen ? 1.0f : (essMask > 0.0f ? dbToGain (-essDb * essMask) : 1.0f);
            const float tkCut = listen ? 0.0f : (tkMask > 0.0f ? 1.0f - dbToGain (-tkDb * tkMask) : 0.0f);
            const bool runTk = tk || tkEnable > 0.0f;
            // Room tone: rellena exactamente la potencia de sala que quita la atenuación,
            // así el fondo no "se cae" durante la respiración.
            const float room = nextRoomSample();
            const float fill = (! listen && settings.roomMode != 0 && outGain < 1.0f)
                                   ? room * std::sqrt (std::max (0.0f, 1.0f - outGain * outGain)) : 0.0f;
            float inPeak = 0.0f, outPeak = 0.0f;
            for (int ch = 0; ch < nch; ++ch)
            {
                // Agudos desde ~1,5 kHz para t, k y ch (solo mientras el botón está activo).
                float tkOut = 0.0f;
                if (runTk)
                {
                    float* hist = &tkHist[(size_t) ch * (size_t) tkLen * 2];
                    hist[tkPos] = hist[tkPos + tkLen] = data[ch][n];
                    const float* x = hist + tkPos + 1;
                    float acc = tkFir[(size_t) tkHalf] * x[tkHalf];
                    for (int k = 0; k < tkHalf; ++k)
                        acc += tkFir[(size_t) k] * (x[k] + x[tkLen - 1 - k]);
                    float& tslot = tkRing[(size_t) (ch * tkDelay + tkRPos)];
                    tkOut = tslot;
                    tslot = acc;
                }

                float& slot = delayRing[(size_t) (ch * stride + delayPos)];
                const float delayed = slot;
                slot = data[ch][n];
                data[ch][n] = listen ? delayed * (outGain + essMask) + tkOut * tkMask
                                     : (delayed - tkOut * tkCut) * essGain * outGain + fill;
                inPeak = std::max (inPeak, std::abs (delayed));
                outPeak = std::max (outPeak, std::abs (data[ch][n]));
            }
            delayPos = (delayPos + 1) % stride;
            if (runTk) { tkPos = (tkPos + 1) % tkLen; tkRPos = (tkRPos + 1) % tkDelay; }

            // 4. Datos para la gráfica (solo lectura del audio, no lo cambia).
            pending.inputPeak = std::max (pending.inputPeak, inPeak);
            pending.outputPeak = std::max (pending.outputPeak, outPeak);
            pending.mask = std::max (pending.mask, mask);
            pending.essMask = std::max (pending.essMask, essMask);
            pending.tkMask = std::max (pending.tkMask, tkMask);
            if (++pendingCount >= displayStride)
            {
                auto& slotD = displayRing[displayWrite.load (std::memory_order_relaxed) % displayRingSize];
                slotD.inputPeak.store (pending.inputPeak, std::memory_order_relaxed);
                slotD.outputPeak.store (pending.outputPeak, std::memory_order_relaxed);
                slotD.mask.store (pending.mask, std::memory_order_relaxed);
                slotD.essMask.store (pending.essMask, std::memory_order_relaxed);
                slotD.tkMask.store (pending.tkMask, std::memory_order_relaxed);
                displayWrite.fetch_add (1, std::memory_order_release);
                pending = {};
                pendingCount = 0;
            }
        }

        for (int ch = nch; ch < numChannels; ++ch)
            std::fill (data[ch], data[ch] + numSamples, 0.0f);
    }

    // Lecturas para la interfaz y las pruebas.
    float getMask() const noexcept { return mask; }
    float getGainReductionDb() const noexcept
    {
        return settings.listenBreaths ? 0.0f : std::clamp (settings.reductionDb, 0.0f, 60.0f) * mask;
    }
    float getEssMask() const noexcept { return essMask; }
    float getTkMask() const noexcept { return tkMask; }
    float getTkReductionDb() const noexcept
    {
        return settings.listenBreaths ? 0.0f : std::clamp (settings.tkReductionDb, 0.0f, 24.0f) * tkMask;
    }
    float getEssReductionDb() const noexcept
    {
        return settings.listenBreaths ? 0.0f : std::clamp (settings.essReductionDb, 0.0f, 24.0f) * essMask;
    }
    const FrameFeatures& getLastFeatures() const noexcept { return last; }
    float getVoiceLevelDb() const noexcept { return voiceLevelDb; }
    float getFloorDb() const noexcept { return floorDb; }
    int getFrameSize() const noexcept { return frameSize; }
    int getHopSize() const noexcept { return hop; }
    long long getHopsDone() const noexcept { return hopsDone; }

    // Gráfica: el hilo de audio escribe un punto cada ~10 ms; la interfaz los lee
    // con su propio contador (se pierden los más viejos si tarda demasiado).
    static constexpr unsigned displayRingSize = 1024;
    unsigned getDisplayWriteCount() const noexcept { return displayWrite.load (std::memory_order_acquire); }
    DisplayPoint getDisplayPoint (unsigned index) const noexcept
    {
        const auto& d = displayRing[index % displayRingSize];
        return { d.inputPeak.load (std::memory_order_relaxed), d.outputPeak.load (std::memory_order_relaxed),
                 d.mask.load (std::memory_order_relaxed), d.essMask.load (std::memory_order_relaxed),
                 d.tkMask.load (std::memory_order_relaxed) };
    }
    double getDisplayPointSeconds() const noexcept { return displayStride / fs; }

private:
    static float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }

    // Salto cuya trama está centrada más cerca de la muestra 'index'. La trama
    // analizada tras el salto h termina en (h+1)*hop - 1, centro (h+1)*hop - N/2.
    long long hopFor (long long index) const noexcept
    {
        return (long long) std::llround ((double) (index + frameSize / 2) / hop) - 1;
    }
    long long hopCentre (long long h) const noexcept { return (h + 1) * hop - frameSize / 2; }

    bool known (long long h) const noexcept { return h >= 0 && h < hopsDone && hopsDone - h < ringSize - 1; }
    bool breathAt (long long h) const noexcept { return known (h) && breathRing[(size_t) (h % ringSize)] != 0; }
    bool voicedAt (long long h) const noexcept { return known (h) && voicedRing[(size_t) (h % ringSize)] != 0; }

    // Respiración confirmada y sin un ataque de nota en los 80 ms siguientes.
    // Un hueco corto sin voz entre dos tramos de la misma respiración (un chasquido
    // de labios, por ejemplo) se rellena para que la ganancia no suba y baje.
    bool bridgedBreathAt (long long h) const noexcept
    {
        if (breathAt (h)) return true;
        if (voicedAt (h)) return false;
        int back = 0, ahead = 0;
        while (back < bridgeHops && ! breathAt (h - back - 1)) { if (voicedAt (h - back - 1)) return false; ++back; }
        if (back >= bridgeHops) return false;
        while (ahead < bridgeHops && ! breathAt (h + ahead + 1)) { if (voicedAt (h + ahead + 1)) return false; ++ahead; }
        return ahead < bridgeHops && back + ahead + 1 <= bridgeHops;
    }

    bool maskedHop (long long h) const noexcept
    {
        if (! bridgedBreathAt (h)) return false;
        for (int k = 1; k <= guardHops; ++k) // los 80 ms siguientes
            if (voicedAt (h + k)) return false;
        return true;
    }

    float maskFor (long long index, double fadeSamples) noexcept
    {
        if (index < 0) { inRegion = false; return 0.0f; }

        const long long h = hopFor (index);
        // Las marcas solo cambian al analizar un salto nuevo: se recalcula una vez
        // por salto, no en cada muestra.
        if (h != cacheHop || hopsDone != cacheHopsDone)
        {
            cacheHop = h;
            cacheHopsDone = hopsDone;
            cacheMasked = maskedHop (h);
            cacheLastHop = h;
            cacheAhead = 0;
            if (cacheMasked)
                while (cacheAhead < fadeHops && maskedHop (cacheLastHop + 1)) { ++cacheLastHop; ++cacheAhead; }
        }
        if (! cacheMasked) { inRegion = false; return 0.0f; }
        const long long lastHop = cacheLastHop;
        const int ahead = cacheAhead;

        if (! inRegion)
        {
            inRegion = true;
            regionStart = index;
            // Lo que queda tras la protección de ataques puede ser un resto de pocos
            // milisegundos: no vale la pena atenuarlo y solo añadiría un bache.
            skipRegion = ahead < fadeHops && (lastHop - h + 1) < minRegionHops;
        }
        if (skipRegion) return 0.0f;
        const double regionEnd = (double) (hopCentre (lastHop) + hop / 2);
        const double fromStart = (double) (index - regionStart);
        const double toEnd = regionEnd - (double) index;

        const double x = std::clamp (std::min (fromStart, toEnd) / fadeSamples, 0.0, 1.0);
        return (float) (0.5 - 0.5 * std::cos (3.14159265358979323846 * x));
    }

    // Máscara de eses para la muestra 'index': 1 en toda la "s" (ganancia fija, como
    // bajar un fader) y rampas de coseno de 4 ms DENTRO de sus bordes, para no tocar
    // la vocal de al lado. Nada de seguir el nivel: así no suena a limitador.
    float sibAt (long long h) const noexcept { return known (h) ? sibRing[(size_t) (h % ringSize)] : 0.0f; }
    float essMaskFor (long long index) noexcept
    {
        if (index < 0) return 0.0f;
        const long long h = hopFor (index);
        if (h != essCacheHop || hopsDone != essCacheDone)
        {
            essCacheHop = h;
            essCacheDone = hopsDone;
            essIn = sibAt (h) > 0.5f;
            long long seed = h;
            // Fuera de la ese: si hay una a pocos saltos (huecos, o el borde afinado y la
            // rampa que caen fuera de sus tramas), se toma esa.
            for (int k = 1; k <= 4 && ! essIn; ++k)
            {
                if (sibAt (h - k) > 0.5f) { essIn = true; seed = h - k; }
                else if (sibAt (h + k) > 0.5f) { essIn = true; seed = h + k; }
            }
            if (essIn)
            {
                essFirst = seed; essLast = seed;
                // Huecos de hasta 2 saltos (~10 ms) dentro de la misma ese no la parten.
                auto on = [this] (long long k) { return sibAt (k) > 0.5f; };
                for (;;)
                {
                    if (h - essFirst >= 64) break;
                    if (on (essFirst - 1)) --essFirst;
                    else if (on (essFirst - 2) && ! voicedAt (essFirst - 1)) essFirst -= 2;
                    else if (on (essFirst - 3) && ! voicedAt (essFirst - 1) && ! voicedAt (essFirst - 2)) essFirst -= 3;
                    else break;
                }
                for (;;)
                {
                    if (essLast - h >= 64) break;
                    if (on (essLast + 1)) ++essLast;
                    else if (on (essLast + 2) && ! voicedAt (essLast + 1)) essLast += 2;
                    else if (on (essLast + 3) && ! voicedAt (essLast + 1) && ! voicedAt (essLast + 2)) essLast += 3;
                    else break;
                }
            }
        }
        if (! essIn) return 0.0f;
        if (essFirst != essEdgeFirst || essLast != essEdgeLast || hopsDone != essEdgeDone)
        {
            // Las tramas son de 21 ms: el borde se afina al milisegundo con el detector
            // rápido, avanzando hacia fuera (hasta 16 ms) mientras los agudos dominen y
            // hacia dentro mientras no lo hagan. La rampa (3 ms) queda FUERA del borde
            // afinado, así la ese suena atenuada desde su primer milisegundo.
            essEdgeFirst = essFirst; essEdgeLast = essLast; essEdgeDone = hopsDone;
            essRunLong = (essLast - essFirst + 1) * hop >= 0.040 * fs;
            auto dom = [this] (long long m) { return m >= 0 && m < tkMs && tkMs - m < tkMarkSize - 1 && hfDom[(size_t) (m % tkMarkSize)] != 0; };
            long long a = (hopCentre (essFirst) - hop / 2) / msSamples;
            long long b = (hopCentre (essLast) + hop / 2) / msSamples;
            int k = 0;
            while (k < 16 && dom (a - 1)) { --a; ++k; }
            k = 0;
            while (k < 8 && a < b && ! dom (a)) { ++a; ++k; }
            k = 0;
            while (k < 16 && dom (b)) { ++b; ++k; }
            k = 0;
            while (k < 8 && b > a && ! dom (b - 1)) { --b; ++k; }
            essStart = (double) ((a - 2) * msSamples); // las envolventes llegan ~2 ms tarde
            essEnd = (double) (b * msSamples);
        }
        const double x = std::clamp (std::min ((double) index - (essStart - essRampSamples), (essEnd + essRampSamples) - (double) index) / essRampSamples, 0.0, 1.0);
        return (float) (0.5 - 0.5 * std::cos (3.14159265358979 * x));
    }

    // --- T, K, CH --------------------------------------------------------------
    struct Biquad { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
                    float run (float x) noexcept { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    void setBiquad (Biquad& q, double f0, bool highpass) const noexcept
    {
        const double w = 2.0 * 3.14159265358979 * f0 / fs, c = std::cos (w), a = std::sin (w) / (2.0 * 0.7071);
        const double a0 = 1.0 + a;
        const double b0 = highpass ? (1.0 + c) / 2.0 : (1.0 - c) / 2.0;
        const double b1 = highpass ? -(1.0 + c) : 1.0 - c;
        q.b0 = (float) (b0 / a0); q.b1 = (float) (b1 / a0); q.b2 = (float) (b0 / a0);
        q.a1 = (float) (-2.0 * c / a0); q.a2 = (float) ((1.0 - a) / a0);
        q.z1 = q.z2 = 0.0f;
    }
    void resetTk() noexcept
    {
        std::fill (tkHist.begin(), tkHist.end(), 0.0f);
        std::fill (tkRing.begin(), tkRing.end(), 0.0f);
        std::fill (tkMarks.begin(), tkMarks.end(), (unsigned char) 0);
        std::fill (hfDom.begin(), hfDom.end(), (unsigned char) 0);
        for (auto& v : hfHistDb) v = -120.0f;
        tkPos = tkRPos = 0; tkMs = 0; tkMsCount = 0; hfEnv = lfEnv = 0.0f; tkBurst = 0; tkMask = 0.0f;
        tkEnable = settings.tkOn ? 1.0f : 0.0f; tkWasOn = settings.tkOn;
        detHp.z1 = detHp.z2 = detLp.z1 = detLp.z2 = 0.0f;
    }

    // Cada milisegundo: un golpe es una subida brusca de los agudos (>1,5 kHz) tras
    // un hueco o algo mucho más flojo (la oclusión de la t, k o ch), con los agudos
    // por encima de los graves y nivel de voz. Dura mientras los agudos dominen
    // (máx. 150 ms); al llegar la vocal se deja libre su comienzo.
    void detectTk (float x) noexcept
    {
        const float h = detHp.run (x), l = detLp.run (x);
        hfEnv = h * h + tkEnvCoef * (hfEnv - h * h);
        lfEnv = l * l + tkEnvCoef * (lfEnv - l * l);
        if (++tkMsCount < msSamples) return;
        tkMsCount = 0;
        const long long ms = tkMs++;
        const float hDb = 10.0f * std::log10 (hfEnv + 1.0e-14f), lDb = 10.0f * std::log10 (lfEnv + 1.0e-14f);
        float prevMin = 0.0f;
        for (int k = 4; k < hfHistSize; ++k) prevMin = std::min (prevMin, hfHistDb[(size_t) ((ms - k) % hfHistSize + hfHistSize) % hfHistSize]);
        hfHistDb[(size_t) (ms % hfHistSize)] = hDb;
        // Para afinar los bordes de las eses al milisegundo: ¿dominan los agudos?
        hfDom[(size_t) (ms % tkMarkSize)] = (hDb > lDb && hDb > floorDb + 6.0f) ? 1 : 0;

        const float ts = std::clamp (settings.tkSensitivity, 0.0f, 100.0f) / 100.0f;
        const float riseDb = 18.0f - 12.0f * ts;   // 50 % -> 12 dB de subida
        const float overLf = 6.0f - 6.0f * ts;     // 50 % -> agudos 3 dB sobre los graves
        const bool loud = hDb > floorDb + 10.0f && hDb > voiceLevelDb - 45.0f && hDb > -80.0f;
        bool on = false;
        if (tkBurst == 0)
            on = loud && hDb - prevMin >= riseDb && hDb > lDb + overLf;
        else
        {
            on = loud && hDb > lDb - 3.0f && hDb > tkPeakDb - 24.0f;
            // Más de 130 ms de agudos no es una t, k ni ch (es aire o una fricativa larga):
            // se borra entero (aún no ha sonado: el lookahead es de ~165 ms).
            if (on && tkBurst >= tkMaxMs)
            {
                for (int k = 1; k <= tkBurst; ++k) tkMarks[(size_t) ((ms - k) % tkMarkSize)] = 0;
                tkMarks[(size_t) (ms % tkMarkSize)] = 0;
                ++tkBurst;
                return;
            }
            if (tkBurst > tkMaxMs) { if (! on) tkBurst = 0; tkMarks[(size_t) (ms % tkMarkSize)] = 0; return; }
            if (! on && lDb > hDb)
                for (int k = 1; k <= 3 && k <= tkBurst; ++k) tkMarks[(size_t) ((ms - k) % tkMarkSize)] = 0; // la vocal arranca limpia
        }
        if (on) { tkPeakDb = tkBurst == 0 ? hDb : std::max (tkPeakDb, hDb); ++tkBurst; }
        else tkBurst = 0;
        tkMarks[(size_t) (ms % tkMarkSize)] = on ? 1 : 0;
    }
    // Entra 3 ms antes del golpe (hay lookahead) y sale en 4 ms, con curva de coseno.
    float tkMaskFor (long long index) const noexcept
    {
        if (index < 0) return 0.0f;
        const double p = (double) index / msSamples;
        const long long c = (long long) std::floor (p);
        float best = 0.0f;
        for (long long k = c - 4; k <= c + 3; ++k)
        {
            if (k < 0 || k >= tkMs || tkMs - k >= tkMarkSize - 1 || tkMarks[(size_t) (k % tkMarkSize)] == 0) continue;
            double v;
            if (p < (double) k) v = 1.0 - ((double) k - p) / 3.0;              // antes del golpe
            else if (p < (double) k + 1.0) v = 1.0;                            // dentro
            else v = 1.0 - (p - ((double) k + 1.0)) / 4.0;                     // después
            best = std::max (best, (float) v);
        }
        best = std::clamp (best, 0.0f, 1.0f);
        return best > 0.0f ? 0.5f - 0.5f * std::cos (3.14159265f * best) : 0.0f;
    }

    void setBreath (long long h, bool on) noexcept
    {
        breathRing[(size_t) (h % ringSize)] = on ? 1 : 0;
        if (on && h > lastMarkedHop) lastMarkedHop = h;
    }
    bool softAt (long long h) const noexcept { return known (h) && softRing[(size_t) (h % ringSize)] != 0; }

    // Alarga una respiración recién confirmada hacia atrás sobre su comienzo suave
    // (aire flojo por encima del fondo), hasta la voz, el silencio o la cola de la
    // nota anterior, sin tocar lo que ya ha sonado.
    void extendBack (long long from) noexcept
    {
        const long long playing = hopFor (samplesSeen - 1 - delaySamples);
        const long long limit = std::max (playing + fadeHops + 2, from - backHops);
        // Nunca sobre algo claramente más fuerte que la propia respiración (la
        // consonante final de la palabra anterior, por ejemplo).
        const float maxDb = runMaxDb + 3.0f;
        for (long long k = from - 1; k >= limit && softAt (k) && ! breathAt (k)
                                     && levelRing[(size_t) (k % ringSize)] <= maxDb; --k)
            setBreath (k, true);
    }

    int minRoomFrames() const noexcept { return (int) std::ceil (0.10 * fs / hop); } // 100 ms de sala

    void analyseFrame() noexcept
    {
        const long long h = hopsDone;
        setBreath (h, false);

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

        // Suma de logaritmos agrupando productos de 8 (un logaritmo cada 8 bins).
        double logSum = 0.0, linSum = 0.0, lowBand = 0.0, highBand = 0.0, prod = 1.0;
        int inProd = 0;
        for (int k = 1; k < fftSize / 2; ++k)
        {
            const double p = (double) std::norm (spectrum[(size_t) k]) + 1.0e-20;
            if (k >= lo && k <= hi)
            {
                prod *= p;
                if (++inProd == 8) { logSum += std::log (prod); prod = 1.0; inProd = 0; }
                linSum += p;
            }
            if (k >= lo && k < sibSplit) lowBand += p;
            else if (k >= sibSplit && k <= sibTop) highBand += p;
        }
        if (inProd > 0) logSum += std::log (prod);
        const int bands = hi - lo + 1;
        const float flatness = bands > 0 ? (float) (std::exp (logSum / bands) / (linSum / bands)) : 0.0f;
        f.sibilanceDb = 10.0f * (float) std::log10 ((highBand + 1.0e-20) / (lowBand + 1.0e-20));

        // Periodicidad: autocorrelación normalizada = IFFT(|X|^2), corregida por la ventana.
        for (int k = 0; k < fftSize; ++k)
            spectrum[(size_t) k] = { std::norm (spectrum[(size_t) k]), 0.0f };
        for (int k = 0; k < roomBins; ++k)
            framePower[(size_t) k] = spectrum[(size_t) k].real();
        fft.perform (spectrum.data(), true);

        const float r0 = spectrum[0].real();
        const float invR0 = r0 > 1.0e-12f ? 1.0f / r0 : 0.0f;
        float bestR = 0.0f;
        if (r0 > 1.0e-12f)
        {
            const int minLag = std::max (2, (int) (fs / 1000.0));
            const int maxLag = frameSize / 2;
            bool pastFirstDip = false;
            float prev = 1.0f;
            for (int lag = 1; lag <= maxLag; ++lag)
            {
                const float r = spectrum[(size_t) lag].real() * invR0 * windowAcInv[(size_t) lag];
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

        // Suavizado: mediana de 5 tramas para la periodicidad (el ruido da picos
        // sueltos) y media de 3 para la planitud.
        periodHistory[historyPos % 5] = std::clamp (bestR, 0.0f, 1.0f);
        flatHistory[historyPos % 3] = flatness;
        ++historyPos;
        float sorted[5];
        std::copy (std::begin (periodHistory), std::end (periodHistory), sorted);
        std::nth_element (sorted, sorted + 2, sorted + 5);
        f.periodicity = sorted[2];
        f.flatness = (flatHistory[0] + flatHistory[1] + flatHistory[2]) / 3.0f;

        // Seguimiento del ruido de fondo: baja rápido, sube despacio (3 dB/s).
        const float hopSeconds = (float) (hop / fs);
        // El silencio digital de una toma editada no es ruido de sala: no cuenta.
        if (f.levelDb < -90.0f) {}
        else if (! floorInitialised) { floorDb = f.levelDb; floorInitialised = true; }
        else if (f.levelDb < floorDb) floorDb = f.levelDb;
        else if (! last.voiced && hopsSinceVoiced > 2) floorDb += 3.0f * hopSeconds; // no sube mientras se canta

        // Nota cantada: periódica (la periodicidad cruda también, para reaccionar
        // rápido al ataque) y con nivel de voz, no de ruido de fondo.
        const float rawP = std::clamp (bestR, 0.0f, 1.0f);
        f.voiced = std::max (f.periodicity, rawP > 0.85f ? rawP : 0.0f) > 0.7f
                && f.levelDb > std::max (floorDb + 12.0f, voiceLevelDb - 30.0f);

        // Nivel de referencia de la voz cantada: sube al instante, cae 1,5 dB/s, nunca por debajo de -45 dBFS.
        if (f.voiced && f.levelDb > voiceLevelDb) voiceLevelDb = f.levelDb;
        else voiceLevelDb = std::max (-45.0f, voiceLevelDb - 1.5f * hopSeconds);

        voicedRing[(size_t) (h % ringSize)] = f.voiced ? 1 : 0;
        if (f.voiced) hopsSinceVoiced = 0;
        else if (hopsSinceVoiced < (1 << 20)) ++hopsSinceVoiced;

        // Umbrales a partir de la sensibilidad.
        const float s = std::clamp (settings.sensitivity, 0.0f, 100.0f) / 100.0f;
        const float dropDb      = 20.0f - 8.0f * s;   // cuánto más baja que la voz debe estar
        const float maxPeriod   = 0.45f + 0.20f * s;   // tolerancia a algo de tono
        const float minFlatness = 0.035f - 0.025f * s; // cuánto debe sonar a aire
        const float floorMargin = 6.0f - 3.0f * s;     // por encima del ruido de fondo
        const float maxSibDb    = -1.0f + 2.0f * s;    // más agudo que esto es una "s" (las respiraciones de las tomas reales quedan por debajo de -5 dB)
        const float protectMs   = 50.0f - 20.0f * s;   // tras el final de una nota (consonante final)
        const int   protectHops = (int) std::ceil (protectMs * 0.001f / hopSeconds);

        // Cola de la nota: tras una nota, mientras el sonido siga teniendo tono es
        // la vocal apagándose, no aire. Termina cuando el tono desaparece.
        if (f.voiced) tailActive = true;
        else if (tailActive && (f.periodicity < 0.6f || f.levelDb < floorDb + 3.0f)) tailActive = false;
        const bool inTail = ! f.voiced && tailActive;

        // Aire suave: lo que puede ser principio o final de una respiración aunque
        // no baste para empezar una (más flojo o algo más tonal).
        const bool soft = ! f.voiced && ! inTail
                       && f.levelDb > floorDb + 3.0f
                       && f.levelDb > -90.0f
                       && f.levelDb > voiceLevelDb - 55.0f // restos muy flojos no son respiración
                       && f.periodicity < 0.75f
                       && f.levelDb < voiceLevelDb - dropDb + 6.0f
                       && f.sibilanceDb < maxSibDb;
        softRing[(size_t) (h % ringSize)] = soft ? 1 : 0;
        levelRing[(size_t) (h % ringSize)] = f.levelDb;

        f.candidate = ! f.voiced
                   && f.levelDb > -80.0f
                   && f.levelDb > voiceLevelDb - 55.0f
                   && f.levelDb > floorDb + floorMargin
                   && f.levelDb < voiceLevelDb - dropDb
                   && f.periodicity < maxPeriod
                   && f.flatness > minFlatness
                   && f.sibilanceDb < maxSibDb
                   && ! inTail
                   && hopsSinceVoiced > protectHops;

        // Histéresis: dentro de una respiración ya confirmada basta con que no haya
        // nota cantada ni "s" y el nivel siga bajo. Así una trama algo más tonal o
        // más silenciosa no parte la respiración en trozos (bajadas y subidas bruscas).
        // Sigue hasta que el aire cae casi al ruido de fondo (la cola suave también
        // es respiración); una "s" o una nota la terminan.
        if (runConfirmed && ! f.candidate)
            f.candidate = soft;

        // Regiones. Una racha de tramas candidatas es respiración si:
        //  a) dura al menos 150 ms (ninguna consonante dura tanto), o
        //  b) dura al menos 40 ms y termina en silencio o en algo que no es voz.
        // Si una racha corta desemboca directamente en una nota cantada, es la
        // consonante que abre la sílaba ("s", "f"...) y se descarta entera.
        // Dentro de una respiración confirmada se toleran huecos de hasta 2 tramas.
        // Una "s" o "z" que se apaga deja un resto de aire: si la racha empieza
        // pegada a una sibilante, solo cuenta como respiración si es larga.
        if (! f.voiced && f.sibilanceDb >= maxSibDb && f.levelDb > floorDb + floorMargin) hopsSinceSibilant = 0;
        else if (hopsSinceSibilant < (1 << 20)) ++hopsSinceSibilant;

        if (f.candidate)
        {
            if (runHops == 0) { runStart = h; runAfterSibilant = hopsSinceSibilant <= 3; runMaxDb = f.levelDb; runTroughDb = f.levelDb; runTroughHop = h; }
            if (f.levelDb > runMaxDb) { runMaxDb = f.levelDb; runTroughDb = f.levelDb; runTroughHop = h; }
            else if (f.levelDb < runTroughDb) { runTroughDb = f.levelDb; runTroughHop = h; }
            ++runHops;
            if (runConfirmed)
            {
                for (long long k = h - gapHops; k <= h; ++k) setBreath (k, true); // rellena el hueco
            }
            else if (runHops >= longRunHops)
            {
                runConfirmed = true;
                for (long long k = runStart; k <= h; ++k) setBreath (k, true);
                extendBack (runStart);
            }
            gapHops = 0;
        }
        else if (runHops > 0)
        {
            ++gapHops;
            if (f.voiced || gapHops > maxGap)
            {
                // Si el sonido sube de golpe por encima de la racha, es el ataque de la
                // sílaba siguiente aunque la nota aún no haya arrancado.
                const bool endsInVoice = f.voiced || f.levelDb > runMaxDb + 6.0f;
                // Si el aire había caído casi a nada y antes de la nota vuelve a subir,
                // esa subida es la consonante que abre la sílaba: la respiración acaba
                // en el mínimo.
                // Una racha corta (< 150 ms) que desemboca en la nota es la consonante
                // que abre la sílaba aunque ya se hubiera confirmado: se desmarca entera
                // mientras no haya empezado a sonar.
                const long long playingNow = hopFor (samplesSeen - 1 - delaySamples);
                if (runConfirmed && endsInVoice && (h - gapHops - runStart + 1) < shortRunHops
                    && runStart > playingNow + fadeHops + 1)
                {
                    for (long long k = runStart; k <= h; ++k) setBreath (k, false);
                }
                else if (runConfirmed && endsInVoice)
                {
                    const long long end = h - gapHops;
                    long long minHop = end;
                    float minDb = 0.0f;
                    for (long long k = std::max (runStart, end - 2 * longRunHops); k <= end; ++k)
                        if (levelRing[(size_t) (k % ringSize)] < minDb) { minDb = levelRing[(size_t) (k % ringSize)]; minHop = k; }
                    float before = -120.0f, after = -120.0f;
                    for (long long k = runStart; k < minHop; ++k) before = std::max (before, levelRing[(size_t) (k % ringSize)]);
                    for (long long k = minHop + 1; k <= end; ++k) after = std::max (after, levelRing[(size_t) (k % ringSize)]);
                    if (before > minDb + 12.0f && after > minDb + 12.0f)
                        for (long long k = minHop + 1; k <= h; ++k) setBreath (k, false);
                }
                if (! runConfirmed && ! endsInVoice && ! runAfterSibilant && runHops >= confirmHops)
                {
                    for (long long k = runStart; k <= h - gapHops; ++k) setBreath (k, true);
                    extendBack (runStart);
                }
                runHops = 0;
                gapHops = 0;
                runConfirmed = false;
            }
        }

        // De-esser: cuánto es "s" esta trama (0..1). Agudos (5-12 kHz) por encima de
        // la banda media, con nivel de voz y no de ruido de fondo. Las vocales
        // cantadas quedan por debajo de -9 dB; las eses, por encima de 0 dB.
        {
            const float es = std::clamp (settings.essSensitivity, 0.0f, 100.0f) / 100.0f;
            const float thr = 3.0f - 12.0f * es; // 50 % -> -3 dB
            // Histéresis: empieza por encima del umbral y sigue hasta 6 dB por debajo,
            // para que una ese no se parta en trozos (la ganancia subiría y bajaría).
            float v = f.sibilanceDb >= (sibActive ? thr - 6.0f : thr) ? 1.0f : 0.0f;
            // Nunca sobre una nota: la ese se baja entera.
            // (una trama suelta "con tono" en plena ese, de agudos muy claros, no la corta).
            if ((f.voiced && f.sibilanceDb < thr + 6.0f) || f.levelDb < floorDb + 8.0f || f.levelDb < voiceLevelDb - 45.0f || f.levelDb < -75.0f) v = 0.0f;
            sibActive = v > 0.0f;
            sibRing[(size_t) (h % ringSize)] = v;
            // Una "t", "k" o "ch" da agudos de 5-35 ms: solo cuenta una "s" de 30 ms o más.
            if (v > 0.0f) ++sibRunHops;
            else
            {
                if (sibRunHops > 0 && sibRunHops < minEssHops)
                    for (long long k = h - sibRunHops; k < h; ++k) sibRing[(size_t) (k % ringSize)] = 0.0f;
                sibRunHops = 0;
            }
        }

        learnRoom (f, inTail, protectHops);
        last = f;
    }

    void learnRoom (const FrameFeatures& f, bool inTail, int protectHops) noexcept
    {
        // Aprendizaje del room tone: tramas de sala (sin voz, sin cola, sin aire,
        // cerca del ruido de fondo y no silencio digital).
        const bool roomFrame = ! f.voiced && ! inTail && ! f.candidate && ! runConfirmed && hopsSinceVoiced > protectHops
                            && f.levelDb < floorDb + 2.0f && f.levelDb > -110.0f;
        if (roomFrame)
        {
            // Media de ~1 s; si aparece una sala claramente más silenciosa (lo de antes
            // tenía algo de aire o de voz), se va hacia ella deprisa.
            float a = std::max ((float) (hop / fs) / 1.0f, 1.0f / (float) (autoFrames + 1));
            if (autoFrames > 0 && f.levelDb < autoLevelDb - 6.0f) a = std::max (a, 0.3f);
            autoLevelDb += a * (f.levelDb - autoLevelDb);
            for (int k = 0; k < roomBins; ++k)
                autoProfile[(size_t) k] += a * (framePower[(size_t) k] - autoProfile[(size_t) k]);
            ++autoFrames;
            if (learning)
            {
                const float b = 1.0f / (float) (learnFrames + 1); // media exacta de lo escuchado
                for (int k = 0; k < roomBins; ++k)
                    learnProfile[(size_t) k] += b * (framePower[(size_t) k] - learnProfile[(size_t) k]);
                ++learnFrames;
            }
        }

    }

    // Genera un salto de ruido con el espectro de la sala (fase aleatoria,
    // ventana de Hann y solapamiento) y lo deja en la cola de salida.
    void synthesiseRoomFrame() noexcept
    {
        const std::vector<float>* prof = nullptr;
        if (settings.roomMode == 2 && learnedValid) prof = &roomProfile;
        else if (settings.roomMode == 1 && autoFrames >= minRoomFrames()) prof = &autoProfile;
        // Solo hace falta ruido de sala si hay una respiración marcada en lo que
        // queda por sonar: el resto del tiempo no se calcula (ahorra CPU).
        const long long playing = hopFor (samplesSeen - 1 - delaySamples);
        const bool needed = ! settings.listenBreaths && lastMarkedHop >= playing - fadeHops - 4;
        // Magnitudes: raíz del perfil, recalculada cada 8 saltos (el perfil cambia despacio).
        if (prof != nullptr && (prof != magSource || --magCountdown <= 0))
        {
            magSource = prof;
            magCountdown = 8;
            double t = 0.0;
            for (int k = 1; k < frameSize; ++k)
            {
                const float pk = std::max (0.0f, (*prof)[(size_t) k]);
                roomMag[(size_t) k] = std::sqrt (pk);
                t += pk;
            }
            roomTotal = t;
        }
        if (prof != nullptr)
            roomLevelDb.store (10.0f * (float) std::log10 (std::max (2.0 * roomTotal / (windowPower * frameSize * 2.0), 1.0e-12)),
                               std::memory_order_relaxed);
        else
            roomLevelDb.store (-120.0f, std::memory_order_relaxed);
        if (! needed) prof = nullptr;

        if (prof != nullptr)
        {
            const int n2 = frameSize * 2;
            roomSpectrum[0] = {};
            roomSpectrum[(size_t) frameSize] = {};
            for (int k = 1; k < frameSize; ++k)
            {
                const auto& ph = phasors[(size_t) (nextRandomBits() & (phasorCount - 1))];
                roomSpectrum[(size_t) k] = ph * roomMag[(size_t) k];
                roomSpectrum[(size_t) (n2 - k)] = std::conj (roomSpectrum[(size_t) k]);
            }
            fft.perform (roomSpectrum.data(), true);
            const float g = synthScale * dbToGain (std::clamp (settings.roomLevelDb, -24.0f, 12.0f)) / (float) n2;
            for (int i = 0; i < frameSize; ++i)
                synthAcc[(size_t) i] += roomSpectrum[(size_t) i].real() * window[(size_t) i] * g;
        }

        // Los primeros 'hop' valores ya están completos: a la cola de salida.
        const int fifoSize = (int) synthFifo.size();
        for (int i = 0; i < hop; ++i)
        {
            synthFifo[(size_t) (synthWrite % fifoSize)] = synthAcc[(size_t) i];
            ++synthWrite;
        }
        std::copy (synthAcc.begin() + hop, synthAcc.end(), synthAcc.begin());
        std::fill (synthAcc.end() - hop, synthAcc.end(), 0.0f);
    }

    unsigned nextRandomBits() noexcept
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return rng >> 8;
    }

    float nextRoomSample() noexcept
    {
        if (synthRead >= synthWrite) return 0.0f;
        const float v = synthFifo[(size_t) (synthRead % (long long) synthFifo.size())];
        ++synthRead;
        return v;
    }

    static constexpr int ringSize = 512;
    // Referencia de voz antes de oír la primera nota: alta, para no perder la
    // respiración inicial de la toma.
    static constexpr float initialVoiceDb = -12.0f;

    Settings settings;
    Fft fft;

    double fs = 44100.0;
    int channels = 2;
    int frameSize = 1024, hop = 256;
    static constexpr int maxGap = 2; // tramas sueltas toleradas dentro de una respiración
    int confirmHops = 8, longRunHops = 15, shortRunHops = 28, bridgeHops = 15, backHops = 23, guardHops = 8, fadeHops = 8, minRegionHops = 6, delaySamples = 0;

    std::vector<float> window, windowAc, windowAcInv, analysisRing, delayRing;
    // De-esser
    std::vector<float> sibRing;
    float essMask = 0.0f, essSmooth = 0.0f;
    double essRampSamples = 192.0;
    bool essIn = false, sibActive = false;
    long long essFirst = 0, essLast = 0, essEdgeFirst = -1, essEdgeLast = -1, essEdgeDone = -1;
    double essStart = 0.0, essEnd = 0.0;
    bool essRunLong = false;
    long long essCacheHop = -1, essCacheDone = -1;
    int sibRunHops = 0, minEssHops = 8;
    float breathEnable = 1.0f, essEnable = 0.0f;
    // T, K, CH
    std::vector<float> tkFir, tkHist, tkRing;
    int tkLen = 241, tkHalf = 120, tkPos = 0, tkDelay = 1, tkRPos = 0, msSamples = 48, tkMsCount = 0, tkBurst = 0;
    static constexpr int tkMarkSize = 1024, hfHistSize = 32, tkMaxMs = 130;
    std::vector<unsigned char> tkMarks, hfDom;
    float hfHistDb[hfHistSize] {};
    long long tkMs = 0;
    float hfEnv = 0.0f, lfEnv = 0.0f, tkEnvCoef = 0.9f, tkPeakDb = -120.0f, tkMask = 0.0f, tkEnable = 0.0f;
    bool tkWasOn = false;
    Biquad detHp, detLp;
    std::vector<std::complex<float>> spectrum;
    std::vector<unsigned char> breathRing, voicedRing, softRing;
    std::vector<float> levelRing;
    bool tailActive = false;

    // Room tone
    int roomBins = 1025;
    std::vector<float> roomProfile, learnProfile, autoProfile, framePower;
    std::vector<std::complex<float>> roomSpectrum;
    std::vector<float> synthAcc, synthFifo;
    long long synthRead = 0, synthWrite = 0;
    float synthScale = 1.0f;
    static constexpr int phasorCount = 4096;
    std::vector<std::complex<float>> phasors;
    std::vector<float> roomMag;
    const std::vector<float>* magSource = nullptr;
    int magCountdown = 0;
    double roomTotal = 0.0;
    int roomFrames = 0, learnFrames = 0, autoFrames = 0;
    float autoLevelDb = -120.0f;
    bool learning = false, learnedValid = false;
    unsigned rng = 0x9e3779b9u;
    std::atomic<float> roomLevelDb { -120.0f };
    double windowPower = 1.0;

    int analysisPos = 0, delayPos = 0, hopCounter = 0;
    long long samplesSeen = 0, hopsDone = 0;
    int runHops = 0, gapHops = 0, hopsSinceVoiced = 0;
    long long runStart = 0;
    bool runConfirmed = false, runAfterSibilant = false;
    int hopsSinceSibilant = 1 << 20;
    float runMaxDb = -120.0f, runTroughDb = -120.0f;
    long long runTroughHop = 0, lastMarkedHop = -1000000;
    float periodHistory[5] {}, flatHistory[3] {};
    int historyPos = 0;
    float voiceLevelDb = -18.0f, floorDb = 0.0f;
    bool floorInitialised = false;

    bool inRegion = false, skipRegion = false, cacheMasked = false;
    long long cacheHop = -1, cacheHopsDone = -1, cacheLastHop = 0;
    int cacheAhead = 0;
    long long regionStart = 0;
    float mask = 0.0f;
    FrameFeatures last;

    struct AtomicPoint { std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f }, mask { 0.0f }, essMask { 0.0f }, tkMask { 0.0f }; };
    AtomicPoint displayRing[displayRingSize];
    std::atomic<unsigned> displayWrite { 0 };
    DisplayPoint pending;
    int pendingCount = 0, displayStride = 441;
};

} // namespace debreath
