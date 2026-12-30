#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "shared/MicTypes.h"
using namespace matiz;

//============================================================================== Texto
juce::String hzText (double f) { return f >= 1000 ? juce::String (f / 1000.0, f >= 10000 ? 1 : 2) + " kHz" : (f < 99.95 ? juce::String (f, 1) : juce::String (juce::roundToInt (f))) + " Hz"; }

juce::String noteName (double hz)
{
    static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double n = 69 + 12 * std::log2 (hz / 440.0); const int k = juce::roundToInt (n), cents = juce::roundToInt ((n - k) * 100);
    return juce::String (names[((k % 12) + 12) % 12]) + juce::String ((int) std::floor (k / 12.0) - 2) + (cents == 0 ? juce::String() : (cents > 0 ? " +" : " ") + juce::String (cents)); // octavas como en Logic: A3 = 440 Hz
}

double parseHz (const juce::String& text)
{
    auto t = text.trim().toLowerCase().replaceCharacter (',', '.');
    if (t.isEmpty()) return 0;
    const int base = juce::String ("c d ef g a b").indexOfChar (t[0]);
    if (base >= 0 && t[0] != ' ')
    {
        int i = 1, semi = base; if (t[1] == '#') { ++semi; ++i; } else if (t[1] == 'b' && (juce::CharacterFunctions::isDigit (t[2]) || t[2] == '-')) { --semi; ++i; }
        auto rest = t.substring (i).removeCharacters (" "); const int plus = juce::jmax (rest.indexOfChar ('+'), rest.lastIndexOfChar ('-') > 0 ? rest.lastIndexOfChar ('-') : -1);
        const int oct = (plus > 0 ? rest.substring (0, plus) : rest).getIntValue(); const double cents = plus > 0 ? rest.substring (plus).getDoubleValue() : 0;
        return 440.0 * std::exp2 ((semi + 12 * (oct + 2) - 69 + cents / 100) / 12.0);
    }
    return t.getDoubleValue() * (t.containsChar ('k') ? 1000.0 : 1.0);
}

//============================================================================== Registro de instancias
static juce::String pairText (const PairData&); static PairData pairFromText (const juce::String&);
namespace
{
    juce::CriticalSection& registryLock() { static juce::CriticalSection l; return l; }
    juce::Array<MatizProcessor*>& registry() { static juce::Array<MatizProcessor*> r; return r; }
    int nextNumber = 1;
    bool isSoundParam (const juce::String& id) { return id != ParamIDs::bypass; }
}
juce::Array<MatizProcessor*> MatizProcessor::others (const MatizProcessor* me)
{
    const juce::ScopedLock l (registryLock()); auto r = registry(); r.removeFirstMatchingValue (const_cast<MatizProcessor*> (me)); return r;
}
juce::ListenerList<MatizProcessor::Watcher>& MatizProcessor::watchers() { static juce::ListenerList<Watcher> w; return w; }
juce::String MatizProcessor::displayName() const { const juce::ScopedLock l (nameLock); return trackName.isNotEmpty() ? trackName : "Matiz " + juce::String (number); }

//==============================================================================
MatizProcessor::MatizProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                       .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state (*this, nullptr, "Matiz", createLayout())
{
    for (int b = 0; b < kBands; ++b) for (int f = 0; f < kFields; ++f) raw.band[(size_t) b][(size_t) f] = state.getRawParameterValue (ParamIDs::band (b, f));
    const auto v = [this] (const char* id) { return state.getRawParameterValue (id); };
    raw.phase = v (ParamIDs::phase); raw.resolution = v (ParamIDs::resolution); raw.character = v (ParamIDs::character); raw.drive = v (ParamIDs::drive); raw.scale = v (ParamIDs::scale);
    raw.output = v (ParamIDs::output); raw.balance = v (ParamIDs::balance); raw.autoGain = v (ParamIDs::autoGain); raw.invert = v (ParamIDs::invert); raw.qLink = v (ParamIDs::qLink); raw.bypass = v (ParamIDs::bypass);
    for (auto* p : getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && isSoundParam (r->paramID)) soundParams.push_back (r);
    otherSlot = snapshot(); history = { otherSlot }; historyPos = 0;
    fifoData.assign ((size_t) (3 << 16), 0);
    addListener (this);
    { const juce::ScopedLock l (registryLock()); registry().add (this); number = nextNumber++; }
    startTimerHz (30);
}

MatizProcessor::~MatizProcessor()
{
    stopTimer(); removeListener (this);
    { const juce::ScopedLock l (registryLock()); registry().removeFirstMatchingValue (this); }
    if (! watchers().isEmpty())
    {
        const juce::MessageManagerLock mm; // no hace nada si ya estamos en el hilo de mensajes
        watchers().call ([this] (Watcher& w) { w.processorGoing (this); });
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout MatizProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const auto add = [&layout] (const String& id, const String& name, NormalisableRange<float> range, float def, const char* unit, int decimals)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def, AudioParameterFloatAttributes().withLabel (unit)
            .withStringFromValueFunction ([decimals] (float v, int) { return String (v, decimals); })
            .withValueFromStringFunction ([] (const String& t) { return t.replaceCharacter (',', '.').getFloatValue(); })));
    };
    const auto addHz = [&layout] (const String& id, const String& name, float lo, float hi, float def)
    {
        const NormalisableRange<float> r (lo, hi, [] (float a, float b, float t) { return a * std::pow (b / a, t); }, [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); }, [] (float a, float b, float v) { return jlimit (a, b, v); });
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return hzText (v); }).withValueFromStringFunction ([] (const String& t) { return (float) parseHz (t); })));
    };
    const auto logRange = [] (float lo, float hi) { return NormalisableRange<float> (lo, hi, [] (float a, float b, float t) { return a * std::pow (b / a, t); }, [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); }, [] (float a, float b, float v) { return jlimit (a, b, v); }); };
    // Rango lineal cuyos pasos caen en el número exacto (0 dB es 0, no -0.0000007) sea cual sea el redondeo del procesador.
    const auto steps = [] (float lo, float hi, double step)
    {
        const double perUnit = std::round (1.0 / step);
        NormalisableRange<float> r (lo, hi, [] (float a, float b, float t) { return a + (b - a) * t; }, [] (float a, float b, float v) { return (v - a) / (b - a); },
                                    [perUnit] (float a, float b, float v) { return jlimit (a, b, (float) (std::round ((double) v * perUnit) / perUnit)); });
        r.interval = (float) step; return r;
    };
    const auto choice = [&layout] (const String& id, const String& name, StringArray items, int def, bool automatable = true) { layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, def, AudioParameterChoiceAttributes().withAutomatable (automatable))); };
    const auto toggle = [&layout] (const String& id, const String& name, bool def = false) { layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def)); };

    // Nombres en el idioma elegido al cargar el plugin. Logic guarda la automatización por identificador, no por nombre.
    choice (ParamIDs::phase, tr ("Modo de fase"), { tr ("Latencia cero"), tr ("Natural"), tr ("Lineal") }, 0, false);
    choice (ParamIDs::resolution, tr ("Resolución lineal"), { tr ("Baja"), tr ("Media"), tr ("Alta"), tr ("Máx.") }, 1, false);
    choice (ParamIDs::character, tr ("Carácter"), { tr ("Limpio"), tr ("Sutil"), tr ("Cálido") }, 0);
    add (ParamIDs::drive, tr ("Empuje"), steps (0, 24, 0.1), 6, "dB", 1);
    add (ParamIDs::scale, tr ("Escala"), steps (0, 200, 0.1), 100, "%", 0);
    add (ParamIDs::output, tr ("Salida"), steps (-24, 24, 0.01), 0, "dB", 1);
    add (ParamIDs::balance, tr ("Balance"), steps (-100, 100, 1), 0, "%", 0);
    toggle (ParamIDs::autoGain, tr ("Autoganancia")); toggle (ParamIDs::invert, tr ("Invertir fase")); toggle (ParamIDs::qLink, tr ("Q analógico")); toggle (ParamIDs::bypass, tr ("Bypass"));

    for (int b = 0; b < kBands; ++b)
    {
        const auto id = [b] (int f) { return ParamIDs::band (b, f); };
        const auto nm = [b] (const char* w) { return "B" + String (b + 1) + " " + tr (w); };
        toggle (id (fOn), nm ("Activa"));
        choice (id (fShape), nm ("Forma"), { tr ("Campana"), tr ("Estante de graves"), tr ("Estante de agudos"), tr ("Corte de graves"), tr ("Corte de agudos"), tr ("Muesca"), tr ("Paso banda"), tr ("Estante inclinado"), tr ("Inclinación"), tr ("Pasa todo (solo fase)") }, 0);
        addHz (id (fHz), nm ("Frecuencia"), 10, 30000, 1000);
        add (id (fGain), nm ("Ganancia"), steps (-30, 30, 0.01), 0, "dB", 2);
        add (id (fQ), nm ("Q"), logRange (0.05f, 40), 1, "", 2);
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id (fSlope), 1 }, nm ("Pendiente"), steps (6, 97, 0.1), 12.0f, AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return v >= kWallSlope ? tr ("Muro") : String (v, std::abs (v - std::round (v)) < 0.05f ? 0 : 1) + " dB/oct"; })
            .withValueFromStringFunction ([] (const String& t) { return ! t.containsAnyOf ("0123456789") ? 97.0f : t.replaceCharacter (',', '.').getFloatValue(); })));
        choice (id (fPlace), nm ("Canal"), { tr ("Estéreo"), tr ("Izquierda"), tr ("Derecha"), tr ("Medio"), tr ("Lados") }, 0);
        choice (id (fDyn), nm ("Modo"), { tr ("Fija"), tr ("Dinámica"), tr ("Espectral") }, 0);
        add (id (fRange), nm ("Movimiento"), steps (-30, 30, 0.1), 0, "dB", 1);
        add (id (fThresh), nm ("Umbral"), steps (-80, 20, 0.1), -30, "dB", 1);
        add (id (fAttack), nm ("Ataque"), logRange (0.5f, 500), 15, "ms", 1);
        add (id (fRelease), nm ("Recuperación"), logRange (5, 3000), 150, "ms", 0);
        toggle (id (fRelative), nm ("Umbral relativo"));
        toggle (id (fBelow), nm ("Actúa por debajo"));
        choice (id (fReact), nm ("Reacciona a"), { tr ("Todo"), tr ("Ataques"), tr ("Cuerpo") }, 0);
        toggle (id (fExt), nm ("Cadena lateral"));
        toggle (id (fFree), nm ("Detector libre"));
        addHz (id (fScLow), nm ("Detector desde"), 20, 20000, 200);
        addHz (id (fScHigh), nm ("Detector hasta"), 20, 20000, 5000);
        add (id (fDensity), nm ("Detalle"), steps (0, 100, 0.1), 60, "%", 0);
    }
    return layout;
}

