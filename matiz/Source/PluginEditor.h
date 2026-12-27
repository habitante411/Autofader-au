#pragma once
#include "PluginProcessor.h"
#include "shared/WindowSize.h"

namespace ui
{
namespace colours
{
    const juce::Colour bg    { 0xff16141b }, panel { 0xff201d27 }, well { 0xff0f0d13 }, line { 0xff353041 }, knob { 0xff2c2836 };
    const juce::Colour text  { 0xfff4f0f8 }, muted { 0xffb7afc4 }, dim { 0xff8d859b }, ivory { 0xfff1e4c3 }, warn { 0xffff8e72 }, side { 0xff7cc8ff };
}
juce::Colour hueFor (double hz); // de rojo (graves) a violeta (agudos): el color dice la frecuencia

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
};

// Mando con nombre y valor. Doble clic en el mando: valor de partida. Clic en el número: escribirlo.
class Knob : public juce::Component
{
public:
    Knob (juce::String name, juce::String tip);
    void attach (MatizProcessor&, const juce::String& id);
    void detach() { att.reset(); }
    void setAccent (juce::Colour c) { slider.setColour (juce::Slider::rotarySliderFillColourId, c); }
    void setHorizontal();
    void paint (juce::Graphics&) override;
    void resized() override;
    juce::Slider slider;
    std::function<void (double before, double now)> onEdit; // para mover a la vez lo seleccionado
private:
    juce::String name; bool horizontal = false; double last = 0;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
};

class Segmented : public juce::Component, public juce::SettableTooltipClient
{
public:
    Segmented (juce::StringArray labels, juce::String tip);
    void attach (MatizProcessor&, const juce::String& id);
    void detach() { att.reset(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void (int)> onEdit; juce::Colour accent = colours::ivory;
    juce::StringArray labels; int selected = 0;
private:
    juce::Rectangle<float> cell (int) const; // cada opción ocupa según su texto
    std::unique_ptr<juce::ParameterAttachment> att;
};

class ShapePicker : public juce::Component, public juce::SettableTooltipClient
{
public:
    ShapePicker();
    void attach (MatizProcessor&, const juce::String& id);
    void detach() { att.reset(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    std::function<void (int)> onEdit; juce::Colour accent = colours::ivory;
private:
    int cellAt (juce::Point<int>) const;
    int selected = 0; std::unique_ptr<juce::ParameterAttachment> att;
};

// Nivel que oye la banda y su umbral, que se arrastra.
class ThresholdMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setBand (MatizProcessor*, int);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    juce::Colour accent = colours::ivory;
private:
    MatizProcessor* p = nullptr; int band = 0; float shown = -80; std::unique_ptr<juce::ParameterAttachment> att; float value = 0;
};

class Graph : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Graph (MatizProcessor&);
    void tick(); void paint (juce::Graphics&) override; void resized() override;
    void mouseMove (const juce::MouseEvent&) override; void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override; void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::Array<int> selection; std::function<void()> onSelection; // el primero es el que muestra el panel
    void select (juce::Array<int>);
    bool sketching = false; std::function<void()> onSketchDone;
    MatizProcessor* compareWith = nullptr;
    std::vector<matiz::Band> ghosts; int ghostHover = -1;
    void copyBands(); void pasteBands(); void deleteSelected();
    juce::Rectangle<float> plotArea() const { return plot; }

    // Vista (se guarda con el proyecto)
    float range() const { return opt ("range", 12); } float opt (const char* k, float def) const { return (float) (double) p.viewOptions.getWithDefault (k, def); }
    void setOpt (const char* k, float v) { p.viewOptions.set (k, v); }

private:
    float xFor (double hz) const { return plot.getX() + plot.getWidth() * (float) (std::log (hz / kMinHz) / std::log (kMaxHz / kMinHz)); }
    double hzFor (float x) const { return kMinHz * std::pow (kMaxHz / kMinHz, (double) (x - plot.getX()) / plot.getWidth()); }
    float yFor (double db) const { return plot.getCentreY() - (float) (db / range()) * plot.getHeight() * 0.46f; }
    double dbFor (float y) const { return (plot.getCentreY() - y) / (plot.getHeight() * 0.46f) * range(); }
    float ySpec (float db, int i) const;
    juce::Point<float> dot (const matiz::Band&) const;
    int bandAt (juce::Point<float>) const; int peakAt (juce::Point<float>) const;
    void menuFor (int band); void beginMove(); void endMove(); int create (juce::Point<float>, bool dynamic);
    juce::RangedAudioParameter* par (int b, BandField f) const { return p.getState().getParameter (ParamIDs::band (b, f)); }
    double snapped (double hz) const;

    MatizProcessor& p; juce::Rectangle<float> plot, keys; juce::Point<float> mouse { -1, -1 };
    std::vector<double> xs; struct Cache { matiz::Band band; float scale = -1; bool link = false; std::vector<float> y; }; std::array<Cache, matiz::kBands> cache;
    std::vector<float> curveOf (const matiz::Band&, double extra) const;
    int hover = -1, hoverPeak = -1; bool moving = false, rubber = false, soloing = false; juce::Rectangle<float> rubberBox;
    struct Start { int band; float hz, gain, q, range; }; std::vector<Start> starts; juce::Point<float> dragOffset;
    std::vector<juce::Point<float>> sketch; std::array<float, matiz::kBands> dyn {};
};
}

class MatizEditor;

// Todo lo que depende de una instancia. Al elegir otra pista se crea de nuevo con la suya.
class MatizView : public juce::Component
{
public:
    MatizView (MatizProcessor& shown, MatizEditor&);
    ~MatizView() override;
    void paint (juce::Graphics&) override; void resized() override; void tick();
    bool keyPressed (const juce::KeyPress&) override;
    ui::Graph graph; MatizProcessor& p; void message (const juce::String&);

private:
    void refreshPanel(); void rebuildPresets(); void presetChosen (int); void askPresetName(); void viewMenu(); void sizeMenu(); void kindMenu (juce::TextButton&, bool star); void nameKinds(); void langMenu(); juce::Component* menuParent(); void matchMenu(); void trackMenu();
    void forOthers (const std::function<void (int)>&);
    void layoutUnmask(); juce::String unmaskText() const; juce::String adaptText() const;
    void openCard (bool open, bool adapt); bool cardReady() const; int cardCount() const; matiz::Band cardBand (int) const;

