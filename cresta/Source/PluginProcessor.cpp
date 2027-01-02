#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace cresta;

CrestaProcessor::CrestaProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Cresta", layout())
{
    threshold = state.getRawParameterValue (ids::threshold); amount = state.getRawParameterValue (ids::amount); region = state.getRawParameterValue (ids::region);
    fade = state.getRawParameterValue (ids::fade); output = state.getRawParameterValue (ids::output); listen = state.getRawParameterValue (ids::listen); bypass = state.getRawParameterValue (ids::bypass);
    startTimerHz (20);
}

juce::AudioProcessorValueTreeState::ParameterLayout CrestaProcessor::layout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    const auto add = [&] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* unit, int decimals, bool automatable)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, es (name), range, def, AudioParameterFloatAttributes().withLabel (unit).withAutomatable (automatable)
            .withStringFromValueFunction ([decimals] (float v, int) { return number (v, decimals); }).withValueFromStringFunction ([] (const String& t) { return parseNumber (t); })));
    };
    // Umbral y Región cambian el análisis, no el sonido al vuelo: no son automatizables.
    add (ids::threshold, "Umbral",    { -48.0f, 0.0f, 0.1f }, -12.0f, "dB", 1, false);
    add (ids::amount,    "Cantidad",  { 0.0f, 150.0f, 1.0f }, 100.0f, "%", 0, true);
    add (ids::region,    "Región",    { -150.0f, 150.0f, 1.0f }, 0.0f, "ms", 0, false);
    add (ids::fade,      "Suavizado", { 5.0f, 80.0f, 1.0f }, 20.0f, "ms", 0, true);
    add (ids::output,    "Salida",    { -12.0f, 12.0f, 0.1f }, 0.0f, "dB", 1, true);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::listen, 1 }, "Escuchar", StringArray { "Resultado", "Solo lo que quita" }, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { ids::bypass, 1 }, "Bypass", false));
    return l;
}

bool CrestaProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) && l.getMainInputChannelSet() == out;
}

void CrestaProcessor::prepareToPlay (double sr, int)
{
    engine.prepare (sr, juce::jmax (1, getTotalNumOutputChannels()));
    setLatencySamples (engine.getLatencySamples());
}

void CrestaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    std::int64_t position = -1;
    if (auto* head = getPlayHead())
        if (const auto p = head->getPosition(); p.hasValue() && p->getIsPlaying())
            position = (std::int64_t) p->getTimeInSamples().orFallback (-1);
    EngineSettings s;
    s.amount = amount->load() * 0.01f; s.fadeMs = fade->load(); s.outputDb = output->load(); s.listenRemoved = listen->load() > 0.5f; s.bypassed = bypass->load() > 0.5f;
    engine.process (buffer.getArrayOfWritePointers(), juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels()), buffer.getNumSamples(), position, s);
    playing.store (position >= 0);
    lastBlock.store (juce::Time::getMillisecondCounter());
}

//============================================================================== Análisis
void CrestaProcessor::startAnalysis() { silentAnalysis = false; problem.clear(); engine.startCapture(); sendChangeMessage(); }
void CrestaProcessor::cancelAnalysis() { engine.cancelCapture(); sendChangeMessage(); }

static juce::String pack (const Envelope& e)
{
    juce::MemoryOutputStream raw;
    { juce::GZIPCompressorOutputStream z (raw, 6); z.write (e.pos.data(), e.pos.size()); z.write (e.neg.data(), e.neg.size()); }
    return juce::Base64::toBase64 (raw.getData(), raw.getDataSize());
}

void CrestaProcessor::finishAnalysis()
{
    auto fresh = engine.finishCapture();
    const auto check = analyse (fresh, { true, 0, 0 }, {});
    if (! check.valid) { silentAnalysis = true; sendChangeMessage(); return; }
    adopt (std::move (fresh), true);
}

void CrestaProcessor::adopt (Envelope&& fresh, bool isPlaced)
{
    {
        const juce::ScopedLock l (dataLock);
        if (placed != isPlaced) edits.clear();   // otro origen de tiempos
        // Se conservan las decisiones cuyo pico sigue igual en la toma nueva.
        const auto around = [] (const Envelope& e, std::int64_t ms) { int m = 0; for (auto t = ms - 20; t <= ms + 20; ++t) m = std::max (m, (int) e.at (t)); return m; };
        edits.erase (std::remove_if (edits.begin(), edits.end(), [&] (const Edit& d) { return std::abs (around (envelope, d.ms) - around (fresh, d.ms)) > 4; }), edits.end());
        history.clear();
        envelope = std::move (fresh);
        packed = pack (envelope);
        placed = isPlaced;
    }
    rebuild (true);
    changed();
}

