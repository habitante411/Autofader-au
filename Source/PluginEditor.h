#pragma once

#include "PluginProcessor.h"

// Interfaz de la Fase 1: cuatro controles y un medidor que muestra la
// posición del fader virtual y el nivel detectado.
class AutoFaderEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AutoFaderEditor (AutoFaderProcessor&);
    ~AutoFaderEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<SliderAttachment> attachment;
    };

    void setupKnob (Knob&, const juce::String& paramId, const juce::String& name);

    AutoFaderProcessor& processor;
    Knob target, rangeUp, rangeDown, vocal;
    juce::ComboBox speed;
    juce::Label speedLabel;
    std::unique_ptr<ComboAttachment> speedAttachment;

    juce::Rectangle<int> meterArea, voiceArea;
    float shownFaderDb = 0.0f, shownInputDb = -100.0f, shownGateDb = -100.0f;
    bool shownVoiced = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFaderEditor)
};