//============================================================================== Presets de fábrica
namespace
{
    Band mk (Shape s, float hz, float gain, float q = 1, float slope = 12) { Band b; b.on = true; b.shape = s; b.freq = hz; b.gain = gain; b.q = q; b.slope = slope; return b; }
    Band dyn (float hz, float range, float q, float thr, float atk = 10, float rel = 120, Dyn mode = Dyn::dynamic, Shape s = Shape::bell)
    { auto b = mk (s, hz, 0, q); b.dyn = mode; b.range = range; b.threshold = thr; b.relative = true; b.attack = atk; b.release = rel; b.density = 60; return b; }
    constexpr float flat = 0.71f;
    struct Preset { const char* name; std::vector<Band> bands; const char* group = nullptr; };
    Band cut (float hz, float slope = 18) { return mk (Shape::lowCut, hz, 0, 0.71f, slope); }
    Band air (float hz, float gain) { return mk (Shape::highShelf, hz, gain, 0.71f); }
    Band at (Band b, Place p) { b.place = p; return b; }
    Band hits (float hz, float range, float q, float thr, float rel = 50) { auto b = dyn (hz, range, q, thr, 1, rel); b.react = React::attacks; return b; }
    Band body (float hz, float range, float q, float thr) { auto b = dyn (hz, range, q, thr, 10, 90); b.react = React::body; return b; }
    // Todos los umbrales son relativos: funcionan igual con la pista alta o baja.
    // Los nuevos se añaden siempre al final: Logic recuerda los de fábrica por su número.
    const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> p {
            { "Vacío", {} },
            { "Voz: limpieza natural", { mk (Shape::lowCut, 80, 0, flat, 18), dyn (250, -3.5f, 1, -4, 20, 200), dyn (3200, -3, 1.2f, -13), dyn (7200, -5, 1.6f, -14, 2, 60) } },
            { "Voz: brillo que no molesta", { mk (Shape::lowCut, 80, 0, flat, 18), mk (Shape::highShelf, 9000, 3, flat), dyn (4000, -4, 0.9f, 7, 5, 100, Dyn::spectral), dyn (7500, -6, 1.4f, -14, 2, 60) } },
            { "Voz: solo eses", { dyn (7000, -8, 1.2f, -13, 1, 50) } },
            { "Voz: proximidad controlada", { mk (Shape::lowCut, 70, 0, flat, 12), dyn (160, -6, 0.8f, -7, 25, 250, Dyn::dynamic, Shape::lowShelf) } },
            { "Voz: resonancias", { mk (Shape::lowCut, 70, 0, flat, 12), dyn (2000, -8, 0.3f, 7, 8, 120, Dyn::spectral) } },
            { "Voz con dinámico: presencia y aire", { mk (Shape::lowCut, 90, 0, flat, 18), mk (Shape::bell, 300, -2), mk (Shape::highShelf, 8000, 3.5f, flat), dyn (4500, -4, 1.3f, -13, 5, 90) } },
            { "Ampli de guitarra con dinámico", { mk (Shape::lowCut, 90, 0, flat, 24), dyn (3300, -5, 1.2f, 7, 8, 100, Dyn::spectral), mk (Shape::highCut, 9500, 0, flat, 18) } },
            { "Guitarra acústica", { mk (Shape::lowCut, 75, 0, flat, 12), dyn (190, -5, 1.3f, -9, 20, 250), dyn (2800, -4, 0.8f, 8, 10, 150, Dyn::spectral), mk (Shape::highShelf, 10000, 1.5f, flat) } },
            { "Bajo: nota estable", { mk (Shape::lowCut, 32, 0, flat, 24), dyn (90, -5, 0.9f, -4, 20, 180), mk (Shape::bell, 800, 1.5f, 0.9f) } },
            { "Bombo: golpe", { mk (Shape::lowCut, 28, 0, flat, 24), mk (Shape::bell, 60, 2), mk (Shape::bell, 350, -3), [] { auto b = dyn (3500, 5, 0.9f, -28, 1, 40); b.react = React::attacks; return b; }() } },
            { "Caja: ataque sin cola", { mk (Shape::lowCut, 100, 0, flat, 18), [] { auto b = dyn (4000, 4, 0.8f, -20, 1, 50); b.react = React::attacks; return b; }(), [] { auto b = dyn (600, -4, 1, -14, 10, 80); b.react = React::body; return b; }() } },
            { "Mezcla: suave", { dyn (250, -1.5f, 0.6f, -7, 30, 300), dyn (3500, -2, 0.7f, -14, 15, 200), mk (Shape::highShelf, 12000, 1, flat) } },
            { "Mezcla: graves en el centro", { [] { auto b = mk (Shape::lowCut, 110, 0, flat, 12); b.place = Place::side; return b; }() } },
            // 1.1
            { "Voz con condensador: cercana", { cut (80), dyn (190, -4, 1.2f, -6, 20, 220), dyn (6600, -5, 1.4f, -19, 2, 70), air (11000, 1.5f) }, "Voz" },
            { "Voz con condensador: sala pequeña", { cut (90), dyn (190, -4, 1.2f, -6, 20, 220), mk (Shape::bell, 420, -2, 1.2f), dyn (3000, -4, 0.8f, 7, 8, 120, Dyn::spectral), dyn (6600, -5, 1.4f, -19, 2, 70) }, "Voz" },
            { "Voz con dinámico: pegada al micro", { cut (100), dyn (200, -6, 0.9f, -5, 20, 220), mk (Shape::bell, 3500, 2, 0.8f), dyn (6000, -4, 1.4f, -18, 2, 70), air (9000, 3) }, "Voz" },
            { "Voz con dinámico: natural", { cut (95), mk (Shape::bell, 400, -2, 1), dyn (4800, -4, 1.3f, -16, 4, 90), air (9000, 4) }, "Voz" },
            { "Voz: hablada", { cut (75), dyn (160, -4, 0.9f, -6, 20, 220), mk (Shape::bell, 350, -1.5f, 1), mk (Shape::bell, 3000, 1.5f, 0.8f), dyn (6800, -5, 1.4f, -18, 2, 60) }, "Voz" },
            { "Voz: íntima, sin graves de más", { cut (70, 12), dyn (180, -5, 0.8f, -5, 25, 260), dyn (3200, -3, 1, -14), dyn (7000, -6, 1.3f, -18, 1, 60), air (12000, 2) }, "Voz" },
            { "Coros: detrás de la principal", { cut (150), mk (Shape::bell, 2500, -2.5f, 0.7f), dyn (7000, -6, 1.2f, -20, 2, 70), air (11000, 1.5f) }, "Voz" },

            { "Guitarra acústica en par XY: arpegios", { cut (75, 12), dyn (200, -4, 1.1f, -7, 20, 260), dyn (2800, -3, 0.8f, 13, 10, 150, Dyn::spectral), at (cut (140, 12), Place::side), at (air (7000, 1.5f), Place::side) }, "Guitarra" },
            { "Guitarra acústica en par XY: rasgueo", { cut (95), dyn (210, -5, 1, -6, 15, 180), dyn (3200, -5, 0.8f, 11, 5, 100, Dyn::spectral), at (cut (160, 12), Place::side), at (air (9000, 1), Place::side) }, "Guitarra" },
            { "Guitarra acústica en par XY: acompañar una voz", { cut (110), dyn (220, -5, 0.9f, -7, 20, 220), at (mk (Shape::bell, 2600, -3, 0.6f), Place::mid), at (mk (Shape::highShelf, 5000, 1.5f, flat), Place::side) }, "Guitarra" },
            { "Guitarra acústica: pastilla o línea", { cut (80, 12), mk (Shape::bell, 1600, -3.5f, 0.9f), dyn (2600, -6, 0.7f, 10, 4, 90, Dyn::spectral), air (9000, 1.5f) }, "Guitarra" },
            { "Guitarra acústica con dinámico", { cut (85), dyn (200, -4, 1.1f, -7, 20, 220), mk (Shape::bell, 700, -1.5f, 1), air (8000, 3) }, "Guitarra" },
            { "Guitarra eléctrica: limpia", { cut (80), dyn (220, -3, 1, -5, 20, 200), dyn (2800, -4, 0.8f, 12, 5, 100, Dyn::spectral), mk (Shape::highShelf, 6000, 1.5f, flat) }, "Guitarra" },
            { "Guitarra eléctrica: distorsión sin aspereza", { cut (85, 24), dyn (130, -5, 0.9f, -8, 10, 140), dyn (3600, -6, 0.6f, 8, 5, 90, Dyn::spectral), mk (Shape::highCut, 9000, 0, flat, 24) }, "Guitarra" },

            { "Bajo: que se oiga en altavoz pequeño", { mk (Shape::lowCut, 35, 0, flat, 24), dyn (80, -4, 0.9f, -4, 20, 180), mk (Shape::bell, 250, -2, 0.9f), mk (Shape::bell, 900, 3, 0.8f), mk (Shape::bell, 2500, 1.5f, 0.8f) }, "Bajo" },
            { "Bajo: ruido de dedos y trastes", { mk (Shape::lowCut, 30, 0, flat, 24), dyn (3000, -6, 0.7f, 9, 1, 60, Dyn::spectral), mk (Shape::highShelf, 7000, -3, flat) }, "Bajo" },

            { "Bombo: redondo", { mk (Shape::lowCut, 26, 0, flat, 24), mk (Shape::bell, 55, 2, 1), mk (Shape::bell, 280, -4, 0.9f), mk (Shape::highShelf, 5000, -2, flat) }, "Batería" },
            { "Caja con dinámico", { cut (110), mk (Shape::bell, 200, 1.5f, 1.2f), body (650, -4, 1, -12), hits (4500, 4, 0.8f, -20) }, "Batería" },
            { "Toms: golpe claro", { cut (60), body (350, -5, 0.9f, -8), hits (3800, 4, 0.8f, -24) }, "Batería" },
            { "Platos: menos filo", { cut (250), dyn (4500, -5, 0.6f, 7, 3, 90, Dyn::spectral), dyn (9000, -3, 0.8f, -4, 3, 100) }, "Batería" },
            { "Batería completa: pegada", { mk (Shape::bell, 70, 1.5f, 0.9f), body (350, -3, 0.8f, -12), hits (4000, 2.5f, 0.7f, -20), mk (Shape::highShelf, 10000, 1, flat) }, "Batería" },

            { "Piano: sin barro", { cut (35), dyn (260, -4, 0.9f, -6, 25, 260), dyn (2600, -3, 0.8f, 13, 8, 140, Dyn::spectral), air (10000, 1) }, "Teclas y otros" },
            { "Colchón de sintetizador: dejar sitio", { cut (150, 12), mk (Shape::bell, 400, -2, 0.7f), at (mk (Shape::bell, 2500, -3, 0.6f), Place::mid), at (mk (Shape::highShelf, 6000, 1.5f, flat), Place::side) }, "Teclas y otros" },
            { "Cuerdas: arco sin aspereza", { cut (90, 12), dyn (3000, -5, 0.6f, 11, 10, 150, Dyn::spectral), air (11000, 1.5f) }, "Teclas y otros" },
            { "Vientos: brillo sin herir", { cut (90), dyn (2200, -5, 0.7f, 10, 6, 120, Dyn::spectral), dyn (6500, -3, 1, -16, 4, 90) }, "Teclas y otros" },

            { "Retorno de reverb: limpio", { mk (Shape::lowCut, 250, 0, flat, 12), dyn (2500, -3, 0.7f, -9, 15, 250), mk (Shape::highCut, 7500, 0, flat, 12) }, "Efectos" },
            { "Retorno de eco: detrás", { mk (Shape::lowCut, 200, 0, flat, 18), mk (Shape::bell, 2500, -2, 0.7f), mk (Shape::highCut, 5000, 0, flat, 12) }, "Efectos" },
            { "Zumbido de red (50 Hz)", { mk (Shape::notch, 50, 0, 12), mk (Shape::notch, 100, 0, 18), mk (Shape::notch, 150, 0, 24), mk (Shape::notch, 200, 0, 30) }, "Efectos" },
            { "Teléfono", { mk (Shape::lowCut, 350, 0, flat, 36), mk (Shape::bell, 1600, 4, 0.8f), mk (Shape::highCut, 3200, 0, flat, 36) }, "Efectos" },

            { "Grupo de voces", { cut (70, 12), dyn (250, -2.5f, 0.7f, -6, 25, 250), dyn (3200, -2.5f, 0.8f, 9, 10, 150, Dyn::spectral), dyn (7000, -3, 1, -18, 2, 80) }, "Grupos y mezcla" },
            { "Grupo de guitarras: sitio a la voz", { cut (90), dyn (230, -3, 0.8f, -6, 20, 220), at (mk (Shape::bell, 2800, -2.5f, 0.6f), Place::mid), at (mk (Shape::bell, 3500, 1, 0.7f), Place::side) }, "Grupos y mezcla" },
            { "Máster: retoque mínimo", { mk (Shape::lowCut, 22, 0, flat, 12), at (cut (100, 12), Place::side), dyn (220, -1.5f, 0.6f, -7, 40, 350), dyn (3200, -1.5f, 0.6f, 12, 20, 250, Dyn::spectral), mk (Shape::highShelf, 12000, 0.8f, flat) }, "Grupos y mezcla" },
            { "Máster: graves firmes", { mk (Shape::lowCut, 25, 0, flat, 18), dyn (70, -2.5f, 0.7f, -4, 30, 200, Dyn::dynamic, Shape::lowShelf), at (cut (120, 12), Place::side) }, "Grupos y mezcla" },
            { "Máster: más ancho arriba", { at (cut (120, 12), Place::side), at (mk (Shape::highShelf, 6000, 1.5f, flat), Place::side), dyn (8000, -2, 0.7f, -16, 5, 120) }, "Grupos y mezcla" },
        };
        return p;
    }
}
// Detrás de los de arriba van los de tipo de micrófono (shared/MicTypes.h), que también se añaden siempre al final.
const mics::MicType* MatizProcessor::micPreset (int i) { const int k = i - (int) presets().size(); return juce::isPositiveAndBelow (k, (int) mics::all().size()) ? &mics::all()[(size_t) k] : nullptr; }
int MatizProcessor::getNumPrograms() { return (int) (presets().size() + mics::all().size()); }
juce::String MatizProcessor::getProgramTip (int i) const { const auto* m = micPreset (i); return m != nullptr ? tr (m->tip) : juce::String(); }
const juce::String MatizProcessor::getProgramName (int i) { if (const auto* m = micPreset (i)) return tr (m->type) + juce::String::fromUTF8 (" · ") + tr (m->pattern); return juce::isPositiveAndBelow (i, (int) presets().size()) ? tr (presets()[(size_t) i].name) : juce::String(); }
juce::String MatizProcessor::getProgramGroup (int i) const
{
    static const char* first[] = { "", "Voz", "Voz", "Voz", "Voz", "Voz", "Voz", "Guitarra", "Guitarra", "Bajo", "Batería", "Batería", "Grupos y mezcla", "Grupos y mezcla" };
    if (micPreset (i) != nullptr) return tr ("Micrófonos"); if (i <= 0 || i >= (int) presets().size()) return {}; const auto* g = presets()[(size_t) i].group; return tr (g != nullptr ? g : first[i]);
}
void MatizProcessor::setCurrentProgram (int i)
{
    if (! juce::isPositiveAndBelow (i, getNumPrograms())) return;
    currentProgram = i; clearBands();
    const auto* m = micPreset (i); const auto& bands = m != nullptr ? m->bands : presets()[(size_t) i].bands; for (size_t b = 0; b < bands.size(); ++b) writeBand ((int) b, bands[b]);
    ++presetVersion;
}

