#pragma once

#include "PluginProcessor.h"

// Interfaz de la Fase 1: tres mandos, el interruptor de escucha y un medidor
// de reducción. La interfaz completa de la maqueta llega en la Fase 4.
class DeBreathEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DeBreathEditor (DeBreathProcessor&);
    ~DeBreathEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    void setupKnob (Knob&, const juce::String& paramId, const juce::String& name);

    DeBreathProcessor& processor;
    Knob sensitivity, reduction, release;
    juce::ToggleButton listen { "Solo respiraciones" };
    std::unique_ptr<ButtonAttachment> listenAttachment;

    juce::Rectangle<int> meterArea;
    float shownReductionDb = 0.0f;
    int shownCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeBreathEditor)
};
