#include "PluginProcessor.h"
#include "PluginEditor.h"

AutoFaderProcessor::AutoFaderProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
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
    autoGainP = state.getRawParameterValue (ParamIDs::autoGain);
    detection = state.getRawParameterValue (ParamIDs::detection);
    music     = state.getRawParameterValue (ParamIDs::music);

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
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::music, 1 }, "Music Sensitivity",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
                                                       AudioParameterFloatAttributes().withLabel ("%")));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::autoGain, 1 }, "Auto Gain", true,
                                                      AudioParameterBoolAttributes().withAutomatable (false)));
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
    ++presetVersion;
}

//==============================================================================
namespace
{
    // Parámetros que guarda un preset (no la automatización ni el modo Read/Write).
    const char* const presetParams[] = { ParamIDs::target, ParamIDs::rangeUp, ParamIDs::rangeDown, ParamIDs::speed,
                                         ParamIDs::vocal, ParamIDs::mode, ParamIDs::peakGuard, ParamIDs::gain, ParamIDs::autoGain,
                                         ParamIDs::detection, ParamIDs::music };
}

juce::File AutoFaderProcessor::getUserPresetFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Application Support").getChildFile ("AutoFader").getChildFile ("Presets");
}

juce::Array<juce::File> AutoFaderProcessor::getUserPresets() const
{
    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.xml");
    files.sort();
    return files;
}

bool AutoFaderProcessor::saveUserPreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty())
        return false;

    juce::XmlElement xml ("AutoFaderPreset");
    xml.setAttribute ("name", name.trim());
    for (auto* id : presetParams)
        if (auto* p = state.getParameter (id))
            xml.setAttribute (id, p->convertFrom0to1 (p->getValue()));

    auto folder = getUserPresetFolder();
    folder.createDirectory();
    return xml.writeTo (folder.getChildFile (clean + ".xml"));
}

bool AutoFaderProcessor::loadUserPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("AutoFaderPreset"))
        return false;

    for (auto* id : presetParams)
        if (xml->hasAttribute (id))
            if (auto* p = state.getParameter (id))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 ((float) xml->getDoubleAttribute (id)));
                p->endChangeGesture();
            }
    return true;
}

//==============================================================================
bool AutoFaderProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (layouts.getMainInputChannelSet() != out)
        return false;

    // Sidechain opcional: desactivado, mono o estéreo.
    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void AutoFaderProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    reportedLatency.store (-1);
    updateLatency();
}

void AutoFaderProcessor::updateLatency()
{
    // Studio: el audio sale 250 ms tarde y Logic lo compensa. Live: latencia 0.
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

    auto mainBuf = getBusBuffer (buffer, true, 0);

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
    s.autoGain      = autoGainP->load() > 0.5f;
    s.detection     = static_cast<autofader::Detection> (juce::roundToInt (detection->load()));
    s.musicSens     = music->load() / 100.0f;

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
    if (autoRestart.exchange (false)) engine.restartAutoMeasure();
    if (const float pend = autoLevelPending.exchange (std::numeric_limits<float>::quiet_NaN()); ! std::isnan (pend))
        engine.setAutoLevelDb (pend);

    // Base musical por sidechain (Logic: menú "Cadena lateral" de la cabecera del plugin).
    if (auto* scBus = getBus (true, 1); scBus != nullptr && scBus->isEnabled())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if (sc.getNumChannels() > 0)
            engine.setSidechain (sc.getArrayOfReadPointers(), sc.getNumChannels());
    }

    engine.process (mainBuf.getArrayOfWritePointers(), mainBuf.getNumChannels(), mainBuf.getNumSamples());
    musicOffset.store (engine.getMusicOffsetDb());
    appliedGain.store (engine.getAppliedOffsetDb());
    autoLevelNow.store ((float) engine.getAutoLevelDb());
    musicActive.store (engine.hasMusic());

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

    // Al apagar Auto Gain, Gain se queda con la ganancia que estaba aplicando
    // (sin saltos de volumen); a partir de ahí es manual.
    if (const bool a = isAutoGain(); a != lastAutoGain)
    {
        lastAutoGain = a;
        if (a) autoRestart.store (true); // al encender AUTO, vuelve a medir la voz
        if (! a)
            if (auto* p = state.getParameter (ParamIDs::gain))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, appliedGain.load())));
                p->endChangeGesture();
            }
    }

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
    {
        // Nivel medido por AUTO: así, al reabrir el proyecto en Read, la voz
        // tiene la misma ganancia que cuando se escribió la automatización.
        if (const float lvl = autoLevelNow.load(); ! std::isnan (lvl))
            xml->setAttribute ("autoLevelDb", (double) lvl);
        copyXmlToBinary (*xml, destData);
    }
}

void AutoFaderProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            if (xml->hasAttribute ("autoLevelDb"))
            {
                const float lvl = (float) xml->getDoubleAttribute ("autoLevelDb");
                autoLevelPending.store (lvl);
                autoLevelNow.store (lvl);
                xml->removeAttribute ("autoLevelDb");
            }
            state.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AutoFaderProcessor();
}
