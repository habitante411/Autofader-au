#include "PluginProcessor.h"
#include "PluginEditor.h"

AutoFaderProcessor::AutoFaderProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "AutoFader", createLayout())
{
    target    = state.getRawParameterValue (ParamIDs::target);
    rangeUp   = state.getRawParameterValue (ParamIDs::rangeUp);
    rangeDown = state.getRawParameterValue (ParamIDs::rangeDown);
    speed     = state.getRawParameterValue (ParamIDs::speed);
    vocal     = state.getRawParameterValue (ParamIDs::vocal);
    autoMode  = state.getRawParameterValue (ParamIDs::autoMode);
    riderGain = state.getRawParameterValue (ParamIDs::riderGain);
    riderParam = state.getParameter (ParamIDs::riderGain);
    mode      = state.getRawParameterValue (ParamIDs::mode);
    peakGuard = state.getRawParameterValue (ParamIDs::peakGuard);
    gain      = state.getRawParameterValue (ParamIDs::gain);
    detection = state.getRawParameterValue (ParamIDs::detection);

    startTimerHz (50);
}

AutoFaderProcessor::~AutoFaderProcessor()
{
    stopTimer();
    if (gestureOpen && riderParam != nullptr)
        riderParam->endChangeGesture();
}

juce::AudioProcessorValueTreeState::ParameterLayout AutoFaderProcessor::createLayout()
{
    using namespace juce;
    auto dB = AudioParameterFloatAttributes().withLabel ("dB");

    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::target, 1 }, "Target",
                                                       NormalisableRange<float> (-40.0f, 0.0f, 0.1f), -18.0f, dB));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::rangeUp, 1 }, "Range Up",
                                                       NormalisableRange<float> (0.0f, 12.0f, 0.1f), 6.0f, dB));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::rangeDown, 1 }, "Range Down",
                                                       NormalisableRange<float> (0.0f, 12.0f, 0.1f), 6.0f, dB));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::speed, 1 }, "Speed",
                                                        StringArray { "Fast", "Slow" }, 1));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::vocal, 1 }, "Vocal Sensitivity",
                                                       NormalisableRange<float> (-80.0f, -20.0f, 0.1f), -45.0f, dB));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::autoMode, 1 }, "Automation",
                                                        StringArray { "Off", "Read", "Write" }, 0,
                                                        AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::riderGain, 1 }, "Rider Gain",
                                                       NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f, dB));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::mode, 1 }, "Mode",
                                                        StringArray { "Studio", "Live" }, 0,
                                                        AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::peakGuard, 1 }, "Peak Control",
                                                        StringArray { "Off", "Suave", "Fuerte" }, 1));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::gain, 1 }, "Gain",
                                                       NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, dB));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::detection, 1 }, "Detection",
                                                        StringArray { "RMS", "RMS+Picos", "Picos" }, 1));
    return layout;
}

//==============================================================================
const std::vector<FactoryPreset>& AutoFaderProcessor::factoryPresets()
{
    // Puntos de partida habituales para un rider de voz. Ajusta Target al
    // nivel de tu mezcla: es lo primero que cambia de una canción a otra.
    static const std::vector<FactoryPreset> presets {
        { "Voz principal (equilibrado)",   -18.0f, 6.0f, 6.0f, 1, -45.0f },
        { "Voz pop (control fino)",        -16.0f, 4.0f, 4.0f, 0, -42.0f },
        { "Balada / voz íntima",           -20.0f, 6.0f, 3.0f, 1, -48.0f },
        { "Rap / voz rápida",              -16.0f, 6.0f, 6.0f, 0, -40.0f },
        { "Rock / voz con mucho rango",    -16.0f, 4.0f, 8.0f, 0, -40.0f },
        { "Coros y dobles",                -22.0f, 3.0f, 3.0f, 1, -45.0f },
        { "Podcast / locución",            -20.0f, 9.0f, 6.0f, 1, -45.0f },
        { "Directo con sangrado",          -18.0f, 4.0f, 6.0f, 0, -35.0f },
        { "Instrumento solista",           -18.0f, 6.0f, 6.0f, 1, -50.0f },
    };
    return presets;
}

int AutoFaderProcessor::getNumPrograms() { return (int) factoryPresets().size(); }

const juce::String AutoFaderProcessor::getProgramName (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))
        return juce::String (juce::CharPointer_UTF8 (factoryPresets()[(size_t) index].name));
    return {};
}

void AutoFaderProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms()))
        return;

    currentProgram = index;
    const auto& p = factoryPresets()[(size_t) index];
    const auto set = [this] (const char* id, float value)
    {
        if (auto* param = state.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set (ParamIDs::target, p.target);
    set (ParamIDs::rangeUp, p.rangeUp);
    set (ParamIDs::rangeDown, p.rangeDown);
    set (ParamIDs::speed, (float) p.speed);
    set (ParamIDs::vocal, p.vocal);
}

//==============================================================================
bool AutoFaderProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void AutoFaderProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    reportedLatency.store (-1);
    updateLatency();
}

void AutoFaderProcessor::updateLatency()
{
    // Studio: el audio sale 30 ms tarde y Logic lo compensa. Live: latencia 0.
    const int latency = isStudio() ? engine.getLookaheadSamples() : 0;
    if (latency != reportedLatency.load())
    {
        reportedLatency.store (latency);
        setLatencySamples (latency);
    }
}

void AutoFaderProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    bool isPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            isPlaying = pos->getIsPlaying();
    playing.store (isPlaying);

    autofader::RiderSettings s;
    s.targetDb      = target->load();
    s.rangeUpDb     = rangeUp->load();
    s.rangeDownDb   = rangeDown->load();
    s.speed         = speed->load() < 0.5f ? autofader::Speed::Fast : autofader::Speed::Slow;
    s.vocalThreshDb = vocal->load();
    s.studio        = isStudio() && reportedLatency.load() > 0;
    s.peakGuard     = static_cast<autofader::PeakGuard> (juce::roundToInt (peakGuard->load()));
    s.gainOffsetDb  = gain->load();
    s.detection     = static_cast<autofader::Detection> (juce::roundToInt (detection->load()));

    // LEARN (arranque y parada pedidos desde la interfaz)
    const bool wantLearn = learnWanted.load();
    if (wantLearn && ! learnActive) { engine.startLearning(); learnActive = true; }
    else if (! wantLearn && learnActive)
    {
        engine.stopLearning();
        learnActive = false;
        const double lvl = engine.getLearnedLevelDb();
        if (! std::isnan (lvl)) { learnedDb.store ((float) lvl); learnReady.store (true); }
    }
    // Read: el fader sigue la curva de "Rider Gain" escrita en Logic.
    s.readMode       = getAutoMode() == AutoMode::Read;
    s.externalGainDb = riderGain->load();
    engine.setSettings (s);

    engine.process (buffer.getArrayOfWritePointers(), getTotalNumOutputChannels(), buffer.getNumSamples());

    faderDb.store (engine.getGainDb());
    inputDb.store (engine.getLevelDb());
    gateDb.store (engine.getGateDb());
    voiced.store (engine.isVoiced());
    guardDb.store (engine.getGuardDb());
}

void AutoFaderProcessor::timerCallback()
{
    // Write: mientras Logic reproduce, el plugin "toca" su parámetro Rider Gain
    // como si fuera un fader físico. Con la pista en Latch o Touch, Logic graba
    // esos movimientos en la automatización de "AutoFader > Rider Gain".
    updateLatency();

    // Resultado de LEARN: Gain = Target - nivel medio de la voz.
    if (learnReady.exchange (false))
        if (auto* p = state.getParameter (ParamIDs::gain))
        {
            const float g = juce::jlimit (-24.0f, 24.0f, target->load() - learnedDb.load());
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (g));
            p->endChangeGesture();
        }

    if (riderParam == nullptr)
        return;

    const bool shouldWrite = getAutoMode() == AutoMode::Write && playing.load();
    if (shouldWrite)
    {
        if (! gestureOpen) { riderParam->beginChangeGesture(); gestureOpen = true; }
        const float v = riderParam->convertTo0to1 (faderDb.load());
        if (std::abs (v - riderParam->getValue()) > 1.0e-4f)
            riderParam->setValueNotifyingHost (v);
    }
    else if (gestureOpen)
    {
        riderParam->endChangeGesture();
        gestureOpen = false;
    }
    writing.store (gestureOpen);
}

juce::AudioProcessorEditor* AutoFaderProcessor::createEditor()
{
    return new AutoFaderEditor (*this);
}

void AutoFaderProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void AutoFaderProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AutoFaderProcessor();
}
