#pragma once
#include <juce_dsp/juce_dsp.h>

// Ricampionatore a flusso (sinc con finestra di Kaiser). Il contenuto resta allineato:
// un campione d'uscita esce solo quando sono arrivati "half" campioni oltre il suo istante.
class StreamResampler
{
public:
    void prepare (double inRate, double outRate, int maxIn)
    {
        step = inRate / outRate;
        const double cut = juce::jmin (1.0, outRate / inRate);
        half = (int) std::ceil (16.0 / cut);
        table.assign ((size_t) ((phases + 1) * 2 * half), 0.0f);
        const double beta = 8.0, i0b = juce::dsp::SpecialFunctions::besselI0 (beta), fc = cut * 0.94;
        for (int p = 0; p <= phases; ++p)
        {
            double sum = 0.0;
            auto* row = table.data() + p * 2 * half;
            for (int k = 0; k < 2 * half; ++k)
            {
                const double x = (double) (k - half + 1) - (double) p / phases;      // distanza dal punto cercato
                const double w = 1.0 - (x / half) * (x / half);
                const double s = std::abs (x) < 1.0e-9 ? fc : std::sin (juce::MathConstants<double>::pi * fc * x) / (juce::MathConstants<double>::pi * x);
                const double v = w <= 0.0 ? 0.0 : s * juce::dsp::SpecialFunctions::besselI0 (beta * std::sqrt (w)) / i0b;
                row[k] = (float) v;
                sum += v;
            }
            for (int k = 0; k < 2 * half; ++k) row[k] /= (float) sum;
        }
        buf.assign ((size_t) (4 * half + maxIn + 8), 0.0f);
        reset();
    }

    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); filled = half; pos = half; }
    int delay() const { return half; }                 // in campioni d'ingresso
    int maxOut (int nIn) const { return (int) std::ceil (nIn / step) + 2; }

    int process (const float* in, int n, float* out)
    {
        std::memcpy (buf.data() + filled, in, sizeof (float) * (size_t) n);
        filled += n;
        int made = 0;
        for (;;)
        {
            const int c = (int) pos;
            if (c + half >= filled) break;
            const double f = (pos - c) * phases;
            const int p = (int) f;
            const float a = (float) (f - p);
            const auto* r0 = table.data() + p * 2 * half;
            const auto* r1 = r0 + 2 * half;
            const auto* x = buf.data() + c - half + 1;
            float s0 = 0.0f, s1 = 0.0f;
            for (int k = 0; k < 2 * half; ++k) { s0 += x[k] * r0[k]; s1 += x[k] * r1[k]; }
            out[made++] = s0 + a * (s1 - s0);
            pos += step;
        }
        const int drop = juce::jlimit (0, filled, (int) pos - half + 1);
        std::memmove (buf.data(), buf.data() + drop, sizeof (float) * (size_t) (filled - drop));
        filled -= drop;
        pos -= drop;
        return made;
    }

private:
    static constexpr int phases = 256;
    std::vector<float> table, buf;
    double step = 1.0, pos = 0.0;
    int half = 16, filled = 0;
};
