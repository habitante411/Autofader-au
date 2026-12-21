#include "PluginEditor.h"

AutoFaderEditor::AutoFaderEditor (AutoFaderProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setupKnob (target,    ParamIDs::target,    "Target");
    setupKnob (rangeUp,   ParamIDs::rangeUp,   "Range +");
    setupKnob (rangeDown, ParamIDs::rangeDown, "Range -");
    setupKnob (vocal,     ParamIDs::vocal,     "Vocal");

    speed.addItemList ({ "Fast", "Slow" }, 1);
    addAndMakeVisible (speed);
    speedAttachment = std::make_unique<ComboAttachment> (processor.getState(), ParamIDs::speed, speed);
    speedLabel.setText ("Speed", juce::dontSendNotification);
    speedLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (speedLabel);

    setSize (680, 280);
    startTimerHz (30);
}

AutoFaderEditor::~AutoFaderEditor() { stopTimer(); }

void AutoFaderEditor::setupKnob (Knob& k, const juce::String& paramId, const juce::String& name)
{
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 20);
    addAndMakeVisible (k.slider);
    k.attachment = std::make_unique<SliderAttachment> (processor.getState(), paramId, k.slider);
    k.label.setText (name, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k.label);
}

void AutoFaderEditor::timerCallback()
{
    shownFaderDb = processor.getFaderDb();
    shownInputDb = processor.getInputDb();
    shownGateDb  = processor.getGateDb();
    shownVoiced  = processor.isVoiced();
    // Se repinta todo el fondo (medidor, textos y piloto de voz); antes los
    // textos bajo el medidor quedaban fuera de la zona repintada.
    repaint();
}

void AutoFaderEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1e1f22));

    g.setColour (juce::Colours::white);
    g.setFont (18.0f);
    g.drawText ("AutoFader", 16, 8, 200, 24, juce::Justification::left);

    // Medidor del fader: centro = 0 dB, escala ±12 dB.
    auto m = meterArea.toFloat();
    g.setColour (juce::Colour (0xff2b2d31));
    g.fillRoundedRectangle (m, 4.0f);

    const auto yFor = [&] (float db)
    {
        return juce::jmap (juce::jlimit (-12.0f, 12.0f, db), 12.0f, -12.0f, m.getY(), m.getBottom());
    };

    const float zero = yFor (0.0f), pos = yFor (shownFaderDb);
    g.setColour (shownFaderDb >= 0.0f ? juce::Colour (0xff4caf50) : juce::Colour (0xffff9800));
    g.fillRect (m.getX() + 6.0f, juce::jmin (zero, pos), m.getWidth() - 12.0f, std::abs (pos - zero));

    g.setColour (juce::Colours::grey);
    g.drawHorizontalLine ((int) zero, m.getX(), m.getRight());

    g.setColour (juce::Colours::white);
    g.setFont (13.0f);
    g.drawText (juce::String (shownFaderDb, 1) + " dB",
                meterArea.withY (meterArea.getBottom() + 4).withHeight (18), juce::Justification::centred);
    g.setColour (juce::Colours::lightgrey);
    g.drawText ("Voz " + juce::String (juce::jmax (-99.0f, shownInputDb), 1),
                meterArea.withY (meterArea.getBottom() + 22).withHeight (16), juce::Justification::centred);

    // Piloto de voz: verde cuando el plugin considera que hay canto/habla,
    // gris en silencio, ruido o respiraciones (el fader se congela).
    auto v = voiceArea.toFloat();
    const auto led = v.removeFromLeft (14.0f).withSizeKeepingCentre (10.0f, 10.0f);
    g.setColour (shownVoiced ? juce::Colour (0xff4caf50) : juce::Colour (0xff4a4d55));
    g.fillEllipse (led);
    g.setColour (juce::Colours::lightgrey);
    g.setFont (13.0f);
    g.drawText (shownVoiced ? "Voz detectada" : "Sin voz (fader congelado)", v.withTrimmedLeft (6.0f),
                juce::Justification::centredLeft);
}

void AutoFaderEditor::resized()
{
    auto area = getLocalBounds().reduced (16).withTrimmedTop (28);

    meterArea = area.removeFromRight (70).withTrimmedBottom (44);
    area.removeFromRight (16);
    voiceArea = area.removeFromBottom (22);
    area.removeFromBottom (6);

    const int w = area.getWidth() / 5;
    for (auto* k : { &target, &rangeUp, &rangeDown, &vocal })
    {
        auto col = area.removeFromLeft (w);
        k->label.setBounds (col.removeFromTop (20));
        k->slider.setBounds (col.reduced (4));
    }

    auto col = area;
    speedLabel.setBounds (col.removeFromTop (20));
    speed.setBounds (col.withSizeKeepingCentre (col.getWidth() - 12, 26));
}
