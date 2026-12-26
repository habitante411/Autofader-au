#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/BreathEngine.h"

namespace ParamIDs
{
    inline constexpr auto sensitivity = "sensitivity";
    inline constexpr auto reduction   = "reduction";
    inline constexpr auto fade        = "fade";
    inline constexpr auto listen      = "listen";
}

class DeBreathProcessor : public juce::AudioProcessor
{
public:
    DeBreathProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() { return state; }

    // Lecturas para la interfaz (se escriben desde el hilo de audio).
    float getReductionDb() const noexcept { return reductionDb.load(); }
    float getInputDb() const noexcept { return inputDb.load(); }
    float getOutputDb() const noexcept { return outputDb.load(); }
    int getBreathCount() const noexcept { return breathCount.load(); }
    // Solo para leer la gráfica (getDisplayWriteCount / getDisplayPoint son atómicos).
    const debreath::BreathEngine& getEngine() const noexcept { return engine; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState state;
    debreath::BreathEngine engine;

    std::atomic<float>* sensitivity = nullptr;
    std::atomic<float>* reduction   = nullptr;
    std::atomic<float>* fade        = nullptr;
    std::atomic<float>* listen      = nullptr;

    std::atomic<float> reductionDb { 0.0f };
    std::atomic<float> inputDb { -100.0f };
    std::atomic<float> outputDb { -100.0f };
    std::atomic<int> breathCount { 0 };
    bool wasInBreath = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeBreathProcessor)
};