//============================================================================== Parámetros
void MatizProcessor::setParam (const juce::String& id, float value)
{
    if (auto* p = state.getParameter (id))
    {
        const float v = p->convertTo0to1 (value); if (std::abs (v - p->getValue()) < 1.0e-7f) return;
        p->beginChangeGesture(); p->setValueNotifyingHost (v); p->endChangeGesture();
    }
}

Band MatizProcessor::readBand (int b) const
{
    const auto v = [this, b] (BandField f) { return getBand (b, f); }; Band x;
    x.on = v (fOn) > 0.5f; x.shape = (Shape) juce::roundToInt (v (fShape)); x.freq = v (fHz); x.gain = v (fGain); x.q = v (fQ); x.slope = v (fSlope); x.place = (Place) juce::roundToInt (v (fPlace));
    x.dyn = (Dyn) juce::roundToInt (v (fDyn)); x.range = v (fRange); x.threshold = v (fThresh); x.attack = v (fAttack); x.release = v (fRelease); x.relative = v (fRelative) > 0.5f; x.below = v (fBelow) > 0.5f;
    x.react = (React) juce::roundToInt (v (fReact)); x.external = v (fExt) > 0.5f; x.freeSc = v (fFree) > 0.5f; x.scLow = v (fScLow); x.scHigh = v (fScHigh); x.density = v (fDensity);
    return x;
}

