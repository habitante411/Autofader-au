#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const char* const rawIds[19] = { ParamIDs::amount, ParamIDs::sensitivity, ParamIDs::detail, ParamIDs::attack, ParamIDs::release,
                                     ParamIDs::maxCut, ParamIDs::maxTilt, ParamIDs::sibilance, ParamIDs::lowHz, ParamIDs::highHz,
                                     ParamIDs::character, ParamIDs::mode, ParamIDs::stereo, ParamIDs::link, ParamIDs::delta,
                                     ParamIDs::bypass, ParamIDs::mix, ParamIDs::output, ParamIDs::sidechain };
    enum RawIndex { rAmount, rSens, rDetail, rAttack, rRelease, rMaxCut, rMaxTilt, rSib, rLow, rHigh,
                    rCharacter, rMode, rStereo, rLink, rDelta, rBypass, rMix, rOut, rSide };
    const char* const nodeKeys[4] = { "On", "Hz", "Db", "Oct" };

    juce::String utf8 (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }

    // Lo que no forma parte de un sonido: no se guarda en presets ni cambia con A/B.
    bool isSoundParam (const juce::String& id)
    {
        return id != ParamIDs::bypass && id != ParamIDs::delta && id != ParamIDs::mode;
    }
}

TersoProcessor::TersoProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      state (*this, nullptr, "Terso", createLayout())
{
    for (int i = 0; i < 19; ++i) raw.p[i] = state.getRawParameterValue (rawIds[i]);
    for (int n = 0; n < terso::kNodes; ++n)
        for (int k = 0; k < 4; ++k) raw.node[n][k] = state.getRawParameterValue (ParamIDs::node (n, nodeKeys[k]));
    otherSlot = snapshot();
    startTimerHz (20);
}

juce::AudioProcessorValueTreeState::ParameterLayout TersoProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    const auto add = [&layout] (const String& id, const char* name, NormalisableRange<float> range, float def, const char* unit, int decimals = 0)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, utf8 (name), range, def,
            AudioParameterFloatAttributes().withLabel (unit).withStringFromValueFunction ([decimals] (float v, int) { return String (v, decimals); })));
    };
    const auto skewed = [] (float lo, float hi, float mid, float step) { NormalisableRange<float> r (lo, hi, step); r.setSkewForCentre (mid); return r; };

    add (ParamIDs::amount,      "Cantidad",       { 0, 100, 0.1f }, 30, "%");
    add (ParamIDs::sensitivity, "Sensibilidad",   { 0, 100, 0.1f }, 60, "%");
    add (ParamIDs::detail,      "Detalle",        { 0, 100, 0.1f }, 50, "%");
    add (ParamIDs::attack,      "Ataque",         skewed (1, 100, 15, 0.1f), 15, "ms", 1);
    add (ParamIDs::release,     "Recuperación",   skewed (20, 1000, 150, 1), 150, "ms");
    add (ParamIDs::maxCut,      "Tope",           { 0, 30, 0.1f }, 9, "dB", 1);
    add (ParamIDs::maxTilt,     "Inclinación del tope", { -100, 100, 1 }, 0, "%");
    add (ParamIDs::sibilance,   "Eses",           { 0, 100, 0.1f }, 0, "%");
    add (ParamIDs::lowHz,       "Zona desde",     skewed (40, 8000, 500, 1), 100, "Hz");
    add (ParamIDs::highHz,      "Zona hasta",     skewed (200, 20000, 5000, 1), 18000, "Hz");
    add (ParamIDs::link,        "Enlace estéreo", { 0, 100, 1 }, 100, "%");
    add (ParamIDs::mix,         "Mezcla",         { 0, 100, 0.1f }, 100, "%");
    add (ParamIDs::output,      "Salida",         { -12, 12, 0.01f }, 0, "dB", 1);

    const auto choice = [&layout] (const char* id, const char* name, StringArray items, bool automatable)
    {
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, utf8 (name), items, 0,
                                                            AudioParameterChoiceAttributes().withAutomatable (automatable)));
    };
    choice (ParamIDs::character, "Carácter", { "Natural", "Firme" }, true);
    choice (ParamIDs::mode,      "Modo",     { "Estudio", "Directo" }, false);
    choice (ParamIDs::stereo,    "Estéreo",  { "I/D", "M/S" }, false);
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::sidechain, 1 }, "Cadena lateral", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::delta, 1 }, "Escuchar lo que quita", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::bypass, 1 }, "Bypass", false));

    const float defHz[terso::kNodes] = { 300, 1000, 3000, 7000 };
    for (int n = 0; n < terso::kNodes; ++n)
    {
        const auto name = [n] (const char* w) { return "Nodo " + String (n + 1) + " " + w; };
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::node (n, "On"), 1 }, name ("activo"), false));
        add (ParamIDs::node (n, "Hz"),  name ("frecuencia").toRawUTF8(), skewed (40, 20000, 1000, 1), defHz[n], "Hz");
        add (ParamIDs::node (n, "Db"),  name ("peso").toRawUTF8(), { -12, 12, 0.1f }, 0, "dB", 1);
        add (ParamIDs::node (n, "Oct"), name ("ancho").toRawUTF8(), { 0.2f, 4, 0.01f }, 1, "oct", 2);
    }
    return layout;
}