bool CrestaProcessor::canOpen (const juce::String& path)
{
    static const juce::StringArray types { ".wav", ".aif", ".aiff", ".aifc", ".caf", ".m4a", ".mp3", ".flac", ".w64", ".bwf" };
    for (auto& t : types) if (path.endsWithIgnoreCase (t)) return true;
    return false;
}

bool CrestaProcessor::openFile (const juce::File& file)
{
    if (isAnalysing()) engine.cancelCapture();
    silentAnalysis = false; problem.clear();
    const auto fail = [this] (const char* why) { problem = es (why); sendChangeMessage(); return false; };
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->numChannels < 1) return fail ("No puedo leer ese archivo");
    const double rate = reader->sampleRate; const auto total = (std::int64_t) reader->lengthInSamples;
    const auto ms = (std::int64_t) ((double) total / rate * 1000.0);
    if (ms < 200) return fail ("El audio es demasiado corto");
    if (ms > PeakEngine::captureLimitMs) return fail ("El audio pasa de 90 minutos");

    Envelope e; e.pos.assign ((size_t) ms + 1, 0); e.neg.assign ((size_t) ms + 1, 0);
    const int chs = juce::jmin (2, (int) reader->numChannels), block = 65536; juce::AudioBuffer<float> b (chs, block);
    std::int64_t slot = 0; float hi = 0, lo = 0;
    const auto store = [&] { if (slot < (std::int64_t) e.pos.size()) { e.pos[(size_t) slot] = quantise (hi); e.neg[(size_t) slot] = quantise (-lo); } hi = lo = 0; };
    auto slotEnd = (std::int64_t) std::ceil (rate / 1000.0);
    for (std::int64_t at = 0; at < total; at += block)
    {
        const int n = (int) std::min<std::int64_t> (block, total - at);
        if (! reader->read (&b, 0, n, at, true, chs > 1)) return fail ("No puedo leer ese archivo");
        for (int i = 0; i < n; ++i)
        {
            if (at + i >= slotEnd) { store(); ++slot; slotEnd = (std::int64_t) std::ceil ((double) (slot + 1) * rate / 1000.0); }
            for (int c = 0; c < chs; ++c) { const float v = b.getReadPointer (c)[i]; hi = juce::jmax (hi, v); lo = juce::jmin (lo, v); }
        }
    }
    store(); e.combine();
    if (! analyse (e, { true, 0, 0 }, {}).valid) return fail ("En ese archivo no hay sonido");
    { const juce::ScopedLock l (dataLock); edits.clear(); }
    adopt (std::move (e), false);
    return true;
}

void CrestaProcessor::place()
{
    // Sin sitio todavía, o la región se ha movido en Logic. Nunca durante un bounce.
    if (envelope.empty() || isAnalysing() || isNonRealtime() || ! playing.load() || (placed && ! audioChanged())) return;
    const auto live = engine.recent (12000); const auto found = align (envelope, live);
    if (! found.found) return;
    const auto shift = found.startMs - envelope.startMs; int louder = (int) std::lround (found.gainDb / stepDb); if (std::abs (louder) < 3) louder = 0;
    if (placed && shift == 0 && louder == 0) return;
    {
        const juce::ScopedLock l (dataLock);
        envelope.startMs = found.startMs;
        if (louder != 0)   // la pista suena más alta o más baja que el archivo (ganancia de región)
        {
            for (auto* q : { &envelope.pos, &envelope.neg }) for (auto& v : *q) if (v > 0) v = (std::uint8_t) juce::jlimit (0, 255, (int) v + louder);
            envelope.combine(); packed = pack (envelope);
        }
        const auto move = [shift] (std::vector<Edit>& list) { for (auto& d : list) { d.ms += shift; if (d.end > d.start) { d.start += shift; d.end += shift; } } };
        move (edits); for (auto& h : history) move (h);
        placed = true;
    }
    if (louder != 0) { auto* p = state.getParameter (ids::threshold); p->setValueNotifyingHost (p->convertTo0to1 (threshold->load() + (float) louder * stepDb)); }
    rebuild (false); changed();
}

