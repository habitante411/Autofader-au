#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Texts.h"

namespace go
{
juce::String micName (const mics::MicType& m) { return tr (m.type) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + tr (m.pattern); }

juce::String micNote (const mics::MicType& m)
{
    const juce::String pattern (juce::CharPointer_UTF8 (m.pattern));
    if (pattern.startsWith ("omni")) return tr ("No engorda los graves al acercarse, y recoge más la sala.");
    if (pattern == "figura de 8") return tr ("Es el que más engorda los graves de cerca. Recoge por delante y por detrás.");
    if (pattern == "supercardioide" || pattern == "hipercardioide") return tr ("De cerca sube mucho los graves. Rechaza más por los lados, pero recoge algo por detrás.");
    if (pattern == "subcardioide") return tr ("Engorda poco los graves de cerca y suena parecido por los lados.");
    if (pattern == "cardioide") return tr ("De cerca engorda los graves: si suena pesada, sepárate un poco.");
    return {};
}

//============================================================================== Presets de fábrica
namespace
{
    // Cantidades por problema, en %. Sin haber oído la pista parten de un ajuste suave general;
    // si ya la ha oído, cada corrección se coloca donde toca. Los nuevos, siempre al final: Logic los recuerda por número.
    struct Preset { const char* name; bool voice; std::array<float, kProblems> amount; const char* pattern = nullptr; }; // con patrón: voz con ese tipo de micro
    const Preset presets[] = { //                 pesada retumba caja nariz entiende áspera eses aire fina
        { "Sin corregir",                      true,  {   0,   0,   0,   0,   0,   0,   0,   0,   0 } },
        { "Voz pegada al micro",               true,  { 100, 100,   0,   0,   0,   0,  70,  60,   0 } },
        { "Voz susurrada",                     true,  { 100,   0,   0,   0,  50,   0, 100, 100,   0 } },
        { "Voz cantada natural",               true,  {  50,   0,   0,   0,   0,  60,  70,  50,   0 } },
        { "Voz hablada o pódcast",             true,  {  60,  60,   0,   0,  80,   0,  80,   0,   0 } },
        { "Voz lejos del micro",               true,  {   0,   0, 100,   0,  60,   0,   0,  50,  80 } },
        { "Voz oscura de micro dinámico",      true,  {  70,   0,  60,   0,  60,   0,   0, 100,   0 } },
        { "Voz brillante de condensador",      true,  {   0,  60,   0,   0,   0, 100, 100,   0,  50 } },
        { "Coros: ligeros",                    true,  { 120,  60,  50,   0,   0,  80, 100,  60,   0 } },
        { "Guitarra acústica: arpegios",       false, {  70, 100,   0,   0,   0,  60,   0,  60,   0 } },
        { "Guitarra acústica: rasgueo",        false, { 100,  60,  50,   0,   0, 100,   0,   0,   0 } },
        { "Guitarra que acompaña a una voz",   false, { 120, 100,  50,   0,   0,  80,   0,  50,   0 } },
        { "Condensador grande",                true,  {  60,  60,   0,   0,   0,   0,  80,   0,   0 }, "cardioide" },
        { "Condensador grande",                true,  {   0,  60,  70,   0,   0,   0,  60,  50,   0 }, "omnidireccional" },
        { "Condensador grande",                true,  { 110,  80,   0,   0,   0,   0,  80,   0,   0 }, "figura de 8" },
        { "Condensador pequeño",               true,  {  50,  50,   0,   0,   0,  80,  80,   0,   0 }, "cardioide" },
        { "Dinámico",                          true,  {  80,  60,  60,   0,  60,   0,   0, 100,   0 }, "cardioide" },
        { "Dinámico",                          true,  {  90,  70,  60,   0,  50,  60,   0,  90,   0 }, "supercardioide" },
        { "Cinta",                             true,  { 110,  60,  50,   0,  60,   0,   0, 130,   0 }, "figura de 8" },
    };
    constexpr const char* fixKeys[] = { "freq", "gain", "q", "slope", "range", "threshold", "attack", "release", "shape", "dyn", "on" };
    void toXml (juce::XmlElement& x, const Band& b)
    {
        const double v[] = { b.freq, b.gain, b.q, b.slope, b.range, b.threshold, b.attack, b.release, (double) b.shape, (double) b.dyn, b.on ? 1.0 : 0.0 };
        for (int i = 0; i < 11; ++i) x.setAttribute (fixKeys[i], v[i]);
    }
    Band fromXml (const juce::XmlElement& x)
    {
        const auto v = [&x] (int i, double def, double lo, double hi) { const double d = x.getDoubleAttribute (fixKeys[i], def); return (float) (std::isfinite (d) ? juce::jlimit (lo, hi, d) : def); };
        Band b; b.freq = v (0, 1000, 20, 20000); b.gain = v (1, 0, -12, 12); b.q = v (2, 1, 0.1, 12); b.slope = v (3, 12, 6, 48); b.range = v (4, 0, -12, 12); b.threshold = v (5, -30, -80, 20); b.attack = v (6, 15, 0.5, 500); b.release = v (7, 150, 5, 3000);
        b.shape = (Shape) juce::roundToInt (v (8, 0, 0, 4)); b.dyn = (Dyn) juce::roundToInt (v (9, 0, 0, 1)); b.on = v (10, 0, 0, 1) > 0.5f; b.relative = b.dyn != Dyn::off; return b;
    }
}

//==============================================================================
Processor::Processor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "MatizGo", createLayout())
{
    for (int p = 0; p < kProblems; ++p) { amounts[(size_t) p] = state.getRawParameterValue (amountId (p)); fixes[(size_t) p] = Diagnosis::general ((Problem) p); }
    for (int z = 0; z < kZones; ++z) { zoneGains[(size_t) z] = state.getRawParameterValue (zoneId (z)); zoneOns[(size_t) z] = state.getRawParameterValue (zoneOnId (z)); }
    weigh(); live = fixes; output = state.getRawParameterValue ("output"); bypass = state.getRawParameterValue ("bypass");
    before.fill (-120); after = before; fifoData.assign ((size_t) (2 << 16), 0);
    startTimerHz (30);
}