//==============================================================================
const std::vector<FactoryPreset>& TersoProcessor::factoryPresets()
{
    static const std::vector<FactoryPreset> p {
        //                                  cant sens det  atq  rec  tope eses  desde hasta  firme sc     nodo
        { "Punto de partida",                30, 60, 50, 15, 150,  9,  0, 100, 18000, false, false, 0, 0, 1 },
        { "Voz natural",                     28, 60, 50, 15, 150,  8, 15, 140, 18000, false, false, 0, 0, 1 },
        { "Voz brillante de condensador",    35, 60, 50, 12, 150,  8, 30, 500, 18000, false, false, 5000, 3, 1.5f },
        { "Voz dura en 2-5 kHz",             40, 62, 45, 10, 130,  9,  0, 300, 16000, false, false, 3000, 5, 1.3f },
        { "Voz nasal",                       38, 66, 45, 18, 200,  8,  0, 300, 12000, false, false, 1100, 6, 1.2f },
        { "Sala pequeña / sonido acajonado", 40, 66, 55, 20, 260, 10,  0, 120, 6000,  false, false, 350, 6, 1.6f },
        { "Gritos y notas fuertes",          35, 58, 40,  8, 120,  9, 20, 200, 16000, true,  false, 0, 0, 1 },
        { "Solo eses",                        0, 60, 50,  5, 80,  12, 55, 100, 18000, false, false, 0, 0, 1 },
        { "Coros y dobles",                  48, 68, 40, 12, 180, 12, 40, 200, 18000, false, false, 0, 0, 1 },
        { "Guitarra acústica",               35, 60, 60, 25, 220,  9,  0, 100, 14000, false, false, 0, 0, 1 },
        { "Guitarra eléctrica distorsionada", 45, 64, 45, 10, 140, 10, 0, 200, 12000, false, false, 3500, 4, 1.5f },
        { "Piano y teclados",                22, 50, 55, 30, 280,  6,  0, 150, 12000, false, false, 0, 0, 1 },
        { "Cuerda y metales",                32, 58, 45, 20, 200,  8,  0, 400, 14000, false, false, 3000, 3, 2 },
        { "Batería: ambiente y buses",       35, 58, 55, 30, 160,  8,  0, 200, 16000, false, false, 0, 0, 1 },
        { "Platos y hi-hat",                 40, 62, 80, 30, 180, 10,  0, 1000, 20000, false, false, 0, 0, 1 },
        { "Mezcla completa (muy suave)",     16, 55, 35, 30, 300,  4,  0, 150, 18000, false, false, 0, 0, 1 },
        { "Hueco para la voz (cadena lateral)", 45, 85, 10, 15, 180, 6, 0, 250, 8000, false, true, 0, 0, 1 },
        // Por micrófono. TLM 102: ajustados con tomas reales. SM58 y SM57: a partir de lo que
        // publica Shure (realce de presencia y efecto de proximidad); son puntos de partida.
        { "TLM 102 · Voz",                   32, 60, 55, 12, 160,  6, 30, 250, 16000, false, false, 11000, -6, 1.2f },
        { "TLM 102 · Voz íntima, muy cerca", 30, 62, 50, 18, 200,  6, 40, 120, 16000, false, false, 230, 4, 1.4f, 11000, -6, 1.2f },
        { "TLM 102 · Guitarra acústica",     32, 60, 60, 25, 220,  7,  0, 100, 14000, false, false, 200, 3, 1.2f, 11000, -6, 1.2f },
        { "SM58 · Voz",                      27, 60, 48, 12, 150,  6, 20, 150, 13000, false, false, 4000, 3, 1.8f, 250, 2, 1.2f },
        { "SM57 · Voz",                      26, 60, 50, 12, 150,  6, 25, 130, 13000, false, false, 4800, 4, 1.2f, 220, 3, 1.4f },
        { "SM57 · Ampli de guitarra",        38, 62, 55, 18, 150,  8,  0, 250, 9000,  false, false, 4200, 4, 1.4f },
        { "SM57 · Caja (anillo)",            40, 62, 65, 30, 110, 10,  0, 250, 6000,  false, false, 700, 4, 2.0f },
        { "Voz hablada / pódcast",           28, 60, 45, 15, 180,  6, 35, 120, 15000, false, false, 300, 2, 1.4f },
    };
    return p;
}