void MatizProcessor::writeBand (int b, const Band& x)
{
    const float v[kFields] = { x.on ? 1.0f : 0.0f, (float) x.shape, x.freq, x.gain, x.q, x.slope, (float) x.place, (float) x.dyn, x.range, x.threshold, x.attack, x.release, x.relative ? 1.0f : 0.0f, x.below ? 1.0f : 0.0f, (float) x.react,
                               x.external ? 1.0f : 0.0f, x.freeSc ? 1.0f : 0.0f, x.scLow, x.scHigh, x.density };
    for (int f = kFields; --f >= 0;) setBand (b, (BandField) f, v[f]); // «activa» al final
}

int MatizProcessor::addBand (const Band& x)
{
    for (int b = 0; b < kBands; ++b) if (getBand (b, fOn) < 0.5f && getBand (b, fGain) == 0 && getBand (b, fRange) == 0) { adapted.reset ((size_t) b); roomed.reset ((size_t) b); paired.reset ((size_t) b); writeBand (b, x); return b; }
    for (int b = 0; b < kBands; ++b) if (getBand (b, fOn) < 0.5f) { adapted.reset ((size_t) b); roomed.reset ((size_t) b); paired.reset ((size_t) b); writeBand (b, x); return b; } // una apagada
    return -1;
}
void MatizProcessor::clearBands() { adapted.reset(); roomed.reset(); paired.reset(); const Band none; for (int b = 0; b < kBands; ++b) writeBand (b, none); }

juce::String MatizProcessor::bandsToText (const juce::Array<int>& list) const
{
    juce::XmlElement x ("MatizBandas");
    for (int b : list) { auto* e = x.createNewChildElement ("B"); for (int f = 0; f < kFields; ++f) e->setAttribute (ParamIDs::bandKeys[f], (double) getBand (b, (BandField) f)); }
    return x.toString();
}
juce::Array<int> MatizProcessor::bandsFromText (const juce::String& t)
{
    juce::Array<int> made; const auto x = juce::parseXML (t); if (x == nullptr || ! x->hasTagName ("MatizBandas")) return made;
    for (auto* e : x->getChildIterator())
    {
        const int b = addBand (mk (Shape::bell, 1000, 0)); if (b < 0) break;
        for (int f = 0; f < kFields; ++f) if (e->hasAttribute (ParamIDs::bandKeys[f])) setBand (b, (BandField) f, (float) e->getDoubleAttribute (ParamIDs::bandKeys[f]));
        made.add (b);
    }
    return made;
}

