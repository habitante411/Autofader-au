#pragma once
#include "Prefs.h"
#include <juce_gui_basics/juce_gui_basics.h>

// Tamaño de la ventana en tanto por ciento del dibujo original. Cada plugin guarda el suyo con su clave.
namespace winsize
{
constexpr int lowest = 50, highest = 200, normal = 125;
constexpr int steps[] = { 50, 75, 100, 125, 150, 175, 200 };

// Lo que cabe en la pantalla donde está la ventana (o en la principal), dejando sitio a la barra del plugin en Logic.
inline int fits (int w, int h, const juce::Component* where = nullptr)
{
    const auto& all = juce::Desktop::getInstance().getDisplays(); const auto* d = where != nullptr && where->isShowing() ? all.getDisplayForRect (where->getScreenBounds()) : all.getPrimaryDisplay();
    if (d == nullptr || d->userBounds.isEmpty()) return highest;
    return juce::jlimit (lowest, highest, (int) (100 * juce::jmin ((d->userBounds.getWidth() - 20.0) / w, (d->userBounds.getHeight() - 90.0) / h)));
}
inline int preferred (const juce::String& key) { return juce::jlimit (lowest, highest, prefs::get ("ventana" + key, juce::String (normal)).getIntValue()); }
inline void remember (const juce::String& key, int percent) { if (percent != preferred (key)) prefs::set ("ventana" + key, juce::String (juce::jlimit (lowest, highest, percent))); }
inline juce::Point<int> at (int w, int h, int percent) { return { juce::roundToInt (w * percent * 0.01), juce::roundToInt (h * percent * 0.01) }; }
// Con qué tamaño se abre: el guardado en el proyecto, si lo hay; si no, el último elegido. Nunca mayor que la pantalla.
inline juce::Point<int> initial (int w, int h, int savedW, const juce::String& key)
{
    const int wanted = savedW > 0 ? juce::roundToInt (100.0 * savedW / w) : preferred (key), top = fits (w, h);
    return wanted > top ? at (w, h, top) : savedW > 0 ? juce::Point<int> (savedW, juce::roundToInt ((double) savedW * h / w)) : at (w, h, wanted);
}
inline juce::Point<int> initial (int w, int h, int savedW, int, const juce::String& key) { return initial (w, h, savedW, key); } // la proporción es fija: basta el ancho
}
