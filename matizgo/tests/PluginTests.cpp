// Pruebas del plugin completo, como lo usa Logic.
// Uso: MatizGoPluginTests [voz.f32 (mono, 48 kHz)] [carpeta para capturas]
#include "PluginEditor.h"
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
    lang::choose (lang::es); e->rebuild(); auto fresh = make(); { std::unique_ptr<Editor> w (dynamic_cast<Editor*> (fresh->createEditor())); w->setSize (Content::W, Content::H); shot (*w, dir, "vacio"); fresh->setSource (false); fresh->toggle (boomy); fresh->setParam ("bypass", 1); w->refresh(); shot (*w, dir, "instrumento-apagado"); }
    { e->setSize (Content::W * 5 / 4, Content::H * 5 / 4); e->refresh(); juce::Image page (juce::Image::ARGB, e->getWidth() * 2, e->getHeight() * 2, true); juce::Graphics g (page); g.addTransform (juce::AffineTransform::scale (2)); e->paintEntireComponent (g, true); const auto t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) { e->refresh(); juce::Graphics::ScopedSaveState keep (g); g.reduceClipRegion (e->getLocalBounds().withTrimmedLeft (e->getWidth() / 5)); e->paintEntireComponent (g, true); } std::printf ("info   pintar la ventana a 125 %%, pantalla Retina: %.1f ms\n", (juce::Time::getMillisecondCounterHiRes() - t0) / 20); }
    for (int s : { 50, 200 }) { e->setSize (Content::W * s / 100, Content::H * s / 100); shot (*e, dir, "tamano-" + juce::String (s)); check (f->viewW == Content::W * s / 100, "   el tamaño se guarda con el proyecto", f->viewW); }
    for (int m = 0; m < (int) mics::all().size(); ++m) for (int l = 0; l < 10; ++l) { lang::choose (l, false); micName (mics::all()[(size_t) m]); } check (lang::missing().empty(), "ningún texto sin traducción", (double) lang::missing().size()); for (auto& t : lang::missing()) std::printf ("      %s\n", t.c_str());
    e.reset(); prefs::folder().deleteRecursively(); std::printf (failures == 0 ? "\nTodo bien\n" : "\n%d FALLOS\n", failures); return failures != 0;
}
