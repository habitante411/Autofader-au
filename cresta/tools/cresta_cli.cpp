// cresta-cli entrada.f32 salida.f32 frecuencia [umbral dB o "auto"] [cantidad]
// Mono, float de 32 bits sin cabecera (ffmpeg -f f32le -ac 1). Hace las dos
// pasadas (analizar y reproducir) como en Logic, e imprime los picos.
#include "dsp/PeakEngine.h"
#include <cstdio>
#include <cstdlib>
using namespace cresta;
int main (int argc, char** argv)
{
    if (argc < 4) return 2;
    std::vector<float> x; float b[4096];
    FILE* f = std::fopen (argv[1], "rb"); if (! f) return 1;
    for (size_t r; (r = std::fread (b, 4, 4096, f)) > 0;) x.insert (x.end(), b, b + r);
    std::fclose (f);
    const int fs = std::atoi (argv[3]), block = 512;
    AnalysisSettings as; as.autoThreshold = argc < 5 || argv[4][0] == 'a'; if (! as.autoThreshold) as.thresholdDb = (float) std::atof (argv[4]);
    EngineSettings es; if (argc > 5) es.amount = (float) std::atof (argv[5]);
    PeakEngine e; e.prepare (fs, 1);
    const int lat = e.getLatencySamples();
    auto run = [&] { std::vector<float> y (x); y.resize (x.size() + (size_t) lat, 0.0f);
        for (size_t p = 0; p < y.size(); p += block) { float* c = y.data() + p; e.process (&c, 1, (int) std::min<size_t> (block, y.size() - p), (std::int64_t) p, es); }
        y.erase (y.begin(), y.begin() + lat); return y; };
    e.startCapture(); run();
    auto plan = std::make_unique<Plan>(); plan->env = e.finishCapture();
    const auto a = analyse (plan->env, as, {});
    std::printf ("ref %.1f  umbral %.1f  max %.1f  suaves %.1f  notas %d  picos %d\n", a.referenceDb, a.thresholdDb, a.maxDb, a.quietDb, a.notes, (int) a.peaks.size());
    for (auto& k : a.peaks) std::printf ("%7.2f s  %4d ms (-%d/+%d)  %6.1f dB  +%.1f  rec -%.1f\n", k.top / 1000.0, (int) (k.end - k.start), (int) (k.top - k.start), (int) (k.end - k.top), k.levelDb, k.excessDb, k.recommendedDb);
    plan->peaks = a.peaks; plan->referenceDb = a.referenceDb;
    e.prepare (fs, 1); e.publish (std::move (plan));
    const auto y = run();
    std::printf ("coinciden %d, no coinciden %d\n", e.getMatched(), e.getMismatched());
    f = std::fopen (argv[2], "wb"); std::fwrite (y.data(), 4, y.size(), f); std::fclose (f);
}