const juce::String TersoProcessor::getProgramName (int i)
{
    return juce::isPositiveAndBelow (i, getNumPrograms()) ? utf8 (factoryPresets()[(size_t) i].name) : juce::String();
}

void TersoProcessor::setParam (const juce::String& id, float value)
{
    if (auto* p = state.getParameter (id))
    {
        const float v = p->convertTo0to1 (value);
        if (std::abs (v - p->getValue()) < 1.0e-6f) return;
        p->beginChangeGesture(); p->setValueNotifyingHost (v); p->endChangeGesture();
    }
}

void TersoProcessor::setCurrentProgram (int i)
{
    if (! juce::isPositiveAndBelow (i, getNumPrograms())) return;
    currentProgram = i;
    const auto& f = factoryPresets()[(size_t) i];
    const std::pair<const char*, float> values[] = {
        { ParamIDs::amount, f.amount }, { ParamIDs::sensitivity, f.sensitivity }, { ParamIDs::detail, f.detail },
        { ParamIDs::attack, f.attack }, { ParamIDs::release, f.release }, { ParamIDs::maxCut, f.maxCut }, { ParamIDs::maxTilt, 0 },
        { ParamIDs::sibilance, f.sibilance }, { ParamIDs::lowHz, f.lowHz }, { ParamIDs::highHz, f.highHz },
        { ParamIDs::character, f.firm ? 1.0f : 0.0f }, { ParamIDs::sidechain, f.sidechain ? 1.0f : 0.0f },
        { ParamIDs::stereo, 0 }, { ParamIDs::link, 100 }, { ParamIDs::mix, 100 }, { ParamIDs::output, 0 } };
    for (const auto& [id, v] : values) setParam (id, v);
    for (int n = 0; n < terso::kNodes; ++n) setParam (ParamIDs::node (n, "On"), 0);
    if (f.nodeDb != 0)
    {
        setParam (ParamIDs::node (0, "Hz"), f.nodeHz); setParam (ParamIDs::node (0, "Db"), f.nodeDb);
        setParam (ParamIDs::node (0, "Oct"), f.nodeOct); setParam (ParamIDs::node (0, "On"), 1);
    }
    if (f.node2Db != 0)
    {
        setParam (ParamIDs::node (1, "Hz"), f.node2Hz); setParam (ParamIDs::node (1, "Db"), f.node2Db);
        setParam (ParamIDs::node (1, "Oct"), f.node2Oct); setParam (ParamIDs::node (1, "On"), 1);
    }
    ++presetVersion;
}

//==============================================================================
std::map<juce::String, float> TersoProcessor::snapshot() const
{
    std::map<juce::String, float> m;
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && isSoundParam (r->paramID))
            m[r->paramID] = r->convertFrom0to1 (r->getValue());
    return m;
}

void TersoProcessor::applySnapshot (const std::map<juce::String, float>& m) { for (const auto& [id, v] : m) setParam (id, v); }

void TersoProcessor::switchSlot()
{
    auto now = snapshot(); applySnapshot (otherSlot); otherSlot = std::move (now); slot = 1 - slot;
}