void CrestaProcessor::rebuild (bool autoThreshold)
{
    AnalysisSettings s { autoThreshold, threshold->load(), region->load() };
    auto a = analyse (envelope, s, edits);
    if (autoThreshold && a.valid)
    {
        auto* p = state.getParameter (ids::threshold);
        p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (a.recommendedThresholdDb)); p->endChangeGesture();
    }
    usedThreshold = threshold->load(); usedRegion = s.regionMs;
    auto plan = std::make_unique<Plan>();
    plan->env.startMs = envelope.startMs; plan->env.q = envelope.q; plan->peaks = a.peaks; plan->referenceDb = a.referenceDb; plan->placed = placed;
    { const juce::ScopedLock l (dataLock); analysis = std::move (a); }
    engine.publish (std::move (plan));
    sendChangeMessage();
}

void CrestaProcessor::update()
{
    if (! envelope.empty() && (usedThreshold != threshold->load() || usedRegion != region->load())) rebuild (false);
}

void CrestaProcessor::tick()
{
    engine.collect();
    update();
    if (++ticks % 8 == 0) place();
    // La toma ha terminado: el transporte se ha parado (Logic puede dejar de llamar al plugin).
    const bool idle = juce::Time::getMillisecondCounter() - lastBlock.load() > 700;
    if (isAnalysing() && hasHeard() && (! playing.load() || idle)) finishAnalysis();
}

void CrestaProcessor::changed() { updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }

//============================================================================== Decisiones
const Peak* CrestaProcessor::find (std::int64_t top) const { for (auto& k : analysis.peaks) if (k.top == top) return &k; return nullptr; }

Edit& CrestaProcessor::editFor (const Peak& k)
{
    for (auto& d : edits) if (d.added == k.added && ! d.removed && (k.added ? d.start == k.start || d.end == k.end || d.ms == k.top : d.ms >= k.start && d.ms <= k.end)) return d;
    Edit d; d.ms = k.top; edits.push_back (d); return edits.back();
}

void CrestaProcessor::checkpoint() { history.push_back (edits); if (history.size() > 100) history.erase (history.begin()); }
void CrestaProcessor::undo()
{
    if (history.empty()) return;
    { const juce::ScopedLock l (dataLock); edits = history.back(); history.pop_back(); }
    rebuild (false); changed();
}
void CrestaProcessor::setReduction (const std::vector<std::int64_t>& tops, float db)
{
    { const juce::ScopedLock l (dataLock); for (auto t : tops) if (auto* k = find (t)) editFor (*k).reductionDb = db < 0 ? -1.0f : juce::jmin (db, maxReductionDb); }
    rebuild (false); changed();
}
void CrestaProcessor::setActive (const std::vector<std::int64_t>& tops, bool on)
{
    { const juce::ScopedLock l (dataLock); for (auto t : tops) if (auto* k = find (t)) editFor (*k).active = on; }
    rebuild (false); changed();
}
void CrestaProcessor::setEdges (std::int64_t top, std::int64_t start, std::int64_t end)
{
    {
        const juce::ScopedLock l (dataLock);
        if (auto* k = find (top)) { auto& d = editFor (*k); d.start = juce::jmin (start, top); d.end = juce::jmax (end, top + 1); d.ms = top; }
    }
    rebuild (false); changed();
}
void CrestaProcessor::remove (const std::vector<std::int64_t>& tops)
{
    {
        const juce::ScopedLock l (dataLock);
        for (auto t : tops)
            if (auto* k = find (t))
            {
                auto& d = editFor (*k);
                if (d.added) edits.erase (edits.begin() + (&d - edits.data())); else d.removed = true;
            }
    }
    rebuild (false); changed();
}
std::int64_t CrestaProcessor::add (std::int64_t start, std::int64_t end)
{
    start = juce::jlimit (envelope.startMs, envelope.endMs() - 1, start); end = juce::jlimit (envelope.startMs, envelope.endMs() - 1, end);
    if (envelope.empty() || end - start < 10) return -1;
    Edit d; d.added = true; d.start = start; d.end = end; d.ms = start; int best = -1;
    for (auto t = start; t <= end; ++t) if (envelope.at (t) > best) { best = envelope.at (t); d.ms = t; }
    if (best <= 0) return -1;
    {
        const juce::ScopedLock l (dataLock);
        // Un pico añadido sustituye a los que también se añadieron ahí.
        edits.erase (std::remove_if (edits.begin(), edits.end(), [&] (const Edit& o) { return o.added && o.ms >= start && o.ms <= end; }), edits.end());
        // Por debajo de la media no hay nada que recomendar: se empieza en 3 dB.
        if (0.75f * (toDb ((std::uint8_t) best) - juce::jmin (analysis.referenceDb, threshold->load())) < 1.0f) d.reductionDb = 3.0f;
        edits.push_back (d);
    }
    rebuild (false); changed();
    for (auto& k : analysis.peaks) if (k.added && k.start == start) return k.top;
    return -1;
}
void CrestaProcessor::restoreAll() { { const juce::ScopedLock l (dataLock); edits.clear(); } rebuild (true); changed(); }

