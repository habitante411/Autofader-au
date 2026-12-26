#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/TersoEngine.h"

namespace ParamIDs
{
    inline constexpr auto amount = "amount", sensitivity = "sensitivity", detail = "detail", attack = "attack",
                          release = "release", maxCut = "maxCut", maxTilt = "maxTilt", sibilance = "sibilance",
                          lowHz = "lowHz", highHz = "highHz", character = "character", mode = "mode",
                          stereo = "stereo", link = "link", delta = "delta", bypass = "bypass", mix = "mix",
                          output = "output", sidechain = "sidechain";
    inline juce::String node (int i, const char* what) { return "node" + juce::String (i + 1) + what; }
}

struct FactoryPreset
{
    const char* name;
    float amount, sensitivity, detail, attack, release, maxCut, sibilance, lowHz, highHz;
    bool firm, sidechain;
    float nodeHz, nodeDb, nodeOct; // nodeDb 0 = sin nodo
    float node2Hz = 0, node2Db = 0, node2Oct = 1;
};

class TersoProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    TersoProcessor();
    ~TersoProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override { engine.clear(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter (ParamIDs::bypass); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    static const std::vector<FactoryPreset>& factoryPresets();
    static constexpr int micPresetsStart = 17; // desde aquí, los presets por micrófono
    int getNumPrograms() override { return (int) factoryPresets().size(); }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    // Presets del usuario: ~/Library/Application Support/Terso/Presets
    static juce::File getUserPresetFolder();
    static juce::Array<juce::File> getUserPresets();
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File&);
    int  getPresetVersion() const noexcept { return presetVersion.load(); }

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Comparación A/B: dos juegos de ajustes que se guardan con el proyecto.
    int  getSlot() const noexcept { return slot; }
    void switchSlot();
    void copyToOtherSlot();

    void setParam (const juce::String& id, float value);
    float getParam (const juce::String& id) const { return state.getRawParameterValue (id)->load(); }
    terso::Settings currentSettings() const;
    juce::AudioProcessorValueTreeState& getState() { return state; }
    const terso::Engine& getEngine() const { return engine; }
    std::atomic<int> soloNode { -1 }; // escucha de un nodo: solo mientras se mantiene pulsado

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override { updateLatency(); }
    void updateLatency();
    std::map<juce::String, float> snapshot() const;
    void applySnapshot (const std::map<juce::String, float>&);

    juce::AudioProcessorValueTreeState state;
    terso::Engine engine;
    std::atomic<bool> liveActive { false };
    std::atomic<bool> prepared { false };
    int currentProgram = 0, slot = 0;
    std::map<juce::String, float> otherSlot;
    std::atomic<int> presetVersion { 0 };

    struct Raw { std::atomic<float>* p[19]; std::atomic<float>* node[terso::kNodes][4]; } raw {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TersoProcessor)
};
