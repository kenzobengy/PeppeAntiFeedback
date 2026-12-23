#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>
#include <complex>
#include "Project.h"

// EQ interno della traccia: pochi biquad, consumo minimo di CPU
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    static Biquad peak (double sr, double f, double q, double db)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2.0 * juce::MathConstants<double>::pi * f / sr;
        const double al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al / A;
        return { (1.0 + al * A) / a0, -2.0 * c / a0, (1.0 - al * A) / a0, -2.0 * c / a0, (1.0 - al / A) / a0 };
    }
    static Biquad hp (double sr, double f, double q)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * f / sr, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        return { (1.0 + c) / 2.0 / a0, -(1.0 + c) / a0, (1.0 + c) / 2.0 / a0, -2.0 * c / a0, (1.0 - al) / a0 };
    }
    static Biquad lp (double sr, double f, double q)
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * f / sr, al = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + al;
        return { (1.0 - c) / 2.0 / a0, (1.0 - c) / a0, (1.0 - c) / 2.0 / a0, -2.0 * c / a0, (1.0 - al) / a0 };
    }
    static Biquad shelf (double sr, double f, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2.0 * juce::MathConstants<double>::pi * f / sr;
        const double c = std::cos (w), s = std::sin (w), al = s / 2.0 * std::sqrt (2.0), sa = 2.0 * std::sqrt (A) * al;
        double b0, b1, b2, a0, a1, a2;
        if (! high)
        {
            b0 = A * ((A + 1) - (A - 1) * c + sa); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - sa);
            a0 = (A + 1) + (A - 1) * c + sa;      a1 = -2 * ((A - 1) + (A + 1) * c);    a2 = (A + 1) + (A - 1) * c - sa;
        }
        else
        {
            b0 = A * ((A + 1) + (A - 1) * c + sa); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - sa);
            a0 = (A + 1) - (A - 1) * c + sa;       a1 = 2 * ((A - 1) - (A + 1) * c);      a2 = (A + 1) - (A - 1) * c - sa;
        }
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }

    // risposta in dB alla frequenza f (per il grafico)
    double magnitudeDb (double f, double sr) const
    {
        const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
        const std::complex<double> z1 = std::polar (1.0, -w), z2 = z1 * z1;
        const auto h = (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
        return 20.0 * std::log10 (juce::jmax (1e-9, std::abs (h)));
    }
};

// Elenco dei filtri calcolati da un'impostazione
struct EqDesign
{
    static constexpr int maxStages = 24;
    Biquad stage[maxStages];
    int count = 0;

    void add (const Biquad& b) { if (count < maxStages) stage[count++] = b; }

    static EqDesign make (const EqSettings& e, double sr)
    {
        EqDesign d;
        if (! e.enabled || sr <= 0) return d;
        const double nyq = sr * 0.49;
        if (e.style == 1)
        {
            if (std::abs (e.lowDb) > 0.05f)  d.add (Biquad::shelf (sr, 120.0, e.lowDb, false));
            if (std::abs (e.midDb) > 0.05f)  d.add (Biquad::peak (sr, juce::jmin ((double) e.midFreq, nyq), 0.8, e.midDb));
            if (std::abs (e.highDb) > 0.05f) d.add (Biquad::shelf (sr, juce::jmin (8000.0, nyq), e.highDb, true));
            return d;
        }
        for (auto& b : e.bands)
        {
            if (! b.on) continue;
            const double f = juce::jlimit (10.0, nyq, (double) b.freq);
            if (b.type == 1)
            {
                if (std::abs (b.gainDb) > 0.05f) d.add (Biquad::peak (sr, f, juce::jmax (0.1f, b.q), b.gainDb));
                continue;
            }
            if (b.type >= 3)
            {
                if (std::abs (b.gainDb) > 0.05f) d.add (Biquad::shelf (sr, f, b.gainDb, b.type == 4));
                continue;
            }
            // passa-alto / passa-basso: cascata Butterworth secondo la pendenza
            const int order = juce::jlimit (2, 8, b.slope / 6);
            const int sections = order / 2;
            for (int k = 0; k < sections; ++k)
            {
                const double q = 1.0 / (2.0 * std::cos (juce::MathConstants<double>::pi * (2.0 * k + 1.0) / (2.0 * order)));
                d.add (b.type == 0 ? Biquad::hp (sr, f, q) : Biquad::lp (sr, f, q));
            }
        }
        return d;
    }

    double magnitudeDb (double f, double sr) const
    {
        double db = 0;
        for (int i = 0; i < count; ++i) db += stage[i].magnitudeDb (f, sr);
        return db;
    }
};

// --- passaggio tra EQ semplice (tre pomelli) e avanzato (punti)
namespace eqswitch
{
    // semplice -> avanzato: tre punti identici ai pomelli, il suono non cambia
    inline void toPoints (EqSettings& e)
    {
        const EqSettings fresh;
        e.bands = fresh.bands;
        e.bands[1] = { true, 3, 120.0f, e.lowDb, 1.0f, 12 };
        e.bands[2] = { true, 1, e.midFreq, e.midDb, 0.8f, 12 };
        e.bands[3] = { true, 4, 8000.0f, e.highDb, 1.0f, 12 };
        e.style = 0;
    }