juce::AudioProcessorValueTreeState::ParameterLayout Processor::createLayout()
{
    using namespace juce; addTexts(); AudioProcessorValueTreeState::ParameterLayout layout;
    const auto number = [] (int decimals) { return AudioParameterFloatAttributes().withStringFromValueFunction ([decimals] (float v, int) { return String (v, decimals); })
        .withValueFromStringFunction ([] (const String& t) { return t.replaceCharacter (',', '.').getFloatValue(); }); };
    for (int p = 0; p < kProblems; ++p)
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { amountId (p), 1 }, problemName (p), NormalisableRange<float> (0, 150, 1), 0.0f, number (0).withLabel ("%")));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "output", 1 }, tr ("Volumen de salida"), NormalisableRange<float> (-12, 12, 0.1f), 0.0f, number (1).withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "source", 1 }, tr ("Qué es"), StringArray { tr ("Voz"), tr ("Instrumento") }, 0, AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    for (int z = 0; z < kZones; ++z) // desde la 1.2: el 2 hace que Logic las ponga detrás de las que ya conoce
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { zoneId (z), 2 }, tr (zones[z].name), NormalisableRange<float> (-12, 12, 0.1f), 0.0f, number (1).withLabel ("dB")));
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { zoneOnId (z), 2 }, tr (zones[z].name) + ": " + tr ("Activa"), true));
    }
    return layout;
}

void Processor::setParam (const juce::String& id, float value)
{
    if (auto* p = state.getParameter (id)) { const float v = p->convertTo0to1 (value); if (std::abs (v - p->getValue()) < 1.0e-7f) return; p->beginChangeGesture(); p->setValueNotifyingHost (v); p->endChangeGesture(); }
}

