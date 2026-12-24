#pragma once
#include <juce_core/juce_core.h>

// Esame di un plugin mentre lavora: cerca gli scatti che si ripetono a ogni blocco (il difetto che "gratta"
// e che a occhio non si vede) e misura quanto tempo usa. Non conserva nessun suono, solo numeri.
struct PluginExam
{
    static constexpr int bins = 16;
    struct Side
    {
        double acc[bins] {};
        juce::int64 blocks = 0;
        float x1 = 0.0f, x2 = 0.0f;

        void add (const float* x, int n)
        {
            const int step = n / bins;
            if (step >= 4)
            {
                float v[bins], sum = 0.0f, a = x1, b = x2;
                for (int k = 0; k < bins; ++k)
                {
                    float s = 0.0f;
                    for (int i = k * step; i < (k + 1) * step; ++i) { s += std::abs (x[i] - 2.0f * a + b); b = a; a = x[i]; }
                    v[k] = s; sum += s;
                }
                const float mean = sum / (float) bins;
                if (mean > 1.0e-5f * (float) step) { for (int k = 0; k < bins; ++k) acc[k] += v[k] / mean; ++blocks; }
            }
            if (n >= 2) { x1 = x[n - 1]; x2 = x[n - 2]; }
        }
        // 1.00 = suono regolare; da circa 1.15 in su c'e uno scatto sempre nello stesso punto del blocco
        double worst() const
        {
            double m = 0.0;
            for (auto a : acc) m = juce::jmax (m, a);
            return blocks > 0 ? m / (double) blocks : 0.0;
        }
    };
    Side in, out;
    juce::int64 blocks = 0, late = 0;
    double sumMs = 0.0, maxMs = 0.0, spanMs = 0.0;

    void time (double ms, double blockMs) { ++blocks; sumMs += ms; maxMs = juce::jmax (maxMs, ms); spanMs = blockMs; if (ms > blockMs) ++late; }

    juce::String describe() const
    {
        const double i = in.worst(), o = out.worst();
        juce::String s;
        s << "suono in entrata " << juce::String (i, 2) << ", in uscita " << juce::String (o, 2)
          << ", tempo medio " << juce::String (sumMs / (double) juce::jmax ((juce::int64) 1, blocks), 2) << " ms, massimo " << juce::String (maxMs, 1)
          << " ms su " << juce::String (spanMs, 1) << ", fuori tempo " << juce::String (late) << " volte su " << juce::String (blocks);
        if (out.blocks < 200) s << "  (troppo poco suono per giudicare)";
        else if (o > 1.15 && o > i * 1.12) s << "  <<< SCATTI A OGNI BLOCCO: li crea questo plugin";
        else if (i > 1.15) s << "  <<< scatti gia presenti prima di questo plugin";
        return s;
    }
};
