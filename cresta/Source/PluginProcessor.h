#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/PeakEngine.h"

namespace ids
{
    inline constexpr auto threshold = "threshold";
    inline constexpr auto amount    = "amount";
    inline constexpr auto region    = "region";
    inline constexpr auto fade      = "fade";
    inline constexpr auto output    = "output";
    inline constexpr auto listen    = "listen";
    inline constexpr auto bypass    = "bypass";
}

// Texto con coma decimal y signo menos tipográfico.
inline juce::String es (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }
inline juce::String number (double v, int decimals = 1)
{
    const double k = std::pow (10.0, decimals); v = std::round (v * k) / k;
    return (v < 0 ? es ("\xe2\x88\x92") : juce::String()) + juce::String (std::abs (v), decimals).replaceCharacter ('.', ',');
}
inline float parseNumber (const juce::String& t) { return t.replace (es ("\xe2\x88\x92"), "-").replaceCharacter (',', '.').retainCharacters ("-0123456789.").getFloatValue(); }

class CrestaProcessor : public juce::AudioProcessor, public juce::ChangeBroadcaster, private juce::Timer
{
public:
    CrestaProcessor();
    ~CrestaProcessor() override { stopTimer(); }

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter (ids::bypass); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Cresta"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return es ("Inicial"); }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState& getState() { return state; }
    float value (const char* id) const { return state.getRawParameterValue (id)->load(); }

    //--- Análisis (hilo de la interfaz)
    void startAnalysis();
    void finishAnalysis();
    void cancelAnalysis();
    bool isAnalysing() const noexcept { return engine.isCapturing(); }
    bool hasHeard() const noexcept { return engine.hasCaptured(); }
    double heardSeconds() const noexcept { return (double) (engine.capturedTo() - engine.capturedFrom() + 1) / 1000.0; }
    const cresta::Analysis& getAnalysis() const noexcept { return analysis; }
    const cresta::Envelope& getEnvelope() const noexcept { return envelope; }
    void tick();                         // tareas periódicas: terminar el análisis, colocar la toma
    void update();                       // vuelve a buscar picos si ha cambiado algo
    bool openFile (const juce::File&);   // análisis al instante desde el archivo de la toma
    static bool canOpen (const juce::String& path);
    bool isPlaced() const noexcept { return placed; }
    juce::String problem;                // por qué no se ha podido abrir el archivo
    bool silentAnalysis = false;         // la última pasada no trajo sonido

    //--- Decisiones sobre los picos (top: punto más alto, los identifica)
    void checkpoint();                   // llamar antes de cada cambio, para Deshacer
    void undo();
    bool canUndo() const noexcept { return ! history.empty(); }
    void setReduction (const std::vector<std::int64_t>& tops, float db); // < 0: la recomendada
    void setActive (const std::vector<std::int64_t>& tops, bool);
    void setEdges (std::int64_t top, std::int64_t start, std::int64_t end);
    void remove (const std::vector<std::int64_t>& tops);
    std::int64_t add (std::int64_t start, std::int64_t end);  // devuelve el punto más alto, o -1
    void restoreAll();                   // todo como lo recomendó el análisis

    //--- Lecturas para la interfaz
    std::int64_t getPlayMs() const noexcept { return playing.load() ? engine.getPlayMs() : -1; }
    bool audioChanged() const noexcept { return engine.getMismatched() > engine.getMatched(); }
    int editorWidth = 0;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void timerCallback() override { tick(); }
    void adopt (cresta::Envelope&&, bool isPlaced);
    void place();                        // busca la toma en lo que está sonando
    void rebuild (bool autoThreshold);
    void changed();
    cresta::Edit& editFor (const cresta::Peak&);
    const cresta::Peak* find (std::int64_t top) const;

    juce::AudioProcessorValueTreeState state;
    std::atomic<float> *threshold, *amount, *region, *fade, *output, *listen, *bypass;
    cresta::PeakEngine engine;
    cresta::Analysis analysis;
    cresta::Envelope envelope;
    juce::String packed;                 // envolvente comprimida, lista para guardar
    std::vector<cresta::Edit> edits;
    std::vector<std::vector<cresta::Edit>> history;
    bool placed = true;
    int ticks = 0;
    float usedThreshold = 0, usedRegion = 0;
    juce::CriticalSection dataLock;      // análisis y decisiones; nunca lo toma el hilo de audio
    std::atomic<bool> playing { false };
    std::atomic<juce::uint32> lastBlock { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrestaProcessor)
};
