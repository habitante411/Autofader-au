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
    inline constexpr auto roomMode    = "roomMode";
    inline constexpr auto roomLevel   = "roomLevel";
    inline constexpr auto breathsOn   = "breathsOn";
    inline constexpr auto essOn       = "essOn";
    inline constexpr auto essReduction = "essReduction";
    inline constexpr auto essSensitivity = "essSensitivity";
    inline constexpr auto tkOn        = "tkOn";
    inline constexpr auto tkReduction = "tkReduction";
    inline constexpr auto tkSensitivity = "tkSensitivity";
}

// Presets de fábrica (Logic los muestra en su menú de ajustes y la interfaz en el suyo).
struct DeBreathPreset
{
    const char* name;
    float sensitivity, reductionDb, fadeMs;
    int roomMode;
    float roomLevelDb;
    bool essOn = false;
    float essReductionDb = 6.0f, essSensitivity = 50.0f;
    bool breathsOn = true;
    bool tkOn = false;
    float tkReductionDb = 4.0f, tkSensitivity = 50.0f;
};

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

    static const std::vector<DeBreathPreset>& presets();
    int getNumPrograms() override { return (int) presets().size(); }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() { return state; }

    // Lecturas para la interfaz (se escriben desde el hilo de audio).
    float getReductionDb() const noexcept { return reductionDb.load(); }
    float getEssReductionDb() const noexcept { return essReductionNow.load(); }
    int getEssCount() const noexcept { return essCount.load(); }
    float getTkReductionDb() const noexcept { return tkReductionNow.load(); }
    int getTkCount() const noexcept { return tkCount.load(); }
    float getInputDb() const noexcept { return inputDb.load(); }
    float getOutputDb() const noexcept { return outputDb.load(); }
    int getBreathCount() const noexcept { return breathCount.load(); }
    // Solo para leer la gráfica (getDisplayWriteCount / getDisplayPoint son atómicos).
    const debreath::BreathEngine& getEngine() const noexcept { return engine; }

    // Room tone: aprender el perfil de la sala (se pide desde la interfaz y lo
    // aplica el hilo de audio al empezar el siguiente bloque).
    void startLearning() noexcept { learnRequest.store (1); }
    void stopLearning() noexcept { learnRequest.store (2); }
    bool isLearning() const noexcept { return learningNow.load(); }
    float getLearnProgress() const noexcept { return engine.getLearnProgress(); }
    bool hasLearnedProfile() const noexcept { return learnedNow.load(); }
    float getRoomLevelDb() const noexcept { return engine.getRoomLevelDb(); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState state;
    debreath::BreathEngine engine;

    std::atomic<float>* sensitivity = nullptr;
    std::atomic<float>* reduction   = nullptr;
    std::atomic<float>* fade        = nullptr;
    std::atomic<float>* listen      = nullptr;
    std::atomic<float>* roomMode    = nullptr;
    std::atomic<float>* roomLevel   = nullptr;
    std::atomic<float>* breathsOn   = nullptr;
    std::atomic<float>* essOn       = nullptr;
    std::atomic<float>* essReduction = nullptr;
    std::atomic<float>* essSensitivity = nullptr;
    std::atomic<float>* tkOn = nullptr;
    std::atomic<float>* tkReduction = nullptr;
    std::atomic<float>* tkSensitivity = nullptr;

    int currentProgram = 0;
    std::atomic<int> learnRequest { 0 };
    std::atomic<bool> learningNow { false }, learnedNow { false };
    // Perfil aprendido: se guarda con el proyecto. El hilo de audio lo copia al
    // motor (o desde él) solo si consigue el cerrojo sin esperar.
    juce::SpinLock profileLock;
    std::vector<float> savedProfile, pendingProfile;
    std::atomic<bool> profilePending { false };

    std::atomic<float> reductionDb { 0.0f };
    std::atomic<float> inputDb { -100.0f };
    std::atomic<float> outputDb { -100.0f };
    std::atomic<int> breathCount { 0 }, essCount { 0 }, tkCount { 0 };
    std::atomic<float> essReductionNow { 0.0f }, tkReductionNow { 0.0f };
    bool wasInBreath = false, wasInEss = false, wasInTk = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeBreathProcessor)
};
