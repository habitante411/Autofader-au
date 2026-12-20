#pragma once

// Motor del auto-fader, independiente de JUCE para poder probarlo en cualquier
// plataforma. No comprime: calcula una única ganancia lenta (el "fader") y la
// aplica por igual a todos los canales, sin tocar la forma de onda.

#include <algorithm>
#include <cmath>

namespace autofader
{

enum class Speed { Fast, Slow };

struct RiderSettings
{
    float targetDb     = -18.0f; // nivel RMS al que se empuja la voz
    float rangeUpDb    = 6.0f;   // cuánto puede subir el fader como máximo
    float rangeDownDb  = 6.0f;   // cuánto puede bajar el fader como máximo
    float silenceDb    = -50.0f; // por debajo de esto el fader se congela (Fase 2: Vocal Sensitivity)
    Speed speed        = Speed::Slow;
};

class RiderEngine
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate > 0.0 ? sampleRate : 44100.0;
        reset();
    }

    void reset()
    {
        meanSquare = 0.0;
        gateSquare = 0.0;
        gainDb = 0.0;
    }

    void setSettings (const RiderSettings& s) { settings = s; }

    // Procesa en bloque. channels: punteros a cada canal (entrada = salida).
    void process (float* const* channels, int numChannels, int numSamples)
    {
        const auto tc = timeConstants (settings.speed);
        const double detCoef  = coef (tc.detectorMs);
        const double gateCoef = coef (gateMs);
        const double faderUp  = coef (tc.faderUpMs);
        const double faderDn  = coef (tc.faderDownMs);
        const double silenceMs = dbToPower (settings.silenceDb);

        for (int i = 0; i < numSamples; ++i)
        {
            // Detector RMS enlazado: la energía media entre canales.
            double e = 0.0;
            for (int ch = 0; ch < numChannels; ++ch)
                e += static_cast<double> (channels[ch][i]) * channels[ch][i];
            e /= std::max (1, numChannels);

            meanSquare += (1.0 - detCoef) * (e - meanSquare);
            gateSquare += (1.0 - gateCoef) * (e - gateSquare);

            // Fader objetivo. En silencio se mantiene donde está (no sube el ruido).
            // La puerta usa un detector rápido para que el final de una frase
            // congele el fader antes de que el detector lento "vea" el silencio.
            if (gateSquare > silenceMs && meanSquare > silenceMs)
            {
                const double levelDb = 10.0 * std::log10 (meanSquare);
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
    float getGainDb() const noexcept { return static_cast<float> (gainDb); }
    float getLevelDb() const noexcept { return static_cast<float> (10.0 * std::log10 (meanSquare + 1e-12)); }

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

    RiderSettings settings;
    double fs = 44100.0;
    static constexpr double gateMs = 10.0;

    double meanSquare = 0.0;
    double gateSquare = 0.0;
    double gainDb = 0.0;
};

} // namespace autofader