Settings MatizProcessor::currentSettings() const
{
    Settings s; for (int b = 0; b < kBands; ++b) s.bands[(size_t) b] = readBand (b);
    s.phase = (Phase) livePhase.load(); s.resolution = liveRes.load(); s.character = (Character) juce::roundToInt (raw.character->load()); s.drive = raw.drive->load(); s.scale = raw.scale->load();
    s.output = raw.output->load(); s.balance = raw.balance->load(); s.autoGain = raw.autoGain->load() > 0.5f; s.invert = raw.invert->load() > 0.5f; s.qLink = raw.qLink->load() > 0.5f; s.bypass = raw.bypass->load() > 0.5f;
    s.soloBand = soloBand.load(); s.soloDelta = soloDelta.load();
    return s;
}

//============================================================================== Deshacer, A/B
MatizProcessor::Snapshot MatizProcessor::snapshot() const { Snapshot s; s.reserve (soundParams.size()); for (auto* p : soundParams) s.push_back (p->getValue()); return s; }
void MatizProcessor::applySnapshot (const Snapshot& s)
{
    for (size_t i = 0; i < juce::jmin (s.size(), soundParams.size()); ++i)
        if (auto* p = soundParams[i]; std::abs (p->getValue() - s[i]) > 1.0e-7f) { p->beginChangeGesture(); p->setValueNotifyingHost (s[i]); p->endChangeGesture(); }
}
void MatizProcessor::remember()
{
    if (! edited.load() || gestures.load() > 0) return;
    edited = false; auto now = snapshot(); if (historyPos >= 0 && now == history[(size_t) historyPos]) return;
    history.resize ((size_t) (historyPos + 1)); history.push_back (std::move (now)); if (history.size() > 200) history.erase (history.begin());
    historyPos = (int) history.size() - 1;
}
void MatizProcessor::undo() { remember(); if (canUndo()) { applySnapshot (history[(size_t) --historyPos]); edited = false; } }
void MatizProcessor::redo() { remember(); if (canRedo()) { applySnapshot (history[(size_t) ++historyPos]); edited = false; } }
void MatizProcessor::switchSlot() { auto now = snapshot(); applySnapshot (otherSlot); otherSlot = std::move (now); std::swap (adapted, otherAdapted); std::swap (roomed, otherRoomed); std::swap (paired, otherPaired); slot = 1 - slot; }

//============================================================================== Presets del usuario
juce::File MatizProcessor::getUserPresetFolder()
{
    return prefs::folder().getChildFile ("Presets");
}
juce::Array<juce::File> MatizProcessor::getUserPresets() { auto f = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.xml"); f.sort(); return f; }
bool MatizProcessor::saveUserPreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim()); if (clean.isEmpty()) return false;
    juce::XmlElement xml ("MatizPreset"); for (auto* p : soundParams) xml.setAttribute (p->paramID, (double) p->convertFrom0to1 (p->getValue()));
    const auto folder = getUserPresetFolder(); return folder.createDirectory().wasOk() && xml.writeTo (folder.getChildFile (clean + ".xml"));
}
bool MatizProcessor::loadUserPreset (const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse (file); if (xml == nullptr || ! xml->hasTagName ("MatizPreset")) return false;
    for (auto* p : soundParams) if (xml->hasAttribute (p->paramID)) setParam (p->paramID, (float) xml->getDoubleAttribute (p->paramID));
    return true;
}

//============================================================================== Audio
bool MatizProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (l.getMainInputChannelSet() != out) return false;
    if (l.inputBuses.size() > 1) { const auto& sc = l.getChannelSet (true, 1); if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false; }
    return true;
}

void MatizProcessor::prepareToPlay (double sampleRate, int block)
{
    livePhase = juce::roundToInt (raw.phase->load()); liveRes = juce::roundToInt (raw.resolution->load());
    engine.prepare (sampleRate); rate = sampleRate; monoIn.assign ((size_t) juce::jmax (block, 8192), 0); linkIn = monoIn; readAt = -1;
    prepared = true; fresh = true;
    if (const int l = engine.latencyFor ((Phase) livePhase.load(), liveRes.load()); l != getLatencySamples()) setLatencySamples (l);
}

void MatizProcessor::updateLatency()
{
    if (! prepared.load()) return;
    const int p = juce::roundToInt (raw.phase->load()), r = juce::roundToInt (raw.resolution->load()); livePhase = p; liveRes = r;
    if (const int l = engine.latencyFor ((Phase) p, r); l != getLatencySamples()) setLatencySamples (l);
}

void MatizProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    engine.setSettings (currentSettings());
    auto main = getBusBuffer (buffer, true, 0); const int n = main.getNumSamples(), nc = main.getNumChannels(); if (n == 0 || nc == 0) return;
    const float* sc[2] = {}; int scCh = 0;
    if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled()) { auto b = getBusBuffer (buffer, true, 1); scCh = juce::jmin (2, b.getNumChannels()); for (int i = 0; i < scCh; ++i) sc[i] = b.getReadPointer (i); }
    // Si se ha elegido otra pista con Matiz, se la escucha a ella. Va un bloque por detrás: así da igual cuál procese antes Logic.
    if (const juce::SpinLock::ScopedTryLockType l (heardLock); l.isLocked() && heard != nullptr && n <= (int) linkIn.size())
    {
        const auto head = heard->head.load (std::memory_order_acquire); if (readAt < 0 || readAt > head || head - readAt > 6 * juce::jmax (n, 512)) readAt = juce::jmax ((juce::int64) 0, head - 2 * n);
        const bool there = head - readAt >= n; for (int i = 0; i < n; ++i) linkIn[(size_t) i] = there ? heard->get (readAt + i) : 0; if (there) readAt += n;
        sc[0] = linkIn.data(); sc[1] = nullptr; scCh = 1;
    }
    scBus.store (scCh > 0, std::memory_order_relaxed);
    const bool room = fifo.getFreeSpace() >= n && n <= (int) monoIn.size();
    if (room) for (int i = 0; i < n; ++i) { float v = 0; for (int c = 0; c < nc; ++c) v += main.getSample (c, i); monoIn[(size_t) i] = v / (float) nc; }
    int s1 = 0, n1 = 0, s2 = 0, n2 = 0; if (room) fifo.prepareToWrite (n, s1, n1, s2, n2);
    // La cadena lateral se copia antes: en algunos anfitriones comparte memoria con la salida.
    const auto at = [&] (int i) { return (size_t) ((i < n1 ? s1 + i : s2 + i - n1) * 3); };
    if (room) for (int i = 0; i < n; ++i) { auto* d = fifoData.data() + at (i); d[0] = monoIn[(size_t) i]; d[2] = scCh == 0 ? 0 : scCh == 1 ? sc[0][i] : 0.5f * (sc[0][i] + sc[1][i]); }
    engine.process (main.getArrayOfWritePointers(), nc, n, scCh > 0 ? sc : nullptr, scCh);
    { const auto h = tap->head.load (std::memory_order_relaxed); for (int i = 0; i < n; ++i) { float v = 0; for (int c = 0; c < nc; ++c) v += main.getSample (c, i); tap->put (h + i, v / (float) nc); } tap->head.store (h + n, std::memory_order_release); }
    if (room) { for (int i = 0; i < n; ++i) { float v = 0; for (int c = 0; c < nc; ++c) v += main.getSample (c, i); fifoData[at (i) + 1] = v / (float) nc; } fifo.finishedWrite (n1 + n2); }
}

//============================================================================== Análisis (hilo de mensajes)
void MatizProcessor::timerCallback() {
    if (roomReset && canResetRoom()) { roomReset = false; unmaskDone = true; } // se deshizo el Restablecer de Hacer hueco
    keepLink(); updateLatency(); pullAnalyser(); remember(); }

