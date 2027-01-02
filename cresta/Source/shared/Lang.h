#pragma once
#include "Prefs.h"
#include <atomic>
#include <set>
#include <string>
#include <unordered_map>

// Idiomas de la interfaz. La clave de cada texto es el propio texto en español: tr ("Ganancia").
// Huecos: tr ("Pista: {1}", nombre). Lo que va tras «|» distingue dos usos del mismo texto y no se muestra: tr ("Fase|polaridad").
namespace lang
{
enum Id { es, en, fr, de, it, pt, ru, zh, ja, ko, count };
struct Row { const char* text[count]; };
}
#include "Texts.h"

namespace lang
{
struct Info { const char* code; const char* native; };
inline const Info& info (int i)
{
    static const Info all[count] = { { "es", "Español" }, { "en", "English" }, { "fr", "Français" }, { "de", "Deutsch" }, { "it", "Italiano" }, { "pt", "Português" }, { "ru", "Русский" }, { "zh", "简体中文" }, { "ja", "日本語" }, { "ko", "한국어" } };
    return all[juce::jlimit (0, (int) count - 1, i)];
}
inline juce::String nativeName (int i) { return juce::String (juce::CharPointer_UTF8 (info (i).native)); }
inline int fromCode (const juce::String& code) { for (int i = 0; i < count; ++i) if (code.startsWithIgnoreCase (info (i).code)) return i; return -1; }

struct Book
{
    juce::CriticalSection lock; std::unordered_map<std::string, const Row*> rows; std::set<std::string> missing;
    Book() { for (const auto& r : texts) rows.emplace (r.text[es], &r); }
};
inline Book& book() { static Book b; return b; }
// Suma los textos de otro plugin. «r» tiene que seguir vivo siempre (una tabla estática).
inline void add (const Row* r, size_t n) { auto& b = book(); const juce::ScopedLock l (b.lock); for (size_t i = 0; i < n; ++i) b.rows[r[i].text[es]] = r + i; }
inline std::set<std::string> missing() { auto& b = book(); const juce::ScopedLock l (b.lock); return b.missing; } // pedidos y sin traducir: para las pruebas

// El idioma elegido o, si no se ha elegido ninguno, el del Mac; y si no está en la lista, inglés.
inline std::atomic<int>& live()
{
    static std::atomic<int> now { [] { int i = fromCode (prefs::get ("idioma")); if (i < 0) i = fromCode (juce::SystemStats::getDisplayLanguage()); return i < 0 ? (int) en : i; }() };
    return now;
}
inline int current() { return live().load (std::memory_order_relaxed); }
inline void choose (int i, bool save = true) { live() = juce::jlimit (0, (int) count - 1, i); if (save) prefs::set ("idioma", info (i).code); }
}

inline juce::String tr (const char* spanish)
{
    const int l = lang::current(); const char* found = nullptr;
    { auto& b = lang::book(); const juce::ScopedLock lock (b.lock); if (const auto r = b.rows.find (spanish); r != b.rows.end()) found = r->second->text[l]; else b.missing.insert (spanish); }
    auto s = juce::String (juce::CharPointer_UTF8 (found != nullptr ? found : spanish)); return l == lang::es || found == nullptr ? s.upToFirstOccurrenceOf ("|", false, false) : s;
}
template <typename First, typename... More> juce::String tr (const char* spanish, const First& first, const More&... more)
{
    auto s = tr (spanish); int i = 0; const auto put = [&] (const juce::String& v) { s = s.replace ("{" + juce::String (++i) + "}", v); };
    put (juce::String (first)); (put (juce::String (more)), ...); return s;
}
