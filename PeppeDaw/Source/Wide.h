#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cmath>
#include "Project.h"
#include "Eq.h"

// Larghezza stereo. Lavora solo sulla differenza tra i due lati: la somma (quello che si sente in mono) non cambia mai.
class WideProcessor
{
public:
    void prepare (double sr)
    {
        rate = sr;
        const double ms[3] = { 2.9, 7.3, 12.7 };
        for (size_t k = 0; k < 3; ++k) ap[k].line.assign ((size_t) juce::jmax (8, (int) (ms[k] * 0.001 * sr)), 0.0f);
        reset();
    }
    void reset()
    {
        for (auto& a : ap) { std::fill (a.line.begin(), a.line.end(), 0.0f); a.pos = 0; }
        for (auto& z : zBass) z = {};
        zAir = {};
        first = true;
    }
    void set (const StereoWidth& w)            // sotto il lock del motore
    {
        if (w.bassFreq != now.bassFreq || ! madeBass)
        {
            bass[0] = Biquad::hp (rate, w.bassFreq, 0.7071);
            air = Biquad::hp (rate, 200.0, 0.7071);
            madeBass = true;
        }
        now = w;
    }
    bool active() const { return now.active() || width != 1.0f || spread != 0.0f; }

    void process (float* l, float* r, int n)
    {
        if (rate <= 0.0 || n <= 0) return;
        if (first) { width = now.width; spread = now.spread; bassMix = now.bassMono ? 1.0f : 0.0f; first = false; }
        const float dw = (now.width - width) / (float) n, ds = (now.spread - spread) / (float) n, db = ((now.bassMono ? 1.0f : 0.0f) - bassMix) / (float) n;
        const bool open = spread != 0.0f || now.spread != 0.0f, low = bassMix != 0.0f || now.bassMono;
        for (int i = 0; i < n; ++i)
        {
            width += dw; spread += ds; bassMix += db;
            const float m = 0.5f * (l[i] + r[i]);
            float s = 0.5f * (l[i] - r[i]);
            if (open)
            {
                float d = (float) tick (air, zAir, m);
                for (auto& a : ap) d = a.tick (d);
                s += d * spread * 0.8f;
            }
            s *= width;
            if (low)
            {
                const float h = (float) tick (bass[0], zBass[1], tick (bass[0], zBass[0], s));
                s += (h - s) * bassMix;
            }
            l[i] = m + s;
            r[i] = m - s;
        }
        width = now.width; spread = now.spread; bassMix = now.bassMono ? 1.0f : 0.0f;
    }

private:
    struct Z { double a = 0, b = 0; };
    static double tick (const Biquad& q, Z& z, double x)
    {
        const double y = q.b0 * x + z.a;
        z.a = q.b1 * x - q.a1 * y + z.b + 1.0e-20;
        z.b = q.b2 * x - q.a2 * y;
        return y;
    }
    struct AllPass
    {
        std::vector<float> line;
        size_t pos = 0;
        float tick (float x)
        {
            const float d = line[pos], v = x + 0.6f * d, y = d - 0.6f * v;
            line[pos] = v;
            if (++pos >= line.size()) pos = 0;
            return y;
        }
    };
    double rate = 0.0;
    StereoWidth now;
    std::array<AllPass, 3> ap;
    Biquad bass[1], air;
    Z zBass[2], zAir;
    bool madeBass = false, first = true;
    float width = 1.0f, spread = 0.0f, bassMix = 0.0f;
};
