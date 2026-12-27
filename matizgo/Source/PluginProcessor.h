#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/Engine.h"    // motor de Matiz
#include "dsp/Diagnose.h"
#include "dsp/LevelMatch.h"
#include "dsp/Zones.h"
#include "MicEffect.h"

namespace go
{
constexpr int kPoints = 240;
inline double pointHz (double i) { return 20 * std::pow (1000.0, i / (kPoints - 1)); }

// Tipo y patrón; el código es el texto español, que no cambia con el idioma
inline juce::String micCode (const mics::MicType& m) { return juce::String (juce::CharPointer_UTF8 (m.type)) + "|" + juce::String (juce::CharPointer_UTF8 (m.pattern)); }
inline const mics::MicType* findMic (const juce::String& code) { for (const auto& m : mics::all()) if (code == micCode (m)) return &m; return nullptr; }
juce::String micName (const mics::MicType&); // en el idioma elegido
juce::String micNote (const mics::MicType&); // cómo se comporta de cerca, según su patrón; vacío si no hay nada útil que decir

class Processor : public juce::AudioProcessor, private juce::Timer
{
public:
    Processor();
    ~Processor() override { stopTimer(); }

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { engine.clear(); match.clear(); listen.clear(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter ("bypass"); }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }
    int getNumPrograms() override;
    int getCurrentProgram() override { return program; }
    void setCurrentProgram (int) override;
    bool matchesProgram() const; // si se ha tocado algo, ya no es ese preset
    const juce::String getProgramName (int) override; // en el idioma elegido
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::String amountId (int p) { return "p" + juce::String (p + 1); }
    float getAmount (int p) const { return amounts[(size_t) p]->load(); }
    void setParam (const juce::String& id, float value);
    juce::AudioProcessorValueTreeState& getState() { return state; }

    // Lo que hace la ventana (hilo de mensajes)
    void toggle (Problem);             // encender busca el problema en lo que ha oído; apagar deja la zona como estaba
    void findOut();                    // «No lo sé, escúchala tú»
    void listenAgain();                // olvida lo oído y vuelve a ajustar lo que esté encendido
    double heard() const { return diagnosis.progress(); }
    bool isPending (int p) const { return pending[(size_t) p] || (searching && ! diagnosis.ready()); }
    bool isSearching() const { return searching; }
    bool foundNothing() const { return nothing; }
    bool takeNews() { return std::exchange (news, false); } // acaba de contestar a «escúchala tú»
    void setSource (bool isVoiceNow);  // cambia con qué se compara; vuelve a ajustar lo encendido
    Fix getFix (int p) const { const juce::SpinLock::ScopedLockType l (fixLock); return fixes[(size_t) p]; }
    std::vector<Band> activeBands() const; // tal y como suenan, para la gráfica
    float movement (int slot) const { return engine.uiDyn[(size_t) slot].load(); }
    static constexpr int slotOf (int p, int b) { return p * 2 + b; }
    // Zonas: el volumen se suma a las correcciones; Solo y Mute son para escuchar, así que ni se guardan ni entran en el bounce
    static juce::String zoneId (int z) { return "z" + juce::String (z + 1); }
    static juce::String zoneOnId (int z) { return zoneId (z) + "on"; }
    float zoneGain (int z) const { return zoneGains[(size_t) z]->load(); }
    bool zoneOn (int z) const { return zoneOns[(size_t) z]->load() > 0.5f; }
    Band zoneNow (int z) const { return zoneBand (z, zoneOn (z) ? zoneGain (z) : 0); }
    std::array<std::atomic<bool>, kZones> solo {}, mute {};
    std::array<bool, kZones> audible() const;
    bool partial() const { for (bool a : audible()) if (! a) return true; return false; }
    void hearAll() { for (int z = 0; z < kZones; ++z) solo[(size_t) z] = mute[(size_t) z] = false; }
    juce::String mic; // tipo de micro y patrón
    void setMic (const juce::String& code) { mic = code; micShapes = true; weigh(); } // elegido en la ventana: adapta consejos y correcciones
    MicEffect effectOf (int p) const; // lo que cambia por el micro, si cambia algo
    float shareOf (int p) const;      // qué parte de la corrección suena
    bool isVoice() const { return state.getRawParameterValue ("source")->load() < 0.5f; }

    enum class Monitor { after, before, change }; // solo para escuchar: nunca entra en el bounce ni se guarda
    std::atomic<Monitor> monitor { Monitor::after };
    std::atomic<float> matchDb { 0 }, peakOut { 0 };

    std::array<float, kPoints> before {}, after {}; // espectros para la gráfica
    int viewW = 0;
    void tick() { timerCallback(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void refit (bool onlyPending); void weigh();
    bool micShapes = false; std::array<std::atomic<float>, kProblems> micWeight; // falso en lo guardado antes de la 1.3 y en los presets, que ya cuentan con su micro
    matiz::Settings settingsFrom (const std::array<Fix, kProblems>&) const;
    void spectrum (std::array<float, kPoints>&, const std::vector<float>& ring, double seconds);

    juce::AudioProcessorValueTreeState state;
    std::array<std::atomic<float>*, kProblems> amounts {}; std::array<std::atomic<float>*, kZones> zoneGains {}, zoneOns {}; std::atomic<float>*output = nullptr, *bypass = nullptr;
    matiz::Engine engine; LevelMatch match; ZoneListen listen; Diagnosis diagnosis;
    std::array<Fix, kProblems> fixes, live; mutable juce::SpinLock fixLock;
    std::array<bool, kProblems> pending {}; bool searching = false, nothing = false, news = false; int program = 0;
    std::atomic<bool> prepared { false }, fresh { false }; double rate = 48000, diagnosisRate = 0;
    juce::AudioBuffer<float> dry; float gainBefore = 1; std::array<float, 3> mix { 1, 0, 0 };

    juce::AbstractFifo fifo { 1 << 16 }; std::vector<float> fifoData; std::array<std::vector<float>, 2> scratch, ring;
    int fftSize = 8192; matiz::RealFft fft; std::vector<float> win, fr, fi, ft;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
} // namespace go
