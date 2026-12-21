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
#include <cmath>

namespace autofader
{

enum class Speed { Fast, Slow };

struct RiderSettings
{
    float targetDb       = -18.0f; // nivel RMS (banda de voz) al que se empuja la voz
    float rangeUpDb      = 6.0f;   // cuánto puede subir el fader como máximo
    float rangeDownDb    = 6.0f;   // cuánto puede bajar el fader como máximo
    float vocalThreshDb  = -45.0f; // Vocal Sensitivity: por debajo no se considera voz
    Speed speed          = Speed::Slow;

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
        }
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < maxChannels; ++ch) { hp1[ch].reset(); hp2[ch].reset(); lp[ch].reset(); }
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

    // Procesa en bloque. channels: punteros a cada canal (entrada = salida).
    void process (float* const* channels, int numChannels, int numSamples)
    {
        numChannels = std::min (numChannels, maxChannels);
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

        for (int i = 0; i < numSamples; ++i)
        {
            // Energía media entre canales de la señal filtrada en banda de voz.
            double e = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const double x = lp[ch].process (hp2[ch].process (hp1[ch].process (channels[ch][i])));
                e += x * x;
            }
            e /= std::max (1, numChannels);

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

                const double levelDb = 10.0 * std::log10 (meanSquare + 1e-20);
                const double wanted = std::clamp (static_cast<double> (settings.targetDb) - levelDb,
                                                  -static_cast<double> (settings.rangeDownDb),
                                                   static_cast<double> (settings.rangeUpDb));
                const double c = wanted > gainDb ? faderUp : faderDn;
                gainDb += (1.0 - c) * (wanted - gainDb);
            }

            const float g = static_cast<float> (std::pow (10.0, gainDb / 20.0));
            for (int ch = 0; ch < numChannels; ++ch)
                channels[ch][i] *= g;
        }
    }

    // Posición actual del fader virtual, en dB (para medidores y automatización).
    float getGainDb() const noexcept  { return static_cast<float> (gainDb); }
    // Nivel de voz medido (banda de voz, último valor cantado).
    float getLevelDb() const noexcept { return static_cast<float> (10.0 * std::log10 (std::max (meanSquare, 0.0) + 1e-12)); }
    // Nivel instantáneo de la puerta, para mostrarlo junto al umbral.
    float getGateDb() const noexcept  { return static_cast<float> (10.0 * std::log10 (gateSquare + 1e-12)); }
    bool isVoiced() const noexcept    { return voiced; }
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

    RiderSettings settings;
    double fs = 44100.0;
    Biquad hp1[maxChannels], hp2[maxChannels], lp[maxChannels];

    double meanSquare = -1.0;
    double gateSquare = 0.0;
    double gainDb = 0.0;
    bool voiced = false;
    int holdLeft = 0;
    int relBlocked = 0;

    std::array<double, numSegments> segMin {};
    double segCurMin = 1.0e9, noiseFloor = 0.0, chunkSum = 0.0;
    int segPos = 0, segCount = 0, segFill = 0, chunkFill = 0;
};

} // namespace autofader
