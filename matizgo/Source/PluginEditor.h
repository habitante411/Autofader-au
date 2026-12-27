#pragma once
#include "PluginProcessor.h"
#include "Texts.h"

namespace go
{
struct Look : public juce::LookAndFeel_V4
{
    Look();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
};

class ProblemButton : public juce::Button
{
public:
    ProblemButton (Processor& proc, int problem);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool selected = false;
private:
    Processor& p; int index;
};

// Lo que suena antes y después, la curva y dónde actúa cada corrección.
class Graph : public juce::Component
{
public:
    explicit Graph (Processor& proc) : p (proc) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    int selected = -1;
private:
    Processor& p;
};

// La explicación: qué he medido, por qué pasa, qué hago y qué hacer la próxima vez.
class Card : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void set (int problem, const Story&, const juce::String& idleText);
private:
    int problem = -1; Story story; juce::String idle;
};

class Content : public juce::Component // tamaño de diseño; la ventana lo escala
{
public:
    static constexpr int W = 1080, H = 700;
    explicit Content (Processor&);
    ~Content() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void select (int problem) { selected = problem; refresh(); }
    std::function<void (int percent)> onSize; std::function<int()> sizeNow; std::function<void()> onLanguage;
private:
    void showPresets(); void showMics(); void showLanguages(); void showSizes();
    Processor& p; Look look; int selected = -1;
    std::array<std::unique_ptr<ProblemButton>, kProblems> problems;
    juce::TextButton preset, voice, instrument, mic, language, size, findOut, again, remove, before, after, change;
    juce::Slider amount, output; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAtt, outputAtt; int attached = -2;
    Graph graph; Card card; juce::TooltipWindow tips { this, 500 };
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Processor&);
    ~Editor() override { stopTimer(); }
    void paint (juce::Graphics& g) override;
    void resized() override;
    void refresh() { if (content != nullptr) content->refresh(); }
    void rebuild(); // al cambiar de idioma
    Content& view() { return *content; }
private:
    void timerCallback() override;
    Processor& p; std::unique_ptr<Content> content; int shownLanguage = -1; juce::ComponentBoundsConstrainer limits;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Editor)
};
} // namespace go
