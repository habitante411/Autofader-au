// Plugin completo, como lo usa Logic: analizar, guardar, reabrir, bounce y ventana con el ratón.
// CrestaPluginTests [voz.wav salida.png]
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cstdio>

static int failures = 0;
#define CHECK(c, ...) do { if (! (c)) { ++failures; std::printf ("FALLO línea %d: ", __LINE__); std::printf (__VA_ARGS__); std::printf ("\n"); } } while (0)

struct Head : juce::AudioPlayHead
{
    std::int64_t pos = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setTimeInSamples (pos); p.setIsPlaying (playing); return p; }
};
static juce::AudioBuffer<float> run (CrestaProcessor& p, Head& h, const juce::AudioBuffer<float>& in, int block = 512)
{
    const int lat = p.getLatencySamples(), n = in.getNumSamples(); juce::AudioBuffer<float> out (2, n), b (2, block); juce::MidiBuffer m; h.pos = 0; h.playing = true;
    for (int at = 0; at < n + lat; at += block)
    {
        b.clear(); for (int c = 0; c < 2; ++c) if (at < n) b.copyFrom (c, 0, in, c, at, juce::jmin (block, n - at));
        p.processBlock (b, m); h.pos += block;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) if (const int o = at + i - lat; o >= 0 && o < n) out.setSample (c, o, b.getSample (c, i));
    }
    h.playing = false; b.clear(); p.processBlock (b, m); return out;
}
static float difference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b) { float d = 0; for (int c = 0; c < 2; ++c) for (int i = 0; i < a.getNumSamples(); ++i) d = juce::jmax (d, std::abs (a.getSample (c, i) - b.getSample (c, i))); return d; }