//============================================================================== Guardar y abrir
void CrestaProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto xml = state.copyState().createXml(); if (xml == nullptr) return;
    const juce::ScopedLock l (dataLock);
    xml->setAttribute ("anchoVentana", editorWidth);
    if (! envelope.empty())
    {
        auto* a = xml->createNewChildElement ("Analisis");
        a->setAttribute ("inicio", juce::String (envelope.startMs)); a->setAttribute ("largo", (int) envelope.q.size()); a->setAttribute ("onda", packed); a->setAttribute ("colocado", placed);
        for (auto& d : edits)
        {
            auto* e = a->createNewChildElement ("Pico");
            e->setAttribute ("ms", juce::String (d.ms)); e->setAttribute ("desde", juce::String (d.start)); e->setAttribute ("hasta", juce::String (d.end)); e->setAttribute ("baja", d.reductionDb);
            e->setAttribute ("activo", d.active); e->setAttribute ("propio", d.added); e->setAttribute ("quitado", d.removed);
        }
    }
    copyXmlToBinary (*xml, dest);
}

void CrestaProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return;
    Envelope env; std::vector<Edit> list; juce::String text; bool inPlace = true;
    if (auto* a = xml->getChildByName ("Analisis"))
    {
        const int n = a->getIntAttribute ("largo"); text = a->getStringAttribute ("onda"); inPlace = a->getBoolAttribute ("colocado", true); juce::MemoryOutputStream raw;
        if (n > 0 && n <= PeakEngine::captureLimitMs && juce::Base64::convertFromBase64 (raw, text))
        {
            juce::MemoryInputStream in (raw.getData(), raw.getDataSize(), false); juce::GZIPDecompressorInputStream z (in);
            env.pos.resize ((size_t) n); env.neg.resize ((size_t) n);
            if (z.read (env.pos.data(), n) == n && z.read (env.neg.data(), n) == n) { env.startMs = a->getStringAttribute ("inicio").getLargeIntValue(); env.combine(); } else env = {};
        }
        for (auto* e : a->getChildWithTagNameIterator ("Pico"))
        {
            Edit d; d.ms = e->getStringAttribute ("ms").getLargeIntValue(); d.start = e->getStringAttribute ("desde").getLargeIntValue(); d.end = e->getStringAttribute ("hasta").getLargeIntValue();
            d.reductionDb = (float) e->getDoubleAttribute ("baja", -1.0); d.active = e->getBoolAttribute ("activo", true); d.added = e->getBoolAttribute ("propio"); d.removed = e->getBoolAttribute ("quitado"); list.push_back (d);
        }
        xml->removeChildElement (a, true);
    }
    editorWidth = xml->getIntAttribute ("anchoVentana"); xml->removeAttribute ("anchoVentana"); xml->removeAttribute ("ventana"); // «ventana»: hasta la 1.1 guardaba siempre el mínimo
    state.replaceState (juce::ValueTree::fromXml (*xml));
    { const juce::ScopedLock l (dataLock); envelope = std::move (env); edits = std::move (list); history.clear(); packed = text; placed = inPlace; }
    rebuild (false);   // listo antes del primer bloque: también en un bounce recién abierto
}

juce::AudioProcessorEditor* CrestaProcessor::createEditor() { return new CrestaEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CrestaProcessor(); }
