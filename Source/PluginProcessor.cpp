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
                                                       NormalisableRange<float> (-80.0f, -20.0f, 0.1f), -50.0f, dB));
    return layout;
}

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
}

void AutoFaderProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    autofader::RiderSettings s;
    s.targetDb    = target->load();
    s.rangeUpDb   = rangeUp->load();
    s.rangeDownDb = rangeDown->load();
    s.speed       = speed->load() < 0.5f ? autofader::Speed::Fast : autofader::Speed::Slow;
    s.vocalThreshDb = vocal->load();
    engine.setSettings (s);

    engine.process (buffer.getArrayOfWritePointers(), getTotalNumOutputChannels(), buffer.getNumSamples());

    faderDb.store (engine.getGainDb());
    inputDb.store (engine.getLevelDb());
    gateDb.store (engine.getGateDb());
    voiced.store (engine.isVoiced());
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