void MatizProcessor::listenTo (MatizProcessor* o)
{
    linked = o; auto t = o != nullptr ? o->tap : nullptr; { const juce::SpinLock::ScopedLockType l (heardLock); heard.swap (t); readAt = -1; } // el anterior se suelta aquí, fuera del hilo de audio
    if (! unmaskDone) unmasker.restart(); side = Spectrum(); silentFor = 0;
}
void MatizProcessor::linkTo (MatizProcessor* o) { linkName = o != nullptr ? o->displayName() : juce::String(); listenTo (o); }
void MatizProcessor::keepLink() // al abrir el proyecto, las pistas y sus nombres llegan en cualquier orden
{
    if (linkName.isEmpty()) return; const auto all = others (this);
    if (linked != nullptr && all.contains (linked)) { linkName = linked->displayName(); return; }
    if (linked != nullptr) listenTo (nullptr);
    for (auto* o : all) if (o->displayName() == linkName) { listenTo (o); return; }
}

void MatizProcessor::pullAnalyser()
{
    if (! prepared.load()) return;
    if (fresh.exchange (false))
    {
        fftSize = rate > 100000 ? 32768 : rate > 50000 ? 16384 : 8192; fft.prepare (fftSize); win.resize ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / (float) fftSize);
        for (auto& r : ring) r.assign ((size_t) fftSize, 0); fr.assign ((size_t) (fftSize / 2 + 1), 0); fi = fr; ft.assign ((size_t) fftSize, 0);
        if (rate != unmaskRate) { unmasker.prepare (rate); adapter.prepare (rate); unmaskRate = rate; } // parar y arrancar no borra lo ya escuchado
    }
    const int n = fifo.getNumReady(); if (n == 0) return;
    for (auto& s : scratch) s.resize ((size_t) n);
    int s1, n1, s2, n2; fifo.prepareToRead (n, s1, n1, s2, n2);
    for (int i = 0; i < n1 + n2; ++i) { const auto* d = fifoData.data() + (size_t) (i < n1 ? s1 + i : s2 + i - n1) * 3; for (size_t k = 0; k < 3; ++k) scratch[k][(size_t) i] = d[k]; }
    fifo.finishedRead (n1 + n2);
    for (size_t k = 0; k < 3; ++k)
    {
        const int m = juce::jmin (n, fftSize); auto& r = ring[k];
        std::memmove (r.data(), r.data() + m, sizeof (float) * (size_t) (fftSize - m)); std::memcpy (r.data() + fftSize - m, scratch[k].data() + n - m, sizeof (float) * (size_t) m);
    }
    adapter.push (scratch[0].data(), n);
    { double own = 0, other = 0; for (int i = 0; i < n; ++i) { own += scratch[0][(size_t) i] * scratch[0][(size_t) i]; other += scratch[2][(size_t) i] * scratch[2][(size_t) i]; } if (other / n > 1e-8) silentFor = 0; else if (own / n > 1e-6) silentFor = juce::jmin (silentFor + n / rate, 60.0); }
    if (scBus.load() && ! unmaskDone) unmasker.push (scratch[1].data(), scratch[2].data(), n, scratch[0].data());
    if (frozen) return;
    const double dt = n / rate; measure (input, ring[0], dt); measure (post, ring[1], dt); if (scBus.load()) measure (side, ring[2], dt);
}

void MatizProcessor::measure (Spectrum& s, const std::vector<float>& r, double dt)
{
    double e = 0; for (int i = 0; i < fftSize; ++i) { ft[(size_t) i] = r[(size_t) i] * win[(size_t) i]; e += r[(size_t) i] * r[(size_t) i]; }
    const bool sound = e / fftSize > 1e-7;
    fft.forward (ft.data(), fr.data(), fi.data());
    const float norm = 16.0f / ((float) fftSize * (float) fftSize); const double hz = rate / fftSize; // seno a 0 dBFS = 0 dB
    const auto pw = [&] (int k) { return (fr[(size_t) k] * fr[(size_t) k] + fi[(size_t) k] * fi[(size_t) k]) * norm; };
    const float up = 0.35f + 0.6f * speed, down = 0.04f + 0.4f * speed * speed;
    if (sound) s.seconds = juce::jmin (s.seconds + dt, 12.0);
    for (int i = 0; i < kPoints; ++i)
    {
        const double a = pointHz (i - 0.5) / hz, b = pointHz (i + 0.5) / hz; float p;
        if (a > fftSize / 2 - 2) p = 0;
        else if (b - a < 1.5) { const double c = pointHz (i) / hz; const int k = juce::jlimit (0, fftSize / 2 - 1, (int) c); const float t = (float) (c - k); p = std::exp (std::log (pw (k) + 1e-14f) * (1 - t) + std::log (pw (k + 1) + 1e-14f) * t); }
        else { p = 0; for (int k = (int) std::ceil (a); k <= juce::jmin (fftSize / 2, (int) b); ++k) p = juce::jmax (p, pw (k)); }
        const float db = 10 * std::log10 (p + 1e-13f); auto& v = s.now[(size_t) i]; v += (db > v ? up : down) * (db - v); s.peak[(size_t) i] = juce::jmax (s.peak[(size_t) i] - 0.15f, v);
        if (sound) { auto& q = s.power[(size_t) i]; q += juce::jmin (1.0, dt / juce::jmax (dt, s.seconds)) * ((double) p - q); }
    }
}

std::array<float, kGrid> MatizProcessor::average (const Spectrum& s)
{
    std::array<float, kGrid> g; const double per = std::log (kMaxHz / kMinHz) / (kPoints - 1);
    for (int i = 0; i < kGrid; ++i)
    {
        const int a = juce::jlimit (0, kPoints - 1, (int) (std::log (gridHz (i) / 1.04 / kMinHz) / per)), b = juce::jlimit (a + 1, kPoints, (int) std::ceil (std::log (gridHz (i) * 1.04 / kMinHz) / per) + 1);
        double p = 0; for (int k = a; k < b; ++k) p += s.power[(size_t) k]; g[(size_t) i] = (float) (10 * std::log10 (p / (b - a) + 1e-13));
    }
    return g;
}

bool MatizProcessor::averageFile (const juce::File& f, std::array<float, kGrid>& out)
{
    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); if (r == nullptr || r->lengthInSamples < 8192) return false;
    constexpr int N = 8192; RealFft t (N); juce::AudioBuffer<float> b ((int) juce::jmin (2u, r->numChannels), N); std::vector<float> x (N), re (N / 2 + 1), im (N / 2 + 1); std::vector<double> p (N / 2 + 1);
    const juce::int64 step = juce::jmax ((juce::int64) N / 2, r->lengthInSamples / 600); // como mucho 600 ventanas repartidas por todo el archivo
    for (juce::int64 at = 0; at + N <= r->lengthInSamples; at += step)
    {
        r->read (&b, 0, N, at, true, true);
        for (int i = 0; i < N; ++i) { float v = 0; for (int c = 0; c < b.getNumChannels(); ++c) v += b.getSample (c, i); x[(size_t) i] = v * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / N)); }
        t.forward (x.data(), re.data(), im.data()); for (size_t k = 0; k <= N / 2; ++k) p[k] += re[k] * re[k] + im[k] * im[k];
    }
    for (int i = 0; i < kGrid; ++i)
    {
        const double hz = r->sampleRate / N; const int a = juce::jlimit (1, N / 2 - 1, (int) (gridHz (i) / 1.04 / hz)), z = juce::jlimit (a + 1, N / 2, (int) std::ceil (gridHz (i) * 1.04 / hz) + 1);
        double s = 0; for (int k = a; k < z; ++k) s += p[(size_t) k]; out[(size_t) i] = (float) (10 * std::log10 (s / (z - a) + 1e-13));
    }
    return true;
}

