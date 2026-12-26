#pragma once

// Motor del auto-fader, independiente de JUCE para poder probarlo en cualquier
// plataforma. No comprime: calcula una única ganancia lenta (el "fader") y la
// aplica por igual a todos los canales, sin tocar la forma de onda.
//
// La detección trabaja sobre una copia filtrada de la señal (banda de voz,
// ~120 Hz a ~8 kHz) para que el retumbe, los golpes de pie de micro o el
// sangrado grave de otros instrumentos no se confundan con la voz. El audio
// que sale no pasa por esos filtros.

#include <algorithm>
#include <array>
#include <vector>
#include <cmath>

namespace autofader
{

enum class Speed { Fast, Slow };
enum class PeakGuard { Off, Soft, Strong };
enum class Detection { Rms, RmsPeak, Peak };

struct RiderSettings
{
    float targetDb       = -18.0f; // nivel RMS (banda de voz) al que se empuja la voz
    float rangeUpDb      = 6.0f;   // cuánto puede subir el fader como máximo
    float rangeDownDb    = 6.0f;   // cuánto puede bajar el fader como máximo
    float vocalThreshDb  = -45.0f; // Vocal Sensitivity: por debajo no se considera voz
    Speed speed          = Speed::Slow;

    // Studio: el análisis va 30 ms por delante del audio (latencia de 30 ms
    // que Logic compensa). Live: sin latencia.
    bool  studio         = true;
    // Control de picos: baja rápido la ganancia en ataques y explosivas que
    // superan el Target en más de 9 dB (Soft) o 6 dB (Strong).
    PeakGuard peakGuard  = PeakGuard::Soft;

    // Gain: ganancia fija que acerca la voz al Target (la fija LEARN). El
    // rider solo corrige las variaciones alrededor de 0 dB.
    float gainOffsetDb   = 0.0f;

    // Auto Gain (por defecto): el motor mide el nivel medio de la voz a largo
    // plazo (~6 s de voz) y fija él solo la ganancia que la lleva al Target.
    // Así el rider se mueve siempre alrededor de 0 dB, sin pasos previos. Con
    // autoGain = false manda gainOffsetDb (manual o LEARN).
    bool  autoGain       = true;

    // Detección: qué nivel sigue el rider. RmsPeak nivela por RMS (nivel medio)
    // y usa los picos solo como freno: el rider no sube más de lo que permiten
    // los picos (pico - 12 dB respecto al Target). Para bajar manda el RMS.
    Detection detection  = Detection::RmsPeak;

    // Music Sensitivity (0..1): cuánto sigue el Target a la base (sidechain).
    // Si la base sube respecto a su nivel medio (estribillo), sube la voz; si
    // baja (estrofa íntima), la atenúa en proporción. Máximo ±6 dB.
    float musicSens      = 0.0f;

    // Modo Read: el fader no se calcula, sigue la automatización (externalGainDb).
    bool  readMode       = false;
    float externalGainDb = 0.0f;
};

// Biquad RBJ (forma directa transpuesta II), suficiente para el detector.
class Biquad
{
public:
    void setHighPass (double fs, double f, double q = 0.7071) { design (fs, f, q, true); }
    void setLowPass  (double fs, double f, double q = 0.7071) { design (fs, f, q, false); }
    void reset() { z1 = z2 = 0.0; }

    double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

private:
    void design (double fs, double f, double q, bool highPass)
    {
        const double w = 2.0 * 3.14159265358979323846 * std::min (f, 0.45 * fs) / fs;
        const double cw = std::cos (w), alpha = std::sin (w) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        if (highPass) { b0 = (1.0 + cw) / 2.0; b1 = -(1.0 + cw); b2 = b0; }
        else          { b0 = (1.0 - cw) / 2.0; b1 =  (1.0 - cw); b2 = b0; }
        b0 /= a0; b1 /= a0; b2 /= a0;
        a1 = -2.0 * cw / a0;
        a2 = (1.0 - alpha) / a0;
    }

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
};

class RiderEngine
{
public:
    static constexpr int maxChannels = 8;

