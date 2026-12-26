#pragma once
#include "PluginProcessor.h"

namespace ui
{
namespace colours
{
    const juce::Colour bg     { 0xff10171a };
    const juce::Colour panel  { 0xff172125 };
    const juce::Colour line   { 0xff26343a };
    const juce::Colour well   { 0xff0b1113 };
    const juce::Colour knob   { 0xff223036 };
    const juce::Colour text   { 0xffeaf2f0 };
    const juce::Colour muted  { 0xff9fb1b1 };
    const juce::Colour dim    { 0xff7b8e90 };
    const juce::Colour silk   { 0xff8be3c9 }; // la voz y los controles
    const juce::Colour cut    { 0xffff8f70 }; // lo que se quita
    const juce::Colour sib    { 0xfff4c86a }; // eses
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
};

// Mando con nombre y valor. Doble clic: valor de partida. Clic en el número: escribirlo.
class Knob : public juce::Component
{
public:
    Knob (TersoProcessor&, const char* paramId, juce::String name, juce::String tip, juce::Colour, bool big = false);
    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Slider slider;
private:
    juce::String name;
    bool big;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (TersoProcessor&, const char* paramId, juce::StringArray labels, juce::String tip);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::StringArray labels;
    int selected = 0;
    std::unique_ptr<juce::ParameterAttachment> att;
};

// Gráfica: espectro, recorte en tiempo real, zona, nodos y huella de los últimos segundos.
class Graph : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Graph (TersoProcessor&);
    void tick();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static constexpr float cutRange = 18.0f;

private:
    enum class Hit { none, low, high, node };
    std::pair<Hit, int> hitTest2 (juce::Point<float>) const;
    float xFor (double hz) const;
    double hzFor (float x) const;
    float yForWeight (float db) const;
    juce::Point<float> nodePos (const terso::Settings&, int) const;
    void beginDrag (Hit, int);
    void endDrag();
    juce::RangedAudioParameter* param (const juce::String& id) const { return processor.getState().getParameter (id); }

    TersoProcessor& processor;
    std::array<float, terso::Engine::kMaxBands> cut {}, level {}, peak {};
    juce::Image trail; int trailTick = 0;
    juce::Rectangle<float> plot, trailArea;
    juce::Point<float> mouse { -1, -1 };
    Hit dragHit = Hit::none, hover = Hit::none; int dragNode = -1, hoverNode = -1;
    bool listening = false;
};
}

class TersoEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TersoEditor (TersoProcessor&);
    ~TersoEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh() { timerCallback(); } // un paso de animación (también lo usan las pruebas)

private:
    void timerCallback() override;
    void rebuildPresets();
    void presetChosen (int id);
    void askPresetName();
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    TersoProcessor& processor;
    ui::LookAndFeel lnf;
    // Todo se dibuja a 1040x680 y se escala entero al cambiar el tamaño de la ventana.
    struct Content : juce::Component { std::function<void (juce::Graphics&)> draw; void paint (juce::Graphics& g) override { draw (g); } } content;
    ui::Graph graph;
    ui::Knob amount, sens, detail, attack, release, maxCut, maxTilt, sib, link, mix, output;
    ui::Segmented character, mode, stereo;
    juce::ComboBox presets;
    juce::TextButton ab, copyAb, compare, listen, side, match;
    std::unique_ptr<ButtonAtt> compareAtt, listenAtt, sideAtt;
    juce::Array<juce::File> userFiles;
    int userSelected = -1, seenPreset = 0;
    juce::Rectangle<int> meterArea, titleArea;
    float shownCut = 0;
    juce::TooltipWindow tips { this, 600 };
};
