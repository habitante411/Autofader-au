#pragma once
#include "PluginProcessor.h"
#include "shared/Look.h"
#include "shared/WindowSize.h"

namespace ui
{
inline const juce::Colour red { 0xffff5148 }, amber { 0xfff2a541 }, green { 0xff8fd0c4 }, wave { 0xffaab4c4 };
// Del rojo apagado (cerca de la media) al rojo intenso (pico muy alto).
struct Heat { juce::Colour colour; float alpha; };
inline Heat heat (float excessDb)
{
    const float u = juce::jlimit (0.0f, 1.0f, (excessDb - 1.5f) / 6.5f);
    return { juce::Colour::fromHSL ((8 - u * 6) / 360.0f, 0.45f + u * 0.5f, 0.46f + u * 0.10f, 1.0f), 0.14f + u * 0.44f };
}

// Onda de toda la toma con los picos: la vista grande y la tira de abajo comparten tiempo visible.
class WaveView : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum Tool { pointer, marquee };
    explicit WaveView (CrestaProcessor&);
    void setTool (Tool t) { tool = t; mouseMove ({}, lastMouse); }
    void refresh();                 // análisis nuevo o cambiado
    void setVisible (double startMs, double lengthMs);
    void selectOnly (std::int64_t top, bool reveal);
    void step (int direction);
    void removeSelected();
    std::vector<std::int64_t> selection;
    std::function<void()> onSelection, onView;
    bool dropHere = false;          // hay un archivo encima
    double viewStart = 0, viewLength = 8000;
    static constexpr float labels = 24, ruler = 22;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent& e) override { mouseMove (e.mods, e.position); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float) override;
    bool keyPressed (const juce::KeyPress&) override;
    void modifierKeysChanged (const juce::ModifierKeys& m) override { mouseMove (m, lastMouse); }

    float xFor (double ms) const { return (float) ((ms - viewStart) / viewLength * getWidth()); }
    double msFor (float x) const { return viewStart + x / juce::jmax (1, getWidth()) * viewLength; }
    float yFor (float db, int side) const { return middle() - (float) side * std::pow (10.0f, (db - fullDb) * 0.05f) * half(); }
    bool isSelected (std::int64_t top) const { return std::find (selection.begin(), selection.end(), top) != selection.end(); }

private:
    enum Grab { none, thresholdLine, leftEdge, rightEdge, body, rubber, paintRegion };
    void mouseMove (juce::ModifierKeys, juce::Point<float>);
    Grab grabAt (juce::Point<float>, const cresta::Peak**) const;
    const cresta::Peak* peakAt (float x) const;
    const cresta::Peak* byTop (std::int64_t) const;
    float middle() const { return labels + half(); }
    float half() const { return ((float) getHeight() - labels - ruler) * 0.5f; }
    void zoom (double factor, float x);

    CrestaProcessor& proc;
    Tool tool = pointer;
    Grab grab = none;
    juce::Point<float> lastMouse, from;
    std::int64_t grabbed = -1, edgeStart = 0, edgeEnd = 0;
    std::vector<std::pair<std::int64_t, float>> bases;  // reducción de cada pico al empezar a arrastrar
    bool moved = false, erasing = false;
    float fullDb = -6;                                  // nivel que llena la altura
    juce::Range<float> drawn;
    std::int64_t origin = 0; size_t length = 0;         // para seguir a la toma cuando se coloca
};

class Overview : public juce::Component
{
public:
    Overview (CrestaProcessor& p, WaveView& v) : proc (p), view (v) { setMouseCursor (juce::MouseCursor::PointingHandCursor); setTitle ("Toma completa"); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent&) override;
private:
    CrestaProcessor& proc; WaveView& view;
};

// Línea de reproducción, aparte para no redibujar la onda 30 veces por segundo.
class Playhead : public juce::Component
{
public:
    Playhead() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override { g.setColour (juce::Colours::white.withAlpha (0.85f)); g.fillRect (getLocalBounds().withSizeKeepingCentre (1, getHeight())); }
};

// Cifra grande de la reducción: se arrastra o, con doble clic, se escribe.
class DbField : public juce::Label
{
public:
    DbField();
    std::function<void()> onStart; std::function<void (float)> onValue;
    void show (float reductionDb, bool mixed);
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
private:
    void textWasEdited() override;
    float value = 0, base = 0;
};

class Card : public juce::Component
{
public:
    Card (const char* name, const char* hint, juce::Colour c) : knob (es (name), es (hint)), line (es (hint)) { knob.setAccent (c); addAndMakeVisible (knob); }
    void paint (juce::Graphics&) override;
    void resized() override { knob.setBounds (getLocalBounds().reduced (8, 0).withTrimmedTop (12).withTrimmedBottom (46)); }
    look::Knob knob;
private:
    juce::String line;
};
}

class CrestaEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer, private juce::ChangeListener
{
public:
    static constexpr int designW = 1200, designH = 740;
    explicit CrestaEditor (CrestaProcessor&);
    ~CrestaEditor() override;
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() > 0 && CrestaProcessor::canOpen (f[0]); }
    void fileDragEnter (const juce::StringArray&, int, int) override { dropping (true); }
    void fileDragExit (const juce::StringArray&) override { dropping (false); }
    void filesDropped (const juce::StringArray& f, int, int) override { dropping (false); open (juce::File (f[0])); }
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (look::theme().bg); }

private:
    struct Content : juce::Component { explicit Content (CrestaEditor& e) : owner (e) {} void paint (juce::Graphics& g) override { owner.paintContent (g); } CrestaEditor& owner; };
    void paintContent (juce::Graphics&);
    void layoutContent();
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    void refreshSelection();
    void sizeMenu();
    void analyseMenu();
    void dropping (bool);
    void open (const juce::File&);
    juce::String status (bool& warn) const;

    CrestaProcessor& proc;
    look::LookAndFeel lnf;
    Content content { *this };
    juce::TextButton analyse { "Analizar toma" }, undo { "Deshacer" }, size { "100 %" }, power { "Bypass" };
    juce::TextButton previous { "Anterior" }, next { "Siguiente" }, active { "Activo" }, recommended { "Volver a lo recomendado" }, removeButton { "Quitar" };
    look::Segmented tools, listen;
    ui::WaveView wave; ui::Overview overview; ui::Playhead head;
    ui::DbField reduction;
    std::array<std::unique_ptr<ui::Card>, 5> cards;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAtt;
    juce::TooltipWindow tips { this, 600 };
    juce::String shownStatus;
    std::unique_ptr<juce::FileChooser> chooser;
};