    void prepare (double sampleRate)
    {
        fs = sampleRate > 0.0 ? sampleRate : 44100.0;
        for (int ch = 0; ch < maxChannels; ++ch)
        {
            hp1[ch].setHighPass (fs, 120.0); hp2[ch].setHighPass (fs, 120.0);
            lp[ch].setLowPass (fs, 8000.0);
            scHp[ch].setHighPass (fs, 150.0); scLp[ch].setLowPass (fs, 8000.0);
            delay[ch].assign ((size_t) (lookaheadMs * 0.001 * fs) + 2, 0.0f);
            rideHist.assign ((size_t) ((lookaheadMs - riderLookMs) * 0.001 * fs) + 2, 0.0f);
        }
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < maxChannels; ++ch)
        {
            hp1[ch].reset(); hp2[ch].reset(); lp[ch].reset();
            std::fill (delay[ch].begin(), delay[ch].end(), 0.0f);
            std::fill (rideHist.begin(), rideHist.end(), 0.0f);
        }
        delayPos = 0; histPos = 0;
        fastSquare = 0.0;
        guardDb = 0.0;
        offsetDb = (settings.autoGain && autoLevelDb > -900.0) ? autoOffsetFor (settings.targetDb) : settings.gainOffsetDb;
        for (int ch = 0; ch < maxChannels; ++ch) { scHp[ch].reset(); scLp[ch].reset(); }
        musicShort = musicLong = -1.0;
        musicOffsetDb = 0.0;
        scChannels = nullptr; scNum = 0;
        meanSquare = -1.0; // sin medir todavía
        gateSquare = 0.0;
        gainDb = 0.0;
        voiced = false;
        holdLeft = 0;
        relBlocked = 0;
        for (auto& m : segMin) m = 1.0e9;
        segCurMin = 1.0e9; noiseFloor = 0.0; chunkSum = 0.0;
        segPos = 0; segCount = 0; segFill = 0; chunkFill = 0;
    }

    void setSettings (const RiderSettings& s) { settings = s; }

    // Sidechain del bloque siguiente (la base musical). nullptr o 0 canales = sin sidechain.
    void setSidechain (const float* const* ch, int num) noexcept { scChannels = ch; scNum = std::min (num, maxChannels); }

