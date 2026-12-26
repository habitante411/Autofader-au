// Pruebas del plugin completo, como lo usa Logic: instancia nueva desde el
// segundo 0, tiempo real y bounce, guardar y reabrir el proyecto.
// Uso: TersoPluginTests [voz.f32 (mono, 48 kHz)] [captura.png]
#include "PluginEditor.h"
#include <cstdio>

static int failures = 0;
static void check (bool ok, const char* what, double v = 0) { std::printf ("%s  %s  (%.4g)\n", ok ? "ok   " : "FALLO", what, v); if (! ok) ++failures; }

static juce::AudioBuffer<float> source (const juce::String& path)
{
    juce::MemoryBlock mb;
    if (path.isNotEmpty() && juce::File (path).loadFileAsData (mb))
    {
        const int n = juce::jmin ((int) (mb.getSize() / 4), 48000 * 20); juce::AudioBuffer<float> b (1, n);
        b.copyFrom (0, 0, static_cast<const float*> (mb.getData()), n); return b;
    }
    juce::AudioBuffer<float> b (1, 48000 * 4); double ph = 0; juce::Random r (4);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        ph += 160.0 * (1 + 0.01 * std::sin (i * 0.0007)) / 48000; double v = 0;
        for (int k = 1; k < 80; ++k) v += std::cos (2 * juce::MathConstants<double>::pi * k * ph) / k * (k == 19 ? 5.0 : 1.0);
        b.setSample (0, i, (float) (0.05 * v) + 0.001f * (r.nextFloat() - 0.5f));
    }
    return b;
}

static juce::AudioBuffer<float> render (TersoProcessor& p, const juce::AudioBuffer<float>& in, int block, bool offline)
{
    p.setNonRealtime (offline); p.setRateAndBufferSizeDetails (48000, block); p.prepareToPlay (48000, block);
    juce::AudioBuffer<float> out (2, in.getNumSamples()); juce::MidiBuffer midi;
    for (int pos = 0; pos < in.getNumSamples(); pos += block)
    {
        const int n = juce::jmin (block, in.getNumSamples() - pos);
        juce::AudioBuffer<float> b (juce::jmax (2, p.getTotalNumInputChannels()), n); b.clear();
        for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, in, 0, pos, n);
        p.processBlock (b, midi);
        for (int c = 0; c < 2; ++c) out.copyFrom (c, pos, b, c, 0, n);
    }
    return out;
}

