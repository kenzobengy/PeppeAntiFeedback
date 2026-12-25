#pragma once
// I nostri effetti: Dinamica, Riverbero, Echo / Delay, Togli ronzio, Stereo/Mono.
// Solo C++ standard, cosi lo stesso codice suona identico in PalcoDaw e nell'app Android.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace ourfx
{
inline float toDb (float g)   { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }
inline float toGain (float d) { return d <= -119.0f ? 0.0f : std::pow (10.0f, d * 0.05f); }
inline float coef (double sr, float ms) { return ms <= 0.0f ? 0.0f : (float) std::exp (-1.0 / (0.001 * ms * sr)); }
inline float clamp (float v, float a, float b) { return v < a ? a : v > b ? b : v; }

struct Line      // linea di ritardo
{
    std::vector<float> d; size_t at = 0;
    void size (size_t n) { d.assign (std::max<size_t> (1, n), 0.0f); at = 0; }
    void clear() { std::fill (d.begin(), d.end(), 0.0f); }
    float read (size_t back) const { const size_t n = d.size(); return d[(at + n - std::min (back, n - 1)) % n]; }     // 1 = ultimo scritto
    float readFrac (float back) const { const size_t i = (size_t) back; const float f = back - (float) i; return read (i) * (1.0f - f) + read (i + 1) * f; }
    void write (float x) { d[at] = x; if (++at == d.size()) at = 0; }
    float tick (float x, size_t delay) { if (delay == 0) return x; const float y = read (delay); write (x); return y; }
};

struct OnePole   // passa-basso; il passa-alto e x - lp
{
    float a = 0, z = 0;
    void freq (double sr, float f) { a = (float) std::exp (-2.0 * 3.14159265358979 * std::min ((double) f, sr * 0.45) / sr); }
    float lp (float x) { z = x + a * (z - x); if (std::fabs (z) < 1.0e-20f) z = 0; return z; }
    float hp (float x) { return x - lp (x); }
};

// ---------------------------------------------------------------- Dinamica
struct DynSet
{
    bool gate = true;   float gateThr = -60, gateRange = -12, gateHold = 120, gateRel = 200;
    bool lev = false;   float levTarget = -22, levDown = 10, levUp = 0;
    bool comp = true;   float thr = -20, ratio = 3, atk = 10, rel = 120;
    bool lim = true;    float ceil = -1;
    float out = 0, mix = 1;
    bool ahead = true;  // Studio: guarda avanti. Dal vivo no: zero ritardo
};

class Dynamics
{
public:
    static constexpr float aheadMs = 40.0f, limMs = 5.0f;

    void prepare (double rate)
    {
        sr = rate;
        W = std::max<size_t> (8, (size_t) (limMs * 0.001 * sr));
        A = (size_t) (aheadMs * 0.001 * sr) - W;
        for (auto& l : look) l.size (A + 2);
        for (auto& l : wait) l.size (W + 2);
        for (auto& l : dry) l.size (A + W + 4);
        det.size (A + 2);
        mins.assign (W + 1, 1.0f); minAt.assign (W + 1, 0); box.size (W + 2);
        reset();
    }
    void reset()
    {
        for (auto& l : look) l.clear();
        for (auto& l : wait) l.clear();
        for (auto& l : dry) l.clear();
        det.clear();
        std::fill (box.d.begin(), box.d.end(), 1.0f); boxSum = (double) W;
        head = tail = 0; count = 0; now = 0;
        gEnv = 0; gGain = 1; hold = 0; open = false; rms = 0; levDb = 0; cEnv = 0; cDb = 0; lGain = 1;
    }
    int latency (const DynSet& s) const { return s.ahead ? (int) (A + W) - 1 : 0; }

    // key: segnale da ascoltare al posto della traccia (sidechain), oppure nullptr
    void process (float* l, float* r, int n, const DynSet& s, const float* key = nullptr)
    {
        if (s.ahead != wasAhead) { reset(); wasAhead = s.ahead; }
        const float gA = coef (sr, 1.0f), gR = coef (sr, 40.0f), gUp = coef (sr, s.ahead ? 4.0f : 1.0f), gDn = coef (sr, s.gateRel);
        const float rmsC = coef (sr, 120.0f), lDn = coef (sr, s.ahead ? 45.0f : 25.0f), lUp = coef (sr, 900.0f);
        const float dC = coef (sr, 4.0f), cA = coef (sr, s.atk), cR = coef (sr, s.rel), lR = coef (sr, 80.0f);
        const float thrOn = toGain (s.gateThr), thrOff = toGain (s.gateThr - 4.0f), range = toGain (s.gateRange), out = toGain (s.out), top = toGain (s.ceil);
        const int holdN = (int) (s.gateHold * 0.001 * sr);
        const float slope = 1.0f - 1.0f / std::max (1.0f, s.ratio);
        float worst = 0, gateMin = 1;
        for (int i = 0; i < n; ++i)
        {
            const float xl = l[i], xr = r != nullptr ? r[i] : xl;
            const float peak = std::max (std::fabs (xl), std::fabs (xr));

            // 1. gate
            gEnv = peak > gEnv ? peak + gA * (gEnv - peak) : peak + gR * (gEnv - peak);
            if (gEnv > thrOn) { open = true; hold = holdN; }
            else if (gEnv < thrOff && open && --hold <= 0) open = false;
            const float gT = ! s.gate || open ? 1.0f : range;
            gGain = gT + (gT > gGain ? gUp : gDn) * (gGain - gT);

            // 2. livellatore: misura solo dove si suona davvero, nelle pause resta fermo
            rms = peak * peak + rmsC * (rms - peak * peak);
            if (s.lev)
            {
                if (gEnv > thrOn * 1.4f)
                {
                    const float want = clamp (s.levTarget - 10.0f * std::log10 (rms + 1.0e-12f) + 3.0f, -s.levDown, s.levUp);
                    levDb = want + (want < levDb ? lDn : lUp) * (levDb - want);
                }
            }
            else levDb *= lUp;
            const float g12 = gGain * (levDb == 0.0f ? 1.0f : fastGain (levDb));

            // da qui in poi il suono arriva dopo: i comandi lo precedono
            float yl = xl, yr = xr;
            if (s.ahead) { yl = look[0].tick (xl, A); yr = look[1].tick (xr, A); }
            yl *= g12; yr *= g12;

            // 3. compressore
            if (s.comp)
            {
                float d = key != nullptr ? std::fabs (key[i]) : std::max (std::fabs (yl), std::fabs (yr));
                if (key != nullptr && s.ahead) d = det.tick (d, A);
                cEnv = d > cEnv ? d : d + dC * (cEnv - d);
                const float over = fastDb (cEnv) - s.thr;
                const float want = over <= -3.0f ? 0.0f : over >= 3.0f ? over * slope : slope * (over + 3.0f) * (over + 3.0f) / 12.0f;
                cDb = want + (want > cDb ? cA : cR) * (cDb - want);
            }
            else cDb *= cR;
            const float g3 = (cDb > 0.01f ? fastGain (-cDb) : 1.0f) * out;
            yl *= g3; yr *= g3;

            // 4. limiter: con l'anticipo non supera mai il tetto e non strappa
            float need = 1.0f;
            const float p2 = std::max (std::fabs (yl), std::fabs (yr));
            if (s.lim && p2 > top) need = top / p2;
            if (s.ahead)
            {
                const float m = slidingMin (need);
                rGain = m < rGain ? m : m + lR * (rGain - m);
                boxSum += (double) rGain - (double) box.read (W); box.write (rGain);
                lGain = std::min (1.0f, (float) (boxSum / (double) W));
                yl = wait[0].tick (yl, W - 1) * lGain; yr = wait[1].tick (yr, W - 1) * lGain;
            }
            else
            {
                lGain = need < lGain ? need : std::min (need, 1.0f + lR * (lGain - 1.0f));
                yl *= lGain; yr *= lGain;
            }
            if (s.mix < 0.999f)
            {
                const float dl = s.ahead ? dry[0].tick (xl, A + W - 1) : xl, dr = s.ahead ? dry[1].tick (xr, A + W - 1) : xr;
                yl = dl + s.mix * (yl - dl); yr = dr + s.mix * (yr - dr);
            }
            else if (s.ahead) { dry[0].write (xl); dry[1].write (xr); }
            l[i] = yl; if (r != nullptr) r[i] = yr;
            worst = std::max (worst, cDb - std::min (0.0f, levDb) - (lGain < 0.999f ? toDbFastSmall (lGain) : 0.0f));
            gateMin = std::min (gateMin, gGain);
        }
        reduction = worst; gateOpen = open || ! s.gate;
        // una somma tenuta per ore accumula errore: si rifa ogni tanto
        if ((tidy += n) > (int) sr * 5) { tidy = 0; boxSum = 0; for (size_t k = 1; k <= W; ++k) boxSum += box.read (k); }
    }
    float reduction = 0;     // dB tolti nell'ultimo blocco (barretta)
    bool gateOpen = true;    // lucina

private:
    static float fastDb (float g) { return g > 1.0e-6f ? 8.685889638f * std::log (g) : -120.0f; }
    static float fastGain (float db) { return std::exp (db * 0.1151292546f); }
    static float toDbFastSmall (float g) { return 8.685889638f * std::log (std::max (g, 1.0e-6f)); }
    float slidingMin (float v)
    {
        const size_t cap = W + 1;
        while (count > 0 && mins[(tail + cap - 1) % cap] >= v) { tail = (tail + cap - 1) % cap; --count; }
        mins[tail] = v; minAt[tail] = now; tail = (tail + 1) % cap; ++count;
        while (now - minAt[head] >= W) { head = (head + 1) % cap; --count; }
        ++now;
        return mins[head];
    }
    double sr = 48000; size_t W = 240, A = 1680;
    std::array<Line, 2> look, wait, dry; Line det, box; double boxSum = 0;
    std::vector<float> mins; std::vector<size_t> minAt; size_t head = 0, tail = 0, count = 0, now = 0;
    float gEnv = 0, gGain = 1, rms = 0, levDb = 0, cEnv = 0, cDb = 0, lGain = 1, rGain = 1; int hold = 0, tidy = 0; bool open = false, wasAhead = true;
};

// ---------------------------------------------------------------- Riverbero
struct RevSet { float mix = 0.2f, time = 1.6f, size = 0.6f, pre = 15, lowCut = 150, highCut = 9000, damp = 0.4f, width = 1; };

class Reverb
{
public:
    void prepare (double rate)
    {
        sr = rate;
        for (auto& l : fdn) l.size ((size_t) (0.13 * sr));
        for (auto& l : dif) l.size ((size_t) (0.03 * sr));
        preL.size ((size_t) (0.26 * sr));
        reset();
    }
    void reset() { for (auto& l : fdn) l.clear(); for (auto& l : dif) l.clear(); preL.clear(); for (auto& d : dmp) d.z = 0; lc.z = hc[0].z = hc[1].z = 0; size = -1; ph = 0; }
    void process (float* l, float* r, int n, const RevSet& s)
    {
        static const float ms[8] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.3f, 61.9f, 71.3f, 79.9f }, dm[4] = { 4.77f, 3.59f, 12.73f, 9.31f };
        if (size < 0) size = s.size;
        lc.freq (sr, s.lowCut); hc[0].freq (sr, s.highCut); hc[1].a = hc[0].a;
        const float dampF = 14000.0f * std::pow (0.12f, clamp (s.damp, 0, 1));
        for (auto& d : dmp) d.freq (sr, dampF);
        const size_t pre = (size_t) (clamp (s.pre, 0, 250) * 0.001 * sr + 0.5), dl[4] = { ds (dm[0]), ds (dm[1]), ds (dm[2]), ds (dm[3]) };
        std::array<float, 8> len, g;
        const float glide = coef (sr, 80.0f);
        for (size_t k = 0; k < 8; ++k)
        {
            const float sec = ms[k] * 0.001f * (0.35f + 1.05f * s.size);
            g[k] = std::pow (10.0f, -3.0f * sec / std::max (0.1f, s.time));
        }
        const float in = 0.25f, outG = 0.40f;
        for (int i = 0; i < n; ++i)
        {
            size = s.size + glide * (size - s.size);
            const float xl = l[i], xr = r != nullptr ? r[i] : xl;
            float x = preL.tick (0.5f * (xl + xr), pre);
            x = lc.hp (x);
            for (size_t k = 0; k < 4; ++k) { const float d = dif[k].read (dl[k]), v = x + 0.62f * d; x = d - 0.62f * v; dif[k].write (v); }
            // un filo di movimento: niente code metalliche
            if ((ph += (float) (0.7 / sr)) >= 1.0f) ph -= 1.0f;
            const float tri = 4.0f * std::fabs (ph - 0.5f) - 1.0f, mv = (float) (0.00018 * sr) * tri;
            std::array<float, 8> v;
            for (size_t k = 0; k < 8; ++k)
            {
                len[k] = ms[k] * 0.001f * (float) sr * (0.35f + 1.05f * size) + ((k & 1) != 0 ? mv : -mv) + 12.0f;
                v[k] = dmp[k].lp (fdn[k].readFrac (len[k])) * g[k];
            }
            const float ol = v[0] - v[2] + v[4] - v[6], orr = v[1] - v[3] + v[5] - v[7];
            for (size_t h = 1; h < 8; h <<= 1)
                for (size_t a = 0; a < 8; a += h << 1)
                    for (size_t b = a; b < a + h; ++b) { const float p = v[b], q = v[b + h]; v[b] = p + q; v[b + h] = p - q; }
            for (size_t k = 0; k < 8; ++k) fdn[k].write (v[k] * 0.35355339f + x * in * ((k & 2) != 0 ? -1.0f : 1.0f));
            const float wl = hc[0].lp (ol) * outG * 2.6f, wr = hc[1].lp (orr) * outG * 2.6f, m = 0.5f * (wl + wr), sd = 0.5f * (wl - wr) * s.width;
            l[i] = xl + s.mix * (m + sd - xl);
            if (r != nullptr) r[i] = xr + s.mix * (m - sd - xr);
        }
    }
private:
    size_t ds (float msv) const { return (size_t) (msv * 0.001 * sr); }
    double sr = 48000; std::array<Line, 8> fdn; std::array<Line, 4> dif; Line preL; std::array<OnePole, 8> dmp; OnePole lc, hc[2]; float size = -1, ph = 0;
};