//============================================================================== Presets
int Processor::getNumPrograms() { return (int) std::size (presets); }
const juce::String Processor::getProgramName (int i) { return juce::isPositiveAndBelow (i, getNumPrograms()) ? (presets[i].pattern == nullptr ? tr (presets[i].name) : micName ({ presets[i].name, presets[i].pattern, "", {} })) : juce::String(); }
bool Processor::matchesProgram() const { for (int z = 0; z < kZones; ++z) if (zoneNow (z).on) return false; for (int p = 0; p < kProblems; ++p) if (std::abs (getAmount (p) - presets[program].amount[(size_t) p]) > 0.5f) return false; return isVoice() == presets[program].voice; }
void Processor::setCurrentProgram (int i)
{
    if (! juce::isPositiveAndBelow (i, getNumPrograms())) return;
    if (presets[i].pattern != nullptr) mic = micCode ({ presets[i].name, presets[i].pattern, "", {} });
    program = i; searching = nothing = false; setParam ("source", presets[i].voice ? 0.0f : 1.0f);
    { const juce::SpinLock::ScopedLockType l (fixLock); for (int p = 0; p < kProblems; ++p) fixes[(size_t) p] = Diagnosis::general ((Problem) p); }
    micShapes = false; weigh(); for (int p = 0; p < kProblems; ++p) { setParam (amountId (p), presets[i].amount[(size_t) p]); pending[(size_t) p] = presets[i].amount[(size_t) p] > 0; }
    for (int z = 0; z < kZones; ++z) { setParam (zoneId (z), 0); setParam (zoneOnId (z), 1); }
    if (diagnosis.ready()) refit (true);
}
std::array<bool, kZones> Processor::audible() const
{
    bool any = false; for (const auto& s : solo) any |= s.load(); std::array<bool, kZones> a {}; for (size_t z = 0; z < kZones; ++z) a[z] = ! mute[z] && (! any || solo[z]); return a;
}

//============================================================================== Diagnóstico
void Processor::toggle (Problem p)
{
    const auto i = (size_t) p; nothing = false; searching = false;
    if (getAmount (p) > 0) { setParam (amountId (p), 0); pending[i] = false; return; }
    setParam (amountId (p), 100); pending[i] = true;
    if (diagnosis.ready()) refit (true);
    else { const juce::SpinLock::ScopedLockType l (fixLock); fixes[i] = Diagnosis::general (p); }
}

void Processor::findOut()
{
    nothing = false; searching = true; if (! diagnosis.ready()) return;
    searching = false; const auto all = diagnosis.run (isVoice()); const auto list = Diagnosis::worst (all, isVoice());
    { const juce::SpinLock::ScopedLockType l (fixLock); fixes = all; }
    pending.fill (false); nothing = list.empty(); news = true;
    for (int p = 0; p < kProblems; ++p) setParam (amountId (p), std::find (list.begin(), list.end(), (Problem) p) != list.end() ? 100.0f : 0.0f);
}

void Processor::listenAgain() { diagnosis.forget(); nothing = false; for (int p = 0; p < kProblems; ++p) pending[(size_t) p] = getAmount (p) > 0; }

void Processor::setSource (bool voiceNow)
{
    if (voiceNow == isVoice()) return; setParam ("source", voiceNow ? 0.0f : 1.0f);
    if (! voiceNow) for (auto p : { nasal, unclear, esses }) { setParam (amountId (p), 0); pending[(size_t) p] = false; } // no tienen sentido en un instrumento
    for (int p = 0; p < kProblems; ++p) if (getAmount (p) > 0) pending[(size_t) p] = true;
    if (diagnosis.ready()) refit (true);
}

void Processor::refit (bool onlyPending)
{
    const auto all = diagnosis.run (isVoice()); const juce::SpinLock::ScopedLockType l (fixLock);
    for (size_t p = 0; p < kProblems; ++p) if (! onlyPending || pending[p]) { fixes[p] = all[p]; pending[p] = false; }
}