    // Procesa en bloque. channels: punteros a cada canal (entrada = salida).
    void process (float* const* channels, int numChannels, int numSamples)
    {
        numChannels = std::min (numChannels, maxChannels);

        // Logic, con "Cadena lateral: No", manda a la entrada de sidechain una
        // copia de la propia pista. Eso no es una base musical: se ignora.
        if (scChannels != nullptr && scNum > 0 && numChannels > 0)
        {
            bool same = true;
            for (int k = 0; k < scNum && same; ++k)
            {
                const float* a = scChannels[k];
                const float* b = channels[std::min (k, numChannels - 1)];
                for (int i = 0; i < numSamples; ++i)
                    if (std::abs (a[i] - b[i]) > 1.0e-6f) { same = false; break; }
            }
            if (same) { scChannels = nullptr; scNum = 0; }
        }

        const auto tc = timeConstants (settings.speed);
        const double detCoef  = coef (tc.detectorMs);
        const double gateCoef = coef (gateMs);
        const double faderUp  = coef (tc.faderUpMs);
        const double faderDn  = coef (tc.faderDownMs);
        const double threshLvl = dbToPower (settings.vocalThreshDb);
        const double hystRatio = dbToPower (-hysteresisDb);
        const double floorOpenRatio  = dbToPower (floorOpenDb);
        const double floorCloseRatio = dbToPower (floorCloseDb);
        const int chunkSamples = std::max (1, static_cast<int> (0.020 * fs));
        const int holdSamples = static_cast<int> (holdMs * 0.001 * fs);
        const double readCoef = coef (readSmoothMs);
        const double relRatio = dbToPower (-15.0f);
        const int relOverride = static_cast<int> (0.5 * fs);

        const int look = settings.studio ? getLookaheadSamples() : 0;
        const int dlen = (int) delay[0].size();
        const bool guardOn = settings.peakGuard != PeakGuard::Off;
        // Techo de picos sobre el Target: la voz tiene de forma natural picos de
        // 5 ms unos 8-10 dB por encima de su RMS; solo se recortan los que van más allá.
        const double ceilingDb = settings.targetDb + (settings.peakGuard == PeakGuard::Strong ? 10.0 : 13.0);
        const double maxCutDb  = settings.peakGuard == PeakGuard::Strong ? 8.0 : 5.0;
        // El rider mira riderLookMs por delante del audio; el resto del lookahead
        // sirve para que la ganancia de AUTO esté lista antes de la primera sílaba.
        const int rideLag = look > 0 ? std::max (0, look - static_cast<int> (riderLookMs * 0.001 * fs)) : 0;
        const int hlen = (int) rideHist.size();
        const double guardAtt  = coef (settings.studio ? 8.0 : 2.0);
        const double guardRel  = coef (120.0);

        const double offsetCoef = coef (50.0);
        const double silenceCoef = coef (silenceReturnMs);
        const double musShortCoef = coef (settings.speed == Speed::Fast ? 800.0 : 1500.0);
        const double musLongCoef  = coef (15000.0);
        const double peakRel = coef (settings.speed == Speed::Fast ? 150.0 : 400.0);

        for (int i = 0; i < numSamples; ++i)
        {
            // Gain suavizado (sin clics al cambiarlo o al aplicar LEARN). Con
            // Auto Gain sigue al nivel medio de la voz a largo plazo.
            {
                const double wantOffset = settings.autoGain
                    ? (autoLevelDb > -900.0 ? autoOffsetFor (settings.targetDb) : offsetDb)
                    : static_cast<double> (settings.gainOffsetDb);
                offsetDb += (1.0 - offsetCoef) * (wantOffset - offsetDb);
            }

            // Energía media entre canales de la señal filtrada en banda de voz.
            double e = 0.0, full = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const double in = channels[ch][i];
                const double x = lp[ch].process (hp2[ch].process (hp1[ch].process (in)));
                e += x * x;
                full += in * in;
            }
            e /= std::max (1, numChannels);
            full /= std::max (1, numChannels);

            // Nivel de banda completa a muy corto plazo (5 ms) para el control
            // de picos: las explosivas (p, t, b) tienen mucha energía grave que
            // el detector de voz filtra a propósito.
            fastSquare += (1.0 - gateCoef) * (full - fastSquare);
            {
                double pk = 0.0;
                for (int ch = 0; ch < numChannels; ++ch) pk = std::max (pk, (double) std::abs (channels[ch][i]));
                instPeak = pk;
            }

            // Base musical (sidechain): nivel a corto plazo frente a su media larga.
            if (scChannels != nullptr && scNum > 0)
            {
                double m = 0.0;
                for (int ch = 0; ch < scNum; ++ch)
                {
                    const double x = scLp[ch].process (scHp[ch].process (scChannels[ch][i]));
                    m += x * x;
                }
                m /= scNum;
                if (musicShort < 0.0) musicShort = m;
                musicShort += (1.0 - musShortCoef) * (m - musicShort);
                if (musicShort > musicSilence)
                {
                    if (musicLong < 0.0) musicLong = musicShort;
                    musicLong += (1.0 - musLongCoef) * (musicShort - musicLong);
                }
                if ((i & 63) == 0)
                {
                    const double d = (musicShort > musicSilence && musicLong > 0.0)
                                   ? 10.0 * std::log10 (musicShort / musicLong) : 0.0;
                    musicOffsetDb = std::clamp (settings.musicSens * d, -6.0, 6.0);
                }
            }
            else if ((i & 63) == 0)
            {
                musicOffsetDb *= 0.99;
            }

            // Puerta de voz rápida con histéresis y hold: abre al superar el
            // umbral, cierra solo si cae 6 dB por debajo durante más que el hold
            // (los huecos entre sílabas no congelan el fader).
            gateSquare += (1.0 - gateCoef) * (e - gateSquare);

            // Ruido de fondo: mínimo del nivel (en tramos de 20 ms) durante los
            // últimos ~4 s. Lo que no supera ese suelo en al menos 6 dB es ruido
            // residual estable (siseo, aire acondicionado, sangrado constante) y
            // no cuenta como voz, aunque esté por encima del umbral Vocal. Los
            // tramos de silencio digital (regiones vacías) no cuentan.
            chunkSum += e;
            if (++chunkFill >= chunkSamples)
            {
                const double m = chunkSum / chunkFill;
                chunkSum = 0.0; chunkFill = 0;
                if (m > digitalSilence)
                {
                    segCurMin = std::min (segCurMin, m);
                    if (++segFill >= chunksPerSegment)
                    {
                        segMin[(size_t) segPos] = segCurMin;
                        segPos = (segPos + 1) % numSegments;
                        segCount = std::min (segCount + 1, numSegments);
                        segFill = 0;
                        segCurMin = 1.0e9;
                    }
                    double f = segCurMin;
                    for (int k = 0; k < segCount; ++k) f = std::min (f, segMin[(size_t) k]);
                    // Hasta tener 1 s de historia no hay suelo fiable.
                    noiseFloor = (segCount > 0 && f < 1.0e8) ? f : 0.0;
                }
            }

            const double openLvl  = std::max (threshLvl, noiseFloor * floorOpenRatio);
            const double closeLvl = std::max (threshLvl * hystRatio, noiseFloor * floorCloseRatio);
            if (gateSquare > openLvl)        { voiced = true; holdLeft = holdSamples; }
            else if (gateSquare < closeLvl)  { if (holdLeft > 0) --holdLeft; else voiced = false; }
            else if (voiced)                 { holdLeft = holdSamples; }

            // El detector lento solo integra mientras suena voz (no durante el
            // hold ni en silencios): conserva el último nivel cantado, así al
            // volver la voz el fader no da un salto por haber "medido" el silencio.
            if (settings.readMode)
            {
                gainDb += (1.0 - readCoef) * (static_cast<double> (settings.externalGainDb) - gainDb);

                // En Read la ganancia de AUTO no cambia: usa la guardada con el
                // proyecto, para que la reproducción y el bounce suenen igual que
                // al escribir. Si no hay ninguna guardada (proyecto antiguo), la
                // mide en los primeros segundos de voz y luego la deja fija.
                if (settings.autoGain && voiced && gateSquare > closeLvl)
                    updateAutoLevel (e, 0.0);
            }
            else if (voiced && gateSquare > closeLvl
                     && (meanSquare < 0.0 || gateSquare > meanSquare * relRatio || ++relBlocked > relOverride))
            {
                // Puerta relativa: las colas de cada sílaba (más de 15 dB por
                // debajo del nivel medido) no rebajan la medida. Si la voz se
                // queda más baja de verdad durante 0,5 s, se vuelve a medir.
                relBlocked = 0;
                if (meanSquare < 0.0) meanSquare = gateSquare; // primera frase: arranque inmediato
                meanSquare += (1.0 - detCoef) * (e - meanSquare);

                // Envolvente de picos (solo con voz): ataque instantáneo, caída lenta.
                peakEnv = instPeak > peakEnv ? instPeak : peakEnv * peakRel;

                const double rmsDb  = 10.0 * std::log10 (meanSquare + 1e-20);
                const double peakDb = 20.0 * std::log10 (peakEnv + 1e-10) - crestRefDb;

                // Nivel medio a largo plazo (Auto Gain): media de la voz en dB,
                // rápida al principio (converge en la primera frase) y de ~6 s
                // después. Solo cuenta voz; en silencios se queda quieto.
                updateAutoLevel (settings.detection == Detection::Peak
                                     ? std::max (e, std::pow (10.0, peakDb / 10.0)) : e, 0.0);
                double effDb = settings.detection == Detection::Peak ? std::max (rmsDb, peakDb) : rmsDb;
                if (settings.detection == Detection::RmsPeak && peakDb > rmsDb)
                {
                    // Freno de picos: solo recorta la subida, nunca empuja a bajar
                    // por debajo de lo que pide el RMS.
                    const double target = static_cast<double> (settings.targetDb) + musicOffsetDb - offsetDb;
                    if (rmsDb < target) effDb = std::min (target, peakDb);
                }

                // Aprendizaje (LEARN): energía media de la voz mientras canta y
                // cuánto suman los picos de media según la detección elegida.
                if (learning) { learnSum += e; learnExtra += effDb - rmsDb; ++learnCount; }

                const double levelDb = effDb + offsetDb;
                const double wanted = std::clamp (static_cast<double> (settings.targetDb) + musicOffsetDb - levelDb,
                                                  -static_cast<double> (settings.rangeDownDb),
                                                   static_cast<double> (settings.rangeUpDb));
                // Las colas de sílaba y de frase (más de 10 dB por debajo del
                // nivel medio) no hacen subir el fader: así no llega arriba
                // justo antes de un silencio ni arranca la frase siguiente alto.
                const bool tail = autoLevelDb > -900.0
                               && 10.0 * std::log10 (gateSquare + 1e-20) < autoLevelDb - tailDb;
                // Con AUTO, el rider espera a la primera medida (~150 ms de voz,
                // dentro del lookahead): si no, subiría al tope y tendría que volver.
                const bool waitAuto = settings.autoGain && autoLevelDb < -900.0;
                if (! (wanted > gainDb && tail) && ! waitAuto)
                {
                    const double c = wanted > gainDb ? faderUp : faderDn;
                    gainDb += (1.0 - c) * (wanted - gainDb);
                }
            }
            else if (! voiced)
            {
                // Silencio (pasado el hold): si el fader estaba subido, vuelve
                // despacio a 0 dB (la posición neutra) para no arrancar la frase
                // siguiente con la ganancia arriba. Nunca sube en silencio.
                if (gainDb > 0.0) gainDb *= silenceCoef;
            }

            // Control de picos: si el ataque, ya con el fader aplicado, supera el
            // techo, baja deprisa (y vuelve en ~120 ms). En Studio el audio va
            // retrasado, así que la bajada empieza antes de que llegue el pico.
            if (guardOn)
            {
                const double shortDb = 10.0 * std::log10 (fastSquare + 1e-20);
                const double need = std::clamp (ceilingDb - (shortDb + offsetDb + gainDb), -maxCutDb, 0.0);
                const double c = need < guardDb ? guardAtt : guardRel;
                guardDb += (1.0 - c) * (need - guardDb);
            }
            else
            {
                guardDb *= 0.999;
            }

            rideHist[(size_t) histPos] = static_cast<float> (gainDb + guardDb);
            const double ride = rideLag > 0 ? rideHist[(size_t) ((histPos - rideLag + hlen) % hlen)] : gainDb + guardDb;
            if (++histPos >= hlen) histPos = 0;
            const float g = static_cast<float> (std::pow (10.0, (offsetDb + ride) / 20.0));
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float out = channels[ch][i];
                if (look > 0)
                {
                    auto& d = delay[ch];
                    d[(size_t) delayPos] = out;
                    out = d[(size_t) ((delayPos - look + dlen) % dlen)];
                }
                channels[ch][i] = out * g;
            }
            if (++delayPos >= dlen) delayPos = 0;
        }

        musicActive = scChannels != nullptr && musicShort > musicSilence;
        scChannels = nullptr; // el sidechain se pasa en cada bloque
        scNum = 0;
    }

    // Posición actual del fader virtual, en dB (para medidores y automatización).
    float getGainDb() const noexcept  { return static_cast<float> (gainDb); }
    // Nivel de voz medido (banda de voz, último valor cantado).
    float getLevelDb() const noexcept { return static_cast<float> (10.0 * std::log10 (std::max (meanSquare, 0.0) + 1e-12)); }
    // Nivel instantáneo de la puerta, para mostrarlo junto al umbral.
    float getGateDb() const noexcept  { return static_cast<float> (10.0 * std::log10 (gateSquare + 1e-12)); }
    bool isVoiced() const noexcept    { return voiced; }
    // LEARN: mide el nivel medio de la voz (solo partes cantadas).
    void startLearning() noexcept { learnSum = 0.0; learnExtra = 0.0; learnCount = 0; learning = true; }
    void stopLearning() noexcept  { learning = false; }
    bool isLearning() const noexcept { return learning; }
    // Nivel medio aprendido en dB (banda de voz, sin Gain), o NaN si no hubo voz.
    double getLearnedLevelDb() const noexcept
    {
        return learnCount > 0 ? 10.0 * std::log10 (learnSum / (double) learnCount + 1e-20) + learnExtra / (double) learnCount
                              : std::nan ("");
    }

    // Ganancia fija aplicada ahora mismo (Auto Gain o manual), en dB.
    float getAppliedOffsetDb() const noexcept { return static_cast<float> (offsetDb); }
    // Ganancia que pondría Auto Gain para el Target dado (NaN sin medir).
    double getAutoGainFor (float targetDb) const noexcept { return autoLevelDb > -900.0 ? autoOffsetFor (targetDb) : std::nan (""); }

    // Nivel medio de la voz medido por AUTO (NaN sin medir), para guardarlo
    // con el proyecto y recuperarlo al abrirlo.
    double getAutoLevelDb() const noexcept { return autoLevelDb > -900.0 ? autoLevelDb : std::nan (""); }
    void setAutoLevelDb (double db) noexcept
    {
        if (std::isnan (db) || db < -150.0 || db > 20.0) return;
        autoLevelDb = db;
        voicedSeconds = autoMeasureSec; // medida terminada: queda fija
        if (settings.autoGain) offsetDb = autoOffsetFor (settings.targetDb);
    }

    // Vuelve a medir la voz (al encender AUTO).
    void restartAutoMeasure() noexcept { autoLevelDb = -1000.0; voicedSeconds = 0.0; autoSum = autoExtra = 0.0; autoN = 0; }
    bool isAutoMeasuring() const noexcept { return voicedSeconds < autoMeasureSec; }

    float getMusicOffsetDb() const noexcept { return static_cast<float> (musicOffsetDb); }
    bool hasMusic() const noexcept { return musicActive; }

    float getGuardDb() const noexcept { return static_cast<float> (guardDb); }
    int getLookaheadSamples() const noexcept { return static_cast<int> (lookaheadMs * 0.001 * fs); }
    float getNoiseFloorDb() const noexcept { return static_cast<float> (10.0 * std::log10 (noiseFloor + 1e-12)); }