// ---------------------------------------------------------------- Echo / Delay
struct EchoSet { float mix = 0.25f, ms = 375, feedback = 0.35f, lowCut = 150, highCut = 5000, duck = 0; bool ping = false, throwOnly = false, throwNow = false; };

class Echo
{
public:
    static constexpr float maxMs = 2500;
    void prepare (double rate) { sr = rate; for (auto& l : ln) l.size ((size_t) (maxMs * 0.001 * sr) + 8); reset(); }
    void reset() { for (auto& l : ln) l.clear(); for (auto& f : lo) f.z = 0; for (auto& f : hi) f.z = 0; cur = -1; fade = 1; env = 0; gate = -1; }
    void process (float* l, float* r, int n, const EchoSet& s)
    {
        const float want = clamp (s.ms, 1, maxMs) * 0.001f * (float) sr, fb = clamp (s.feedback, 0, 0.95f);
        if (cur < 0) cur = old = want;
        for (auto& f : lo) f.freq (sr, s.lowCut);
        for (auto& f : hi) f.freq (sr, s.highCut);
        const float step = (float) (1.0 / (0.03 * sr)), eA = coef (sr, 5), eR = coef (sr, 250), gC = coef (sr, 8);
        const float gT = ! s.throwOnly || s.throwNow ? 1.0f : 0.0f;
        if (gate < 0) gate = gT;
        for (int i = 0; i < n; ++i)
        {
            if (fade >= 1.0f && std::fabs (want - cur) > 0.5f) { old = cur; cur = want; fade = 0; }      // cambio di tempo: dissolvenza, niente fischi
            if (fade < 1.0f) fade = std::min (1.0f, fade + step);
            const float xl = l[i], xr = r != nullptr ? r[i] : xl;
            float a = ln[0].readFrac (cur), b = ln[1].readFrac (cur);
            if (fade < 1.0f) { a = ln[0].readFrac (old) * (1 - fade) + a * fade; b = ln[1].readFrac (old) * (1 - fade) + b * fade; }
            gate = gT + gC * (gate - gT);
            const float il = xl * gate, ir = xr * gate;
            const float fa = lo[0].hp (hi[0].lp (a)), fbk = lo[1].hp (hi[1].lp (b));
            if (s.ping) { ln[0].write (0.5f * (il + ir) + fbk * fb); ln[1].write (fa * (fb > 0 ? 1.0f : 0.0f) ); }
            else        { ln[0].write (il + fa * fb); ln[1].write (ir + fbk * fb); }
            const float p = std::max (std::fabs (xl), std::fabs (xr));
            env = p + (p > env ? eA : eR) * (env - p);
            const float d = s.duck > 0 ? 1.0f - s.duck * std::min (1.0f, env * 6.0f) : 1.0f;
            const float wl = a * d, wr = b * d;
            // sotto il 50% la voce pulita resta piena
            const float dryG = s.mix <= 0.5f ? 1.0f : 2.0f - 2.0f * s.mix, wetG = s.mix >= 0.5f ? 1.0f : 2.0f * s.mix;
            l[i] = xl * dryG + wl * wetG;
            if (r != nullptr) r[i] = xr * dryG + wr * wetG;
        }
    }
private:
    double sr = 48000; std::array<Line, 2> ln; std::array<OnePole, 2> lo, hi; float cur = -1, old = 0, fade = 1, env = 0, gate = -1;
};