//============================================================================== De correcciones a bandas
static bool trusts (const Fix& f) { return f.level == Fix::Level::general || f.level == Fix::Level::slight || f.level == Fix::Level::clear; } // donde no se mide nada raro, el micro no añade nada
constexpr int kFirstZone = matiz::kBands - kZones; // la primera coincide con la segunda banda de «Suena fina», que no la usa
static_assert (kFirstZone >= Processor::slotOf (thin, 1));
matiz::Settings Processor::settingsFrom (const std::array<Fix, kProblems>& all) const
{
    matiz::Settings s; std::array<float, kProblems> amount; for (int p = 0; p < kProblems; ++p) amount[(size_t) p] = getAmount (p);
    for (int p = 0; p < kProblems; ++p)
    {
        const float a = amount[(size_t) p] * 0.01f * Diagnosis::overlap (all, (Problem) p, amount) * (trusts (all[(size_t) p]) ? micWeight[(size_t) p].load() : 1.0f);
        for (int b = 0; b < 2; ++b)
        {
            auto x = all[(size_t) p].bands[(size_t) b]; if (! x.on) continue; x.on = amount[(size_t) p] > 0.01f;
            if (x.shape == Shape::lowCut) x.freq = 15 * std::pow (x.freq / 15, juce::jmin (1.0f, amount[(size_t) p] * 0.01f)); // el corte entra desde abajo
            else { x.gain *= a; x.range *= a; }
            s.bands[(size_t) slotOf (p, b)] = x;
        }
    }
    for (int z = 0; z < kZones; ++z) s.bands[(size_t) (kFirstZone + z)] = zoneNow (z);
    s.output = output->load(); s.bypass = bypass->load() > 0.5f; return s;
}
void Processor::weigh() { const auto* m = micShapes ? findMic (mic) : nullptr; for (int p = 0; p < kProblems; ++p) micWeight[(size_t) p] = m == nullptr ? 1.0f : micEffect (*m, (Problem) p).weight; }
MicEffect Processor::effectOf (int p) const { const auto* m = micShapes ? findMic (mic) : nullptr; return m != nullptr && trusts (getFix (p)) ? micEffect (*m, (Problem) p) : MicEffect(); }
float Processor::shareOf (int p) const
{
    std::array<Fix, kProblems> now; { const juce::SpinLock::ScopedLockType l (fixLock); now = fixes; } std::array<float, kProblems> amount; for (int i = 0; i < kProblems; ++i) amount[(size_t) i] = getAmount (i); return Diagnosis::overlap (now, (Problem) p, amount) * effectOf (p).weight;
}
std::vector<Band> Processor::activeBands() const
{
    std::array<Fix, kProblems> now; { const juce::SpinLock::ScopedLockType l (fixLock); now = fixes; }
    auto s = settingsFrom (now); s.bands[kFirstZone].on = false; return { s.bands.begin(), s.bands.begin() + kProblems * 2 };
}

//============================================================================== Audio
bool Processor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet(); return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) && l.getMainInputChannelSet() == out;
}

void Processor::prepareToPlay (double sampleRate, int block)
{
    engine.prepare (sampleRate); match.prepare (sampleRate); listen.prepare (sampleRate); rate = sampleRate; dry.setSize (2, juce::jmax (block, 8192)); mix = { 1, 0, 0 }; gainBefore = 1;
    { const juce::SpinLock::ScopedLockType l (fixLock); live = fixes; }
    setLatencySamples (0); prepared = true; fresh = true;
}