int MatizProcessor::matchTo (const std::array<float, kGrid>& ref, int bands)
{
    if (input.seconds < 2) return -1;
    int made = 0; for (const auto& f : fitCurve (matchTarget (average (input), ref, 0.3f, 12), bands, 0.6)) if (addBand (mk (f.shape, f.freq, f.gain, f.q)) >= 0) ++made;
    return made;
}

int MatizProcessor::applyProposals (const std::vector<Proposal>& list)
{
    int made = 0;
    for (const auto& p : list)
    {
        auto b = mk (Shape::bell, p.freq, 0, p.q); b.dyn = Dyn::dynamic; b.range = p.range; b.threshold = p.threshold; b.external = true; b.attack = 15; b.release = 180;
        if (const int k = addBand (b); k >= 0) { roomed.set ((size_t) k); ++made; }
    }
    unmaskDone = true; roomReset = false; return made;
}

void MatizProcessor::setMic (int i) { micIndex = juce::isPositiveAndBelow (i, (int) mics::all().size()) ? i : -1; adapter.mic = micIndex < 0 ? MicTraits() : mics::traits (mics::all()[(size_t) micIndex]); }
void MatizProcessor::adapt (bool fromScratch)
{
    adapter.existing.clear(); for (int b = 0; b < kBands; ++b) if (const auto x = readBand (b); x.on) adapter.existing.push_back (x);
    if (fromScratch) adapter.again(); else adapter.ask();
}

int MatizProcessor::applyAdvice (const std::vector<Advice>& list)
{
    int made = 0; for (const auto& a : list) if (const int b = addBand (a.band); b >= 0) { adapted.set ((size_t) b); ++made; }
    adapter.stop(); return made;
}
bool MatizProcessor::isPlaced (const Marks& m, int b) const { return m[(size_t) b] && (getBand (b, fOn) > 0.5f || getBand (b, fGain) != 0 || getBand (b, fRange) != 0); }
bool MatizProcessor::anyPlaced (const Marks& m) const { for (int b = 0; b < kBands; ++b) if (isPlaced (m, b)) return true; return false; }
int MatizProcessor::resetRoom() { const int n = removePlaced (roomed); if (n > 0) { unmaskDone = false; roomReset = true; } return n; } // la propuesta vuelve a estar por aplicar
int MatizProcessor::removePlaced (const Marks& m)
{
    // La marca se queda: si se deshace el Restablecer, las bandas vuelven y se pueden quitar otra vez.
    int gone = 0; for (int b = 0; b < kBands; ++b) if (isPlaced (m, b)) { writeBand (b, Band()); ++gone; }
    return gone;
}

//============================================================================== Complementar
static juce::String pairText (const PairData& d)
{
    juce::StringArray a; for (auto& z : d.zone) { a.add (juce::String ((int) z.lead)); a.add (juce::String (z.hz, 2)); a.add (juce::String (z.have, 3)); } a.add (juce::String (d.amount)); return a.joinIntoString (" ");
}
static PairData pairFromText (const juce::String& t)
{
    const auto a = juce::StringArray::fromTokens (t, " ", ""); PairData d; if (a.size() < 7) return d;
    for (int z = 0; z < 2; ++z) d.zone[(size_t) z] = { (Lead) juce::jlimit (0, 2, a[z * 3].getIntValue()), juce::jlimit (100.0f, 6000.0f, a[z * 3 + 1].getFloatValue()), juce::jlimit (-90.0f, 90.0f, a[z * 3 + 2].getFloatValue()) };
    d.amount = juce::jlimit (0, 2, a[6].getIntValue()); return d;
}
juce::File MatizProcessor::pairFile() { return prefs::folder().getChildFile ("complementar.xml"); }
MatizProcessor* MatizProcessor::pairMate() const { if (mateId.isNotEmpty()) for (auto* o : others (this)) if (o->uid == mateId) return o; return nullptr; }

MatizProcessor* MatizProcessor::findMate() const // la instancia cuya salida es lo que llega por la cadena lateral, solo si no hay duda
{
    if (linked != nullptr && others (this).contains (linked)) return linked; // elegida a mano: es esa
    if (! scBus.load() || side.seconds < 2) return nullptr; const auto s = average (side); MatizProcessor* best = nullptr; double d1 = 99, d2 = 99;
    for (auto* o : others (this)) if (o->post.seconds >= 2) { const double d = pairDistance (average (o->post), s); if (d < d1) { d2 = d1; d1 = d; best = o; } else d2 = juce::jmin (d2, d); }
    return d1 < 2.5 && d2 > d1 + 1 ? best : nullptr;
}
const Spectrum* MatizProcessor::pairSource() const { if (scBus.load() && ! mateChosen) return &side; if (auto* m = pairMate()) return &m->post; return nullptr; }
double MatizProcessor::pairProgress() const { const auto* o = pairSource(); return o == nullptr ? 0 : juce::jmin (1.0, juce::jmin (input.seconds, o->seconds) / 5.0); }

void MatizProcessor::listenPair()
{
    // Si la otra mitad ya se recogió, lo que llegue por la cadena lateral la lleva puesta: se descuenta al medir
    if (pairMate() == nullptr && canResetPair() && pair.valid() && ! pairPending()) { pairAssumed.clear(); for (int z = 0; z < 2; ++z) pairAssumed.push_back (pairBand (pair, z, true)); }
    const int amount = pair.amount; if (pairOffered) pairFile().deleteFile(); pairOffered = pairTouched = false; pair = {}; pair.amount = amount; frozen = false;
    for (auto* s : { &input, &side }) { s->power.fill (0); s->seconds = 0; } if (scBus.load() && ! mateChosen) mateId.clear(); // puede que ahora llegue otra pista
    else if (auto* m = pairMate()) { m->post.power.fill (0); m->post.seconds = 0; }
}

void MatizProcessor::setPairMate (MatizProcessor* m) { mateChosen = m != nullptr; mateId = m != nullptr ? m->uid : juce::String(); pairAssumed.clear(); }

MatizProcessor::PairState MatizProcessor::updatePair()
{
    if (pair.valid()) return PairState::ready;
    const auto* o = pairSource(); if (o == nullptr || (o->seconds <= 0 && input.seconds >= 3)) return PairState::waiting;
    if (scBus.load() && ! mateChosen && ! unmaskDone && unmasker.getState() == Unmasker::State::copy) return PairState::copy;
    if (pairProgress() < 1) return PairState::listening;
    const auto raw = average (input); auto mine = raw, his = average (*o); if (pairDistance (raw, his) < 0.35) return PairState::copy;
    if (pairMate() == nullptr) if (auto* m = findMate()) mateId = m->uid;
    // Cuenta la EQ fija que ya hay, menos lo que puso Complementar, que se vuelve a calcular entero
    const auto add = [] (std::array<float, kGrid>& c, const Band& b, float k) { if (b.on && b.place == Place::stereo) for (int i = 0; i < kGrid; ++i) c[(size_t) i] += k * (float) Engine::bandDb (b, gridHz (i)); };
    for (int b = 0; b < kBands; ++b) if (! isPlaced (paired, b)) add (mine, readBand (b), 1);
    if (auto* m = pairMate()) { for (int b = 0; b < kBands; ++b) if (m->isPlaced (m->paired, b)) add (his, m->readBand (b), -1); } else for (auto& b : pairAssumed) add (his, b, -1);
    measurePair (pair, mine, his, ! pairTouched); return PairState::ready;
}

