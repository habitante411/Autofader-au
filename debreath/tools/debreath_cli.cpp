// Procesa un WAV con el motor, para ajustar el detector con tomas reales sin
// abrir Logic.
//
//   debreath-cli entrada.wav salida.wav [--sens 50] [--red 9] [--fade 20] [--listen] [--room 0|1|2] [--roomdb 0] [--ess 6] [--esssens 50] [--nobreath] [--log detecciones.csv] [--features rasgos.csv]
//
// Lee WAV PCM de 16/24/32 bits o float de 32 bits; escribe float de 32 bits.
// La salida está alineada con la entrada (se descuenta la latencia).

#include "dsp/BreathEngine.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{
struct Wav { int channels = 0; double rate = 0; std::vector<std::vector<float>> data; };

uint32_t u32 (const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24); }
uint16_t u16 (const unsigned char* p) { return (uint16_t) (p[0] | (p[1] << 8)); }

bool readWav (const std::string& path, Wav& w)
{
    std::ifstream f (path, std::ios::binary);
    std::vector<unsigned char> b ((std::istreambuf_iterator<char> (f)), {});
    if (b.size() < 12 || std::memcmp (b.data(), "RIFF", 4) || std::memcmp (b.data() + 8, "WAVE", 4)) return false;

    int fmt = 0, bits = 0;
    size_t pos = 12;
    while (pos + 8 <= b.size())
    {
        const uint32_t size = u32 (&b[pos + 4]);
        const unsigned char* c = &b[pos + 8];
        if (! std::memcmp (&b[pos], "fmt ", 4))
        {
            fmt = u16 (c); w.channels = u16 (c + 2); w.rate = u32 (c + 4); bits = u16 (c + 14);
            if (fmt == 0xFFFE && size >= 26) fmt = u16 (c + 24); // WAVE_FORMAT_EXTENSIBLE
        }
        else if (! std::memcmp (&b[pos], "data", 4) && w.channels > 0)
        {
            const int bytes = bits / 8;
            const size_t frames = std::min<size_t> (size, b.size() - pos - 8) / (size_t) (bytes * w.channels);
            w.data.assign ((size_t) w.channels, std::vector<float> (frames));
            for (size_t i = 0; i < frames; ++i)
                for (int ch = 0; ch < w.channels; ++ch)
                {
                    const unsigned char* s = c + (i * (size_t) w.channels + (size_t) ch) * (size_t) bytes;
                    float v = 0;
                    if (fmt == 3 && bits == 32) std::memcpy (&v, s, 4);
                    else if (bits == 16) v = (int16_t) u16 (s) / 32768.0f;
                    else if (bits == 24) v = (float) ((int32_t) ((s[0] << 8) | (s[1] << 16) | ((uint32_t) s[2] << 24)) >> 8) / 8388608.0f;
                    else if (bits == 32) v = (float) ((int32_t) u32 (s)) / 2147483648.0f;
                    else return false;
                    w.data[(size_t) ch][i] = v;
                }
            return true;
        }
        pos += 8 + size + (size & 1);
    }
    return false;
}