static double diff (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    double m = 0; for (int i = 0; i < a.getNumSamples(); ++i) m = juce::jmax (m, (double) std::abs (a.getSample (0, i) - b.getSample (0, i))); return m;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto in = source (argc > 1 ? juce::String (argv[1]) : juce::String());
    const auto make = [] { return std::unique_ptr<TersoProcessor> (dynamic_cast<TersoProcessor*> (createPluginFilter())); };

    auto a = make();
    a->setParam (ParamIDs::amount, 55); a->setParam (ParamIDs::sibilance, 40); a->setParam (ParamIDs::release, 210);
    a->setParam (ParamIDs::node (1, "On"), 1); a->setParam (ParamIDs::node (1, "Hz"), 2900); a->setParam (ParamIDs::node (1, "Db"), 4);
    const auto live = render (*a, in, 128, false);
    check (a->getLatencySamples() == 1408, "latencia declarada en modo Estudio", a->getLatencySamples());
    auto b = make(); juce::MemoryBlock st; a->getStateInformation (st); b->setStateInformation (st.getData(), (int) st.getSize());
    const auto bounce = render (*b, in, 1024, true);
    check (diff (live, bounce) == 0.0, "reabrir el proyecto y hacer bounce = lo mismo que sonaba", diff (live, bounce));
    a->reset(); const auto again = render (*a, in, 512, false);
    check (diff (live, again) == 0.0, "volver al principio y reproducir = igual", diff (live, again));
    double chg = 0; for (int i = 1408; i < in.getNumSamples(); ++i) chg += std::abs (live.getSample (0, i) - in.getSample (0, i - 1408));
    check (chg > 0.5, "el plugin actúa", chg);

    a->switchSlot(); check (std::abs (a->getParam (ParamIDs::amount) - 30) < 0.01, "A/B: B empieza con los valores de partida", a->getParam (ParamIDs::amount));
    a->getStateInformation (st); auto c = make(); c->setStateInformation (st.getData(), (int) st.getSize());
    check (c->getSlot() == 1, "el juego activo se guarda"); c->switchSlot();
    check (std::abs (c->getParam (ParamIDs::amount) - 55) < 0.01, "y el otro juego también", c->getParam (ParamIDs::amount));

    auto d = make(); d->setParam (ParamIDs::mode, 1); const auto direct = render (*d, in, 64, false);
    check (d->getLatencySamples() == 0, "Directo declara latencia 0", d->getLatencySamples());
    d->setParam (ParamIDs::bypass, 1); const auto by = render (*d, in, 64, false); double e = 0;
    for (int i = 0; i < in.getNumSamples(); ++i) e = juce::jmax (e, (double) std::abs (by.getSample (1, i) - in.getSample (0, i)));
    check (e == 0, "bypass exacto", e);
    for (int i = 0; i < d->getNumPrograms(); ++i) { d->setCurrentProgram (i); }
    check (d->getProgramName (0).isNotEmpty(), "presets de fábrica", d->getNumPrograms());

    check (d->getProgramName (TersoProcessor::micPresetsStart).startsWith ("TLM 102"), "los presets de micro empiezan donde dice el menú");
    d->setCurrentProgram (TersoProcessor::micPresetsStart + 1);
    check (d->currentSettings().nodes[1].on && d->currentSettings().live, "un preset pone sus dos nodos y no cambia el modo", d->currentSettings().nodes[1].freq);
    // Con "presets" como tercer argumento: cuánto recorta cada uno con el audio dado.
    if (argc > 3)
        for (int i = 0; i < d->getNumPrograms(); ++i)
        {
            auto q = make(); q->setCurrentProgram (i); q->prepareToPlay (48000, 512); juce::MidiBuffer midi; std::vector<float> mx;
            for (int pos = 0; pos + 512 < in.getNumSamples(); pos += 512)
            {
                juce::AudioBuffer<float> buf (juce::jmax (2, q->getTotalNumInputChannels()), 512); buf.clear();
                for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, in, 0, pos, 512);
                q->processBlock (buf, midi); if (in.getRMSLevel (0, pos, 512) > 0.01f) mx.push_back (q->getEngine().uiMaxCut);
            }
            std::sort (mx.begin(), mx.end()); if (mx.empty()) continue;
            std::printf ("  %-36s mediana %.1f  p95 %.1f  perdida %.2f dB\n", q->getProgramName (i).toRawUTF8(), mx[mx.size() / 2], mx[mx.size() * 95 / 100], (double) q->getEngine().lossDb);
        }

    // Interfaz: se abre, recibe datos y se dibuja.
    auto g = make(); render (*g, in, 512, false);
    if (argc > 2 && juce::String (argv[2]).contains ("nodos"))
    {
        g->setCurrentProgram (1); g->setParam (ParamIDs::node (1, "On"), 1); g->setParam (ParamIDs::node (1, "Hz"), 1500); g->setParam (ParamIDs::node (1, "Db"), -7);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (g->createEditor());
    if (argc > 2)
    {
        g->prepareToPlay (48000, 1600); juce::MidiBuffer midi;
        for (int pos = 48000 * 7 / 2; pos + 1600 < juce::jmin (in.getNumSamples(), 48000 * 10); pos += 1600)
        {
            juce::AudioBuffer<float> buf (juce::jmax (2, g->getTotalNumInputChannels()), 1600); buf.clear();
            for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, in, 0, pos, 1600);
            g->processBlock (buf, midi);
            dynamic_cast<TersoEditor&> (*ed).refresh();
            if (pos > 48000 * 13 / 2 - 4800) break;
        }
    }
    const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    check (img.getWidth() == 2080, "la interfaz se dibuja", img.getWidth());
    if (argc > 2) { juce::File f (argv[2]); f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os); }
    ed.reset();
    std::printf ("%d fallos\n", failures);
    return failures ? 1 : 0;
}
