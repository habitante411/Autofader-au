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
};

// Un punto de la gráfica de la interfaz: ~10 ms de audio ya alineado con la salida.
struct DisplayPoint
{
    float inputPeak = 0.0f;  // pico de la entrada (retrasada, sin procesar)
    float outputPeak = 0.0f; // pico de la salida
    float mask = 0.0f;       // máscara de respiración máxima en el tramo (0..1)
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
    static constexpr float maxFadeMs = 40.0f;
    static constexpr float onsetGuardMs = 40.0f;
    static constexpr float extendBackMs = 120.0f;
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
        longRunHops = (int) std::ceil (0.150 * fs / hop);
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
                     + (std::max (longRunHops + maxGap + 1, guardHops + 1) + backHops + fadeHops + 3) * hop;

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
        synthFifo.assign ((size_t) frameSize * 2, 0.0f);
        // Escala para que el ruido sintetizado tenga la misma potencia que la sala.
        synthScale = (float) (std::sqrt (2.0 * frameSize * hop) / windowPower);

        reset();
    }

    void reset()
    {
        std::fill (analysisRing.begin(), analysisRing.end(), 0.0f);
        std::fill (delayRing.begin(), delayRing.end(), 0.0f);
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

            // 2. Máscara para la muestra que sale ahora.
            mask = maskFor (samplesSeen - 1 - delaySamples, fadeSamples);

            // 3. Línea de retardo y ganancia.
            const float outGain = settings.listenBreaths ? mask
                                                         : dbToGain (-reductionDb * mask);
            // Room tone: rellena exactamente la potencia de sala que quita la atenuación,
            // así el fondo no "se cae" durante la respiración.
            const float room = nextRoomSample();
            const float fill = (! settings.listenBreaths && settings.roomMode != 0)
                                   ? room * std::sqrt (std::max (0.0f, 1.0f - outGain * outGain)) : 0.0f;
            float inPeak = 0.0f, outPeak = 0.0f;
            for (int ch = 0; ch < nch; ++ch)
            {
                float& slot = delayRing[(size_t) (ch * stride + delayPos)];
                const float delayed = slot;
                slot = data[ch][n];
                data[ch][n] = delayed * outGain + fill;
                inPeak = std::max (inPeak, std::abs (delayed));
                outPeak = std::max (outPeak, std::abs (data[ch][n]));
            }
            delayPos = (delayPos + 1) % stride;

            // 4. Datos para la gráfica (solo lectura del audio, no lo cambia).
            pending.inputPeak = std::max (pending.inputPeak, inPeak);
            pending.outputPeak = std::max (pending.outputPeak, outPeak);
            pending.mask = std::max (pending.mask, mask);
            if (++pendingCount >= displayStride)
            {
                auto& slotD = displayRing[displayWrite.load (std::memory_order_relaxed) % displayRingSize];
                slotD.inputPeak.store (pending.inputPeak, std::memory_order_relaxed);
                slotD.outputPeak.store (pending.outputPeak, std::memory_order_relaxed);
                slotD.mask.store (pending.mask, std::memory_order_relaxed);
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
                 d.mask.load (std::memory_order_relaxed) };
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
        if (! maskedHop (h)) { inRegion = false; return 0.0f; }

        // Distancia al final de la región, mirando hacia delante.
        long long lastHop = h;
        int ahead = 0;
        while (ahead < fadeHops && maskedHop (lastHop + 1)) { ++lastHop; ++ahead; }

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

    void setBreath (long long h, bool on) noexcept { breathRing[(size_t) (h % ringSize)] = on ? 1 : 0; }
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

        double logSum = 0.0, linSum = 0.0, lowBand = 0.0, highBand = 0.0;
        for (int k = 1; k < fftSize / 2; ++k)
        {
            const double p = (double) std::norm (spectrum[(size_t) k]) + 1.0e-20;
            if (k >= lo && k <= hi) { logSum += std::log (p); linSum += p; }
            if (k >= lo && k < sibSplit) lowBand += p;
            else if (k >= sibSplit && k <= sibTop) highBand += p;
        }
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
                if (runConfirmed && endsInVoice)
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

        synthesiseRoomFrameAndLearn (f, inTail, protectHops);
        last = f;
    }

    void synthesiseRoomFrameAndLearn (const FrameFeatures& f, bool inTail, int protectHops) noexcept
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

        synthesiseRoomFrame();
    }

    // Genera un salto de ruido con el espectro de la sala (fase aleatoria,
    // ventana de Hann y solapamiento) y lo deja en la cola de salida.
    void synthesiseRoomFrame() noexcept
    {
        const std::vector<float>* prof = nullptr;
        if (settings.roomMode == 2 && learnedValid) prof = &roomProfile;
        else if (settings.roomMode == 1 && autoFrames >= minRoomFrames()) prof = &autoProfile;

        double total = 0.0;
        if (prof != nullptr)
        {
            const int n2 = frameSize * 2;
            roomSpectrum[0] = {};
            roomSpectrum[(size_t) frameSize] = {};
            for (int k = 1; k < frameSize; ++k)
            {
                const float mag = std::sqrt (std::max (0.0f, (*prof)[(size_t) k]));
                total += (*prof)[(size_t) k];
                const float ph = 6.28318530718f * nextRandom();
                roomSpectrum[(size_t) k] = std::polar (mag, ph);
                roomSpectrum[(size_t) (n2 - k)] = std::conj (roomSpectrum[(size_t) k]);
            }
            fft.perform (roomSpectrum.data(), true);
            const float g = synthScale * dbToGain (std::clamp (settings.roomLevelDb, -24.0f, 12.0f)) / (float) n2;
            for (int i = 0; i < frameSize; ++i)
                synthAcc[(size_t) i] += roomSpectrum[(size_t) i].real() * window[(size_t) i] * g;
        }
        // Nivel informativo: potencia media de la sala, en dBFS.
        roomLevelDb.store (prof != nullptr ? 10.0f * (float) std::log10 (std::max (2.0 * total / (windowPower * frameSize * 2.0), 1.0e-12))
                                           : -120.0f, std::memory_order_relaxed);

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

    float nextRandom() noexcept
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng & 0xffffff) / 16777216.0f;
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
    int confirmHops = 8, longRunHops = 28, bridgeHops = 15, backHops = 23, guardHops = 8, fadeHops = 8, minRegionHops = 6, delaySamples = 0;

    std::vector<float> window, windowAc, analysisRing, delayRing;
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
    long long runTroughHop = 0;
    float periodHistory[5] {}, flatHistory[3] {};
    int historyPos = 0;
    float voiceLevelDb = -18.0f, floorDb = 0.0f;
    bool floorInitialised = false;

    bool inRegion = false, skipRegion = false;
    long long regionStart = 0;
    float mask = 0.0f;
    FrameFeatures last;

    struct AtomicPoint { std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f }, mask { 0.0f }; };
    AtomicPoint displayRing[displayRingSize];
    std::atomic<unsigned> displayWrite { 0 };
    DisplayPoint pending;
    int pendingCount = 0, displayStride = 441;
};

} // namespace debreath