void Processor::processBlock (juce::AudioBuffer<float>& io, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals; const int total = io.getNumSamples(), nc = juce::jmin (2, getTotalNumInputChannels(), io.getNumChannels()); if (total == 0 || nc == 0) return;
    if (const juce::SpinLock::ScopedTryLockType l (fixLock); l.isLocked()) live = fixes;
    engine.setSettings (settingsFrom (live)); const bool offline = isNonRealtime(), bypassed = bypass->load() > 0.5f;
    const auto open = audible(); const auto want = offline || bypassed ? Monitor::after : monitor.load(); const float step = 1 - std::exp (-1 / (0.008f * (float) rate));
    for (int at = 0; at < total;)
    {
        const int n = juce::jmin (total - at, dry.getNumSamples()); float* x[2] = {}; for (int c = 0; c < nc; ++c) { x[c] = io.getWritePointer (c, at); dry.copyFrom (c, 0, x[c], n); }
        engine.process (x, nc, n);
        if (! offline)
        {
            for (int c = 0; c < nc; ++c) { match.add (0, c, dry.getReadPointer (c), n); match.add (1, c, x[c], n); }
            const double db = match.update(); matchDb.store ((float) db, std::memory_order_relaxed); const float gBefore = (float) std::pow (10.0, db / 20);
            const std::array<float, 3> goal { want == Monitor::after ? 1.0f : 0.0f, want == Monitor::before ? 1.0f : 0.0f, want == Monitor::change ? 1.0f : 0.0f };
            const float* const d[2] = { dry.getReadPointer (0), dry.getReadPointer (1) };

            // Analizador: antes y después, en mono
            if (fifo.getFreeSpace() >= n)
            {
                int s1, n1, s2, n2; fifo.prepareToWrite (n, s1, n1, s2, n2);
                for (int i = 0; i < n; ++i) { auto* q = fifoData.data() + (size_t) (i < n1 ? s1 + i : s2 + i - n1) * 2; q[0] = q[1] = 0; for (int c = 0; c < nc; ++c) { q[0] += d[c][i] / (float) nc; q[1] += x[c][i] / (float) nc; } }
                fifo.finishedWrite (n1 + n2);
            }
            if (mix[0] < 1 || want != Monitor::after)
                for (int i = 0; i < n; ++i)
                {
                    for (size_t k = 0; k < 3; ++k) mix[k] += step * (goal[k] - mix[k]); gainBefore += step * 0.1f * (gBefore - gainBefore);
                    for (int c = 0; c < nc; ++c) x[c][i] = mix[0] * x[c][i] + mix[1] * gainBefore * d[c][i] + mix[2] * (x[c][i] - d[c][i]);
                }
            else gainBefore = gBefore;
            if (want == Monitor::after && mix[0] > 0.9999f) mix = { 1, 0, 0 };
            if (! bypassed) listen.process (x, nc, n, open);
        }
        float pk = 0; for (int c = 0; c < nc; ++c) pk = juce::jmax (pk, juce::FloatVectorOperations::findMaximum (x[c], n), -juce::FloatVectorOperations::findMinimum (x[c], n));
        peakOut.store (juce::jmax (pk, peakOut.load (std::memory_order_relaxed) * std::exp (-(float) n / (0.6f * (float) rate))), std::memory_order_relaxed);
        at += n;
    }
}

//============================================================================== Análisis (hilo de mensajes)
void Processor::timerCallback()
{
    if (! prepared.load()) return;
    if (fresh.exchange (false))
    {
        fftSize = rate > 100000 ? 32768 : rate > 50000 ? 16384 : 8192; fft.prepare (fftSize); win.resize ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / (float) fftSize);
        for (auto& r : ring) r.assign ((size_t) fftSize, 0); fr.assign ((size_t) (fftSize / 2 + 1), 0); fi = fr; ft.assign ((size_t) fftSize, 0);
        if (rate != diagnosisRate) { diagnosis.prepare (rate); diagnosisRate = rate; } // parar y arrancar no borra lo oído
    }
    const int n = fifo.getNumReady(); if (n == 0) return;
    for (auto& s : scratch) s.resize ((size_t) n);
    int s1, n1, s2, n2; fifo.prepareToRead (n, s1, n1, s2, n2);
    for (int i = 0; i < n; ++i) { const auto* q = fifoData.data() + (size_t) (i < n1 ? s1 + i : s2 + i - n1) * 2; scratch[0][(size_t) i] = q[0]; scratch[1][(size_t) i] = q[1]; }
    fifo.finishedRead (n1 + n2);
    for (size_t k = 0; k < 2; ++k)
    {
        const int m = juce::jmin (n, fftSize); auto& r = ring[k]; std::memmove (r.data(), r.data() + m, sizeof (float) * (size_t) (fftSize - m)); std::memcpy (r.data() + fftSize - m, scratch[k].data() + n - m, sizeof (float) * (size_t) m);
    }
    spectrum (before, ring[0], n / rate); spectrum (after, ring[1], n / rate);
    diagnosis.push (scratch[0].data(), n);
    if (diagnosis.ready()) { if (searching) findOut(); else if (std::find (pending.begin(), pending.end(), true) != pending.end()) refit (true); }
}

