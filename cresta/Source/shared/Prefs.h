#pragma once
#include <juce_core/juce_core.h>

// Preferencias del usuario, comunes a Matiz y Matiz Go: ~/Library/Application Support/Matiz/preferencias.xml
namespace prefs
{
inline juce::File& folder() // las pruebas la cambian para no tocar las del usuario
{
    static juce::File f = []
    {
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support");
       #endif
        return base.getChildFile ("Matiz");
    }();
    return f;
}
inline juce::File file() { return folder().getChildFile ("preferencias.xml"); }

inline juce::String get (const juce::String& key, const juce::String& fallback = {})
{
    const auto x = juce::parseXML (file()); return x != nullptr && x->hasTagName ("Preferencias") ? x->getStringAttribute (key, fallback) : fallback;
}
inline bool set (const juce::String& key, const juce::String& value)
{
    auto x = juce::parseXML (file()); if (x == nullptr || ! x->hasTagName ("Preferencias")) x = std::make_unique<juce::XmlElement> ("Preferencias");
    x->setAttribute (key, value); return folder().createDirectory().wasOk() && x->writeTo (file()); // writeTo pasa por un archivo temporal: nunca queda a medias
}
}