void MatizProcessor::placePair()
{
    // Se escribe encima de lo que ya hubiera puesto, para que al cambiar la cantidad la curva no dé saltos
    std::vector<int> had; for (int b = 0; b < kBands; ++b) if (isPlaced (paired, b)) had.push_back (b);
    size_t used = 0; for (int z = 0; z < 2; ++z) if (const auto b = pairBand (pair, z); b.on) { if (used < had.size()) writeBand (had[used++], b); else if (const int k = addBand (b); k >= 0) paired.set ((size_t) k); }
    for (; used < had.size(); ++used) writeBand (had[used], Band());
}
void MatizProcessor::receivePair (const PairData& d, const MatizProcessor& from) { pair = d; pairOffered = false; pairTouched = true; mateId = from.uid; placePair(); }

int MatizProcessor::applyPair()
{
    if (! pair.valid()) return 0; placePair();
    if (pairOffered) { pairOffered = false; pairFile().deleteFile(); } // la otra pista ya tiene su mitad
    else if (auto* m = pairMate()) m->receivePair (pair.mirrored(), *this);
    else
    {
        juce::XmlElement x ("Complementar"); x.setAttribute ("id", uid); x.setAttribute ("name", displayName()); x.setAttribute ("time", juce::String (juce::Time::currentTimeMillis())); x.setAttribute ("pair", pairText (pair.mirrored()));
        if (prefs::folder().createDirectory().wasOk()) x.writeTo (pairFile());
    }
    int n = 0; for (int b = 0; b < kBands; ++b) n += isPlaced (paired, b); return n;
}

bool MatizProcessor::pairPending() const { const auto x = juce::parseXML (pairFile()); return x != nullptr && x->getStringAttribute ("id") == uid; }
bool MatizProcessor::checkPairOffer (bool take)
{
    const auto x = juce::parseXML (pairFile()); if (x == nullptr || ! x->hasTagName ("Complementar") || x->getStringAttribute ("id") == uid) return false;
    const auto age = juce::Time::currentTimeMillis() - x->getStringAttribute ("time").getLargeIntValue(); const auto d = pairFromText (x->getStringAttribute ("pair")); if (! d.valid() || age < 0 || age > 30 * 60 * 1000) return false;
    if (take) { pair = d; pairOffered = pairTouched = true; pairFrom = x->getStringAttribute ("name"); mateId = x->getStringAttribute ("id"); }
    return true;
}
int MatizProcessor::resetPair()
{
    int n = removePlaced (paired); if (auto* m = pairMate(); m != nullptr && m->mateId == uid) n += m->removePlaced (m->paired); if (pairPending()) pairFile().deleteFile(); return n;
}

int MatizProcessor::fitThresholds()
{
    int done = 0;
    for (int b = 0; b < kBands; ++b)
    {
        const auto x = readBand (b); if (! x.isDynamic() || x.dyn != Dyn::dynamic || ! x.relative || x.below || x.external || x.freeSc || x.range > 0 || x.react != React::all) continue;
        float t = 0; if (! adapter.threshold (x, t)) return -1;
        setBand (b, fThresh, t); ++done;
    }
    return done;
}

//============================================================================== Guardar con el proyecto
void MatizProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = state.copyState().createXml())
    {
        xml->setAttribute ("slot", slot); xml->setAttribute ("viewW", viewW); xml->setAttribute ("viewH", viewH); xml->setAttribute ("viewSet", viewSet); xml->setAttribute ("kind", unmasker.own != nullptr ? unmasker.own->code : ""); xml->setAttribute ("star", unmasker.star != nullptr ? unmasker.star->code : ""); xml->setAttribute ("adapted", juce::String (adapted.to_string())); xml->setAttribute ("otherAdapted", juce::String (otherAdapted.to_string())); if (micIndex >= 0) { const auto& m = mics::all()[(size_t) micIndex]; xml->setAttribute ("micType", juce::String::fromUTF8 (m.type)); xml->setAttribute ("micPattern", juce::String::fromUTF8 (m.pattern)); }
        xml->setAttribute ("roomed", juce::String (roomed.to_string())); xml->setAttribute ("otherRoomed", juce::String (otherRoomed.to_string())); xml->setAttribute ("unmaskDone", unmaskDone); xml->setAttribute ("link", linkName);
        xml->setAttribute ("paired", juce::String (paired.to_string())); xml->setAttribute ("otherPaired", juce::String (otherPaired.to_string())); xml->setAttribute ("pairId", uid); if (mateId.isNotEmpty()) xml->setAttribute ("pairMate", mateId); if (pair.valid() && ! pairOffered) xml->setAttribute ("pair", pairText (pair) + (pairTouched ? " 1" : " 0"));
        auto* o = xml->createNewChildElement ("OtroAB"); for (size_t i = 0; i < soundParams.size(); ++i) o->setAttribute (soundParams[i]->paramID, (double) otherSlot[i]);
        auto* v = xml->createNewChildElement ("Vista"); viewOptions.copyToXmlAttributes (*v);
        copyXmlToBinary (*xml, dest);
    }
}

void MatizProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return;
    slot = juce::jlimit (0, 1, xml->getIntAttribute ("slot")); viewW = xml->getIntAttribute ("viewW"); viewH = xml->getIntAttribute ("viewH"); viewSet = xml->getBoolAttribute ("viewSet", viewW > 0 && viewW != 1240);  // hasta la 1.1, 1240 era el tamaño de fábrica: esos proyectos se abren con el nuevo
    const auto bits = [&] (const char* k) { const auto s = xml->getStringAttribute (k); return s.length() == kBands && s.containsOnly ("01") ? std::bitset<kBands> (s.toStdString()) : std::bitset<kBands>(); }; adapted = bits ("adapted"); setKind (false, findInstrument (xml->getStringAttribute ("kind").toRawUTF8())); setKind (true, findInstrument (xml->getStringAttribute ("star").toRawUTF8())); otherAdapted = bits ("otherAdapted"); roomed = bits ("roomed"); otherRoomed = bits ("otherRoomed"); roomReset = false; paired = bits ("paired"); otherPaired = bits ("otherPaired"); mateId = xml->getStringAttribute ("pairMate"); pairOffered = false; pair = pairFromText (xml->getStringAttribute ("pair")); pairTouched = xml->getStringAttribute ("pair").endsWith (" 1");
    { const auto id = xml->getStringAttribute ("pairId"); bool used = id.isEmpty(); for (auto* o : others (this)) used |= o->uid == id; if (! used) uid = id; } // una pista duplicada no comparte identidad
    setMic (mics::find (xml->getStringAttribute ("micType").toStdString(), xml->getStringAttribute ("micPattern").toStdString()));
    unmaskDone = xml->getBoolAttribute ("unmaskDone"); linkName = xml->getStringAttribute ("link"); listenTo (nullptr);
    if (auto* o = xml->getChildByName ("OtroAB")) { for (size_t i = 0; i < soundParams.size(); ++i) otherSlot[i] = (float) o->getDoubleAttribute (soundParams[i]->paramID, otherSlot[i]); xml->removeChildElement (o, true); }
    if (auto* v = xml->getChildByName ("Vista")) { viewOptions.setFromXmlAttributes (*v); xml->removeChildElement (v, true); }
    for (auto* a : { "slot", "viewW", "viewH", "viewSet", "kind", "star", "adapted", "otherAdapted", "micType", "micPattern", "roomed", "otherRoomed", "unmaskDone", "paired", "otherPaired", "pairId", "pairMate", "pair", "link" }) xml->removeAttribute (a);
    state.replaceState (juce::ValueTree::fromXml (*xml));
    updateLatency(); history = { snapshot() }; historyPos = 0; edited = false;
}

juce::AudioProcessorEditor* MatizProcessor::createEditor() { return new MatizEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MatizProcessor(); }
