#include "PluginProcessor.h"
#include "PluginEditor.h"

DeBreathProcessor::DeBreathProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "DeBreath", createLayout())
{
    sensitivity = state.getRawParameterValue (ParamIDs::sensitivity);
    reduction   = state.getRawParameterValue (ParamIDs::reduction);
    fade        = state.getRawParameterValue (ParamIDs::fade);
    listen      = state.getRawParameterValue (ParamIDs::listen);
    roomMode    = state.getRawParameterValue (ParamIDs::roomMode);
    roomLevel   = state.getRawParameterValue (ParamIDs::roomLevel);
    breathsOn   = state.getRawParameterValue (ParamIDs::breathsOn);
    essOn       = state.getRawParameterValue (ParamIDs::essOn);
    essReduction = state.getRawParameterValue (ParamIDs::essReduction);
    essSensitivity = state.getRawParameterValue (ParamIDs::essSensitivity);
    tkOn = state.getRawParameterValue (ParamIDs::tkOn);
    tkReduction = state.getRawParameterValue (ParamIDs::tkReduction);
    tkSensitivity = state.getRawParameterValue (ParamIDs::tkSensitivity);
    savedProfile.reserve (8193); // el hilo de audio copia aquí sin reservar memoria
    pendingProfile.reserve (8193);
}

const std::vector<DeBreathPreset>& DeBreathProcessor::presets()
{
    // nombre, sensibilidad %, reducción dB, suavizado ms, room tone (0 Off, 1 Auto, 2 Aprendido), nivel room tone dB,
    // [eses activas, reducción de eses dB, sensibilidad de eses %, respiraciones activas,
    //  t/k/ch activas, reducción t/k/ch dB, sensibilidad t/k/ch %]
    // Los presets nuevos van siempre al final (Logic los guarda por número).
    static const std::vector<DeBreathPreset> list {
        { "Natural",                   50.0f,  9.0f, 20.0f, 1,  0.0f },
        { "Suave (apenas se nota)",    45.0f,  6.0f, 30.0f, 1,  0.0f },
        { "Fuerte",                    60.0f, 15.0f, 15.0f, 1,  0.0f },
        { "Casi eliminar",             60.0f, 24.0f, 12.0f, 1,  0.0f },
        { "Voz susurrada / con aire",  35.0f,  8.0f, 25.0f, 1, -2.0f },
        { "Locución / podcast",        55.0f, 12.0f, 15.0f, 1,  0.0f },
        { "Directo seco (sin room tone)", 50.0f, 9.0f, 20.0f, 0, 0.0f },
        { "Natural + eses suaves",     50.0f,  9.0f, 20.0f, 1,  0.0f, true,  4.0f, 50.0f },
        { "Natural + eses",            50.0f,  9.0f, 20.0f, 1,  0.0f, true,  6.0f, 50.0f },
        { "Solo eses",                 50.0f,  9.0f, 20.0f, 1,  0.0f, true,  6.0f, 50.0f, false },
        { "Solo eses fuerte",          50.0f,  9.0f, 20.0f, 1,  0.0f, true, 10.0f, 60.0f, false },
        { "Natural + eses + t, k, ch", 50.0f,  9.0f, 20.0f, 1,  0.0f, true,  6.0f, 50.0f, true,  true, 4.0f, 50.0f },
        { "Solo eses + t, k, ch",      50.0f,  9.0f, 20.0f, 1,  0.0f, true,  6.0f, 50.0f, false, true, 4.0f, 50.0f },
    };
    return list;
}

void DeBreathProcessor::setCurrentProgram (int index)
{
    const auto& list = presets();
    if (index < 0 || index >= (int) list.size()) return;
    currentProgram = index;
    const auto& p = list[(size_t) index];
    auto set = [this] (const char* id, float value)
    {
        if (auto* param = state.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    set (ParamIDs::sensitivity, p.sensitivity);
    set (ParamIDs::reduction, p.reductionDb);
    set (ParamIDs::fade, p.fadeMs);
    set (ParamIDs::roomMode, (float) p.roomMode);
    set (ParamIDs::roomLevel, p.roomLevelDb);
    set (ParamIDs::breathsOn, p.breathsOn ? 1.0f : 0.0f);
    set (ParamIDs::essOn, p.essOn ? 1.0f : 0.0f);
    set (ParamIDs::essReduction, p.essReductionDb);
    set (ParamIDs::essSensitivity, p.essSensitivity);
    set (ParamIDs::tkOn, p.tkOn ? 1.0f : 0.0f);
    set (ParamIDs::tkReduction, p.tkReductionDb);
    set (ParamIDs::tkSensitivity, p.tkSensitivity);
    set (ParamIDs::listen, 0.0f);
}

const juce::String DeBreathProcessor::getProgramName (int index)
{
    const auto& list = presets();
    return index >= 0 && index < (int) list.size() ? juce::String (juce::CharPointer_UTF8 (list[(size_t) index].name)) : juce::String();
}

juce::AudioProcessorValueTreeState::ParameterLayout DeBreathProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::sensitivity, 1 }, "Sensibilidad",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
                                                       AudioParameterFloatAttributes().withLabel ("%")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::reduction, 1 }, "Reduccion",
                                                       NormalisableRange<float> (0.0f, 24.0f, 0.1f), 9.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::fade, 1 }, "Suavizado",
                                                       NormalisableRange<float> (5.0f, 30.0f, 1.0f), 20.0f,
                                                       AudioParameterFloatAttributes().withLabel ("ms")));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::listen, 1 }, "Escuchar lo detectado", false));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::roomMode, 1 }, "Room tone",
                                                        StringArray { "Off", "Auto", "Aprendido" }, 1));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::roomLevel, 1 }, "Nivel room tone",
                                                       NormalisableRange<float> (-12.0f, 6.0f, 0.5f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    // Añadidos en la 0.5 (versionHint 2): por defecto, los proyectos guardados suenan igual.
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::breathsOn, 2 }, "Respiraciones", true));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::essOn, 2 }, "Eses", false));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::essReduction, 2 }, "Reduccion eses",
                                                       NormalisableRange<float> (0.0f, 12.0f, 0.1f), 6.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::essSensitivity, 2 }, "Sensibilidad eses",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
                                                       AudioParameterFloatAttributes().withLabel ("%")));
    // Añadidos en la 0.6 (versionHint 3).
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::tkOn, 3 }, "T K CH", false));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::tkReduction, 3 }, "Reduccion t k ch",
                                                       NormalisableRange<float> (0.0f, 12.0f, 0.1f), 4.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::tkSensitivity, 3 }, "Sensibilidad t k ch",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
                                                       AudioParameterFloatAttributes().withLabel ("%")));
    return layout;
}

