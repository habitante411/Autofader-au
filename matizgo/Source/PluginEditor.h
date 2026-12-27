#pragma once
#include "Night.h"
#include "PluginProcessor.h"
#include "Texts.h"

namespace go
{
// Un problema de la columna: icono de color, nombre debajo y, si está encendido, cuánto se corrige.
class ProblemButton : public juce::Button
{
public:
    ProblemButton (Processor& proc, int problem);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void update (bool isSelected); // solo repinta si cambia algo
private:
    Processor& p; int index; bool selected = false; float amount = 0;
};

class FindButton : public juce::Button // «No lo sé, escúchala tú»
{
public:
    FindButton();
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// Lo que suena antes y después, la curva y dónde actúa cada corrección.
class Graph : public juce::Component
{
public:
    explicit Graph (Processor& proc) : p (proc) { setOpaque (true); }
    void draw (juce::Graphics&);
    void paint (juce::Graphics&) override;
    void setHover (int zone);
    bool rested() const { return juce::Time::getMillisecondCounterHiRes() - done > cost * 4; } // que dibujar no pase de una quinta parte del tiempo
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { setHover (-1); }
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    int selected = -1; std::function<void (int problem)> onPick;
    static float xOf (double hz, float width) { return width * (float) (std::log (hz / 20) / std::log (1000.0)); }
private:
    juce::Image canvas, under; double cost = 0, done = 0;
    int nodeAt (juce::Point<float>) const; int zoneOf (float x) const { return zoneAt (20 * std::pow (1000.0, x / getWidth())); } float unit() const { return (float) getHeight() * 0.0288f; }
    int hover = -1, dragging = -1, picked = -1; float from = 0;
    Processor& p; std::array<juce::Point<float>, kProblems> nodes {};
};

// Mando de una zona: nombre, volumen, encendido, Solo y Mute
class ZoneControl : public juce::Component
{
public:
    ZoneControl (Processor&, int zone);
    void paint (juce::Graphics&) override;
    void resized() override;
    void update();
private:
    struct Key : juce::Button { Key (const juce::String& n, const juce::String& t) : Button (n), letter (t) { setMouseCursor (juce::MouseCursor::PointingHandCursor); } void paintButton (juce::Graphics&, bool, bool) override; juce::String letter; juce::Colour on; };
    Processor& p; int z; juce::Colour colour; night::Bar gain; Key active, solo, mute; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att; float shown = -99; bool heardNow = true;
};

// La explicación: qué he medido, por qué pasa, qué hago y qué hacer la próxima vez.
class Card : public juce::Component
{
public:
    Card() { setInterceptsMouseClicks (false, false); setBufferedToImage (true); }
    static constexpr int margin = 20; // sitio para la sombra
    void paint (juce::Graphics&) override;
    void set (int problem, const Story&, const juce::String& idleText, const juce::String& micText);
private:
    int problem = -1; Story story; juce::String idle, micText;
};

class Backdrop : public juce::Component // lo que no se mueve: fondo, logotipo, paneles y franja de zonas
{
public:
    Backdrop() { setInterceptsMouseClicks (false, false); setBufferedToImage (true); setOpaque (true); }
    void paint (juce::Graphics&) override;
    static void background (juce::Graphics&, int width, int height);
};

class Content : public juce::Component // tamaño de diseño; la ventana lo escala
{
public:
    static constexpr int W = 1240, H = 850;
    explicit Content (Processor&);
    ~Content() override;
    void paint (juce::Graphics&) override {}
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void select (int problem) { selected = problem; refresh(); }
    juce::PopupMenu micMenu();
    Graph& spectrumView() { return graph; }
    std::function<void (int percent)> onSize; std::function<int()> sizeNow; std::function<void()> onLanguage;
private:
    void showPresets(); void showMics(); void showLanguages(); void showSizes(); void choosePreset (int);
    void placeCard(); juce::Rectangle<int> noteBox() const { return { listen.getRight() + 16, listen.getY(), W - 16 - listen.getRight() - 16, listen.getHeight() }; }
    Processor& p; night::Look look; int selected = -1;
    Backdrop backdrop; std::array<std::unique_ptr<ProblemButton>, kProblems> problems; FindButton findOut;
    std::array<std::unique_ptr<ZoneControl>, kZones> strip; night::Pill hearAll, preset, previous { night::icon::left }, next { night::icon::right }, mic { night::icon::mic }, language, size, power { night::icon::power }, again { night::icon::reset }, remove { night::icon::trash };
    night::Segments source, listen; night::Knob amount; night::Bar output;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAtt, outputAtt; juce::String micDrawn { "?" }; int attached = -2; double drawn = -1e30, heardDrawn = -1, outDrawn = -1e30;
    Graph graph; Card card; juce::TooltipWindow tips { this, 500 };
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override;
    void paint (juce::Graphics& g) override;
    void resized() override;
    void refresh() { if (content != nullptr) content->refresh(); }
    void rebuild(); // al cambiar de idioma
    Content& view() { return *content; }
private:
    void timerCallback() override;
    Processor& p; std::unique_ptr<Content> content; int shownLanguage = -1, openedW = 0; juce::ComponentBoundsConstrainer limits;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};
} // namespace go
