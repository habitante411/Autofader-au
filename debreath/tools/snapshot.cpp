// Captura de la interfaz real sin abrir Logic: procesa un WAV con el plugin,
// crea el editor y guarda un PNG. Uso: debreath-snapshot entrada.wav salida.png [segundos] [escucha]

#include "PluginProcessor.h"
#include "PluginEditor.h"

int main (int argc, char** argv)
{
    if (argc < 3) { std::fprintf (stderr, "Uso: %s entrada.wav salida.png [segundos] [escucha]\n", argv[0]); return 2; }

    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]))));
    if (reader == nullptr) { std::fprintf (stderr, "No pude leer %s\n", argv[1]); return 1; }

    const double seconds = argc > 3 ? std::atof (argv[3]) : 8.6;
    const double fs = reader->sampleRate;
    const int block = 512;

    DeBreathProcessor proc;
    proc.setPlayConfigDetails (2, 2, fs, block);
    proc.prepareToPlay (fs, block);
    if (argc > 4 && std::atoi (argv[4]) != 0)
        if (auto* p = proc.getState().getParameter (ParamIDs::listen)) p->setValueNotifyingHost (1.0f);
    if (std::getenv ("DEBREATH_ESS") != nullptr) // captura con el de-esser activo
        for (auto id : { ParamIDs::essOn, ParamIDs::tkOn })
            if (auto* p = proc.getState().getParameter (id)) p->setValueNotifyingHost (1.0f);

    auto editor = std::unique_ptr<juce::AudioProcessorEditor> (proc.createEditor());
    auto* ed = dynamic_cast<DeBreathEditor*> (editor.get());

    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    const auto total = (juce::int64) juce::jmin ((double) reader->lengthInSamples, seconds * fs) + proc.getLatencySamples();
    int sinceRefresh = 0;
    for (juce::int64 pos = 0; pos < total; pos += block)
    {
        buf.clear();
        reader->read (&buf, 0, block, pos, true, true);
        proc.processBlock (buf, midi);
        if ((sinceRefresh += block) >= (int) (fs / 30.0)) { ed->refresh(); sinceRefresh = 0; }
    }
    ed->refresh();

    if (std::getenv ("DEBREATH_PAINT_BENCH") != nullptr)
    {
        // Mide lo que cuesta pintar la interfaz (gráfica completa) a escala 2 (Retina).
        juce::Image img (juce::Image::ARGB, editor->getWidth() * 2, editor->getHeight() * 2, true);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 30; ++i) { juce::Graphics g (img); g.addTransform (juce::AffineTransform::scale (2.0f)); editor->paintEntireComponent (g, true); }
        std::printf ("Pintar la interfaz entera: %.1f ms por fotograma\n", (juce::Time::getMillisecondCounterHiRes() - t0) / 30.0);
    }
    auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! png.writeImageToStream (image, stream)) { std::fprintf (stderr, "No pude escribir %s\n", argv[2]); return 1; }
    editor.reset();
    std::printf ("Captura guardada en %s\n", argv[2]);
    return 0;
}
