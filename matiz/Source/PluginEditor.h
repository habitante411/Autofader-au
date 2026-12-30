#pragma once
#include "PluginProcessor.h"
#include "shared/WindowSize.h"
#include "shared/Look.h"
#include "shared/MicIcons.h"

namespace ui
{
namespace colours // los del tema de Matiz
{
    inline const look::Theme theme = look::studio();
    inline const juce::Colour bg = theme.bg, panel = theme.panel, well = theme.well, line = theme.line, text = theme.text, muted = theme.muted, dim = theme.dim, ivory = theme.ivory, warn = theme.warn, side = theme.side;
}
using look::Knob; using look::Segmented; using look::font;
inline juce::Colour hueFor (double hz) { return look::hue (hz); }

class ShapePicker : public juce::Component, public juce::SettableTooltipClient
{
public:
    ShapePicker();
    void attach (juce::AudioProcessorValueTreeState&, const juce::String& id);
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
    ui::Graph graph; MatizProcessor& p; void message (const juce::String&); void analyseAgain();

private:
    void refreshPanel(); void rebuildPresets(); void presetChosen (int); void askPresetName(); void viewMenu(); void sizeMenu(); void kindMenu (juce::TextButton&, bool star); void nameKinds(); void micMenu(); void langMenu(); juce::Component* menuParent(); void matchMenu(); void trackMenu(); void phaseMenu(); void stepPreset (int); juce::String bandText() const; juce::String phaseText() const;
    void forOthers (const std::function<void (int)>&);
    void layoutUnmask(); juce::String unmaskText() const; juce::String adaptText() const;
    void openCard (bool open, bool adapt, bool pair = false); bool wantsApply() const; juce::String pairText() const; void mateMenu(); bool cardReady() const; int cardCount() const; matiz::Band cardBand (int) const;

    MatizEditor& editor;
    juce::ComboBox presets; juce::TextButton undo, redo, ab, copyAb, tracks, bypass, prevB, nextB, phaseB, sketchB, matchB, holeB, adaptB, resetB, viewB, sizeB, langB, autoB, invertB, on, remove, zone, delta, measureB, relative, below, ext, freeB, applyB, laterB, ownB, starB, closeB, cardResetB, micB, pairB, mateB;
    ui::Segmented character, place, mode, react, intensity, leadLow, leadHigh, pairAmount;
    ui::Knob freq, gain, q, slope, range, attack, release, density, scLow, scHigh, drive, scale, output, balance;
    ui::ShapePicker shape; ui::ThresholdMeter meter;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ButtonAtt> bypassAtt, autoAtt, invertAtt; std::vector<std::unique_ptr<ButtonAtt>> bandAtts;
    juce::Array<juce::File> userFiles; std::vector<int> presetOrder; juce::String headText; int userSelected = -1, seenPreset = 0, band = -1; bool wasDyn = false, wasSpec = false, wasFree = false, hadBand = true;
    std::unique_ptr<juce::FileChooser> chooser; juce::String note; int noteTicks = 0; bool holeOpen = false, holeHidden = false, adaptCard = false, pairCard = false, pairWaits = false; int offerTicks = 0; // la tarjeta de abajo sirve para Hacer hueco, Adaptar y Complementar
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
    look::LookAndFeel lnf; juce::TooltipWindow tips { this, 600 };
};