    MatizEditor& editor;
    juce::ComboBox presets; juce::TextButton undo, redo, ab, copyAb, tracks, bypass, sketchB, matchB, holeB, adaptB, resetB, viewB, sizeB, langB, autoB, invertB, on, remove, zone, delta, measureB, relative, below, ext, freeB, applyB, laterB, ownB, starB, closeB;
    ui::Segmented phase, resolution, character, place, mode, react, intensity;
    ui::Knob freq, gain, q, slope, range, attack, release, density, scLow, scHigh, drive, scale, output, balance;
    ui::ShapePicker shape; ui::ThresholdMeter meter;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ButtonAtt> bypassAtt, autoAtt, invertAtt; std::vector<std::unique_ptr<ButtonAtt>> bandAtts;
    juce::Array<juce::File> userFiles; int userSelected = -1, seenPreset = 0, band = -1; bool wasDyn = false, wasSpec = false, wasFree = false, hadBand = true;
    std::unique_ptr<juce::FileChooser> chooser; juce::String note; int noteTicks = 0; bool holeOpen = false, holeHidden = false, adaptCard = false; // la tarjeta de abajo sirve para Hacer hueco y para Adaptar
    std::vector<bool> chosen; std::array<float, 2> level { -80, -80 }, hold { -80, -80 };
    struct Layer : juce::Component { std::function<void (juce::Graphics&)> draw; std::function<void (juce::Point<int>)> click; void paint (juce::Graphics& g) override { draw (g); } void mouseDown (const juce::MouseEvent& e) override { if (click) click (e.getPosition()); } } cardLayer, noteLayer;
    void paintCard (juce::Graphics&);
    juce::Rectangle<int> meterBox, card; std::vector<juce::Rectangle<int>> rows;
    void mouseDown (const juce::MouseEvent&) override;
    enum { userBase = 1000, saveId = 9001, deleteId = 9002 };
};

class MatizEditor : public juce::AudioProcessorEditor, private juce::Timer, private MatizProcessor::Watcher
{
public:
    explicit MatizEditor (MatizProcessor&); ~MatizEditor() override;
    void paint (juce::Graphics& g) override { g.fillAll (ui::colours::bg); }
    void resized() override;
    void show (MatizProcessor*); // diferido: se puede llamar desde la propia vista
    void showNow (MatizProcessor*);
    void setPercent (int); int percent() const { return juce::roundToInt (100.0 * getWidth() / W); }
    void refresh() { timerCallback(); } // un paso de animación (también lo usan las pruebas)
    MatizProcessor& own; std::unique_ptr<MatizView> view;
    static constexpr int W = 1240, H = 780;
private:
    void timerCallback() override;
    int shownLang = lang::current(), openedW = 0; bool ready = false;
    void processorGoing (MatizProcessor*) override;
    ui::LookAndFeel lnf; juce::TooltipWindow tips { this, 600 };
};