bool DeBreathProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void DeBreathProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate, juce::jmax (1, getTotalNumOutputChannels()));
    setLatencySamples (engine.getLatencySamples());
    {
        const juce::SpinLock::ScopedLockType lock (profileLock);
        if (! savedProfile.empty()) engine.setLearnedProfile (savedProfile);
    }
    learnedNow.store (engine.hasLearnedProfile());
    breathCount.store (0);
    essCount.store (0);
    tkCount.store (0);
    wasInBreath = wasInEss = wasInTk = false;
}

void DeBreathProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    float peakIn = 0.0f;
    for (int ch = 0; ch < getTotalNumInputChannels(); ++ch)
        peakIn = juce::jmax (peakIn, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));

    debreath::Settings s;
    s.sensitivity   = sensitivity->load();
    s.reductionDb   = reduction->load();
    s.fadeMs        = fade->load();
    s.listenBreaths = listen->load() > 0.5f;
    s.roomMode      = juce::jlimit (0, 2, (int) std::lround (roomMode->load()));
    s.roomLevelDb   = roomLevel->load();
    s.breathsOn     = breathsOn->load() > 0.5f;
    s.essOn         = essOn->load() > 0.5f;
    s.essReductionDb = essReduction->load();
    s.essSensitivity = essSensitivity->load();
    s.tkOn          = tkOn->load() > 0.5f;
    s.tkReductionDb = tkReduction->load();
    s.tkSensitivity = tkSensitivity->load();
    engine.setSettings (s);

    // Peticiones de la interfaz y perfil cargado del proyecto.
    if (const int req = learnRequest.load(); req != 0)
    {
        if (req == 1) { engine.setLearning (true); learnRequest.store (0); }
        else
        {
            const juce::SpinLock::ScopedTryLockType lock (profileLock);
            if (lock.isLocked())
            {
                engine.setLearning (false);
                if (engine.hasLearnedProfile()) savedProfile = engine.getLearnedProfileRef(); // mismo tamaño: sin reservar memoria
                learnRequest.store (0);
            }
        }
    }
    if (profilePending.load())
    {
        const juce::SpinLock::ScopedTryLockType lock (profileLock);
        if (lock.isLocked()) { engine.setLearnedProfile (pendingProfile); profilePending.store (false); }
    }
    learningNow.store (engine.isLearning());
    learnedNow.store (engine.hasLearnedProfile());

    engine.process (buffer.getArrayOfWritePointers(), getTotalNumOutputChannels(), buffer.getNumSamples());

    const bool inBreath = engine.getMask() > 0.5f;
    if (inBreath && ! wasInBreath) breathCount.fetch_add (1);
    wasInBreath = inBreath;
    const bool inEss = engine.getEssMask() > 0.5f;
    if (inEss && ! wasInEss) essCount.fetch_add (1);
    wasInEss = inEss;
    essReductionNow.store (engine.getEssReductionDb());
    const bool inTk = engine.getTkMask() > 0.5f;
    if (inTk && ! wasInTk) tkCount.fetch_add (1);
    wasInTk = inTk;
    tkReductionNow.store (engine.getTkReductionDb());

    float peakOut = 0.0f;
    for (int ch = 0; ch < getTotalNumOutputChannels(); ++ch)
        peakOut = juce::jmax (peakOut, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
    outputDb.store (juce::Decibels::gainToDecibels (peakOut, -100.0f));

    reductionDb.store (engine.getGainReductionDb());
    inputDb.store (juce::Decibels::gainToDecibels (peakIn, -100.0f));
}

juce::AudioProcessorEditor* DeBreathProcessor::createEditor()
{
    return new DeBreathEditor (*this);
}

void DeBreathProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = state.copyState().createXml())
    {
        const juce::SpinLock::ScopedLockType lock (profileLock);
        if (! savedProfile.empty())
        {
            juce::MemoryBlock mb (savedProfile.data(), savedProfile.size() * sizeof (float));
            xml->setAttribute ("roomProfile", mb.toBase64Encoding());
        }
        copyXmlToBinary (*xml, destData);
    }
}

void DeBreathProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            juce::MemoryBlock mb;
            std::vector<float> profile;
            if (mb.fromBase64Encoding (xml->getStringAttribute ("roomProfile")) && mb.getSize() >= sizeof (float))
            {
                profile.resize (mb.getSize() / sizeof (float));
                std::memcpy (profile.data(), mb.getData(), profile.size() * sizeof (float));
            }
            xml->removeAttribute ("roomProfile");
            state.replaceState (juce::ValueTree::fromXml (*xml));
            if (! profile.empty())
            {
                const juce::SpinLock::ScopedLockType lock (profileLock);
                savedProfile = profile;
                pendingProfile = profile;
                profilePending.store (true);
            }
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DeBreathProcessor();
}
