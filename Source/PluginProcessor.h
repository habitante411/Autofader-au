#pragma once
#include <limits>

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
    inline constexpr auto autoMode  = "autoMode";  // Off / Read / Write
    inline constexpr auto riderGain = "riderGain"; // posición del fader, la que Logic graba
    inline constexpr auto mode      = "mode";      // Studio (lookahead) / Live (latencia 0)
    inline constexpr auto peakGuard = "peakGuard"; // Off / Suave / Fuerte
    inline constexpr auto gain      = "gain";      // ganancia fija (la ajusta LEARN)
    inline constexpr auto detection = "detection"; // RMS / RMS+Picos / Picos
    inline constexpr auto music     = "music";     // Music Sensitivity 0..100 %
    inline constexpr auto autoGain  = "autoGain";  // Auto Gain: el plugin fija la ganancia y centra el rider
}

enum class AutoMode { Off = 0, Read = 1, Write = 2 };

struct FactoryPreset
{
    const char* name;
    float target, rangeUp, rangeDown;
    int speed; // 0 Fast, 1 Slow
    float vocal;
};

class AutoFaderProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    AutoFaderProcessor();
    ~AutoFaderProcessor() override;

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

    // Presets de fábrica: Logic los muestra en su menú de ajustes.
    static const std::vector<FactoryPreset>& factoryPresets();
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    // Presets del usuario: archivos .xml en ~/Library/Application Support/AutoFader/Presets
    static juce::File getUserPresetFolder();
    juce::Array<juce::File> getUserPresets() const;
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File& file);
    int getPresetVersion() const noexcept { return presetVersion.load(); }

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() { return state; }

    // Lecturas para la interfaz (se escriben desde el hilo de audio).
    float getFaderDb() const noexcept { return faderDb.load(); }
    float getInputDb() const noexcept { return inputDb.load(); }
    float getGateDb() const noexcept  { return gateDb.load(); }
    bool  isVoiced() const noexcept   { return voiced.load(); }
    bool  isWriting() const noexcept  { return writing.load(); }
    float getGuardDb() const noexcept { return guardDb.load(); }
    float getMusicOffsetDb() const noexcept { return musicOffset.load(); }
    // Ganancia fija aplicada ahora (la de Auto Gain o la manual).
    float getAppliedGainDb() const noexcept { return appliedGain.load(); }
    bool  isAutoGain() const noexcept { return autoGainP->load() > 0.5f; }
    bool  hasSidechainSignal() const noexcept { return musicActive.load(); }

    // LEARN: mientras está activo mide la voz; al pararlo ajusta Gain para
    // que la voz llegue al Target y el rider trabaje alrededor de 0 dB.
    void setLearning (bool on) { learnWanted.store (on); }
    bool isLearning() const noexcept { return learnWanted.load(); }
    bool  isStudio() const noexcept   { return mode->load() < 0.5f; }
    AutoMode getAutoMode() const noexcept { return static_cast<AutoMode> (juce::roundToInt (autoMode->load())); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override; // escritura de automatización (hilo de mensajes)

    juce::AudioProcessorValueTreeState state;
    autofader::RiderEngine engine;

    std::atomic<float>* target    = nullptr;
    std::atomic<float>* rangeUp   = nullptr;
    std::atomic<float>* rangeDown = nullptr;
    std::atomic<float>* speed     = nullptr;
    std::atomic<float>* vocal     = nullptr;
    std::atomic<float>* autoMode  = nullptr;
    std::atomic<float>* riderGain = nullptr;
    std::atomic<float>* mode      = nullptr;
    std::atomic<float>* peakGuard = nullptr;
    std::atomic<float>* gain      = nullptr;
    std::atomic<float>* autoGainP = nullptr;
    std::atomic<float>  appliedGain { 0.0f };
    // Nivel medido por AUTO: se guarda con el proyecto y se restaura al abrirlo.
    std::atomic<float>  autoLevelNow { std::numeric_limits<float>::quiet_NaN() };
    std::atomic<float>  autoLevelPending { std::numeric_limits<float>::quiet_NaN() };
    bool                lastAutoGain = true; // hilo de mensajes
    std::atomic<bool>   autoRestart { false };
    std::atomic<float>* detection = nullptr;
    std::atomic<float>* music     = nullptr;
    std::atomic<float>  musicOffset { 0.0f };
    std::atomic<bool>   musicActive { false };
    std::atomic<bool>   learnWanted { false };
    bool                learnActive = false;          // hilo de audio
    std::atomic<float>  learnedDb { 0.0f };
    std::atomic<bool>   learnReady { false };
    std::atomic<int> reportedLatency { -1 };
    void updateLatency();
    juce::RangedAudioParameter* riderParam = nullptr;

    std::atomic<float> faderDb { 0.0f };
    std::atomic<float> inputDb { -100.0f };
    std::atomic<float> gateDb { -100.0f };
    std::atomic<bool>  voiced { false };
    std::atomic<float> guardDb { 0.0f };
    std::atomic<bool>  playing { false };
    std::atomic<bool>  writing { false };
    bool gestureOpen = false;
    int currentProgram = 0;
    std::atomic<int> presetVersion { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFaderProcessor)
};
