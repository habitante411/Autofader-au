// Procesa audio en bruto (float32 intercalado) con el motor de Terso.
// Uso: terso-cli entrada.f32 salida.f32 sr canales [clave=valor ...] [cuts=archivo] [f0=archivo]
#include "dsp/TersoEngine.h"
#include <chrono>
#include <cstdio>
#include <string>
int main (int argc, char** argv)
{
    if (argc < 5) { std::puts ("terso-cli in.f32 out.f32 sr ch [k=v]"); return 1; }
    const int sr = std::stoi (argv[3]), nc = std::stoi (argv[4]);
    terso::Settings s; std::string cutsFile; int block = 512;
    for (int i = 5; i < argc; ++i)
    {
        const std::string a = argv[i]; const auto e = a.find ('='); const auto k = a.substr (0, e), vs = a.substr (e + 1);
        if (k == "cuts") { cutsFile = vs; continue; }
        const float v = std::stof (vs);
        if (k == "amount") s.amount = v; else if (k == "sens") s.sensitivity = v; else if (k == "detail") s.detail = v;
        else if (k == "attack") s.attackMs = v; else if (k == "release") s.releaseMs = v; else if (k == "max") s.maxCutDb = v;
        else if (k == "sib") s.sibilance = v; else if (k == "low") s.lowHz = v; else if (k == "high") s.highHz = v;
        else if (k == "firm") s.firm = v > 0; else if (k == "live") s.live = v > 0; else if (k == "ms") s.midSide = v > 0;
        else if (k == "link") s.link = v; else if (k == "delta") s.delta = v > 0; else if (k == "mix") s.mix = v;
        else if (k == "block") block = (int) v; else { std::printf ("? %s\n", k.c_str()); return 1; }
    }
    std::vector<float> d; { FILE* f = std::fopen (argv[1], "rb"); if (! f) return 2; float b[4096]; size_t n; while ((n = std::fread (b, 4, 4096, f)) > 0) d.insert (d.end(), b, b + n); std::fclose (f); }
    const int n = (int) d.size() / nc;
    std::vector<std::vector<float>> c ((size_t) nc, std::vector<float> ((size_t) n));
    for (int i = 0; i < n; ++i) for (int j = 0; j < nc; ++j) c[(size_t) j][(size_t) i] = d[(size_t) (i * nc + j)];
    static terso::Engine eng; eng.prepare (sr); eng.setSettings (s);
    FILE* cf = cutsFile.empty() ? nullptr : std::fopen (cutsFile.c_str(), "wb");
    const auto t0 = std::chrono::steady_clock::now();
    for (int p = 0; p < n; p += block)
    {
        float* io[2] = { c[0].data() + p, nc > 1 ? c[1].data() + p : nullptr };
        eng.process (io, nc, std::min (block, n - p));
        if (cf) { float o[terso::Engine::kMaxBands + 2]; for (int b = 0; b < terso::Engine::kMaxBands; ++b) o[b] = eng.uiCut[(size_t) b]; o[terso::Engine::kMaxBands] = eng.uiF0; o[terso::Engine::kMaxBands + 1] = eng.uiSib; std::fwrite (o, 4, terso::Engine::kMaxBands + 2, cf); }
    }
    const double el = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    std::printf ("latencia %d  cpu %.2f %%  perdida %.2f dB\n", eng.getLatency (s.live), 100.0 * el * sr / n, (double) eng.lossDb);
    if (cf) std::fclose (cf);
    for (int i = 0; i < n; ++i) for (int j = 0; j < nc; ++j) d[(size_t) (i * nc + j)] = c[(size_t) j][(size_t) i];
    FILE* f = std::fopen (argv[2], "wb"); std::fwrite (d.data(), 4, d.size(), f); std::fclose (f);
}