// Arrastre de ratón entre dos puntos de un componente.
static void drag (juce::Component& c, juce::Point<float> a, juce::Point<float> b, juce::ModifierKeys mods = {}, int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime(); auto src = juce::Desktop::getInstance().getMainMouseSource(); mods = mods.withFlags (juce::ModifierKeys::leftButtonModifier);
    const auto ev = [&] (juce::Point<float> p, bool moved) { return juce::MouseEvent (src, p, mods, 1.0f, 0, 0, 0, 0, &c, &c, now, a, now, clicks, moved); };
    c.mouseMove (ev (a, false)); c.mouseDown (ev (a, false)); if (a != b) { c.mouseDrag (ev ((a + b) / 2.0f, true)); c.mouseDrag (ev (b, true)); } c.mouseUp (ev (b, a != b)); if (clicks == 2) c.mouseDoubleClick (ev (a, false));
}
static juce::Component* named (juce::Component& c, const juce::String& t) { if (c.getTitle() == t) return &c; for (auto* k : c.getChildren()) if (auto* f = named (*k, t)) return f; return nullptr; }
static void save (juce::Component& c, const juce::String& path) { auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 2.0f); juce::File f (path); f.deleteFile(); juce::FileOutputStream s (f); juce::PNGImageFormat().writeImageToStream (img, s); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; prefs::folder() = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cresta-pruebas");
    const double fs = 48000; juce::AudioBuffer<float> take (2, (int) (fs * 12)); take.clear();
    if (argc > 2) { juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (argv[1]))); if (r != nullptr) { take.setSize (2, (int) r->lengthInSamples); r->read (&take, 0, take.getNumSamples(), 0, true, true); } }
    else for (int k = 0, wob = 0; k < 22; ++k, wob = (wob * 7 + 3) % 11) { const double db = k == 8 ? -7 : k == 15 ? -11 : -19 - (k % 3); for (int i = 0; i < (int) (0.3 * fs); ++i) { const double t = i / fs; const float v = (float) (std::pow (10, db / 20) * std::min ({ 1.0, t / 0.02, (0.3 - t) / 0.08 }) * std::sin (6.2831853 * (200 + 11 * k) * t)); for (int c = 0; c < 2; ++c) take.setSample (c, (int) ((0.5 + k * 0.5 + wob * 0.017) * fs) + i, v); } }

    Head head; auto p = std::make_unique<CrestaProcessor>(); p->setPlayHead (&head); p->setPlayConfigDetails (2, 2, fs, 512); p->prepareToPlay (fs, 512);
    CHECK (p->getLatencySamples() == 12000, "latencia %d", p->getLatencySamples());
    CHECK (difference (run (*p, head, take), take) == 0, "sin analizar debe pasar intacto");
    { std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor()); if (argc > 2) save (*ed, juce::String (argv[2]).replace (".png", "-vacia.png")); }

    p->startAnalysis(); CHECK (difference (run (*p, head, take), take) == 0, "analizando debe pasar intacto"); p->finishAnalysis();
    const auto found = p->getAnalysis().peaks.size(); CHECK (argc > 2 ? found > 0 : found == 2, "picos: %d", (int) found);
    const auto y = run (*p, head, take); CHECK (difference (y, take) > 0.01f, "no baja nada"); CHECK (! p->audioChanged(), "dice que ha cambiado la toma");

    // Ventana: marquesina, arrastrar dB, bordes, umbral, doble clic, Suprimir y Deshacer.
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor()); auto* w = dynamic_cast<ui::WaveView*> (named (*ed, "Onda y picos")); CHECK (w != nullptr, "sin onda"); if (w == nullptr) return 1;
        if (argc > 2) { w->setVisible (8300, 7000); w->selectOnly (p->getAnalysis().peaks[juce::jmin ((size_t) 15, found - 1)].top, false); save (*ed, argv[2]); }
        w->setVisible (0, 12000); const auto peaks = [&]() -> const std::vector<cresta::Peak>& { return p->getAnalysis().peaks; }; const float mid = 211; const auto x = [&] (double ms) { return w->xFor (ms); }; const auto& e = p->getEnvelope(); juce::ignoreUnused (e);
        if (argc <= 2)
        {
            const auto k = peaks()[0]; const float c = x ((double) (k.start + k.end) / 2);
            drag (*w, { c, mid + 60 }, { c, mid + 100 }); CHECK (std::abs (peaks()[0].userDb - (std::round ((k.recommendedDb + 2) * 10) / 10)) < 0.06f, "arrastrar dB: %.2f desde %.2f", peaks()[0].userDb, k.recommendedDb);
            drag (*w, { x ((double) k.end), mid }, { x ((double) k.end + 120), mid }); CHECK (std::abs ((double) peaks()[0].end - (double) k.end - 120) < 15, "borde derecho: %d", (int) (peaks()[0].end - k.end));
            drag (*w, { c, mid + 60 }, { c, mid + 60 }, {}, 2); CHECK (! peaks()[0].active, "doble clic desactiva"); p->undo(); CHECK (peaks()[0].active && peaks()[0].edited(), "deshacer");
            w->setTool (ui::WaveView::marquee); drag (*w, { x (1000), mid }, { x (1300), mid }); CHECK (peaks().size() == 3 && peaks()[0].added && peaks()[0].reduction (1) >= 1, "marquesina añade: %d", (int) peaks().size());
            drag (*w, { x (950), mid }, { x (1100), mid }, juce::ModifierKeys::altModifier); CHECK (peaks().size() == 2, "marquesina con Opción quita"); p->undo(); CHECK (peaks().size() == 3, "deshacer quitar");
            w->setTool (ui::WaveView::pointer); w->selectOnly (peaks()[2].top, false); CHECK (w->keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey)) && peaks().size() == 2, "Suprimir"); CHECK (! w->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)), "la barra espaciadora es de Logic");
            const float th = p->value (ids::threshold), yt = w->yFor (th, 1); drag (*w, { 3, yt }, { 3, w->yFor (-9, 1) }); CHECK (std::abs (p->value (ids::threshold) + 9) < 0.3f, "arrastrar umbral: %.1f", p->value (ids::threshold)); CHECK (peaks().size() == 2, "con umbral -9: %d", (int) peaks().size());
            drag (*w, { 3, w->yFor (-9, -1) }, { 3, w->yFor (th, -1) }); CHECK (std::abs (p->value (ids::threshold) - th) < 0.3f, "línea de abajo");
            std::vector<juce::MemoryBlock> states; 
        }
    }
    // Guardar, reabrir y bounce desde el primer bloque: mismo resultado.
    const auto before = run (*p, head, take); juce::MemoryBlock mb; p->getStateInformation (mb); std::printf ("Estado guardado: %d KB\n", (int) mb.getSize() / 1024);
    auto q = std::make_unique<CrestaProcessor>(); q->setPlayHead (&head); q->setStateInformation (mb.getData(), (int) mb.getSize()); q->setPlayConfigDetails (2, 2, fs, 1024); q->prepareToPlay (fs, 1024); q->setNonRealtime (true);
    CHECK (q->getAnalysis().peaks.size() == p->getAnalysis().peaks.size(), "picos al reabrir"); const auto d = difference (run (*q, head, take, 1024), before); CHECK (d < 1e-5f, "bounce distinto: %g", d);
    { std::unique_ptr<juce::AudioProcessorEditor> ed (q->createEditor()); CHECK (ed->getWidth() > 0, "ventana"); }
    // Desde el archivo: picos al momento, se coloca al reproducir, se guarda colocado y sigue a la región si se mueve.
    {
        auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("cresta-toma.wav"); wav.deleteFile();
        { auto s = std::make_unique<juce::FileOutputStream> (wav); std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (s.get(), fs, 2, 24, {}, 0)); s.release(); w->writeFromAudioSampleBuffer (take, 0, take.getNumSamples()); }
        const auto moved = [&] (int lead) { juce::AudioBuffer<float> b (2, take.getNumSamples() + lead); b.clear(); for (int c = 0; c < 2; ++c) b.copyFrom (c, lead, take, c, 0, take.getNumSamples()); return b; };
        auto f = std::make_unique<CrestaProcessor>(); f->setPlayHead (&head); f->setPlayConfigDetails (2, 2, fs, 512); f->prepareToPlay (fs, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (f->createEditor()); auto* target = dynamic_cast<juce::FileDragAndDropTarget*> (ed.get()); CHECK (target != nullptr && target->isInterestedInFileDrag ({ wav.getFullPathName() }) && ! target->isInterestedInFileDrag ({ "/a.txt" }), "arrastrar");
        const auto t0 = juce::Time::getMillisecondCounterHiRes(); target->filesDropped ({ wav.getFullPathName() }, 0, 0); std::printf ("Analizar %.0f s de archivo: %.0f ms\n", take.getNumSamples() / fs, juce::Time::getMillisecondCounterHiRes() - t0);
        CHECK (f->getAnalysis().peaks.size() == found && ! f->isPlaced(), "picos del archivo: %d", (int) f->getAnalysis().peaks.size()); if (argc > 2) save (*ed, juce::String (argv[2]).replace (".png", "-archivo.png"));
        const int lead = 48 * 2345 + 20; const auto track = moved (lead); CHECK (difference (run (*f, head, track), track) == 0, "sin colocar debe pasar intacto");
        // Como en Logic: el temporizador trabaja mientras suena.
        const auto listen = [&] (const juce::AudioBuffer<float>& in, double from, double secs) { juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; head.pos = (std::int64_t) (from * fs); head.playing = true; for (int k = 0; k < (int) (secs * fs / 512); ++k) { b.clear(); const int n = juce::jmin (512, in.getNumSamples() - (int) head.pos); if (n > 0) for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, c, (int) head.pos, n); f->processBlock (b, m); head.pos += 512; } for (int k = 0; k < 16; ++k) f->tick(); };
        listen (track, 2.0, 5.0); CHECK (f->isPlaced() && std::abs ((int) f->getEnvelope().startMs - 2345) <= 3, "colocado en %d", (int) f->getEnvelope().startMs);
        const auto out = run (*f, head, track); float top = 0, was = 0; for (int i = 0; i < out.getNumSamples(); ++i) { top = juce::jmax (top, std::abs (out.getSample (0, i))); was = juce::jmax (was, std::abs (track.getSample (0, i))); } CHECK (top < was * 0.85f && ! f->audioChanged(), "no baja los picos del archivo: %.3f de %.3f", top, was);
        juce::MemoryBlock s; f->getStateInformation (s); CrestaProcessor g; g.setPlayHead (&head); g.setStateInformation (s.getData(), (int) s.getSize()); g.setPlayConfigDetails (2, 2, fs, 512); g.prepareToPlay (fs, 512); g.setNonRealtime (true); CHECK (difference (run (g, head, track), out) < 1e-5f, "bounce del archivo");
        const auto later = moved (lead + 48 * 1700); for (double at : { 4.0, 7.0 }) listen (later, at, 5.0); CHECK (std::abs ((int) f->getEnvelope().startMs - 4045) <= 3 && ! f->audioChanged(), "región movida: %d", (int) f->getEnvelope().startMs);
        CHECK (! f->openFile (juce::File ("/no/existe.wav")) && f->problem.isNotEmpty() && f->getAnalysis().valid, "archivo que no existe"); wav.deleteFile();
    }
    // La ventana se abre al 100 %, también en proyectos de la 1.0 y la 1.1, y recuerda el tamaño elegido.
    if (winsize::fits (1200, 740) >= 150)
    {
        CrestaProcessor w; w.setPlayConfigDetails (2, 2, fs, 512); const auto width = [&] { std::unique_ptr<juce::AudioProcessorEditor> ed (w.createEditor()); return ed->getWidth(); };
        CHECK (width() == 1200, "se abre a %d", width());
        juce::MemoryBlock s; w.getStateInformation (s); auto xml = juce::AudioProcessor::getXmlFromBinary (s.getData(), (int) s.getSize()); xml->removeAttribute ("anchoVentana"); xml->setAttribute ("ventana", 600); juce::AudioProcessor::copyXmlToBinary (*xml, s); w.setStateInformation (s.getData(), (int) s.getSize()); CHECK (width() == 1200, "proyecto de la 1.1 se abre a %d", width());
        { std::unique_ptr<juce::AudioProcessorEditor> ed (w.createEditor()); ed->setSize (1500, 925); } w.getStateInformation (s); w.setStateInformation (s.getData(), (int) s.getSize()); CHECK (width() == 1500, "no recuerda el tamaño: %d", width());
    }
    else std::printf ("Pantalla pequeña: sin probar el tamaño de la ventana\n");
    q->setStateInformation ("basura", 6);
    std::printf (failures ? "%d fallos\n" : "Todo correcto\n", failures); return failures != 0;
}