void TersoProcessor::copyToOtherSlot() { otherSlot = snapshot(); }

juce::File TersoProcessor::getUserPresetFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Terso").getChildFile ("Presets");
}

juce::Array<juce::File> TersoProcessor::getUserPresets()
{
    auto f = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.xml"); f.sort(); return f;
}

bool TersoProcessor::saveUserPreset (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    juce::XmlElement xml ("TersoPreset");
    for (const auto& [id, v] : snapshot()) xml.setAttribute (id, (double) v);
    const auto folder = getUserPresetFolder();
    return folder.createDirectory().wasOk() && xml.writeTo (folder.getChildFile (clean + ".xml"));
}

bool TersoProcessor::loadUserPreset (const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName ("TersoPreset")) return false;
    for (const auto& [id, v] : snapshot()) if (xml->hasAttribute (id)) setParam (id, (float) xml->getDoubleAttribute (id));
    return true;
}

//==============================================================================
bool TersoProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    if (l.getMainInputChannelSet() != out) return false;
    if (l.inputBuses.size() > 1)
    {
        const auto& sc = l.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void TersoProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    prepared.store (true);
    updateLatency();
}

void TersoProcessor::updateLatency()
{
    if (! prepared.load()) return;
    const bool live = raw.p[rMode]->load() > 0.5f;
    liveActive.store (live);
    if (const int l = engine.getLatency (live); l != getLatencySamples()) setLatencySamples (l);
}

terso::Settings TersoProcessor::currentSettings() const
{
    const auto v = [this] (RawIndex i) { return raw.p[i]->load (std::memory_order_relaxed); };
    terso::Settings s;
    s.amount = v (rAmount); s.sensitivity = v (rSens); s.detail = v (rDetail); s.attackMs = v (rAttack); s.releaseMs = v (rRelease);
    s.maxCutDb = v (rMaxCut); s.maxCutTilt = v (rMaxTilt); s.sibilance = v (rSib);
    s.lowHz = v (rLow); s.highHz = std::max (v (rHigh), s.lowHz * 1.1f);
    s.firm = v (rCharacter) > 0.5f; s.midSide = v (rStereo) > 0.5f; s.link = v (rLink);
    s.delta = v (rDelta) > 0.5f; s.bypass = v (rBypass) > 0.5f; s.mix = v (rMix); s.outDb = v (rOut); s.sidechain = v (rSide) > 0.5f;
    for (int n = 0; n < terso::kNodes; ++n)
        s.nodes[(size_t) n] = { raw.node[n][0]->load() > 0.5f, raw.node[n][1]->load(), raw.node[n][2]->load(), raw.node[n][3]->load() };
    s.live = liveActive.load();
    s.soloNode = soloNode.load();
    return s;
}

void TersoProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    engine.setSettings (currentSettings());
    auto mainBuf = getBusBuffer (buffer, true, 0);
    const float* sc[2] = {}; int scCh = 0;
    if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled())
    {
        auto b = getBusBuffer (buffer, true, 1);
        scCh = juce::jmin (2, b.getNumChannels());
        for (int i = 0; i < scCh; ++i) sc[i] = b.getReadPointer (i);
    }
    engine.process (mainBuf.getArrayOfWritePointers(), mainBuf.getNumChannels(), mainBuf.getNumSamples(), scCh > 0 ? sc : nullptr, scCh);
}

//==============================================================================
void TersoProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = state.copyState().createXml())
    {
        xml->setAttribute ("slot", slot);
        auto* o = xml->createNewChildElement ("OtroAB");
        for (const auto& [id, v] : otherSlot) o->setAttribute (id, (double) v);
        copyXmlToBinary (*xml, dest);
    }
}

void TersoProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return;
    slot = juce::jlimit (0, 1, xml->getIntAttribute ("slot"));
    xml->removeAttribute ("slot");
    if (auto* o = xml->getChildByName ("OtroAB"))
    {
        for (auto& [id, v] : otherSlot) v = (float) o->getDoubleAttribute (id, v);
        xml->removeChildElement (o, true);
    }
    state.replaceState (juce::ValueTree::fromXml (*xml));
    updateLatency();
}

juce::AudioProcessorEditor* TersoProcessor::createEditor() { return new TersoEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TersoProcessor(); }
