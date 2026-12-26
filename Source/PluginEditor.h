#pragma once

#include "PluginProcessor.h"

// Interfaz con el diseño de la maqueta: cabecera con modos, gráfica del fader
// sobre la voz, cinco tarjetas de control, selector Fast/Slow y panel "Rider"
// con el fader virtual. Los controles de fases futuras (Studio/Live,
// Off/Read/Write, Music y sidechain) se ven atenuados hasta que funcionen.

namespace ui
{
namespace colours
{
    const juce::Colour bg       { 0xff17191e };
    const juce::Colour header   { 0xff1f2228 };
    const juce::Colour card     { 0xff1f2228 };
    const juce::Colour border   { 0xff2c3038 };
    const juce::Colour well     { 0xff121418 };
    const juce::Colour wellLine { 0xff262a31 };
    const juce::Colour track    { 0xff2f343d };
    const juce::Colour knob     { 0xff2a2e36 };
    const juce::Colour text     { 0xffe8eaee };
    const juce::Colour muted    { 0xffa9aeb8 };
    const juce::Colour dim      { 0xff8b919c };
    const juce::Colour amber    { 0xfff2a541 };
    const juce::Colour voice    { 0xff3b6f8f };
    const juce::Colour teal     { 0xff4fc3b5 };
    const juce::Colour grey     { 0xff7b8391 };
    const juce::Colour red      { 0xffff6b5e };
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
};

// Selector segmentado (Studio/Live, Off/Read/Write, Fast/Slow).
class Segmented : public juce::Component
{
public:
    Segmented (juce::StringArray labels, juce::Colour selectedColour);
    void setSelected (int index);
    int getSelected() const noexcept { return selected; }
    std::function<void (int)> onChange;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> segmentBounds (int i) const;
    juce::StringArray labels;
    juce::Colour selectedColour;
    int selected = 0;
};

// Tarjeta con nombre, mando giratorio, valor y descripción.
class KnobCard : public juce::Component
{
public:
    KnobCard (juce::String name, juce::String hint, juce::Colour colour, juce::String suffix);
    juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    std::function<juce::String (double)> format;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::String name, hint, suffix;
};
} // namespace ui

class AutoFaderEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AutoFaderEditor (AutoFaderProcessor&);
    ~AutoFaderEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void paintGraph (juce::Graphics&, juce::Rectangle<float>);
    void paintRider (juce::Graphics&, juce::Rectangle<float>);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    AutoFaderProcessor& processor;
    ui::LookAndFeel lnf;

    ui::Segmented mode       { { "Studio", "Live" }, ui::colours::amber };
    ui::Segmented automation { { "Off", "Read", "Write" }, ui::colours::amber };
    ui::Segmented speed      { { "Fast", "Slow" }, ui::colours::amber };
    ui::Segmented peaks      { { "Off", "Suave", "Fuerte" }, ui::colours::amber };
    ui::Segmented detect     { { "RMS", "Mix", "Picos" }, ui::colours::amber };
    std::unique_ptr<juce::ParameterAttachment> speedAttachment, autoAttachment, modeAttachment, peaksAttachment, detectAttachment;
    void attachSegmented (ui::Segmented&, const char* paramId, std::unique_ptr<juce::ParameterAttachment>&);
    juce::ComboBox presets;
    juce::Array<juce::File> userPresetFiles;
    int currentUserPreset = -1, seenPresetVersion = -1, lastPresetId = 0;
    void rebuildPresetMenu();
    void presetChosen (int id);
    void askPresetName();
    static constexpr int userBaseId = 1001, saveId = 9001, deleteId = 9002;

    ui::KnobCard target    { "TARGET",  "Nivel al que empuja", ui::colours::amber, " dB" };
    ui::KnobCard rangeUp   { "RANGE +", juce::CharPointer_UTF8 ("Subida máxima"),       ui::colours::amber, " dB" };
    ui::KnobCard rangeDown { "RANGE -", juce::CharPointer_UTF8 ("Bajada máxima"),       ui::colours::amber, " dB" };
    ui::KnobCard gain      { "GAIN",    "",                    ui::colours::amber, " dB" };
    juce::TextButton autoBtn { "AUTO" };
    std::unique_ptr<juce::ButtonParameterAttachment> autoBtnAtt;
    ui::KnobCard music     { "MUSIC",   "Sigue a la base",     ui::colours::grey,  " %" };
    ui::KnobCard vocal     { "VOCAL",   "Umbral voz/ruido",    ui::colours::teal,  " dB" };
    std::unique_ptr<SliderAttachment> targetAtt, rangeUpAtt, rangeDownAtt, vocalAtt, gainAtt, musicAtt;
    int pinnedTicks = 0; // tiempo con el rider en el tope (para sugerir LEARN)

    juce::Rectangle<int> headerArea, graphArea, riderArea, speedRow;

    // Historia para la gráfica (~20 s a 30 Hz).
    static constexpr int historySize = 600;
    std::array<float, historySize> faderHistory {}, voiceHistory {}, musicHistory {};
    int historyPos = 0;

    float faderDb = 0.0f, voiceDb = -100.0f, gateDb = -100.0f;
    bool voiced = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoFaderEditor)
};
