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
                                                       NormalisableRange<float> (5.0f, 40.0f, 1.0f), 20.0f,
                                                       AudioParameterFloatAttributes().withLabel ("ms")));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::listen, 1 }, "Solo respiraciones", false));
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
    breathCount.store (0);
    wasInBreath = false;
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
    engine.setSettings (s);

    engine.process (buffer.getArrayOfWritePointers(), getTotalNumOutputChannels(), buffer.getNumSamples());

    const bool inBreath = engine.getMask() > 0.5f;
    if (inBreath && ! wasInBreath) breathCount.fetch_add (1);
    wasInBreath = inBreath;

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
        copyXmlToBinary (*xml, destData);
}

void DeBreathProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DeBreathProcessor();
}
