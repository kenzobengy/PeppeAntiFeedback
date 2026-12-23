#include "ResourceCheck.h"
#include "Lang.h"
#include <cmath>

using namespace juce;

bool slowComputer()
{
    const int mhz = SystemStats::getCpuSpeedInMegahertz();
    return SystemStats::getNumCpus() <= 4 && mhz > 0 && mhz <= 1700;
}

bool lightGraphics (PropertiesFile& st)
{
    const int v = st.getIntValue ("grafica_leggera", -1);
    return v >= 0 ? v == 1 : slowComputer();
}

ResourceSuggestion runResourceCheck (double cardRate)
{
    ResourceSuggestion r;
    r.cores = jmax (1, SystemStats::getNumCpus());
    r.ramMB = SystemStats::getMemorySizeInMegabytes();

    // prova di carico: catena di filtri simile a una traccia con plugin, per ~150 ms
    const int block = 512;
    float buf[block];
    for (int i = 0; i < block; ++i) buf[i] = std::sin ((float) i * 0.01f);
    float z1[8] = {}, z2[8] = {};
    const float b0 = 0.98f, b1 = -1.9f, b2 = 0.95f, a1 = -1.9f, a2 = 0.93f;

    const double t0 = Time::getMillisecondCounterHiRes();
    int64 samples = 0;
    while (Time::getMillisecondCounterHiRes() - t0 < 150.0)
    {
        for (int f = 0; f < 8; ++f)
            for (int i = 0; i < block; ++i)
            {
                const float x = buf[i];
                const float y = b0 * x + z1[f];
                z1[f] = b1 * x - a1 * y + z2[f];
                z2[f] = b2 * x - a2 * y;
                buf[i] = y * 0.999f + 1e-6f;
            }
        samples += block;
    }
    static volatile float sink = 0.0f;
    sink = buf[0] + buf[block - 1] + z1[3];   // impedisce al compilatore di saltare il calcolo
    const double secs = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    const double perSec = (double) samples / jmax (0.001, secs);
    // una traccia con plugin stimata come 25 di queste catene (8 filtri) a 48 kHz, su un solo core
    r.benchScore = perSec / (48000.0 * 25.0);

    int t = (int) std::floor (r.benchScore * 0.5);   // margine del 50%
    if (r.cores <= 2) t = jmin (t, 6);
    if (r.ramMB > 0 && r.ramMB <= 2048) t = jmin (t, 4);
    r.tracks = jlimit (2, 24, t);

    if (r.tracks <= 4)      { r.sampleRate = 44100.0; r.bits = 16; }
    else                    { r.sampleRate = 48000.0; r.bits = 24; }
    // la frequenza migliore e quella a cui la scheda sta gia lavorando
    const bool fromCard = cardRate == 44100.0 || cardRate == 48000.0 || cardRate == 88200.0 || cardRate == 96000.0;
    if (fromCard) r.sampleRate = cardRate;

    r.description = TR ("Processori: ") + String (r.cores)
                  + (r.ramMB > 0 ? TR ("   Memoria: ") + String (r.ramMB / 1024.0, 1) + " GB" : String())
                  + TR ("\nConsigliato: ") + String (r.tracks) + TR (" tracce, ")
                  + String (r.sampleRate / 1000.0, std::fmod (r.sampleRate, 1000.0) > 0.0 ? 1 : 0) + " kHz"
                  + (fromCard ? TR (" (come la scheda audio)") : "") + " / " + String (r.bits) + " bit";
    return r;
}