void Processor::spectrum (std::array<float, kPoints>& out, const std::vector<float>& r, double seconds)
{
    double w = 0; for (int i = 0; i < fftSize; ++i) { ft[(size_t) i] = r[(size_t) i] * win[(size_t) i]; w += win[(size_t) i]; }
    fft.forward (ft.data(), fr.data(), fi.data()); const double hz = rate / fftSize, norm = 4 / (w * w); const float up = 1 - (float) std::exp (-seconds / 0.05), down = 1 - (float) std::exp (-seconds / 0.45);
    for (int i = 0; i < kPoints; ++i)
    {
        const double f = pointHz (i), a = f / 1.03 / hz, b = f * 1.03 / hz; double p = 0;
        const int lo = juce::jmax (1, (int) std::floor (a + 0.5)), hi = juce::jmin (fftSize / 2, (int) std::floor (b + 0.5)); for (int k = lo; k <= hi; ++k) p += (fr[(size_t) k] * fr[(size_t) k] + fi[(size_t) k] * fi[(size_t) k]) * juce::jmax (0.0, juce::jmin (b, k + 0.5) - juce::jmax (a, k - 0.5));
        const float db = (float) (10 * std::log10 (p * norm + 1e-12)); auto& o = out[(size_t) i]; o += (db > o ? up : down) * (db - o);
    }
}

//============================================================================== Guardar con el proyecto
void Processor::getStateInformation (juce::MemoryBlock& dest)
{
    auto xml = state.copyState().createXml(); if (xml == nullptr) return;
    xml->setAttribute ("viewW", viewW); xml->setAttribute ("mic", mic); xml->setAttribute ("micShapes", micShapes); xml->setAttribute ("program", program);
    for (int p = 0; p < kProblems; ++p)
    {
        const auto f = getFix (p); auto* e = xml->createNewChildElement ("Correccion"); e->setAttribute ("n", p); e->setAttribute ("level", (int) f.level); e->setAttribute ("hz", f.hz); e->setAttribute ("db", f.db); e->setAttribute ("percent", f.percent); e->setAttribute ("pending", pending[(size_t) p]);
        for (const auto& b : f.bands) toXml (*e->createNewChildElement ("Banda"), b);
    }
    copyXmlToBinary (*xml, dest);
}

void Processor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return;
    viewW = xml->getIntAttribute ("viewW"); mic = xml->getStringAttribute ("mic"); micShapes = xml->getBoolAttribute ("micShapes"); weigh(); program = juce::jlimit (0, getNumPrograms() - 1, xml->getIntAttribute ("program")); searching = nothing = false;
    std::array<Fix, kProblems> read; for (int p = 0; p < kProblems; ++p) read[(size_t) p] = Diagnosis::general ((Problem) p); pending.fill (false);
    for (auto* e = xml->getChildByName ("Correccion"); e != nullptr;)
    {
        auto* const next = e->getNextElementWithTagName ("Correccion"); const int p = e->getIntAttribute ("n", -1);
        if (juce::isPositiveAndBelow (p, (int) kProblems))
        {
            Fix f; f.level = (Fix::Level) juce::jlimit (0, 4, e->getIntAttribute ("level")); f.hz = (float) e->getDoubleAttribute ("hz"); f.db = (float) e->getDoubleAttribute ("db"); f.percent = (float) e->getDoubleAttribute ("percent");
            int i = 0; for (auto* b : e->getChildWithTagNameIterator ("Banda")) if (i < 2) f.bands[(size_t) i++] = fromXml (*b); if (i == 2) read[(size_t) p] = f; pending[(size_t) p] = e->getBoolAttribute ("pending");
        }
        xml->removeChildElement (e, true); e = next;
    }
    for (auto* a : { "viewW", "mic", "micShapes", "program" }) xml->removeAttribute (a);
    { const juce::SpinLock::ScopedLockType l (fixLock); fixes = read; }
    state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }
} // namespace go

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new go::Processor(); }