private:
    struct TimeConstants { double detectorMs, faderUpMs, faderDownMs; };

    static TimeConstants timeConstants (Speed s)
    {
        // Constantes de "ingeniero moviendo el fader": cientos de ms, no los
        // pocos ms de un compresor. Bajar es algo más rápido que subir para
        // controlar frases fuertes sin disparar el ruido en las débiles.
        return s == Speed::Fast ? TimeConstants { 50.0, 150.0, 100.0 }
                                : TimeConstants { 200.0, 600.0, 400.0 };
    }

    // AUTO mide la voz una sola vez: la energía media de los primeros
    // autoMeasureSec segundos con voz. Después la ganancia queda FIJA para
    // toda la toma (como un ajuste de ganancia de entrada); lo único que se
    // mueve es el rider. Se guarda con el proyecto.
    void updateAutoLevel (double energy, double extraDb) noexcept
    {
        if (voicedSeconds >= autoMeasureSec) return;
        voicedSeconds += 1.0 / fs;
        autoSum += energy; autoExtra += extraDb; ++autoN;
        if (autoN >= (long long) (autoMinSec * fs))
            autoLevelDb = 10.0 * std::log10 (autoSum / (double) autoN + 1e-20) + autoExtra / (double) autoN;
    }
    double autoOffsetFor (float targetDb) const noexcept { return std::clamp (static_cast<double> (targetDb) - autoLevelDb, -24.0, 24.0); }
    double coef (double ms) const { return std::exp (-1.0 / (0.001 * ms * fs)); }
    static double dbToPower (float db) { return std::pow (10.0, db / 10.0); }

    static constexpr double gateMs = 5.0;
    static constexpr double holdMs = 150.0;
    static constexpr float  hysteresisDb = 6.0f;
    static constexpr float  floorOpenDb  = 6.0f;  // la voz debe superar el ruido de fondo en 6 dB...
    static constexpr float  floorCloseDb = 3.0f;  // ...y se da por terminada a 3 dB de él
    static constexpr int    chunksPerSegment = 50; // 50 x 20 ms = 1 s
    static constexpr int    numSegments = 4;      // ventana de ~4 s
    static constexpr double digitalSilence = 1.0e-10; // -100 dB
    static constexpr double readSmoothMs = 20.0;
    static constexpr double lookaheadMs = 250.0; // Studio: latencia total (Logic la compensa)
    static constexpr double riderLookMs = 30.0;  // anticipación del rider y del control de picos

    RiderSettings settings;
    double fs = 44100.0;
    Biquad hp1[maxChannels], hp2[maxChannels], lp[maxChannels];

    double meanSquare = -1.0;
    double gateSquare = 0.0;
    double gainDb = 0.0;
    bool voiced = false;
    int holdLeft = 0;
    int relBlocked = 0;

    Biquad scHp[maxChannels], scLp[maxChannels];
    const float* const* scChannels = nullptr;
    int scNum = 0;
    bool musicActive = false;
    double musicShort = -1.0, musicLong = -1.0, musicOffsetDb = 0.0;
    static constexpr double musicSilence = 1.0e-6; // -60 dB

    bool learning = false;
    double learnSum = 0.0, learnExtra = 0.0;
    double peakEnv = 0.0, instPeak = 0.0;
    static constexpr double crestRefDb = 12.0; // pico típico de voz sobre su RMS
    long long learnCount = 0;
    // Auto Gain: no se borra con reset() (Logic lo llama al parar y arrancar),
    // para que al volver a reproducir no tenga que aprender de nuevo.
    double autoLevelDb = -1000.0, voicedSeconds = 0.0, autoSum = 0.0, autoExtra = 0.0;
    long long autoN = 0;
    static constexpr double autoMeasureSec = 2.0; // segundos de voz que mide AUTO
    static constexpr double autoMinSec = 0.15;    // voz mínima antes de aplicar la primera estimación
    static constexpr double tailDb = 10.0;
    static constexpr double silenceReturnMs = 600.0;

    std::vector<float> delay[maxChannels];
    std::vector<float> rideHist;
    int delayPos = 0, histPos = 0;
    double fastSquare = 0.0, guardDb = 0.0, offsetDb = 0.0;

    std::array<double, numSegments> segMin {};
    double segCurMin = 1.0e9, noiseFloor = 0.0, chunkSum = 0.0;
    int segPos = 0, segCount = 0, segFill = 0, chunkFill = 0;
};

} // namespace autofader
