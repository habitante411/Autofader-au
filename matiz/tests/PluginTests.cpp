// Pruebas del plugin completo, como lo usa Logic: instancia nueva desde el
// segundo 0, tiempo real y bounce, guardar y reabrir, varias pistas a la vez.
// Uso: MatizPluginTests [voz.f32 (mono, 48 kHz)] [carpeta para capturas]
#include "PluginEditor.h"
#include <cstdio>
using namespace matiz;

static int failures = 0;
static void check (bool ok, const char* what, double v = 0) { std::printf ("%s  %-80s %.4g\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }
using Audio = juce::AudioBuffer<float>;

static Audio source (const juce::String& path)
{
    juce::MemoryBlock mb; if (path.isNotEmpty() && juce::File (path).loadFileAsData (mb)) { const int skip = 48000 * 4, n = juce::jmin ((int) (mb.getSize() / 4) - skip, 48000 * 12); Audio b (1, n); b.copyFrom (0, 0, static_cast<const float*> (mb.getData()) + skip, n); return b; }
    Audio b (1, 48000 * 14); double ph = 0; juce::Random r (4); for (int i = 0; i < b.getNumSamples(); ++i) { ph += 170.0 * (1 + 0.02 * std::sin (i * 0.0007)) / 48000; double v = 0; for (int k = 1; k < 60; ++k) v += std::cos (2 * kPi * k * ph) / k * (k == 15 ? 4 : 1); b.setSample (0, i, (float) (0.05 * v * (i % 96000 < 70000 ? 1 : 0.02)) + 0.002f * (r.nextFloat() - 0.5f)); } return b;
}
static Audio guitar (int n) { Audio b (1, n); b.clear(); for (int hit = 0; hit * 14000 < n; ++hit) for (double f0 : { 110., 164.8, 220., 277.2 }) for (int h = 1; h < 24; ++h) for (int i = hit * 14000; i < juce::jmin (n, hit * 14000 + 28000); ++i) { const double t = (i - hit * 14000) / 48000.0; b.addSample (0, i, (float) (0.025 / std::pow (h, 0.7) * std::exp (-t * 3 * std::sqrt (h)) * std::sin (2 * kPi * f0 * h * t))); } return b; }

static Audio render (MatizProcessor& p, const Audio& in, int block, bool offline, const Audio* sc = nullptr, bool tick = false)
{
    if (sc != nullptr) { auto l = p.getBusesLayout(); l.inputBuses.getReference (1) = juce::AudioChannelSet::stereo(); p.setBusesLayout (l); }
    p.setNonRealtime (offline); p.setRateAndBufferSizeDetails (48000, block); p.prepareToPlay (48000, block); Audio out (2, in.getNumSamples()); juce::MidiBuffer midi; int since = 0;
    for (int pos = 0; pos < in.getNumSamples(); pos += block)
    {
        const int n = juce::jmin (block, in.getNumSamples() - pos); Audio b (juce::jmax (2, p.getTotalNumInputChannels()), n); b.clear();
        for (int c = 0; c < 2; ++c) { b.copyFrom (c, 0, in, 0, pos, n); if (sc != nullptr) b.copyFrom (2 + c, 0, *sc, 0, pos, n); }
        p.processBlock (b, midi); for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, b, c, 0, n); if (tick && (since += n) >= 1600) { since = 0; p.tick(); }
    }
    return out;
}
static double diff (const Audio& a, const Audio& b) { double m = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) m = juce::jmax (m, (double) std::abs (a.getSample (c, i) - b.getSample (c, i))); return m; }
static void shot (MatizEditor& e, const juce::String& dir, const char* name)
{
    for (int i = 0; i < 12; ++i) e.refresh(); const auto img = e.createComponentSnapshot (e.getLocalBounds(), true, dir.isEmpty() ? 1.0f : 2.0f); check (img.isValid(), name);
    if (dir.isNotEmpty()) { auto f = juce::File (dir).getChildFile (juce::String (name) + ".png"); f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os); }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init; prefs::folder() = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MatizPruebas" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30))); lang::choose (lang::es, false); // sin tocar las preferencias del usuario
    const auto in = source (argc > 1 ? juce::String (argv[1]) : juce::String()); const juce::String dir = argc > 2 ? argv[2] : "";
    const auto make = [] { return std::unique_ptr<MatizProcessor> (dynamic_cast<MatizProcessor*> (createPluginFilter())); };
    check (std::abs (parseHz ("2k") - 2000) + std::abs (parseHz ("1,5k") - 1500) + std::abs (parseHz ("A3") - 440) + std::abs (parseHz ("a4") - 880) + std::abs (parseHz ("440") - 440) < 0.01 && std::abs (parseHz ("C#2+13") - 138.59 * std::exp2 (13 / 1200.0)) < 0.1, "frecuencias escritas a mano", parseHz ("C#2+13"));

    for (int phase = 0; phase < 3; ++phase)
    {
        auto a = make(); a->setCurrentProgram (2); a->setParam (ParamIDs::phase, (float) phase); a->setParam (ParamIDs::character, 2); a->setBand (5, fShape, 3); a->setBand (5, fPlace, 4); a->setBand (5, fHz, 200); a->setBand (5, fOn, 1);
        const auto live = render (*a, in, 128, false); auto b = make(); juce::MemoryBlock st; a->getStateInformation (st); b->setStateInformation (st.getData(), (int) st.getSize()); const auto bounce = render (*b, in, 1024, true);
        check (diff (live, bounce) < 1.0e-6, "reabrir el proyecto y hacer bounce = lo que sonaba", diff (live, bounce)); a->reset(); const auto again = render (*a, in, 512, false); check (diff (live, again) == 0, "   volver al principio = igual; latencia declarada", a->getLatencySamples());
        check (a->getLatencySamples() == (phase == 0 ? 0 : phase == 1 ? 768 : 2560), "   latencia correcta", a->getLatencySamples());
    }
    { // Mono
        auto a = make(); juce::AudioProcessor::BusesLayout l; l.inputBuses.add (juce::AudioChannelSet::mono()); l.inputBuses.add (juce::AudioChannelSet::disabled()); l.outputBuses.add (juce::AudioChannelSet::mono()); check (a->setBusesLayout (l), "admite pista mono"); a->setCurrentProgram (1); a->prepareToPlay (48000, 512); juce::MidiBuffer m; double top = 0; for (int p = 0; p + 512 < 96000; p += 512) { Audio b (1, 512); b.copyFrom (0, 0, in, 0, p, 512); a->processBlock (b, m); top = juce::jmax (top, (double) b.getMagnitude (0, 512)); } check (top > 0.001 && top < 4, "   y suena", top);
    }
    { // Presets, deshacer, A/B, copiar y pegar
        auto a = make(); for (int i = 0; i < a->getNumPrograms(); ++i) { a->setCurrentProgram (i); render (*a, in, 512, true); } a->setCurrentProgram (0); a->tick();
        a->setBand (0, fGain, 5); a->tick(); a->setBand (0, fGain, 9); a->tick(); a->undo(); check (a->getBand (0, fGain) == 5, "deshacer", a->getBand (0, fGain)); a->redo(); check (a->getBand (0, fGain) == 9, "rehacer", a->getBand (0, fGain));
        a->switchSlot(); check (a->getBand (0, fGain) == 0, "A/B: el otro juego", a->getBand (0, fGain)); a->switchSlot(); a->setBand (0, fHz, 333); a->setBand (0, fOn, 1); auto b = make(); const auto m = b->bandsFromText (a->bandsToText ({ 0 })); check (m.size() == 1 && std::abs (b->getBand (m[0], fHz) - 333) < 0.1, "copiar bandas a otra pista", b->getBand (m[0], fHz));
    }
    { // Umbrales de los presets con la toma: que ninguno esté siempre parado ni siempre a tope
        for (int i : { 1, 2, 3, 4, 5, 6 }) { auto a = make(); a->setCurrentProgram (i); a->setRateAndBufferSizeDetails (48000, 512); a->prepareToPlay (48000, 512); juce::MidiBuffer m; double acc[kBands] {}; int n = 0; for (int p = 0; p + 512 < in.getNumSamples(); p += 512) { Audio b (2, 512); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, 0, p, 512); a->processBlock (b, m); ++n; for (int k = 0; k < kBands; ++k) if (a->readBand (k).isDynamic()) acc[k] += std::abs (a->getEngine().uiDyn[(size_t) k].load() / a->getBand (k, fRange)); }
            for (int k = 0; k < kBands; ++k) if (a->readBand (k).isDynamic()) std::printf ("     preset %d banda %d (%s): actúa de media al %.0f %%, nivel habitual %.0f, umbral %.0f\n", i, k + 1, hzText (a->getBand (k, fHz)).toRawUTF8(), 100 * acc[k] / n, a->getEngine().uiTypical[(size_t) k].load(), a->getBand (k, fThresh)); }
    }

    { // Todos los presets, ajustados a la pista: las bandas dinámicas trabajan, pero no siempre
        auto a = make(); check (a->getNumPrograms() == 68 && a->getProgramName (13) == "Mezcla: graves en el centro", "presets de fábrica; los de 1.0 conservan su número", a->getNumPrograms()); render (*a, in, 512, false, nullptr, true); double lo = 1, hi = 0; int silent = 0, loud = 0;
        for (int i = 1; i < a->getNumPrograms(); ++i)
        {
            a->setCurrentProgram (i); const int fit = a->fitThresholds(); check (fit >= 0 && a->getProgramGroup (i).isNotEmpty(), a->getProgramName (i).toRawUTF8(), fit); juce::MidiBuffer m; double acc[kBands] {}, top = 0; int n = 0; a->reset();
            for (int p = 0; p + 512 < 48000 * 6; p += 512) { Audio b (juce::jmax (2, a->getTotalNumInputChannels()), 512); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, 0, p, 512); a->processBlock (b, m); top = juce::jmax (top, (double) b.getMagnitude (0, 512)); ++n; for (int k = 0; k < kBands; ++k) if (a->readBand (k).isDynamic()) acc[k] += std::abs (a->getEngine().uiDyn[(size_t) k].load() / a->getBand (k, fRange)); }
            for (int k = 0; k < kBands; ++k) if (const auto x = a->readBand (k); x.isDynamic() && x.dyn == Dyn::spectral) std::printf ("     espectral a %.0f Hz (umbral %.0f, %.0f dB): de media al %.0f %%\n", x.freq, x.threshold, x.range, 100 * acc[k] / n);
            if (top < 1e-4) ++silent; if (top > 2) ++loud; for (int k = 0; k < kBands; ++k) if (const auto x = a->readBand (k); fit > 0 && x.isDynamic() && x.dyn == Dyn::dynamic && x.range < 0 && x.react == React::all) { const double w = acc[k] / n; lo = juce::jmin (lo, w); hi = juce::jmax (hi, w); }
        }
        check (silent + loud == 0, "ningún preset calla la pista ni la dispara"); check (lo > 0.1, "   la banda dinámica que menos trabaja (de 1)", lo); check (hi < 0.75, "   la que más", hi);
        auto q = make(); q->setCurrentProgram (1); check (q->fitThresholds() == -1 && q->getBand (1, fThresh) == -4, "sin haber oído nada: umbrales de fábrica", q->getBand (1, fThresh));
    }
    { // Adaptar: propone, no toca nada hasta aplicar, y no vuelve a proponer lo mismo
        auto a = make(); std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); a->adapt (false); check (a->adapter.getState() == Adapter::State::listening, "adaptar: espera a oír la pista"); const auto out = render (*a, in, 512, false, nullptr, true); double d = 0; for (int i = 0; i < in.getNumSamples(); ++i) d = juce::jmax (d, (double) std::abs (out.getSample (0, i) - in.getSample (0, i)));
        check (a->adapter.getState() == Adapter::State::ready, "adaptar: propuestas", (double) a->adapter.advice.size()); check (d == 0, "   ...sin tocar el sonido hasta aplicar", d);
        for (auto* b : e->view->getChildren()) if (auto* t = dynamic_cast<juce::TextButton*> (b); t != nullptr && t->getButtonText() == "Adaptar") t->onClick(); shot (*e, dir, "adaptar"); a->setKind (false, findInstrument ("voice")); a->adapter.analyse(); shot (*e, dir, "adaptar-voz");
        { // Micro en Adaptar: se guarda con el proyecto; todos tienen sus dos iconos
            a->setMic (mics::find ("Dinámico", "cardioide")); e->view->analyseAgain(); shot (*e, dir, "adaptar-micro"); juce::MemoryBlock st; a->getStateInformation (st); auto z = make(); z->setStateInformation (st.getData(), (int) st.getSize()); check (a->micIndex >= 0 && z->micIndex == a->micIndex && z->adapter.mic.proximity > 0, "el proyecto recuerda el micro elegido", z->micIndex);
            int drawn = 0; juce::PopupMenu menu; juce::Image img (juce::Image::ARGB, 2 * 330, 2 * 27 * (int) mics::all().size(), true); { juce::Graphics g (img); g.addTransform (juce::AffineTransform::scale (2)); g.fillAll (juce::Colour (0xff262a31)); int y = 0;
            for (const auto& m : mics::all()) { const auto ty = juce::String::fromUTF8 (m.type), pa = juce::String::fromUTF8 (m.pattern); if (! mics::typeIcon (ty).isEmpty() && ! mics::patternIcon (pa).isEmpty()) ++drawn; look::addIcon ("a" + ty, mics::typeIcon (ty)); look::addIcon ("b" + pa, mics::patternIcon (pa)); look::IconItem item (tr (m.type) + u (" · ") + tr (m.pattern), { "a" + ty, "b" + pa }); item.setBounds (0, 0, 330, 27); juce::Graphics::ScopedSaveState save (g); g.setOrigin (0, y); item.paint (g); y += 27; } }
            check (drawn == (int) mics::all().size(), "iconos: cada micro tiene el de su tipo y el de su patrón", drawn); if (dir.isNotEmpty()) { auto f = juce::File (dir).getChildFile ("micros.png"); f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os); } a->setMic (-1); e->view->analyseAgain();
        }
        const int n = (int) a->adapter.advice.size(); for (auto* b : e->view->getChildren()) if (auto* t = dynamic_cast<juce::TextButton*> (b); t != nullptr && t->getButtonText() == "Aplicar") t->onClick(); int on = 0; for (int b = 0; b < kBands; ++b) on += a->getBand (b, fOn) > 0.5f; check (on == n && n > 0, "   aplicar añade justo esas bandas", on); shot (*e, dir, "adaptada");
        a->tick(); const auto had = a->currentSettings().bands; a->adapt (false); int again = 0; for (auto& q : a->adapter.advice) for (auto& x : had) if (x.on && x.shape == q.band.shape && std::abs (std::log2 (x.freq / q.band.freq)) < 0.5) ++again; check (again == 0, "   al repetir no propone otra vez lo mismo", again); a->adapter.stop();
        { // Restablecer quita lo de Adaptar y nada más, también tras guardar y reabrir; Deshacer lo devuelve
            Band mine; mine.on = true; mine.freq = 777; mine.gain = 3; const int k = a->addBand (mine); a->tick(); juce::MemoryBlock st; a->getStateInformation (st); auto c = make(); c->setStateInformation (st.getData(), (int) st.getSize()); check (c->canResetAdvice() && c->adapter.kind == findInstrument ("voice"), "restablecer: el proyecto recuerda qué puso Adaptar y el instrumento");
            for (auto* q : { a.get(), c.get() }) { const int gone = q->resetAdvice(); q->tick(); int left = 0; for (int b = 0; b < kBands; ++b) left += q->getBand (b, fOn) > 0.5f; check (gone == n && left == 1 && q->getBand (k, fHz) == a->getBand (k, fHz) && ! q->canResetAdvice(), "   quita solo esas bandas y respeta las del usuario", gone); }
            a->undo(); check (a->canResetAdvice(), "   y Deshacer las devuelve"); const auto find = [&] (const char* t) { juce::TextButton* f = nullptr; for (auto* x : e->view->getChildren()) if (auto* q = dynamic_cast<juce::TextButton*> (x); q != nullptr && q->isVisible() && q->getButtonText() == t) f = q; return f; };
            e->view->graph.select ({}); find ("Adaptar")->onClick(); e->refresh(); auto* r = find ("Restablecer"); check (r != nullptr && r->isEnabled(), "   en el panel Adaptar, encendido tras aplicar y volver a abrir"); r->onClick(); a->tick(); e->refresh(); check (! a->canResetAdvice() && ! r->isEnabled() && find ("Aplicar") != nullptr, "   y tras pulsarlo se apaga y vuelve a proponer"); shot (*e, dir, "adaptar-restablecido"); find ("Adaptar")->onClick(); a->undo(); a->tick(); a->undo();
        }
        a->undo(); on = 0; for (int b = 0; b < kBands; ++b) on += a->getBand (b, fOn) > 0.5f; check (on == 0, "   un solo Deshacer lo quita todo", on);
    }

    { // Dibujar la ventana no debe costar mucho: Logic la repinta 30 veces por segundo
        auto a = make(); a->setCurrentProgram (1); std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); e->view->graph.select ({ 2 }); e->refresh(); juce::Image img (juce::Image::ARGB, e->getWidth(), e->getHeight(), true); juce::Graphics g (img);
        const auto t = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) e->view->graph.paint (g); const double ms = (juce::Time::getMillisecondCounterHiRes() - t) / 20; check (ms < 60, "dibujar la gráfica (ms)", ms);
    }
    { // Flechas de presets y menú de fase
        auto a = make(); std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); const auto find = [&] (const juce::String& t) { juce::TextButton* f = nullptr; for (auto* c : e->view->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == t) f = b; return f; };
        std::set<int> seen; const int n = a->getNumPrograms(); for (int i = 0; i < n; ++i) { find (">")->onClick(); seen.insert (a->getCurrentProgram()); e->refresh(); } check ((int) seen.size() == n, "la flecha recorre todos los presets", (double) seen.size()); const int last = a->getCurrentProgram(); find ("<")->onClick(); find (">")->onClick(); check (a->getCurrentProgram() == last, "   y vuelve atrás", last);
        a->setParam (ParamIDs::phase, 2); a->setParam (ParamIDs::resolution, 2); e->refresh(); check (find (tr ("Lineal") + u (" · ") + tr ("Alta")) != nullptr, "   el botón de fase dice cuál está puesta");
    }
    { // Tamaños e idiomas: todo traducido, y los textos caben
        auto a = make(); a->setCurrentProgram (18); std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); int bad = 0;
        for (int z : winsize::steps) { const auto s = winsize::at (MatizEditor::W, MatizEditor::H, z); e->setSize (s.x, s.y); if (e->percent() != z || std::abs (e->view->getBoundsInParent().getWidth() - s.x) > 1) ++bad; if (z == 50 || z == 200) shot (*e, dir, z == 50 ? "tamano-50" : "tamano-200"); } check (bad == 0, "tamaños de 50 a 200 %: la ventana y su contenido", bad);
        { juce::MemoryBlock st; a->getStateInformation (st); auto c = make(); c->setStateInformation (st.getData(), (int) st.getSize()); check (c->viewSet && c->viewW == e->getWidth(), "   el proyecto recuerda su tamaño", c->viewW); }
        const auto s = winsize::at (MatizEditor::W, MatizEditor::H, 100); e->setSize (s.x, s.y); a->setKind (false, findInstrument ("acoustic")); a->setKind (true, findInstrument ("voice"));
        for (int l = 0; l < lang::count; ++l)
        {
            lang::choose (l, false); const juce::String code (lang::info (l).code); juce::String tight; const auto look = [&] (const char* where) { for (int i = 0; i < 3; ++i) e->refresh(); for (auto* c : e->view->getChildren()) if (auto* t = dynamic_cast<juce::TextButton*> (c); t != nullptr && t->isVisible()) { if ((bool) t->getProperties()["iconOnly"] || t->getProperties()["kind"] == "pair") continue; if (look::widthOf (t->getButtonText(), t->getProperties()["kind"] == "helper" ? 13.0f : look::buttonText) * 0.75f > (float) look::textArea (*t).getWidth()) tight << where << ":" << t->getButtonText() << " "; if (const auto line = t->getProperties()["line"].toString(); look::widthOf (line, 10.5f, false) * 0.75f > (float) look::textArea (*t).getWidth()) tight << line << " "; } else if (auto* q = dynamic_cast<look::Segmented*> (c); q != nullptr && q->isVisible() && q->tightness() > 1 / 0.7f) tight << where << ":" << q->labels.joinIntoString ("/") << " "; };
            a->setBand (1, fExt, 1); look ("vacio"); shot (*e, dir, ("idioma-" + code).toRawUTF8()); e->view->graph.select ({ 1 }); look ("banda"); shot (*e, dir, ("idioma-" + code + "-banda").toRawUTF8()); e->view->graph.select ({});
            const auto press = [&] (const juce::String& t) { for (auto* c : e->view->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == t) { b->onClick(); return; } }; press (tr ("Hacer hueco")); look ("hueco"); shot (*e, dir, ("idioma-" + code + "-hueco").toRawUTF8()); press (tr ("Hacer hueco")); press (tr ("Complementar")); look ("complementar"); a->pair.zone = { PairData::Zone { Lead::own, 330, 0.5f }, PairData::Zone { Lead::other, 2300, 1 } }; look ("complementar"); shot (*e, dir, ("idioma-" + code + "-complementar").toRawUTF8()); a->pair = {}; press (tr ("Complementar")); a->setMic (l); press (tr ("Adaptar")); look ("adaptar"); shot (*e, dir, ("idioma-" + code + "-adaptar").toRawUTF8()); press (tr ("Adaptar")); a->setMic (-1);
            for (auto* t : { "Tu micro engorda los graves de cerca", "Tu micro recoge menos agudos", "Tu micro suele destacar aquí" }) tr (t);
            for (int i = 0; i < a->getNumPrograms(); ++i) { a->getProgramName (i); a->getProgramGroup (i); a->getProgramTip (i); } for (const auto& k : instruments()) { tr (k.name); if (*k.group) tr (k.group); } auto fresh = make(); int blank = 0; for (auto* q : fresh->getParameters()) if (q->getName (64).isEmpty()) ++blank;
            check (blank == 0 && tight.isEmpty(), ("idioma " + code + ": nombres y botones que caben " + tight).toRawUTF8(), l);
        }
        juce::String gaps; for (auto& m : lang::missing()) gaps << "[" << juce::String::fromUTF8 (m.c_str()) << "] "; check (gaps.isEmpty(), ("ningún texto sin traducir " + gaps).toRawUTF8());
        for (const auto& r : lang::texts) for (int l = 0; l < lang::count; ++l) if (r.text[l] == nullptr || *r.text[l] == 0) { check (false, r.text[0], l); break; }
        lang::choose (lang::de); check (prefs::get ("idioma") == "de", "el idioma elegido queda guardado"); lang::choose (lang::es); winsize::remember ("Matiz", 150); check (winsize::preferred ("Matiz") == 150 && prefs::get ("idioma") == "es", "   y el tamaño también"); prefs::folder().deleteRecursively();
    }

    { // Ratón sobre la gráfica: crear, arrastrar, varias a la vez, agarrar un pico, dibujar
        auto a = make(); a->setCurrentProgram (0); render (*a, in, 512, false, nullptr, true); std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); auto& g = e->view->graph; const auto pl = g.plotArea(); const auto src = juce::Desktop::getInstance().getMainMouseSource(); const auto left = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
        const auto ev = [&] (juce::Point<float> p, juce::Point<float> down, juce::ModifierKeys m, bool moved) { return juce::MouseEvent (src, p, m, 0, 0, 0, 0, 0, &g, &g, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, moved); };
        const auto X = [&] (double hz) { return pl.getX() + pl.getWidth() * (float) (std::log (hz / kMinHz) / std::log (kMaxHz / kMinHz)); }; const auto Y = [&] (float db) { return pl.getCentreY() - db / 12 * pl.getHeight() * 0.46f; };
        const auto drag = [&] (juce::Point<float> f, juce::Point<float> t2, juce::ModifierKeys m) { g.mouseMove (ev (f, f, {}, false)); g.mouseDown (ev (f, f, m, false)); for (int i = 1; i <= 40; ++i) g.mouseDrag (ev (f + (t2 - f) * (i / 40.0f), f, m, true)); g.mouseUp (ev (t2, f, m, true)); };
        g.mouseDoubleClick (ev ({ X (1000), Y (4) }, { X (1000), Y (4) }, left, false)); check (g.selection.size() == 1 && std::abs (a->getBand (0, fGain) - 4) < 0.1 && std::abs (a->getBand (0, fHz) - 1000) < 5, "ratón: doble clic crea la banda donde se pulsa", a->getBand (0, fHz));
        drag ({ X (1000), Y (4) }, { X (3000), Y (-6) }, left); check (std::abs (a->getBand (0, fHz) - 3000) < 30 && std::abs (a->getBand (0, fGain) + 6) < 0.1, "ratón: arrastrar mueve frecuencia y ganancia", a->getBand (0, fGain));
        g.mouseDoubleClick (ev ({ X (300), Y (-5) }, { X (300), Y (-5) }, left.withFlags (juce::ModifierKeys::altModifier), false)); check (a->readBand (1).isDynamic() && std::abs (a->getBand (1, fRange) + 5) < 0.1, "ratón: Alt + doble clic crea una dinámica", a->getBand (1, fRange));
        drag ({ X (100), Y (10) }, { X (9000), Y (-11) }, left); check (g.selection.size() == 2, "ratón: recuadro selecciona varias", g.selection.size()); g.deleteSelected(); check (a->getBand (0, fOn) < 0.5f && a->getBand (1, fOn) < 0.5f, "borrar lo seleccionado");
        g.sketching = true; const juce::Point<float> s0 (X (30), Y (0)); g.mouseDown (ev (s0, s0, left, false)); for (int i = 0; i <= 200; ++i) { const double hz = 30 * std::pow (500.0, i / 200.0), o = std::log2 (hz / 400), o2 = std::log2 (hz / 5000); const juce::Point<float> q (X (hz), Y ((float) (-6 * std::exp (-o * o) + 5 * std::exp (-o2 * o2)))); g.mouseDrag (ev (q, s0, left, true)); } g.mouseUp (ev ({ X (15000), Y (0) }, s0, left, true));
        double at400 = 0, at5k = 0; int n = 0; for (int b = 0; b < kBands; ++b) { const auto x = a->readBand (b); if (x.on) { ++n; at400 += Engine::bandDb (x, 400); at5k += Engine::bandDb (x, 5000); } } check (n > 0 && n <= 6 && std::abs (at400 + 6) < 1 && std::abs (at5k - 5) < 1, "dibujar a mano: la curva sale como el trazo (dB a 400 Hz)", at400); shot (*e, dir, "dibujada");
    }

    // Interfaz
    const auto gt = guitar (in.getNumSamples());
    {
        auto a = make(); render (*a, in, 512, false, nullptr, true); std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); shot (*e, dir, "vacio");
        a->setCurrentProgram (2); render (*a, in, 512, false, nullptr, true); e->refresh(); e->view->graph.select ({ 2 }); shot (*e, dir, "espectral"); a->setCurrentProgram (1); render (*a, in, 512, false, nullptr, true); e->refresh(); a->setBand (2, fFree, 1); e->view->graph.select ({ 2 }); shot (*e, dir, "dinamica"); e->view->graph.select ({ 0 }); a->viewOptions.set ("keys", 1); e->view->graph.resized(); a->setParam (ParamIDs::phase, 2); shot (*e, dir, "corte-teclado");
    }
    { // Complementar: dos guitarras parecidas, cada una con su Matiz y la otra en la cadena lateral
        Audio other (1, gt.getNumSamples()); { const int shift = 7000; for (int i = 0; i < other.getNumSamples(); ++i) other.setSample (0, i, 0.8f * gt.getSample (0, juce::jmax (0, i - shift))); juce::IIRFilter f; f.setCoefficients (juce::IIRCoefficients::makePeakFilter (48000, 1800, 0.7, 1.5f)); f.processSamples (other.getWritePointer (0), other.getNumSamples()); }
        const auto count = [] (MatizProcessor& q) { int n = 0; for (int b = 0; b < kBands; ++b) n += q.getBand (b, fOn) > 0.5f; return n; }; const auto at = [] (MatizProcessor& q, double hz) { double d = 0; for (int b = 0; b < kBands; ++b) if (const auto x = q.readBand (b); x.on) d += Engine::bandDb (x, hz); return d; };
        for (const bool seen : { true, false }) // la otra instancia a la vista, o en otro proceso
        {
            auto a = make(); juce::AudioProcessor::TrackProperties tp; tp.name = juce::String ("Guitarra izquierda"); a->updateTrackProperties (tp); auto b = seen ? make() : nullptr; if (seen) { tp.name = juce::String ("Guitarra derecha"); b->updateTrackProperties (tp); render (*b, other, 512, false, nullptr, true); }
            std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); const auto find = [&] (MatizEditor& w, const char* t) { juce::TextButton* f = nullptr; for (auto* x : w.view->getChildren()) if (auto* q = dynamic_cast<juce::TextButton*> (x); q != nullptr && q->isVisible() && q->getButtonText() == t) f = q; return f; };
            check (a->updatePair() == MatizProcessor::PairState::waiting, seen ? "complementar: sin otra pista, espera" : "complementar sin ver la otra instancia"); find (*e, "Complementar")->onClick(); if (seen) shot (*e, dir, "complementar-espera");
            const auto dry = render (*a, gt, 512, false, &other, true); e->refresh(); check (a->pair.valid() && count (*a) == 0 && find (*e, "Aplicar") != nullptr, "   propone y no cambia nada hasta Aplicar"); check ((a->pairMate() == b.get()), "   encuentra sola la otra pista si está a la vista"); shot (*e, dir, seen ? "complementar" : "complementar-sin-ver");
            Band mine; mine.on = true; mine.freq = 777; mine.gain = 1; a->addBand (mine); a->tick(); find (*e, "Aplicar")->onClick(); a->tick(); e->refresh(); check (a->canResetPair() && count (*a) >= 2 && find (*e, "Aplicar") == nullptr && find (*e, "Restablecer")->isEnabled(), "   aplicar pone su mitad y deja ajustar", count (*a));
            if (! seen)
            {
                shot (*e, dir, "complementar-falta-la-otra"); b = make(); check (a->pairPending() && b->checkPairOffer (false) && ! a->checkPairOffer (false), "   deja la otra mitad preparada, y no se la ofrece a sí misma"); std::unique_ptr<MatizEditor> f (dynamic_cast<MatizEditor*> (b->createEditor())); f->refresh(); f->refresh(); find (*f, "Complementar")->onClick(); shot (*f, dir, "complementar-otra-mitad");
                find (*f, "Aplicar")->onClick(); check (! a->pairPending() && b->canResetPair(), "   la otra pista la recoge con dos clics");
            }
            for (int z = 0; z < 2; ++z) { const auto r = pairResult (a->pair, z); const double hz = a->pair.zone[(size_t) z].hz; check (pairResult (b->pair, z).own == r.other && std::abs (at (*b, hz) - r.other) < 0.8, "   las dos mitades encajan (dB en la otra)", at (*b, hz)); }
            const float g1 = std::abs (pairResult (a->pair, 0).own); a->setPairAmount (2); check (std::abs (pairResult (a->pair, 0).own) >= g1 && (! seen || b->pair.amount == 2), "   Fuerte se oye al momento, en las dos si se ven", pairResult (a->pair, 0).own); a->setLead (1, Lead::none); check (pairResult (a->pair, 1).what == PairResult::What::off && a->canResetPair(), "   se puede usar solo una zona"); a->setLead (1, Lead::own); a->setLead (0, Lead::other);
            check (pairBand (a->pair, 1).gain > 0 && pairBand (a->pair, 0).gain < 0, "   se le puede dar la vuelta"); if (seen) shot (*e, dir, "complementar-aplicado"); a->tick();
            juce::MemoryBlock st; a->getStateInformation (st); { auto z = make(); z->setStateInformation (st.getData(), (int) st.getSize()); check (z->canResetPair() && z->pair.zone[1].lead == Lead::own && std::abs (z->pair.zone[1].hz - a->pair.zone[1].hz) < 0.1 && z->pair.amount == 2, "   el proyecto lo recuerda"); }
            a->resetPair(); check (count (*a) == 1 && ! a->canResetPair() && (! seen || count (*b) == 0), "   Restablecer quita solo lo suyo, en las dos si se ven", count (*a)); a->tick(); a->undo(); check (a->canResetPair(), "   y Deshacer lo devuelve");
        }
        { auto a = make(); render (*a, gt, 512, false, &gt, true); check (a->updatePair() == MatizProcessor::PairState::copy, "   avisa si por la lateral llega la misma pista"); }
        { // Sonido: medido en el audio, la separación aparece donde se dijo
            auto a = make(), b = make(); render (*b, other, 512, false, nullptr, true); render (*a, gt, 512, false, &other, true); a->updatePair(); a->setPairAmount (2); a->applyPair(); double hz = 0; for (double f0 : { 110., 164.8, 220., 277.2 }) for (int h = 1; h < 24; ++h) if (std::abs (std::log (f0 * h / a->pair.zone[0].hz)) < std::abs (std::log (juce::jmax (1.0, hz) / a->pair.zone[0].hz))) hz = f0 * h; // la nota más cercana al centro
            const auto note = [&] (const Audio& x) { double re = 0, im = 0; const int n = x.getNumSamples(); for (int i = 0; i < n; ++i) { const double w = x.getSample (0, i) * (0.5 - 0.5 * std::cos (2 * kPi * i / n)); re += w * std::cos (2 * kPi * hz * i / 48000); im += w * std::sin (2 * kPi * hz * i / 48000); } return 10 * std::log10 (re * re + im * im); };
            const double d0 = note (gt) - note (other); const auto x = render (*a, gt, 512, true), y = render (*b, other, 512, true); const double want = at (*a, hz) - at (*b, hz), got = note (x) - note (y) - d0; check (std::abs (got - want) < 0.3 && std::abs (got) > 3, "   medido en el audio: separación en medios graves (dB)", got);
        }
        prefs::folder().getChildFile ("complementar.xml").deleteFile();
    }
    {
        // Guitarra con la voz por la cadena lateral: la propuesta sale sola y no cambia nada hasta aceptarla
        auto a = make(); auto v = in, g = gt; v.applyGain (0.06f / v.getRMSLevel (0, 0, v.getNumSamples())); g.applyGain (0.1f / g.getRMSLevel (0, 0, g.getNumSamples())); const auto out = render (*a, g, 512, false, &v, true);
        double d = 0; for (int i = 0; i < g.getNumSamples(); ++i) d = juce::jmax (d, (double) std::abs (out.getSample (0, i) - g.getSample (0, i))); check (a->unmasker.getState() == Unmasker::State::ready, "hacer hueco: propone solo, sin pulsar nada", (double) a->unmasker.proposals.size()); check (d == 0, "   ...y no toca el sonido hasta aceptarlo", d);
        std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (a->createEditor())); shot (*e, dir, "hacer-hueco");
        { // Restablecer está siempre en la tarjeta: apagado si no hay nada que quitar, y tras aplicar y reabrir
            const auto find = [&] (const char* t) { juce::TextButton* f = nullptr; for (auto* c : e->view->getChildren()) if (auto* q = dynamic_cast<juce::TextButton*> (c); q != nullptr && q->isVisible() && q->getButtonText() == t) f = q; return f; }; const auto bandsOn = [&] { int k = 0; for (int x = 0; x < kBands; ++x) k += a->getBand (x, fOn) > 0.5f; return k; };
            Band mine; mine.on = true; mine.freq = 777; mine.gain = 0.5f; a->addBand (mine); a->tick(); e->refresh(); auto* r = find ("Restablecer"); check (r != nullptr && ! r->isEnabled(), "restablecer en Hacer hueco: a la vista y apagado antes de aplicar");
            find ("Aplicar")->onClick(); a->tick(); e->refresh(); const int all = bandsOn(); find ("Hacer hueco")->onClick(); e->refresh(); r = find ("Restablecer"); check (all > 1 && r != nullptr && r->isEnabled(), "   encendido tras aplicar y volver a abrir", all); shot (*e, dir, "hueco-restablecer");
            juce::MemoryBlock st; a->getStateInformation (st); auto z = make(); z->setStateInformation (st.getData(), (int) st.getSize()); check (z->canResetRoom() && ! z->canResetAdvice(), "   el proyecto recuerda qué puso Hacer hueco");
            r->onClick(); a->tick(); e->refresh(); check (bandsOn() == 1 && ! a->canResetRoom() && ! a->unmaskDone && find ("Aplicar") != nullptr, "   quita solo lo suyo y la propuesta vuelve a estar por aplicar", bandsOn()); a->undo(); a->tick(); check (bandsOn() == all && a->unmaskDone, "   y Deshacer lo devuelve", bandsOn()); a->resetRoom(); a->clearBands(); a->tick(); e->refresh();
        }
        const int n = a->applyProposals (a->unmasker.proposals); const auto after = render (*a, g, 512, false, &v, true); double c = 0; for (int i = 0; i < g.getNumSamples(); ++i) c = juce::jmax (c, (double) std::abs (after.getSample (0, i) - g.getSample (0, i))); check (n > 0 && c > 0.005, "   aceptada: la guitarra cede", c); shot (*e, dir, "hueco-aplicado");
        auto b = make(); render (*b, g, 512, false, &g, true); check (b->unmasker.getState() == Unmasker::State::copy, "«Cadena lateral: No» de Logic (copia de la pista): no propone");
        // Igualar: la guitarra hacia la voz
        const int made = b->matchTo (MatizProcessor::average (a->side), 8); check (made > 0, "igualar a una referencia: bandas", made); const auto before = matchTarget (MatizProcessor::average (b->input), MatizProcessor::average (a->side), 0.3f, 12); render (*b, g, 512, false, nullptr, true); auto now = b->post; now = Spectrum(); b->post = Spectrum(); render (*b, g, 512, false, nullptr, true);
        const auto left = matchTarget (MatizProcessor::average (b->post), MatizProcessor::average (a->side), 0.3f, 12); double s0 = 0, s1 = 0; for (int i = 10; i < kGrid - 10; ++i) { s0 += before[(size_t) i] * before[(size_t) i]; s1 += left[(size_t) i] * left[(size_t) i]; } check (s1 < s0 * 0.25, "   la diferencia de tono que queda (de 1)", std::sqrt (s1 / s0));
        // Varias pistas: editar otra desde aquí y cerrarla mientras se mira
        check (MatizProcessor::others (a.get()).size() == 1, "ve las otras pistas", MatizProcessor::others (a.get()).size()); std::unique_ptr<MatizEditor> f (dynamic_cast<MatizEditor*> (a->createEditor())); f->showNow (b.get()); check (&f->view->p == b.get(), "se ve la otra pista desde esta"); f->view->graph.select ({ 0 }); f->refresh(); b.reset(); check (&f->view->p == a.get(), "si se quita la otra pista, vuelve a la propia"); shot (*f, {}, "tras quitar la otra pista"); f.reset(); e.reset();
    }
    { // Hacer hueco escuchando directamente a otra pista, en canal mono y sin que llegue nada por la cadena lateral
        auto gp = make(), vp = make(); const auto name = [] (MatizProcessor& x, const char* t) { juce::AudioProcessor::TrackProperties tp; tp.name = juce::String (t); x.updateTrackProperties (tp); }; name (*gp, "coros"); name (*vp, "voz principal");
        auto v = in, g = gt; v.applyGain (0.06f / v.getRMSLevel (0, 0, v.getNumSamples())); g.applyGain (0.1f / g.getRMSLevel (0, 0, g.getNumSamples()));
        const auto mono = [] (MatizProcessor& x, bool side) { auto l = x.getBusesLayout(); l.inputBuses.getReference (0) = l.outputBuses.getReference (0) = juce::AudioChannelSet::mono(); l.inputBuses.getReference (1) = side ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled(); const bool ok = x.setBusesLayout (l); x.setRateAndBufferSizeDetails (48000, 512); x.prepareToPlay (48000, 512); return ok; };
        check (mono (*gp, true) && mono (*vp, false), "otra pista: canales mono");
        const auto play = [&] (MatizProcessor& a, MatizProcessor* b, bool swap) { Audio out (1, g.getNumSamples()); juce::MidiBuffer midi; int since = 0; for (int pos = 0, k = 0; pos + 512 <= g.getNumSamples(); pos += 512, ++k) { Audio x (juce::jmax (1, a.getTotalNumInputChannels()), 512), y (1, 512); x.clear(); x.copyFrom (0, 0, g, 0, pos, 512); y.copyFrom (0, 0, v, 0, pos, 512); const bool first = swap && (k % 3 == 0); if (b != nullptr && first) b->processBlock (y, midi); a.processBlock (x, midi); if (b != nullptr && ! first) b->processBlock (y, midi); out.copyFrom (0, pos, x, 0, 0, 512); if ((since += 512) >= 1600) { since = 0; a.tick(); if (b != nullptr) b->tick(); } } return out; };
        play (*gp, vp.get(), false); check (gp->unmasker.getState() == Unmasker::State::waiting && gp->sideSilent(), "   cadena lateral muda: espera y lo avisa");
        std::unique_ptr<MatizEditor> e (dynamic_cast<MatizEditor*> (gp->createEditor())); for (auto* c : e->view->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->getButtonText() == "Hacer hueco") b->onClick(); shot (*e, dir, "hueco-sin-senal");
        gp->linkTo (vp.get()); const auto before = play (*gp, vp.get(), true); check (gp->unmasker.getState() == Unmasker::State::ready, "   eligiendo la pista, propone (propuestas)", (double) gp->unmasker.proposals.size()); shot (*e, dir, "hueco-otra-pista");
        { gp->listenPair(); play (*gp, vp.get(), true); check (gp->updatePair() == MatizProcessor::PairState::ready && gp->pairMate() == vp.get(), "   Complementar usa esa misma pista"); const int k = gp->applyPair(); check (k > 0 && vp->canResetPair(), "   y se aplica en las dos", k); gp->resetPair(); check (! gp->canResetPair() && ! vp->canResetPair(), "   y se quita de las dos"); }
        const int n = gp->applyProposals (gp->unmasker.proposals); const auto after = play (*gp, vp.get(), true); double d = 0; for (int i = 48000; i < g.getNumSamples() - 512; ++i) d = juce::jmax (d, (double) std::abs (after.getSample (0, i) - before.getSample (0, i))); check (n > 0 && d > 0.005, "   aplicada: cede cuando suena la otra", d);
        const auto alone = play (*gp, nullptr, false); double r = 0; for (int i = 96000; i < g.getNumSamples() - 512; ++i) r = juce::jmax (r, (double) std::abs (alone.getSample (0, i) - before.getSample (0, i))); check (r < 0.002, "   y si la otra se para, deja de ceder", r);
        juce::MemoryBlock st; gp->getStateInformation (st); auto z = make(); z->setStateInformation (st.getData(), (int) st.getSize()); z->tick(); check (z->isLinked() && z->linkedTrack() == "voz principal", "   el proyecto recuerda la pista"); mono (*z, true); play (*z, vp.get(), false); check (z->side.seconds > 2, "   y la vuelve a escuchar al reabrir", z->side.seconds);
        e.reset(); vp.reset(); play (*gp, nullptr, false); check (gp->isLinked(), "   quitar la otra pista no rompe nada"); auto w = make(); name (*w, "voz principal"); mono (*w, false); gp->tick(); play (*gp, w.get(), false); check (! gp->sideSilent(), "   y si vuelve, la reconoce"); gp->linkTo (nullptr); check (! gp->isLinked(), "   se puede volver a la cadena lateral");
    }
    { // Complementar sin cadena lateral: la otra pista elegida a mano
        auto a = make(), b = make(); Audio o = in; o.applyGain (0.1f / o.getRMSLevel (0, 0, o.getNumSamples())); a->setPairMate (b.get()); a->listenPair(); render (*b, o, 512, false, nullptr, true); render (*a, gt, 512, false, nullptr, true);
        check (a->updatePair() == MatizProcessor::PairState::ready && a->applyPair() + (int) b->canResetPair() > 1, "complementar eligiendo la otra pista, sin cadena lateral");
    }
    std::printf ("%d fallos\n", failures); return failures ? 1 : 0;
}