    // i tre pomelli possono riprodurre esattamente questi punti? (se si, scrive i valori)
    inline bool exactKnobs (const EqSettings& e, float& lo, float& mi, float& hi, float& mf)
    {
        lo = mi = hi = 0.0f; mf = e.midFreq;
        bool useLo = false, useMi = false, useHi = false;
        for (auto& b : e.bands)
        {
            if (! b.on) continue;
            if (b.hasGain() && std::abs (b.gainDb) <= 0.05f)
            {
                if (b.type == 1 && ! useMi && b.freq >= 200.0f && b.freq <= 5000.0f) mf = b.freq;
                continue;
            }
            if (b.isCut() || std::abs (b.gainDb) > 18.0f) return false;
            if (b.type == 3 && ! useLo && std::abs (b.freq - 120.0f) < 0.6f) { lo = b.gainDb; useLo = true; continue; }
            if (b.type == 4 && ! useHi && std::abs (b.freq - 8000.0f) < 1.0f) { hi = b.gainDb; useHi = true; continue; }
            if (b.type == 1 && ! useMi && std::abs (b.q - 0.8f) < 0.006f && b.freq >= 200.0f && b.freq <= 5000.0f)
            { mi = b.gainDb; mf = b.freq; useMi = true; continue; }
            return false;
        }
        return true;
    }
    inline bool isSimple (const EqSettings& e) { float a, b, c, d; return e.style == 1 || exactKnobs (e, a, b, c, d); }

    // avanzato -> semplice: uguale se possibile, altrimenti i pomelli piu vicini alla curva
    inline void toKnobs (EqSettings& e, double sr)
    {
        float lo, mi, hi, mf;
        if (! exactKnobs (e, lo, mi, hi, mf))
        {
            auto src = e; src.enabled = true; src.style = 0;
            const auto d = EqDesign::make (src, sr);
            constexpr int N = 48;
            double f[N], y[N], best = 1e30, r[3] = { 0, 0, 0 };
            for (int i = 0; i < N; ++i)
            {
                f[i] = 40.0 * std::pow (400.0, i / (double) (N - 1));
                y[i] = juce::jlimit (-18.0, 18.0, d.magnitudeDb (f[i], sr));
            }
            for (int k = 0; k <= 40; ++k)
            {
                // minimi quadrati sulle tre forme (a 6 dB), con la frequenza dei medi provata a passi
                const double mid = 200.0 * std::pow (25.0, k / 40.0);
                const Biquad shape[3] = { Biquad::shelf (sr, 120.0, 6.0, false), Biquad::peak (sr, mid, 0.8, 6.0), Biquad::shelf (sr, 8000.0, 6.0, true) };
                double m[3][4] = {};
                double b[N][3];
                for (int i = 0; i < N; ++i)
                {
                    for (int a = 0; a < 3; ++a) b[i][a] = shape[a].magnitudeDb (f[i], sr) / 6.0;
                    for (int a = 0; a < 3; ++a) { for (int c = 0; c < 3; ++c) m[a][c] += b[i][a] * b[i][c]; m[a][3] += b[i][a] * y[i]; }
                }
                for (int a = 0; a < 3; ++a) m[a][a] += 1e-3;
                for (int a = 0; a < 3; ++a)
                    for (int c = 0; c < 3; ++c)
                        if (c != a) { const double q = m[c][a] / m[a][a]; for (int z = a; z < 4; ++z) m[c][z] -= q * m[a][z]; }
                double x[3], err = 0;
                for (int a = 0; a < 3; ++a) x[a] = juce::jlimit (-18.0, 18.0, m[a][3] / m[a][a]);
                for (int i = 0; i < N; ++i) { const double v = y[i] - x[0] * b[i][0] - x[1] * b[i][1] - x[2] * b[i][2]; err += v * v; }
                if (err < best - 1e-9) { best = err; for (int a = 0; a < 3; ++a) r[a] = x[a]; mf = (float) std::round (mid); }
            }
            auto r1 = [] (double v) { return (float) (std::round (v * 10.0) / 10.0); };
            lo = r1 (r[0]); mi = r1 (r[1]); hi = r1 (r[2]);
        }
        e.lowDb = lo; e.midDb = mi; e.highDb = hi; e.midFreq = mf;
        e.style = 1;
    }
}

// Processore in tempo reale (stereo)
class TrackEq
{
public:
    void setDesign (const EqDesign& d)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        pending = d;
        hasPending = true;
    }

    void reset() { for (auto& s : st) s = {}; }      // solo dal thread audio

    void process (float* l, float* r, int n)
    {
        {
            const juce::SpinLock::ScopedTryLockType sl (lock);
            if (sl.isLocked() && hasPending)
            {
                // se cambia il numero di filtri si azzera lo stato
                if (pending.count != design.count) for (auto& s : st) s = {};
                design = pending;
                hasPending = false;
            }
        }
        if (design.count == 0) return;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* x = ch == 0 ? l : r;
            if (x == nullptr) continue;
            for (int k = 0; k < design.count; ++k)
            {
                const auto& c = design.stage[k];
                auto& s = st[(size_t) (k * 2 + ch)];
                double z1 = s.z1, z2 = s.z2;
                for (int i = 0; i < n; ++i)
                {
                    const double in = x[i];
                    const double out = c.b0 * in + z1;
                    z1 = c.b1 * in - c.a1 * out + z2;
                    z2 = c.b2 * in - c.a2 * out;
                    x[i] = (float) out;
                }
                // evita numeri denormali nel silenzio
                s.z1 = std::abs (z1) < 1e-20 ? 0.0 : z1;
                s.z2 = std::abs (z2) < 1e-20 ? 0.0 : z2;
            }
        }
    }

    bool isActive() const { return design.count > 0; }

private:
    struct State { double z1 = 0, z2 = 0; };
    EqDesign design, pending;
    bool hasPending = false;
    std::array<State, EqDesign::maxStages * 2> st {};
    juce::SpinLock lock;
};
