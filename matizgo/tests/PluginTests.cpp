// Pruebas del plugin completo, como lo usa Logic.
// Uso: MatizGoPluginTests [voz.f32 (mono, 48 kHz)] [carpeta para capturas]
#include "PluginEditor.h"
#include "shared/MicIcons.h"
#include <cstdio>
using namespace go;

static int failures = 0;
static void check (bool ok, const char* what, double v = 0) { std::printf ("%s  %-86s %.4g\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }
using Audio = juce::AudioBuffer<float>;

static Audio source (const juce::String& path)
{
    juce::MemoryBlock mb; if (path.isNotEmpty() && juce::File (path).loadFileAsData (mb)) { const int n = juce::jmin ((int) (mb.getSize() / 4), 48000 * 12); Audio b (1, n); b.copyFrom (0, 0, static_cast<const float*> (mb.getData()), n); return b; }
    // Sin archivo: armónicos con un exceso claro en torno a 200 Hz y nada de aire
    Audio b (1, 48000 * 12); double ph = 0; for (int i = 0; i < b.getNumSamples(); ++i) { ph += 110.0 * (1 + 0.03 * std::sin (i * 0.0006)) / 48000; double v = 0; for (int k = 1; k < 60; ++k) v += std::sin (6.283185307 * ph * k) * std::pow (k, -1.0) * (k == 2 || k == 3 ? 10 : 1); b.setSample (0, i, (float) (0.05 * v * (0.4 + 0.6 * std::pow (std::sin (i * 0.00012), 2)))); }
    return b;
}
static Audio render (Processor& p, const Audio& in, int block, bool offline, bool tick, bool prepare = true)
{
    p.setNonRealtime (offline); if (prepare) { p.setRateAndBufferSizeDetails (48000, block); p.prepareToPlay (48000, block); } Audio out (2, in.getNumSamples()); juce::MidiBuffer midi; int since = 0;
    for (int at = 0; at < in.getNumSamples(); at += block) { const int n = juce::jmin (block, in.getNumSamples() - at); Audio b (2, n); for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, 0, at, n); p.processBlock (b, midi); for (int c = 0; c < 2; ++c) out.copyFrom (c, at, b, c, 0, n); if (tick && (since += n) >= 1600) { since = 0; p.tick(); } }
    return out;
}
static double diff (const Audio& a, const Audio& b) { double m = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i) m = juce::jmax (m, (double) std::abs (a.getSample (c, i) - b.getSample (c % b.getNumChannels(), i))); return m; }
static double rms (const Audio& a, int from) { return a.getRMSLevel (0, from, a.getNumSamples() - from); }
static void shot (Editor& e, const juce::String& dir, const juce::String& name, float scale = 1)
{
    for (int i = 0; i < 3; ++i) e.refresh(); const auto img = e.createComponentSnapshot (e.getLocalBounds(), true, scale); check (img.isValid(), ("captura " + name).toRawUTF8(), img.getWidth());
    if (dir.isNotEmpty()) { auto f = juce::File (dir).getChildFile (name + ".png"); f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os); }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init; const auto in = source (argc > 1 ? juce::String (argv[1]) : juce::String()); const juce::String dir = argc > 2 ? argv[2] : ""; prefs::folder() = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MatizGoPruebas" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30))); lang::choose (lang::es); // sin tocar las preferencias del usuario
    const auto make = [] { return std::unique_ptr<Processor> (dynamic_cast<Processor*> (createPluginFilter())); };

    { auto p = make(); check (p->getLatencySamples() == 0, "sin latencia"); const auto out = render (*p, in, 256, false, true); check (diff (out, in) < 1.0e-6, "recién abierto no cambia el sonido", diff (out, in)); check (p->heard() >= 1, "y ya ha oído la pista por si haces falta", p->heard()); }

    // Pulsar un problema antes de darle al play: ajuste suave ya, y a los 8 segundos el suyo
    auto p = make(); p->toggle (heavy); check (p->getAmount (heavy) == 100 && p->isPending (heavy) && p->getFix (heavy).level == Fix::Level::general, "sin haber oído nada: ajuste general y a la espera");
    render (*p, in, 256, false, true); check (! p->isPending (heavy) && p->getFix (heavy).level != Fix::Level::general, "tras 8 segundos se ajusta a la toma (Hz)", p->getFix (heavy).hz);
    p->toggle (noAir); check (! p->isPending (noAir), "con la pista ya oída responde al momento"); p->toggle (esses);

    // Guardar, reabrir y bounce
    juce::MemoryBlock st; p->mic = micCode (mics::all()[1]); p->getStateInformation (st); auto q = make(); q->setStateInformation (st.getData(), (int) st.getSize()); check (q->mic == p->mic && q->getFix (heavy).hz == p->getFix (heavy).hz && q->getAmount (noAir) == 100, "reabrir el proyecto conserva correcciones, cantidades y micro");
    const auto live = render (*p, in, 128, false, false), bounce = render (*q, in, 1024, true, false); check (diff (live, bounce) < 1.0e-6, "bounce = lo que sonaba", diff (live, bounce)); check (diff (live, in) > 0.005, "y de verdad corrige", diff (live, in));

    // Escuchar «antes» o «solo lo que cambia» nunca entra en el bounce
    q->monitor = Processor::Monitor::before; check (diff (bounce, render (*q, in, 1024, true, false)) == 0, "con «Antes» puesto, el bounce sale corregido");
    const auto a = render (*q, in, 256, false, false); const int late = 48000 * 6; LevelMatch m; m.prepare (48000); m.add (0, 0, a.getReadPointer (0), a.getNumSamples()); m.add (1, 0, live.getReadPointer (0), live.getNumSamples()); check (std::abs (m.update()) < 0.5, "«Antes» suena al mismo volumen que «Después» (dB de diferencia)", m.update());
    q->monitor = Processor::Monitor::change; const auto d = render (*q, in, 256, false, false); { double e = 0; for (int i = late; i < in.getNumSamples(); ++i) e = juce::jmax (e, (double) std::abs (d.getSample (0, i) - (live.getSample (0, i) - in.getSample (0, i)))); check (e < 1.0e-4, "«Solo lo que cambia» es la diferencia exacta", e); }
    q->monitor = Processor::Monitor::after; q->setParam ("bypass", 1); check (diff (render (*q, in, 256, false, false), in) < 1.0e-6, "bypass = sonido original"); q->setParam ("bypass", 0);
    for (int i = 0; i < kProblems; ++i) q->setParam (Processor::amountId (i), 0); check (diff (render (*q, in, 256, false, false), in) < 1.0e-6, "quitarlo todo = sonido original");
    { double worst = 0; for (int i = 0; i < kProblems; ++i) { auto r = make(); for (int k = 0; k < kProblems; ++k) r->setParam (Processor::amountId (k), 150); const auto o = render (*r, in, 512, true, false); worst = juce::jmax (worst, rms (o, late) / rms (in, late)); } check (std::isfinite (worst) && worst < 2, "todo al máximo: estable", worst); }

    // El micro elegido pesa en la corrección; sin micro, o en un proyecto de antes, todo suena igual
    {
        const auto take = [&] (const juce::String& code) { auto r = make(); if (code.isNotEmpty()) r->setMic (code); r->toggle (heavy); r->toggle (noAir); render (*r, in, 256, false, true); return r; };
        const auto code = [] (int i) { return micCode (mics::all()[(size_t) i]); }; const auto none = take ({}), card = take (code (0)), omni = take (code (1)), eight = take (code (2)), dyn = take (code (7)); const auto deep = [] (const Processor& r) { return r.activeBands()[(size_t) Processor::slotOf (heavy, 0)].gain; }; const auto high = [] (const Processor& r) { return r.activeBands()[(size_t) Processor::slotOf (noAir, 0)].gain; };
        check (deep (*eight) < deep (*card) && deep (*card) < deep (*none) && deep (*none) < deep (*omni), "figura de 8 > cardioide > sin micro > omni en graves", deep (*eight) / deep (*none)); check (none->getFix (noAir).level == Fix::Level::notFound || none->getFix (noAir).level == Fix::Level::empty ? high (*dyn) == high (*none) : high (*dyn) > high (*none), "dinámico: más aire si falta", high (*dyn) / high (*none));
        { auto r = make(); r->toggle (noAir); const auto plain = high (*r); r->setMic (code (7)); check (std::abs (high (*r) / plain - 1.2f) < 0.05f && r->effectOf (noAir).why != nullptr, "dinámico: cerca de un 20 % más de aire", high (*r) / plain); r->setMic ({}); check (high (*r) == plain, "«No sé cuál es»: como sin micro"); r->setCurrentProgram (16); check (r->mic.isNotEmpty() && r->effectOf (noAir).why == nullptr, "un preset de micro no lo cuenta dos veces"); }
        const auto sound = render (*none, in, 512, true, false); juce::MemoryBlock b; card->getStateInformation (b); auto again = make(); again->setStateInformation (b.getData(), (int) b.getSize()); check (diff (render (*again, in, 512, true, false), render (*card, in, 512, true, false)) == 0 && diff (render (*card, in, 512, true, false), sound) > 1.0e-4, "se guarda con el proyecto y se oye");
        auto xml = juce::AudioProcessor::getXmlFromBinary (b.getData(), (int) b.getSize()); xml->removeAttribute ("micShapes"); juce::AudioProcessor::copyXmlToBinary (*xml, b); auto old = make(); old->setStateInformation (b.getData(), (int) b.getSize()); check (old->mic == code (0) && diff (render (*old, in, 512, true, false), sound) == 0, "un proyecto de la 1.2 con micro elegido suena como antes");
        for (const auto& m : mics::all()) for (int p1 = 0; p1 < kProblems; ++p1) { const auto e = micEffect (m, (Problem) p1); if (e.weight < 0.8f || e.weight > 1.31f || (e.weight != 1) != (e.why != nullptr)) check (false, "efecto del micro fuera de lo previsto", e.weight); if (e.why != nullptr) for (int l = 0; l < 10; ++l) { lang::choose (l, false); tr (e.why); } } lang::choose (lang::es, false);
    }

    // Zonas: se suman a lo que haya; Solo y Mute solo se oyen
    {
        const auto energy = [] (const Audio& x, double lo, double hi) { double e = 0; int n = 0; for (double hz = lo; hz <= hi; hz *= 1.02, ++n) { const double w = juce::MathConstants<double>::twoPi * hz / 48000, c = 2 * std::cos (w); double s1 = 0, s2 = 0; const int from = x.getNumSamples() - 48000; for (int i = 0; i < 48000; ++i) { const double s = x.getSample (0, from + i) * (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / 48000)) + c * s1 - s2; s2 = s1; s1 = s; } e += s1 * s1 + s2 * s2 - c * s1 * s2; } return 10 * std::log10 (e / n + 1e-12); };
        Audio noise (2, 48000 * 4); juce::Random rnd (3); for (int i = 0; i < noise.getNumSamples(); ++i) { const float v = rnd.nextFloat() * 0.4f - 0.2f; noise.setSample (0, i, v); noise.setSample (1, i, v); }
        for (int z = 0; z < kZones; ++z)
        {
            const auto& at = zones[z]; const double mid = at.centre(), lo = z == 0 ? 30 : mid / 1.1, hi = z == 0 ? 50 : z == 6 ? 19000 : mid * 1.1, l2 = z == 6 ? 17000 : lo; auto r = make(); r->setParam (Processor::zoneId (z), 6); const auto up = render (*r, noise, 256, true, false); const double d = energy (up, l2, hi) - energy (noise, l2, hi); check (std::abs (d - 6) < 1, ("zona " + tr (at.name) + " +6 dB: sube").toRawUTF8(), d);
            r->setParam (Processor::zoneOnId (z), 0); check (diff (render (*r, noise, 256, true, false), noise) < 1.0e-6, "   apagada: sonido original", diff (render (*r, noise, 256, true, false), noise));
            auto s = make(); s->solo[(size_t) z] = true; const auto one = render (*s, noise, 256, false, false); double in1 = energy (one, l2, hi) - energy (noise, l2, hi), out1 = -99; for (int o = 0; o < kZones; ++o) if (std::abs (o - z) > 1) out1 = juce::jmax (out1, energy (one, zones[o].centre() / 1.1, zones[o].centre() * 1.1) - energy (noise, zones[o].centre() / 1.1, zones[o].centre() * 1.1)); check (std::abs (in1) < 1.5 && out1 < -40, "   Solo: deja esa y quita las demás", in1);
            auto k = make(); k->mute[(size_t) z] = true; const auto rest = render (*k, noise, 256, false, false); const double gone = energy (rest, l2, hi) - energy (noise, l2, hi); check (gone < -20, "   Mute: la quita", gone); check (diff (render (*k, noise, 256, true, false), noise) < 1.0e-6, "   y el bounce sale completo");
        }
        auto r = make(); for (auto& s : r->solo) s = true; check (diff (render (*r, noise, 256, false, false), noise) < 1.0e-6, "todas en Solo = todo"); r->toggle (heavy); r->setParam (Processor::zoneId (6), 4); juce::MemoryBlock b; r->getStateInformation (b); auto t = make(); t->setStateInformation (b.getData(), (int) b.getSize()); check (std::abs (t->zoneGain (6) - 4) < 0.01 && t->getAmount (heavy) == 100 && ! t->partial(), "reabrir conserva las zonas y vuelve sin Solo");
        t->setCurrentProgram (0); check (! t->zoneNow (6).on, "un preset pone las zonas a cero");
        ZoneListen flat; flat.prepare (48000); std::array<bool, kZones> open; open.fill (true); open[0] = false; Audio x (noise); float* q[] = { x.getWritePointer (0), x.getWritePointer (1) }; flat.process (q, 2, x.getNumSamples(), open); double worst = 0; for (int z = 2; z < kZones; ++z) worst = juce::jmax (worst, std::abs (energy (x, zones[z].lo, zones[z].hi * 0.95) - energy (noise, zones[z].lo, zones[z].hi * 0.95))); check (worst < 0.3, "con una zona callada, las demás suenan igual (dB)", worst);
    }

    // Presets, instrumento y «escúchala tú»
    for (int i = 0; i < p->getNumPrograms(); ++i) { auto r = make(); r->setCurrentProgram (i); const auto o = render (*r, in, 512, false, true); check (std::isfinite (rms (o, late)) && r->getProgramName (i).isNotEmpty() && r->isVoice() == (i < 9 || i > 11), ("preset " + r->getProgramName (i)).toRawUTF8(), rms (o, late)); }
    { auto r = make(); r->toggle (esses); r->setSource (false); check (r->getAmount (esses) == 0, "al pasar a instrumento se apaga lo que solo es de voz"); }
    auto f = make(); f->findOut(); check (f->isSearching(), "«escúchala tú» espera a oír la pista"); render (*f, in, 256, false, true); int on = 0; for (int i = 0; i < kProblems; ++i) on += f->getAmount (i) > 0; check (! f->isSearching() && on > 0 && on <= 3, "y enciende como mucho tres cosas", on);
    { auto r = make(); const char junk[] = "nada que ver"; r->setStateInformation (junk, sizeof junk); juce::MemoryBlock b; r->getStateInformation (b); check (b.getSize() > 0, "un estado dañado no rompe nada"); }

    // Ventana: diez idiomas y tamaños
    std::unique_ptr<Editor> e (dynamic_cast<Editor*> (f->createEditor())); e->setSize (Content::W, Content::H); e->refresh(); shot (*e, dir, "encontrado", dir.isEmpty() ? 1.0f : 2.0f);
    for (int l = 0; l < 10; ++l)
    {
        lang::choose (l); e->rebuild(); int gaps = 0; for (const auto& row : texts) { const auto key = juce::String (juce::CharPointer_UTF8 (row.text[0])); const auto t = tr (row.text[0]); if (t.isEmpty() || (l != 0 && row.text[0][0] != 0 && t == key && key.length() > 24)) ++gaps; for (auto* h : { "{1}", "{2}", "{3}" }) if (key.contains (h) != t.contains (h)) ++gaps; }
        check (gaps == 0, (lang::nativeName (l) + ": todo traducido y con sus números").toRawUTF8(), gaps); e->view().select (l % 2 ? (int) boomy : (int) heavy); if (dir.isNotEmpty()) shot (*e, dir, "idioma-" + juce::String (l));
    }
    lang::choose (lang::es); e->rebuild(); auto fresh = make(); { std::unique_ptr<Editor> w (dynamic_cast<Editor*> (fresh->createEditor())); w->setSize (Content::W, Content::H); shot (*w, dir, "vacio"); fresh->setMic (micCode (mics::all()[7])); w->refresh(); shot (*w, dir, "micro"); { auto menu = w->view().micMenu(); int i = 0; juce::Image img (juce::Image::ARGB, 800, 1240, true); juce::Graphics g (img); g.fillAll (juce::Colour (0xff1f2138)); g.addTransform (juce::AffineTransform::scale (2)); for (juce::PopupMenu::MenuItemIterator it (menu); it.next();) if (auto* row = dynamic_cast<juce::PopupMenu::CustomComponent*> (it.getItem().customComponent.get())) { int rw = 0, rh = 0; row->getIdealSize (rw, rh); row->setSize (390, rh); juce::Graphics::ScopedSaveState k (g); g.setOrigin (5, 8 + i++ * rh); row->paint (g); } check (i == (int) mics::all().size(), "menú de micros con sus dibujos", i); if (dir.isNotEmpty()) { auto file = juce::File (dir).getChildFile ("menu-micros.png"); file.deleteFile(); juce::FileOutputStream os (file); juce::PNGImageFormat().writeImageToStream (img, os); } } for (const auto& m : mics::all()) if (mics::typeIcon (juce::String (juce::CharPointer_UTF8 (m.type))).isEmpty() || mics::patternIcon (juce::String (juce::CharPointer_UTF8 (m.pattern))).isEmpty()) check (false, m.type); e->view().select (heavy); f->setMic (micCode (mics::all()[0])); shot (*e, dir, "micro-elegido"); f->setMic ({}); fresh->setParam (Processor::zoneId (1), -4.5f); fresh->setParam (Processor::zoneId (5), 3); fresh->mute[0] = true; fresh->mute[3] = true; w->view().spectrumView().setHover (5); shot (*w, dir, "zonas"); fresh->hearAll(); fresh->setSource (false); fresh->toggle (boomy); fresh->setParam ("bypass", 1); w->refresh(); shot (*w, dir, "instrumento-apagado"); }
    { // arrastrar una zona en el espectro mueve su mando
        auto r = make(); std::unique_ptr<Editor> w (dynamic_cast<Editor*> (r->createEditor())); auto& v = w->view().spectrumView(); const juce::Point<float> down { Graph::xOf (zones[4].centre(), (float) v.getWidth()), 200 }; const auto at = [&] (float y, bool moved) { const auto now = juce::Time::getCurrentTime(); return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { down.x, y }, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &v, &v, now, down, now, 1, moved); };
        const float unit = (float) v.getHeight() * 0.0288f; r->setParam (Processor::zoneOnId (4), 0); v.mouseDown (at (200, false)); v.mouseDrag (at (200 - 5 * unit, true)); v.mouseUp (at (200 - 5 * unit, true)); check (std::abs (r->zoneGain (4) - 5) < 0.11 && r->zoneOn (4) && std::abs (r->zoneGain (3)) < 0.001, "arrastrar hacia arriba en Presencia: +5 dB y se enciende", r->zoneGain (4)); v.mouseDown (at (200, false)); v.mouseDrag (at (900, true)); v.mouseUp (at (900, true)); check (std::abs (r->zoneGain (4) + 12) < 0.001, "hacia abajo: hasta el tope", r->zoneGain (4)); v.mouseDoubleClick (at (200, false)); check (std::abs (r->zoneGain (4)) < 0.001, "doble clic: a cero", r->zoneGain (4));
    }
    { // por partes, para saber qué cuesta
        auto& v = e->view(); juce::Image page (juce::Image::ARGB, Content::W * 5 / 2, Content::H * 5 / 2, true); const auto time = [&] (const char* what, juce::Component& c) { juce::Graphics g (page); g.addTransform (juce::AffineTransform::scale (2.5f)); c.paintEntireComponent (g, false); const auto t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) c.paintEntireComponent (g, false); std::printf ("info   %s: %.1f ms\n", what, (juce::Time::getMillisecondCounterHiRes() - t0) / 20); };
        time ("solo la gráfica", v.spectrumView()); { juce::Graphics g (page); g.addTransform (juce::AffineTransform::scale (2.5f)); const auto t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) v.spectrumView().draw (g); std::printf ("info   la gráfica sin imagen propia: %.1f ms\n", (juce::Time::getMillisecondCounterHiRes() - t0) / 20); } time ("solo el fondo, sin guardar", *v.getChildComponent (0));
    }
    { e->setSize (Content::W * 5 / 4, Content::H * 5 / 4); e->refresh(); juce::Image page (juce::Image::ARGB, e->getWidth() * 2, e->getHeight() * 2, true); juce::Graphics g (page); g.addTransform (juce::AffineTransform::scale (2)); e->paintEntireComponent (g, true); const auto t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) { e->refresh(); juce::Graphics::ScopedSaveState keep (g); g.reduceClipRegion (juce::Rectangle<int> (Content::W, Content::H).withTrimmedLeft (244).withTrimmedTop (58).withTrimmedBottom (298) * 5 / 4); /* lo que se repinta al sonar */ e->paintEntireComponent (g, true); } std::printf ("info   repintar la gráfica a 125 %%, pantalla Retina: %.1f ms\n", (juce::Time::getMillisecondCounterHiRes() - t0) / 20); }
    for (int s : { 50, 200 }) { e->setSize (Content::W * s / 100, Content::H * s / 100); shot (*e, dir, "tamano-" + juce::String (s)); check (f->viewW == Content::W * s / 100, "   el tamaño se guarda con el proyecto", f->viewW); }
    for (int m = 0; m < (int) mics::all().size(); ++m) for (int l = 0; l < 10; ++l) { lang::choose (l, false); micName (mics::all()[(size_t) m]); micNote (mics::all()[(size_t) m]); } check (lang::missing().empty(), "ningún texto sin traducción", (double) lang::missing().size()); for (auto& t : lang::missing()) std::printf ("      %s\n", t.c_str());
    e.reset(); prefs::folder().deleteRecursively(); std::printf (failures == 0 ? "\nTodo bien\n" : "\n%d FALLOS\n", failures); return failures != 0;
}
