#include "PluginEditor.h"

namespace
{
    const juce::Colour background (0xff17191e), panel (0xff1f2228), well (0xff121418),
                       amber (0xfff2a541), text (0xffe8eaee), muted (0xffa9aeb8);
}

DeBreathEditor::DeBreathEditor (DeBreathProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setupKnob (sensitivity, ParamIDs::sensitivity, "Sensibilidad");
    setupKnob (reduction,   ParamIDs::reduction,   "Reduccion");
    setupKnob (release,     ParamIDs::release,     "Release");

    listen.setColour (juce::ToggleButton::tickColourId, amber);
    listen.setColour (juce::ToggleButton::textColourId, text);
    addAndMakeVisible (listen);
    listenAttachment = std::make_unique<ButtonAttachment> (processor.getState(), ParamIDs::listen, listen);

    setSize (600, 300);
    startTimerHz (30);
}

DeBreathEditor::~DeBreathEditor() { stopTimer(); }

void DeBreathEditor::setupKnob (Knob& k, const juce::String& paramId, const juce::String& name)
{
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, amber);
    k.slider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff2f343d));
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (k.slider);
    k.attachment = std::make_unique<SliderAttachment> (processor.getState(), paramId, k.slider);
    k.label.setText (name.toUpperCase(), juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setColour (juce::Label::textColourId, muted);
    addAndMakeVisible (k.label);
}

void DeBreathEditor::timerCallback()
{
    shownReductionDb = processor.getReductionDb();
    shownCount = processor.getBreathCount();
    repaint();
}

void DeBreathEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (panel);
    g.fillRect (0, 0, getWidth(), 44);

    g.setColour (text);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText ("DeBreath", 16, 10, 200, 24, juce::Justification::left);
    g.setColour (muted);
    g.setFont (juce::FontOptions (11.0f));
    const auto latencyMs = 1000.0 * processor.getLatencySamples() / juce::jmax (1.0, processor.getSampleRate());
    g.drawText ("Lookahead " + juce::String (juce::roundToInt (latencyMs)) + " ms",
                getWidth() - 216, 10, 200, 24, juce::Justification::right);

    // Medidor de reducción: 0 arriba, -24 dB abajo.
    auto m = meterArea.toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (m, 5.0f);
    const float frac = juce::jlimit (0.0f, 1.0f, shownReductionDb / 24.0f);
    g.setColour (amber);
    g.fillRoundedRectangle (m.withHeight (m.getHeight() * frac), 5.0f);

    g.setColour (amber);
    g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    g.drawText (juce::String (-shownReductionDb, 1) + " dB",
                meterArea.withY (meterArea.getBottom() + 4).withHeight (20).expanded (30, 0), juce::Justification::centred);
    g.setColour (muted);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("Resp.: " + juce::String (shownCount),
                meterArea.withY (meterArea.getBottom() + 24).withHeight (16).expanded (30, 0), juce::Justification::centred);
}

void DeBreathEditor::resized()
{
    auto area = getLocalBounds().reduced (16).withTrimmedTop (40);

    meterArea = area.removeFromRight (40).withTrimmedBottom (48).reduced (8, 0);
    area.removeFromRight (24);

    listen.setBounds (area.removeFromBottom (30));
    area.removeFromBottom (8);

    const int w = area.getWidth() / 3;
    for (auto* k : { &sensitivity, &reduction, &release })
    {
        auto col = area.removeFromLeft (w);
        k->label.setBounds (col.removeFromTop (20));
        k->slider.setBounds (col.reduced (4));
    }
}