bool writeWav (const std::string& path, const Wav& w)
{
    std::ofstream f (path, std::ios::binary);
    const uint32_t frames = (uint32_t) w.data[0].size(), dataBytes = frames * (uint32_t) w.channels * 4;
    auto put32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto put16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    f.write ("RIFF", 4); put32 (36 + dataBytes); f.write ("WAVEfmt ", 8);
    put32 (16); put16 (3); put16 ((uint16_t) w.channels); put32 ((uint32_t) w.rate);
    put32 ((uint32_t) w.rate * (uint32_t) w.channels * 4); put16 ((uint16_t) (w.channels * 4)); put16 (32);
    f.write ("data", 4); put32 (dataBytes);
    for (uint32_t i = 0; i < frames; ++i)
        for (int ch = 0; ch < w.channels; ++ch)
            f.write ((const char*) &w.data[(size_t) ch][i], 4);
    return (bool) f;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf (stderr, "Uso: %s entrada.wav salida.wav [--sens 50] [--red 9] [--fade 20] [--listen] [--room 0|1] [--roomdb 0] [--log f.csv]\n", argv[0]);
        return 2;
    }

    debreath::Settings s;
    std::string logPath, featPath;
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a == "--sens" && i + 1 < argc) s.sensitivity = std::stof (argv[++i]);
        else if (a == "--red" && i + 1 < argc) s.reductionDb = std::stof (argv[++i]);
        else if (a == "--fade" && i + 1 < argc) s.fadeMs = std::stof (argv[++i]);
        else if (a == "--listen") s.listenBreaths = true;
        else if (a == "--room" && i + 1 < argc) s.roomMode = std::stoi (argv[++i]);
        else if (a == "--roomdb" && i + 1 < argc) s.roomLevelDb = std::stof (argv[++i]);
        else if (a == "--ess" && i + 1 < argc) { s.essOn = true; s.essReductionDb = std::stof (argv[++i]); }
        else if (a == "--esssens" && i + 1 < argc) s.essSensitivity = std::stof (argv[++i]);
        else if (a == "--nobreath") s.breathsOn = false;
        else if (a == "--tk" && i + 1 < argc) { s.tkOn = true; s.tkReductionDb = std::stof (argv[++i]); }
        else if (a == "--tksens" && i + 1 < argc) s.tkSensitivity = std::stof (argv[++i]);
        else if (a == "--log" && i + 1 < argc) logPath = argv[++i];
        else if (a == "--features" && i + 1 < argc) featPath = argv[++i];
    }

    Wav in;
    if (! readWav (argv[1], in)) { std::fprintf (stderr, "No pude leer %s\n", argv[1]); return 1; }

    debreath::BreathEngine e;
    e.prepare (in.rate, in.channels);
    e.setSettings (s);
    const int latency = e.getLatencySamples();
    const size_t frames = in.data[0].size(), total = frames + (size_t) latency;

    Wav out = in;
    for (auto& ch : out.data) ch.resize (total, 0.0f);

    std::FILE* log = logPath.empty() ? nullptr : std::fopen (logPath.c_str(), "w");
    if (log) std::fprintf (log, "inicio_s,fin_s\n");
    bool inBreath = false;
    double breathStart = 0;
    int breaths = 0;

    std::FILE* feat = featPath.empty() ? nullptr : std::fopen (featPath.c_str(), "w");
    if (feat) std::fprintf (feat, "t_s,nivel_db,voz_db,fondo_db,periodicidad,planitud,sibilancia_db,sonora,candidata,sala_db\n");
    long long lastHop = 0;

    std::vector<float*> ptrs ((size_t) in.channels);
    for (size_t pos = 0; pos < total; ++pos)
    {
        for (int ch = 0; ch < in.channels; ++ch) ptrs[(size_t) ch] = &out.data[(size_t) ch][pos];
        e.process (ptrs.data(), in.channels, 1);

        if (feat && e.getHopsDone() != lastHop && pos + 1 >= (size_t) e.getFrameSize())
        {
            lastHop = e.getHopsDone();
            const auto& f = e.getLastFeatures();
            const double centre = ((double) pos + 1 - e.getFrameSize() / 2) / in.rate;
            std::fprintf (feat, "%.4f,%.1f,%.1f,%.1f,%.3f,%.3f,%.1f,%d,%d,%.1f\n", centre, f.levelDb, e.getVoiceLevelDb(),
                          e.getFloorDb(), f.periodicity, f.flatness, f.sibilanceDb, f.voiced ? 1 : 0, f.candidate ? 1 : 0, e.getRoomLevelDb());
        }

        if (pos >= (size_t) latency)
        {
            const double t = (double) (pos - (size_t) latency) / in.rate;
            const bool b = e.getMask() > 0.5f;
            if (b && ! inBreath) { inBreath = true; breathStart = t; }
            if (! b && inBreath) { inBreath = false; ++breaths; if (log) std::fprintf (log, "%.3f,%.3f\n", breathStart, t); }
        }
    }
    if (log) std::fclose (log);
    if (feat) std::fclose (feat);

    for (auto& ch : out.data) ch.erase (ch.begin(), ch.begin() + latency);
    if (! writeWav (argv[2], out)) { std::fprintf (stderr, "No pude escribir %s\n", argv[2]); return 1; }

    std::printf ("%d respiraciones detectadas. Latencia del plugin: %.1f ms\n", breaths, 1000.0 * latency / in.rate);
    return 0;
}
