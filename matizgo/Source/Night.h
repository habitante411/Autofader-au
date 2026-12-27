#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

// Estilo «Noche»: colores, letra, iconos y controles de la ventana.
namespace go::night
{
const juce::Colour ink { 0xffeef0ff }, soft { 0xffc9cdea }, label { 0xff9ba0c3 }, faint { 0xff8d92b5 }, dim { 0xff6b7098 }, dark { 0xff14152a }, panel { 0xe81c1e33 }, pill { 0x0dffffff }, pillStrong { 0x14ffffff }, edge { 0x14ffffff }, well { 0xaa0b0c17 }, power { 0xff7ce88f }, alarm { 0xffff8e72 };

// El color dice la frecuencia, como en Matiz
inline juce::Colour hue (double hz, float sat = 0.58f, float val = 1.0f) { return juce::Colour::fromHSV (juce::jlimit (0.0f, 1.0f, (float) (std::log (hz / 30) / std::log (16000.0 / 30))) * 0.78f, sat, val, 1.0f); }
inline juce::ColourGradient spectrum (float x0, float x1, float alpha = 1, float sat = 0.58f)
{
    juce::ColourGradient g (hue (20, sat).withAlpha (alpha), x0, 0, hue (20000, sat).withAlpha (alpha), x1, 0, false); for (int i = 1; i < 14; ++i) g.addColour (i / 14.0, hue (20 * std::pow (1000.0, i / 14.0), sat).withAlpha (alpha)); return g;
}

enum class Weight { medium, semi, title };
juce::Font font (float size, Weight = Weight::medium);
inline float widthOf (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidth (f, t); }

// Iconos de línea en una caja de 24 × 24
namespace icon
{
constexpr const char *left = "m15 18-6-6 6-6", *right = "m9 18 6-6-6-6", *down = "m6 9 6 6 6-6", *power = "M12 3v9M18.4 6.6a9 9 0 1 1-12.8 0", *trash = "M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13", *reset = "M4 12a8 8 0 1 0 2.5-5.8L4 8.5M4 4v4.5h4.5",
    *mic = "M12 3a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3M6 11a6 6 0 0 0 12 0M12 17v4", *wand = "m4 20 11-11M14 4v3M20 10h-3M18.5 5.5 17 7M17 13l1.5 1.5M9 5l1 1", *check = "m6 12.5 4 4 8-9", *updown = "M12 4v16M8 8l4-4 4 4M8 16l4 4 4-4";
}
void drawIcon (juce::Graphics&, const char* path, juce::Rectangle<float>, juce::Colour, float stroke = 1.8f);
void drawIcon (juce::Graphics&, const juce::Path&, juce::Rectangle<float>, juce::Colour, float stroke = 1.8f);
void drawPanel (juce::Graphics&, juce::Rectangle<float>, float radius = 18); // tarjeta flotante con su sombra
float drawBlock (juce::Graphics&, juce::Rectangle<float>, const juce::String&, float size, juce::Colour, Weight = Weight::medium, juce::Justification = juce::Justification::topLeft); // texto con saltos: encoge un poco si no cabe

float heightOf (const juce::String&, float size, float width, Weight = Weight::medium); // lo que ocupa ese texto con saltos

struct Look : juce::LookAndFeel_V4 // menús y ayudas emergentes
{
    Look();
    juce::Font getPopupMenuFont() override { return font (15); }
    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int, int, const juce::PopupMenu::Options&) override;
    int getPopupMenuBorderSize() override { return 8; }
};

class Pill : public juce::Button
{
public:
    explicit Pill (const char* iconPath = nullptr) : Button ({}), icon (iconPath) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    const char* icon; juce::Path art[2]; bool chevron = false; juce::Colour fill = pill, text = soft;
};

class Segments : public juce::Component // «una de estas»
{
public:
    Segments (const juce::StringArray& names);
    void paint (juce::Graphics&) override;
    void resized() override;
    void choose (int); // sin avisar
    int idealWidth() const;
    std::function<void (int)> onPick;
private:
    struct Option : juce::Button { explicit Option (const juce::String& n) : Button (n) {} void paintButton (juce::Graphics&, bool, bool) override; };
    juce::OwnedArray<Option> options;
};

class Knob : public juce::Slider // arco de color con el valor dentro
{
public:
    Knob();
    void paint (juce::Graphics&) override;
    juce::Colour colour = ink; double mark = -1; // marca del valor recomendado
};

class Bar : public juce::Slider // horizontal, fino
{
public:
    Bar();
    void paint (juce::Graphics&) override;
    juce::Colour colour = soft; bool lit = true;
};
} // namespace go::night
