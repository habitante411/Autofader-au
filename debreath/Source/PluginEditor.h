#pragma once

#include "PluginProcessor.h"

// Interfaz con el diseño de la maqueta (mismo estilo que AutoFader): cabecera
// con el modo de escucha, gráfica en tiempo real de la voz con las
// respiraciones detectadas y la reducción, cuatro tarjetas de control, fila de
// room tone (Off / Auto / Aprendido) y panel de reducción, más menú de presets.

namespace dbui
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
    const juce::Colour ess      { 0xffc58cff }; // eses (lila)
    const juce::Colour tk       { 0xff6fa8ff }; // t, k, ch (azul claro)
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override
    {
        return juce::Font (juce::FontOptions (12.0f, juce::Font::bold));
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (13.0f, juce::Font::bold)); }
    juce::Font getPopupMenuFont() override { return juce::Font (juce::FontOptions (14.0f)); }
};

// Selector segmentado (Normal / Solo respiraciones, Off / Auto / Aprendido).
class Segmented : public juce::Component
{
public:
    explicit Segmented (juce::StringArray labels);
    void setSelected (int index);
    int getSelected() const noexcept { return selected; }
    std::function<void (int)> onChange;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> segmentBounds (int i) const;
    juce::StringArray labels;
    int selected = 0;
};

// Cabecera de grupo con interruptor (Respiraciones / Eses): todo el rótulo es pulsable.
class GroupToggle : public juce::Component
{
public:
    GroupToggle (juce::String title, juce::String hint, juce::Colour colour);
    void setOn (bool shouldBeOn) { if (on != shouldBeOn) { on = shouldBeOn; repaint(); } }
    bool isOn() const noexcept { return on; }
    std::function<void (bool)> onChange;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::String title, hint;
    juce::Colour colour;
    bool on = true;
};

// Tarjeta con nombre, mando giratorio, valor y descripción.
class KnobCard : public juce::Component
{
public:
    KnobCard (juce::String name, juce::String hint, juce::Colour colour);
    juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    std::function<juce::String (double)> format;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::String name, hint;
};
} // namespace dbui

class DeBreathEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DeBreathEditor (DeBreathProcessor&);
    ~DeBreathEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Avanza la gráfica leyendo los puntos nuevos del motor (lo llama el temporizador).
    void refresh();

private:
    void timerCallback() override { refresh(); }
    void paintGraph (juce::Graphics&, juce::Rectangle<float>);
    void paintMeter (juce::Graphics&, juce::Rectangle<float>);

    DeBreathProcessor& processor;
    dbui::LookAndFeel lnf;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    dbui::Segmented listenMode { { "Normal", juce::CharPointer_UTF8 ("Solo lo detectado") } };
    std::unique_ptr<juce::ParameterAttachment> listenAttachment;

    dbui::KnobCard sensitivity { "SENSIBILIDAD", juce::CharPointer_UTF8 ("Qué cuenta como respiración"), dbui::colours::amber };
    dbui::KnobCard reduction   { juce::CharPointer_UTF8 ("REDUCCIÓN"), juce::CharPointer_UTF8 ("Cuánto baja cada respiración"), dbui::colours::amber };
    dbui::KnobCard fade        { "SUAVIZADO", "Fundido de entrada y salida", dbui::colours::grey };
    dbui::KnobCard roomTone    { "ROOM TONE", "Nivel del relleno de sala", dbui::colours::teal };
    dbui::KnobCard essSensitivity { "SENSIBILIDAD", juce::CharPointer_UTF8 ("Qué cuenta como «s»"), dbui::colours::ess };
    dbui::KnobCard essReduction   { juce::CharPointer_UTF8 ("REDUCCIÓN"), juce::CharPointer_UTF8 ("Cuánto bajan los agudos"), dbui::colours::ess };
    dbui::KnobCard tkSensitivity  { "SENSIBILIDAD", juce::CharPointer_UTF8 ("Qué cuenta como golpe"), dbui::colours::tk };
    dbui::KnobCard tkReduction    { juce::CharPointer_UTF8 ("REDUCCIÓN"), juce::CharPointer_UTF8 ("Cuánto baja cada golpe"), dbui::colours::tk };
    std::unique_ptr<SliderAttachment> sensitivityAtt, reductionAtt, fadeAtt, roomLevelAtt, essSensAtt, essRedAtt, tkSensAtt, tkRedAtt;

    dbui::GroupToggle breathsToggle { "RESPIRACIONES", juce::CharPointer_UTF8 ("Atenúa cada respiración entera"), dbui::colours::amber };
    dbui::GroupToggle essToggle { "ESES", juce::CharPointer_UTF8 ("Solo sus agudos"), dbui::colours::ess };
    dbui::GroupToggle tkToggle { juce::CharPointer_UTF8 ("T · K · CH"), juce::CharPointer_UTF8 ("Golpes, desde 1,5 kHz"), dbui::colours::tk };
    std::unique_ptr<juce::ParameterAttachment> breathsAttachment, essAttachment, tkAttachment;
    void updateGroups();

    dbui::Segmented roomMode { { "Off", "Auto", "Aprendido" } };
    std::unique_ptr<juce::ParameterAttachment> roomModeAttachment;
    juce::TextButton learn { "Aprender" };
    juce::ComboBox presetBox;
    bool wasLearning = false;
    juce::String roomStatus;
    void updateRoomStatus();

    // Historia de la gráfica: un punto cada ~10 ms, ventana de ~4 s.
    static constexpr int historySize = 400;
    std::vector<float> inHistory, maskHistory, essHistory, tkHistory;
    int historyPos = 0;
    unsigned readCount = 0;
    bool firstRead = true;

    float shownReductionDb = 0.0f, shownInputDb = -100.0f, shownOutputDb = -100.0f, shownEssDb = 0.0f, shownTkDb = 0.0f;
    int shownCount = 0, shownEssCount = 0, shownTkCount = 0;

    juce::Rectangle<int> headerArea, graphArea, roomRowArea, meterArea, breathGroupArea, essGroupArea, tkGroupArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeBreathEditor)
};