// ---------------------------------------------------------------- Togli ronzio
struct HumProfile { static constexpr int N = 24; float base = 0; std::array<float, N> amp {}; float floorDb = -120; bool ok() const { return base > 0; } };

// ascolta una pausa (almeno 2 s) e trova frequenza esatta e forza di ogni multiplo
inline HumProfile learnHum (const float* x, int n, double sr)
{
    HumProfile h;
    if (n < (int) sr * 2) return h;
    n = std::min (n, (int) sr * 8);
    const double pi2 = 6.283185307179586;
    double wsum = 0, e = 0; std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i) { const double k = 0.5 - 0.5 * std::cos (pi2 * i / (n - 1)); w[(size_t) i] = (float) (x[i] * k); wsum += k; e += (double) x[i] * x[i]; }
    auto mag = [&] (double f) { double c = 2.0 * std::cos (pi2 * f / sr), s1 = 0, s2 = 0; for (float v : w) { const double s0 = v + c * s1 - s2; s2 = s1; s1 = s0; } return 2.0 * std::sqrt (std::max (0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / wsum; };
    double best = 0, bf = 0;
    for (double b0 : { 50.0, 60.0 })
        for (double f = b0 - 0.3; f <= b0 + 0.301; f += 0.05) { double s = 0; for (int k : { 1, 2, 3, 5 }) s += mag (f * k); if (s > best) { best = s; bf = f; } }
    for (double st : { 0.02, 0.007 }) { const double c = bf; for (int k = -2; k <= 2; ++k) { const double f = c + st * k; double s = 0; for (int q : { 1, 2, 3, 5, 7 }) s += mag (f * q); if (s > best || k == -2) { if (k == -2) best = 0; best = std::max (best, s); if (s >= best) bf = f; } } }
    int found = 0;
    for (int k = 0; k < HumProfile::N; ++k)
    {
        const double f = bf * (k + 1); if (f > sr * 0.45) break;
        const double m = mag (f), around = 0.25 * (mag (f - 4) + mag (f + 4) + mag (f - 7) + mag (f + 7));
        if (m > around * 3.0 && m > 1.0e-6) { h.amp[(size_t) k] = (float) m; ++found; }       // solo i multipli che spuntano davvero
    }
    if (found > 0) h.base = (float) bf;
    h.floorDb = (float) (10.0 * std::log10 (e / n + 1.0e-14));
    return h;
}

class HumRemover
{
public:
    void prepare (double rate) { sr = rate; reset(); }
    void reset() { for (auto& c : ch) c = {}; ph.fill (0); env = 0; }
    // amount 0..1; only = si sente solo quello che toglie
    void process (float* l, float* r, int n, const HumProfile& h, float amount, bool only = false)
    {
        if (! h.ok()) { if (only) { std::fill (l, l + n, 0.0f); if (r != nullptr) std::fill (r, r + n, 0.0f); } return; }
        const float mu = (float) (2.0 / (0.35 * sr)), eR = coef (sr, 150), quiet = toGain (h.floorDb + 14.0f);
        std::array<double, HumProfile::N> cr, sr2, c, s;
        for (size_t k = 0; k < (size_t) HumProfile::N; ++k) { const double w = 6.283185307179586 * h.base * (double) (k + 1) / sr; cr[k] = std::cos (w); sr2[k] = std::sin (w); c[k] = std::cos (ph[k]); s[k] = std::sin (ph[k]); ph[k] = std::fmod (ph[k] + w * n, 6.283185307179586); }
        for (int i = 0; i < n; ++i)
        {
            const float p = std::max (std::fabs (l[i]), r != nullptr ? std::fabs (r[i]) : 0.0f);
            env = p > env ? p : p + eR * (env - p);
            const bool learn = env < quiet;               // si aggancia nelle pause, sotto le note tiene quello che sa
            for (int side = 0; side < (r != nullptr ? 2 : 1); ++side)
            {
                float& x = side == 0 ? l[i] : r[i]; auto& q = ch[(size_t) side];
                float est = 0;
                for (size_t k = 0; k < (size_t) HumProfile::N; ++k) if (h.amp[k] > 0) est += q.a[k] * (float) c[k] + q.b[k] * (float) s[k];
                if (learn)
                {
                    const float e = (x - est) * mu;
                    for (size_t k = 0; k < (size_t) HumProfile::N; ++k)
                        if (h.amp[k] > 0)
                        {
                            q.a[k] += e * (float) c[k]; q.b[k] += e * (float) s[k];
                            const float m = std::sqrt (q.a[k] * q.a[k] + q.b[k] * q.b[k]), top = h.amp[k] * 1.6f;
                            if (m > top) { q.a[k] *= top / m; q.b[k] *= top / m; }
                        }
                }
                x = only ? est * amount : x - est * amount;
            }
            for (size_t k = 0; k < (size_t) HumProfile::N; ++k) { const double t = c[k] * cr[k] - s[k] * sr2[k]; s[k] = s[k] * cr[k] + c[k] * sr2[k]; c[k] = t; }
        }
    }
private:
    struct Side { std::array<float, HumProfile::N> a {}, b {}; };
    double sr = 48000; std::array<Side, 2> ch; std::array<double, HumProfile::N> ph {}; float env = 0;
};

// ---------------------------------------------------------------- Stereo/Mono
// Una manopola sola: sotto 1 stringe, sopra allarga. Lavora solo sulla differenza tra i lati: in mono non cambia niente.
struct WideSet { float width = 1; float open = -1; int mono = 0; bool bass = false; float freq = 120; };   // open < 0: decide da solo se la traccia e gia stereo; mono 1 somma, 2 sinistro, 3 destro

class Wide
{
public:
    void prepare (double rate) { sr = rate; const double ms[3] = { 2.9, 7.3, 12.7 }; for (size_t k = 0; k < 3; ++k) ap[k].assign (std::max<size_t> (8, (size_t) (ms[k] * 0.001 * sr)), 0.0f); madeF = -1; make (air, 200.0); reset(); }
    void reset() { for (size_t k = 0; k < 3; ++k) { std::fill (ap[k].begin(), ap[k].end(), 0.0f); at[k] = 0; } for (auto& z : zb) z = {}; za = {}; first = true; stereo = -1; }
    void process (float* l, float* r, int n, const WideSet& s)
    {
        if (n <= 0) return;
        if (s.freq != madeF) { madeF = s.freq; make (bass, s.freq); }
        if (s.mono == 2) std::copy (l, l + n, r); else if (s.mono == 3) std::copy (r, r + n, l);
        double mid = 0, side = 0;
        for (int i = 0; i < n; ++i) { const double a = l[i] + r[i], d = l[i] - r[i]; mid += a * a; side += d * d; }
        if (mid + side > 1.0e-9) { const float is = side > mid * 1.0e-5 ? 1.0f : 0.0f, st = (float) (n / (0.5 * sr)); stereo = stereo < 0 ? is : stereo + clamp (is - stereo, -st, st); }
        const float k = std::max (0.0f, stereo), w = s.mono != 0 ? 0.0f : s.width;
        const float tw = s.open >= 0 || w <= 1 ? w : 1 + (w - 1) * k, ts = s.mono != 0 ? 0.0f : s.open >= 0 ? s.open : w > 1 ? (w - 1) * (1 - k) : 0.0f, tb = s.bass ? 1.0f : 0.0f;
        if (first) { cw = tw; cs = ts; cb = tb; first = false; }
        const float dw = (tw - cw) / (float) n, dsp = (ts - cs) / (float) n, db = (tb - cb) / (float) n; const bool open = cs != 0 || ts != 0, low = cb != 0 || tb != 0;
        for (int i = 0; i < n; ++i)
        {
            cw += dw; cs += dsp; cb += db;
            const float m = 0.5f * (l[i] + r[i]); float d = 0.5f * (l[i] - r[i]);
            if (open) { float x = (float) tick (air, za, m); for (size_t q = 0; q < 3; ++q) { auto& ln = ap[q]; const float y = ln[at[q]], v = x + 0.6f * y; x = y - 0.6f * v; ln[at[q]] = v; if (++at[q] >= ln.size()) at[q] = 0; } d += x * cs * 0.8f; }
            d *= cw;
            if (low) { const float h = (float) tick (bass, zb[1], tick (bass, zb[0], d)); d += (h - d) * cb; }
            l[i] = m + d; r[i] = m - d;
        }
        cw = tw; cs = ts; cb = tb;
    }
private:
    struct B { double b0, b1, b2, a1, a2; }; struct Z { double a = 0, b = 0; };
    void make (B& q, double f) const { const double w = 6.283185307179586 * std::min (f, sr * 0.45) / sr, c = std::cos (w), al = std::sin (w) / (2 * 0.7071), a0 = 1 + al; q = { (1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - al) / a0 }; }
    static double tick (const B& q, Z& z, double x) { const double y = q.b0 * x + z.a; z.a = q.b1 * x - q.a1 * y + z.b + 1.0e-20; z.b = q.b2 * x - q.a2 * y; return y; }
    double sr = 48000; std::array<std::vector<float>, 3> ap; std::array<size_t, 3> at {}; B bass {}, air {}; Z zb[2], za; float madeF = -1, cw = 1, cs = 0, cb = 0, stereo = -1; bool first = true;
};
}
