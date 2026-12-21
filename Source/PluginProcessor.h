#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "dsp/RiderEngine.h"

namespace ParamIDs
{
    inline constexpr auto target    = "target";
    inline constexpr auto rangeUp   = "rangeUp";
    inline constexpr auto rangeDown = "rangeDown";
    inline constexpr auto speed     = "speed";
    inline constexpr auto vocal     = "vocal";
}

class AutoFaderProcessor : public juce::AudioProcessor
{
public:
    AutoFaderProcessor();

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
    float getFaderDb() const noexcept { return faderDb.load(); }
    float getInputDb() const noexcept { return inputDb.load(); }
    float getGateDb() const noexcept  { return gateDb.load(); }
    bool  isVoiced() const noexcept   { return voiced.load(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState state;
    autofader::RiderEngine engine;

    std::atomic<float>* target    = nullptr;
    std::atomic<float>* rangeUp   = nullptr;
    std::atomic<float>* rangeDown = nullptr;
    std::atomic<float>* speed     = nullptr;
    std::atomic<float>* vocal     = nullptr;

    std::atomic<float> faderDb { 0.0f };
    std::atomic<float> inputDb { -100.0f };
    std::atomic<float> gateDb { -100.0f };
    std::atomic<bool>  voiced { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFaderProcessor)
};
