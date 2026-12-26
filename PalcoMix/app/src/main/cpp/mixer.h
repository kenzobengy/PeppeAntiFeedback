#pragma once
// Motore dell'app: legge le tracce del brano, applica i nostri effetti (gli stessi di PalcoDaw) e fa il mix.
#include "OurFx.h"
#include "amp.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <map>

namespace pm
{
using ourfx::toGain;

struct Biq   // stesse formule dell'EQ di PalcoDaw
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z[2][2] {};
    static Biq peak (double sr, double f, double q, double db) { const double A = std::pow (10.0, db / 40.0), w = 2 * M_PI * f / sr, al = std::sin (w) / (2 * q), c = std::cos (w), a0 = 1 + al / A; Biq r; r.b0 = (1 + al * A) / a0; r.b1 = -2 * c / a0; r.b2 = (1 - al * A) / a0; r.a1 = -2 * c / a0; r.a2 = (1 - al / A) / a0; return r; }
    static Biq shelf (double sr, double f, double db, bool high)
    {
        const double A = std::pow (10.0, db / 40.0), w = 2 * M_PI * f / sr, c = std::cos (w), al = std::sin (w) / 2 * std::sqrt (2.0), sa = 2 * std::sqrt (A) * al, h = high ? -1 : 1;
        const double a0 = (A + 1) + h * (A - 1) * c + sa; Biq r;
        r.b0 = A * ((A + 1) - h * (A - 1) * c + sa) / a0; r.b1 = h * 2 * A * ((A - 1) - h * (A + 1) * c) / a0; r.b2 = A * ((A + 1) - h * (A - 1) * c - sa) / a0;
        r.a1 = h * -2 * ((A - 1) + h * (A + 1) * c) / a0; r.a2 = ((A + 1) + h * (A - 1) * c - sa) / a0; return r;
    }
    static Biq cut (double sr, double f, double q, bool low) { const double w = 2 * M_PI * f / sr, al = std::sin (w) / (2 * q), c = std::cos (w), a0 = 1 + al, h = low ? 1 - c : 1 + c; Biq r; r.b0 = h / 2 / a0; r.b1 = (low ? h : -h) / a0; r.b2 = h / 2 / a0; r.a1 = -2 * c / a0; r.a2 = (1 - al) / a0; return r; }
    void copy (const Biq& o) { b0 = o.b0; b1 = o.b1; b2 = o.b2; a1 = o.a1; a2 = o.a2; }
    void run (float* x, int n, int ch) { double p = z[ch][0], q = z[ch][1]; for (int i = 0; i < n; ++i) { const double v = x[i], y = b0 * v + p; p = b1 * v - a1 * y + q; q = b2 * v - a2 * y; x[i] = (float) y; } z[ch][0] = std::fabs (p) < 1e-20 ? 0 : p; z[ch][1] = std::fabs (q) < 1e-20 ? 0 : q; }
};

// un punto dell'EQ avanzato. tipo: 0 taglia sotto, 1 campana, 2 taglia sopra, 3 scaffale bassi, 4 scaffale alti
struct Band { bool on = false; int type = 1; float freq = 1000, gain = 0, q = 1; int slope = 12; };
inline std::vector<Biq> stages (const std::array<Band, 5>& bands, double sr)
{
    std::vector<Biq> o; const double nyq = sr * 0.49;
    for (auto& b : bands)
    {
        if (! b.on) continue;
        const double f = std::max (10.0, std::min (nyq, (double) b.freq));
        if (b.type == 1 || b.type >= 3) { if (std::fabs (b.gain) > 0.05f) o.push_back (b.type == 1 ? Biq::peak (sr, f, std::max (0.1f, b.q), b.gain) : Biq::shelf (sr, f, b.gain, b.type == 4)); continue; }
        const int order = std::max (2, std::min (8, b.slope / 6)), n = order / 2;
        for (int k = 0; k < n; ++k) o.push_back (Biq::cut (sr, f, 1.0 / (2.0 * std::cos (M_PI * (2.0 * k + 1.0) / (2.0 * order))), b.type == 2));
    }
    return o;
}

// file decompresso: 24 bit, mono o stereo
class Pcm
{
public:
    Pcm (const std::string& path, bool isMono) : mono (isMono) { f = std::fopen (path.c_str(), "rb"); if (f != nullptr) { std::setvbuf (f, nullptr, _IOFBF, 1 << 17); fseeko (f, 0, SEEK_END); frames = ftello (f) / size(); at = -1; } }
    ~Pcm() { if (f != nullptr) std::fclose (f); }
    Pcm (const Pcm&) = delete;
    bool ok() const { return f != nullptr; }
    int64_t length() const { return frames; }
    void read (int64_t pos, int n, float gain, float* l, float* r)
    {
        int lead = 0;
        if (pos < 0) { lead = (int) std::min<int64_t> (n, -pos); std::fill (l, l + lead, 0.0f); std::fill (r, r + lead, 0.0f); pos = 0; }
        const int want = (int) std::max<int64_t> (0, std::min<int64_t> (n - lead, frames - pos));
        int got = 0;
        if (want > 0)
        {
            if (at != pos) fseeko (f, pos * size(), SEEK_SET);
            raw.resize ((size_t) (want * size()));
            got = (int) (std::fread (raw.data(), (size_t) size(), (size_t) want, f));
            at = pos + got;
            const float k = gain / 2147483648.0f;
            const uint8_t* b = raw.data();
            auto s = [&] (const uint8_t* p) { return (float) (int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) * k; };
            if (mono) for (int i = 0; i < got; ++i, b += 3) l[lead + i] = r[lead + i] = s (b);
            else for (int i = 0; i < got; ++i, b += 6) { l[lead + i] = s (b); r[lead + i] = s (b + 3); }
        }
        std::fill (l + lead + got, l + n, 0.0f); std::fill (r + lead + got, r + n, 0.0f);
    }
private:
    int64_t size() const { return mono ? 3 : 6; }
    FILE* f = nullptr; bool mono; int64_t frames = 0, at = -1; std::vector<uint8_t> raw;
};

// tagli: il file non si tocca mai, ogni pezzo dice solo dove sta (s), da dove a dove legge (a, b) e il suo volume
struct Seg { int64_t s = 0, a = 0, b = 0; float g = 1; int64_t fi = 0, fo = 0; int64_t e() const { return s + b - a; } };
struct Cuts
{
    std::vector<Seg> v; bool whole = true;                // whole: nessun taglio, si legge il file com'e
    static constexpr int F = 256;                         // giunture morbide, circa 5 ms
    static bool joined (const Seg& p, const Seg& n) { return p.e() == n.s && p.b == n.a && p.fo == 0 && n.fi == 0; }
    template <class In> void read (In& f, int64_t pos, int n, float gain, float* l, float* r, std::array<std::vector<float>, 2>& q) const
    {
        if (whole) { f.read (pos, n, gain, l, r); return; }
        std::fill (l, l + n, 0.0f); std::fill (r, r + n, 0.0f);
        size_t i = (size_t) (std::partition_point (v.begin(), v.end(), [pos] (const Seg& s) { return s.e() + F <= pos; }) - v.begin());
        for (; i < v.size() && v[i].s < pos + n; ++i)
        {
            const Seg& c = v[i]; const bool in = i > 0 && joined (v[i - 1], c), out = i + 1 < v.size() && joined (c, v[i + 1]);
            const int64_t from = std::max (pos, c.s), to = std::min (pos + n, c.e() + (out ? 0 : F)); const int k = (int) (to - from), at = (int) (from - pos);
            if (k <= 0) continue;
            f.read (c.a + from - c.s, k, gain, q[0].data(), q[1].data());
            const float g0 = in ? v[i - 1].g : 0.0f; const bool soft = in ? g0 != c.g : c.s > 0 || c.a > 0;
            for (int x = 0; x < k; ++x)
            {
                const int64_t t = from + x; float g = c.g;
                if (soft && t < c.s + F) g = g0 + (c.g - g0) * ((float) (t - c.s) + 0.5f) / F;
                if (t >= c.e()) g *= 1.0f - ((float) (t - c.e()) + 0.5f) / F;
                if (t - c.s < c.fi) g *= (float) (t - c.s) / (float) c.fi;
                if (c.e() - t < c.fo) g *= (float) std::max<int64_t> (0, c.e() - t) / (float) c.fo;
                l[at + x] += q[0][(size_t) x] * g; r[at + x] += q[1][(size_t) x] * g;
            }
        }
    }
};

// un effetto della catena: gli stessi di PalcoDaw, senza ritardo
struct Node
{
    enum { none, eq, dyn, hum, wide, rev, echo, amp };
    const int kind; bool on = true; float mx = -1;
    float lo = 0, mi = 0, hi = 0, mf = 1000; bool eqNew = true; Biq q[3]; bool adv = false; std::array<Band, 5> band; std::vector<Biq> st;
    ourfx::DynSet d; ourfx::Dynamics dy; ourfx::HumProfile hp; ourfx::HumRemover hr; float much = 1; bool only = false;
    ourfx::WideSet ws; ourfx::Wide wi; ourfx::RevSet rs; ourfx::Reverb re; ourfx::EchoSet es; ourfx::Echo ec;
    std::unique_ptr<Tone> tone; std::unique_ptr<Cab> cab; float gain = 5, bass = 5, mid = 5, treb = 5, vol = 5; bool cabOn = true; float gNow = -1, vNow = -1, dcx = 0, dcy = 0; std::vector<float> am, ao;
    Node (int k, double sr) : kind (k) { d.ahead = false; if (k == dyn) dy.prepare (sr); if (k == hum) hr.prepare (sr); if (k == wide) wi.prepare (sr); if (k == rev) re.prepare (sr); if (k == echo) ec.prepare (sr); if (k == amp) { am.assign (512, 0); ao.assign (512, 0); } }
    void reset() { mx = -1; dcx = dcy = 0; if (cab) cab->reset(); for (auto& e : q) e.z[0][0] = e.z[0][1] = e.z[1][0] = e.z[1][1] = 0; for (auto& e : st) e.z[0][0] = e.z[0][1] = e.z[1][0] = e.z[1][1] = 0; if (kind == dyn) dy.reset(); if (kind == hum) hr.reset(); if (kind == wide) wi.reset(); if (kind == rev) re.reset(); if (kind == echo) ec.reset(); }
    void set (const std::string& k, float v)
    {
        const bool b = v > 0.5f;
        if (k == "on") { on = b; return; }
        if (kind == eq) { if (k == "lo") lo = v; else if (k == "mi") mi = v; else if (k == "hi") hi = v; else if (k == "mf") mf = v; else if (k == "adv") adv = b;
            else if (k.size() == 3 && k[0] == 'b' && k[1] >= '0' && k[1] <= '4') { auto& e = band[(size_t) (k[1] - '0')]; switch (k[2]) { case 'o': e.on = b; break; case 't': e.type = (int) std::lrint (v); break; case 'f': e.freq = v; break; case 'g': e.gain = v; break; case 'q': e.q = v; break; case 's': e.slope = (int) std::lrint (v); break; } }
            eqNew = true; }
        else if (kind == dyn)
        {
            if (k == "gate") d.gate = b; else if (k == "gthr") d.gateThr = v; else if (k == "grange") d.gateRange = v; else if (k == "grel") d.gateRel = v; else if (k == "ghold") d.gateHold = v;
            else if (k == "lev") d.lev = b; else if (k == "ltarget") d.levTarget = v; else if (k == "ldown") d.levDown = v; else if (k == "lup") d.levUp = v;
            else if (k == "comp") d.comp = b; else if (k == "thr") d.thr = v; else if (k == "ratio") d.ratio = v; else if (k == "atk") d.atk = v; else if (k == "rel") d.rel = v;
            else if (k == "lim") d.lim = b; else if (k == "ceil") d.ceil = v; else if (k == "out") d.out = v; else if (k == "mix") d.mix = v;
        }
        else if (kind == hum) { if (k == "q") much = v; else if (k == "only") only = b; else if (k == "base") hp.base = v; else if (k == "fondo") hp.floorDb = v; else if (k[0] == 'h') { const int i = std::atoi (k.c_str() + 1); if (i >= 0 && i < ourfx::HumProfile::N) hp.amp[(size_t) i] = v; } }
        else if (kind == wide) { if (k == "width") ws.width = v; else if (k == "apri") ws.open = v; else if (k == "mono") ws.mono = (int) std::lrint (v); else if (k == "bass") ws.bass = b; else if (k == "freq") ws.freq = v; }
        else if (kind == rev) { if (k == "mix") rs.mix = v; else if (k == "time") rs.time = v; else if (k == "size") rs.size = v; else if (k == "pre") rs.pre = v; else if (k == "low") rs.lowCut = v; else if (k == "high") rs.highCut = v; else if (k == "damp") rs.damp = v; else if (k == "width") rs.width = v; }
        else if (kind == echo) { if (k == "mix") es.mix = v; else if (k == "ms") es.ms = v; else if (k == "fb") es.feedback = v; else if (k == "low") es.lowCut = v; else if (k == "high") es.highCut = v; else if (k == "ping") es.ping = b; else if (k == "duck") es.duck = v; else if (k == "throw") es.throwOnly = b; else if (k == "now") es.throwNow = b; }
        else if (kind == amp) { if (k == "gain") gain = v; else if (k == "bass") bass = v; else if (k == "middle") mid = v; else if (k == "treble") treb = v; else if (k == "volume") vol = v; else if (k == "cab") cabOn = b; eqNew = true; }
    }
    void amplify (float* l, float* r, int n, double sr)      // n al massimo 512; una chitarra e una sola: si somma in mono
    {
        float* d = am.data(); for (int i = 0; i < n; ++i) d[i] = 0.5f * (l[i] + r[i]);
        auto ramp = [n, d] (float& now, float to) { if (now < 0) now = to; const float st = (to - now) / (float) n; float g = now; for (int i = 0; i < n; ++i) { d[i] *= g; g += st; } now = to; };
        ramp (gNow, toGain ((gain - 5) * 4));
        float* a[] = { d }; float* b[] = { ao.data() }; tone->dsp->process (a, b, n);
        const float c = (float) (1.0 - 2.0 * M_PI * 12.0 / sr);  // toglie la corrente continua
        for (int i = 0; i < n; ++i) { const float x = ao[(size_t) i] * tone->level, y = x - dcx + c * dcy; dcx = x; dcy = std::fabs (y) < 1e-20f ? 0 : y; d[i] = y; }
        if (eqNew) { eqNew = false; q[0].copy (Biq::shelf (sr, 140, (bass - 5) * 2.4, false)); q[1].copy (Biq::peak (sr, 600, 0.7, (mid - 5) * 2.4)); q[2].copy (Biq::shelf (sr, 2600, (treb - 5) * 2.4, true)); }
        for (auto& e : q) e.run (d, n, 0);
        if (cab && cabOn) cab->run (d, n);
        const float v = vol / 5; ramp (vNow, v < 0.004f ? 0 : v * v);
        for (int i = 0; i < n; ++i) if (! std::isfinite (d[i])) { std::fill (d, d + n, 0.0f); dcx = dcy = 0; for (auto& e : q) e.z[0][0] = e.z[0][1] = 0; if (cab) cab->reset(); break; }
        std::copy (d, d + n, l); std::copy (d, d + n, r);
    }
    void run (float* l, float* r, int n, double sr, float* dl, float* dr)
    {
        const float to = on ? 1.0f : 0.0f; if (mx < 0) mx = to;
        if (mx == 0 && to == 0) return;
        const bool fade = mx != to; if (fade) { std::copy (l, l + n, dl); std::copy (r, r + n, dr); }
        if (kind == eq)
        {
            if (eqNew && adv) { eqNew = false; auto d = stages (band, sr); if (d.size() == st.size()) for (size_t k = 0; k < d.size(); ++k) st[k].copy (d[k]); else st.swap (d); }
            if (adv) { for (auto& e : st) { e.run (l, n, 0); e.run (r, n, 1); } }
            else {
            if (eqNew) { eqNew = false; q[0].copy (Biq::shelf (sr, 120, lo, false)); q[1].copy (Biq::peak (sr, mf, 0.8, mi)); q[2].copy (Biq::shelf (sr, 8000, hi, true)); }
            const float gain[3] = { lo, mi, hi }; for (int k = 0; k < 3; ++k) if (std::fabs (gain[k]) > 0.05f) { q[k].run (l, n, 0); q[k].run (r, n, 1); } }
        }
        else if (kind == dyn) dy.process (l, r, n, d); else if (kind == hum) hr.process (l, r, n, hp, much, only); else if (kind == wide) wi.process (l, r, n, ws); else if (kind == rev) re.process (l, r, n, rs); else if (kind == echo) ec.process (l, r, n, es); else if (kind == amp && tone) amplify (l, r, n, sr);
        if (fade) { const float st = (float) (1.0 / (0.01 * sr)); for (int i = 0; i < n; ++i) { mx = to > mx ? std::min (to, mx + st) : std::max (to, mx - st); l[i] = dl[i] + (l[i] - dl[i]) * mx; r[i] = dr[i] + (r[i] - dr[i]) * mx; } }
    }
};
struct Chain
{
    static constexpr size_t maxNodes = 12;
    std::array<std::unique_ptr<Node>, maxNodes> n; int see = -1;
    void reset() { for (auto& p : n) if (p) p->reset(); }
    void run (float* l, float* r, int k, double sr, float* a, float* b) { for (auto& p : n) if (p) p->run (l, r, k, sr, a, b); }
    // quanto toglie e se il gate e aperto: l'effetto che si sta guardando, altrimenti il primo
    void meter (std::vector<float>& v) const { const Node* d = see >= 0 && see < (int) maxNodes ? n[(size_t) see].get() : nullptr; if (d == nullptr || d->kind != Node::dyn) for (auto& p : n) if (p && p->kind == Node::dyn) { d = p.get(); break; } const bool ok = d != nullptr && d->kind == Node::dyn && d->on; v.push_back (ok ? d->dy.reduction : 0.0f); v.push_back (ok && d->dy.gateOpen ? 1.0f : 0.0f); }
};

// un effetto condiviso che non riceve niente e ha finito la coda smette di lavorare. Tre secondi: l'eco arriva a 2,5
struct Rest
{
    int still = 1 << 30;
    static float top (const float* l, const float* r, int n) { float p = 0; for (int i = 0; i < n; ++i) p = std::max (p, std::max (std::fabs (l[i]), std::fabs (r[i]))); return p; }
    bool sleeps (const float* l, const float* r, int n, double sr) { if (top (l, r, n) > 1e-7f) still = 0; return still > (int) (sr * 3); }
    void after (const float* l, const float* r, int n) { if (top (l, r, n) > 1e-6f) still = 0; else if (still < (1 << 30)) still += n; }
};

struct Smooth { float now = 0; bool first = true; void ramp (float to, int n, float& from, float& step) { if (first) { now = to; first = false; } from = now; step = (to - now) / (float) n; now = to; } };

// una traccia: la registrazione, e sopra i tratti puliti da Pulisci. Si passa dall'una agli altri senza toccare la registrazione
struct Source
{
    struct Part { std::unique_ptr<Pcm> f; int64_t at = 0; };
    static constexpr int64_t K = 4000000000LL;             // audio importato: il file n si legge da n x K in poi
    std::map<int, std::unique_ptr<Pcm>> extra;
    std::unique_ptr<Pcm> pcm; std::vector<Part> parts; Part trial; bool clean = false, tryOn = false; float now = 0, st = 0; std::vector<float> a, b, c, d;
    int64_t length() const { return pcm->length(); }
    // da chiamare una volta per blocco: il passaggio e una dissolvenza lunga un blocco
    void step (int n) { const float to = clean ? 1.0f : 0.0f; st = (to - now) / (float) n; from = now; now = to; }
    void read (int64_t pos, int n, float g, float* l, float* r)
    {
        if (pos > K / 2) { const int64_t k = (pos + K / 2) / K; const auto e = extra.find ((int) k); if (e != extra.end()) e->second->read (pos - k * K, n, g, l, r); else { std::fill (l, l + n, 0.0f); std::fill (r, r + n, 0.0f); } return; }
        pcm->read (pos, n, g, l, r);
        if ((parts.empty() || (from == 0 && now == 0)) && ! tryOn) return;
        if (from == now && ! tryOn) { over (pos, n, g, l, r); return; }
        a.resize ((size_t) n); b.resize ((size_t) n); std::copy (l, l + n, a.begin()); std::copy (r, r + n, b.begin());
        over (pos, n, g, a.data(), b.data());
        for (int i = 0; i < n; ++i) { const float w = tryOn ? 1.0f : std::max (0.0f, std::min (1.0f, from + st * (float) (i + 1))); l[i] += (a[(size_t) i] - l[i]) * w; r[i] += (b[(size_t) i] - r[i]) * w; }
    }
private:
    float from = 0;
    void over (int64_t pos, int n, float g, float* l, float* r)
    {
        if (tryOn) lay (trial, pos, n, g, l, r); else for (auto& p : parts) lay (p, pos, n, g, l, r);
    }
    void lay (Part& p, int64_t pos, int n, float g, float* l, float* r)
    {
        constexpr int F = 480; const int64_t end = p.at + p.f->length(), s = std::max (pos, p.at), e = std::min (pos + n, end); const int k = (int) (e - s), o = (int) (s - pos); if (k <= 0) return;
        c.resize ((size_t) k); d.resize ((size_t) k); p.f->read (s - p.at, k, g, c.data(), d.data()); const bool first = p.at == 0, last = end >= pcm->length();
        for (int i = 0; i < k; ++i) { const int64_t x = s + i; float w = 1; if (! first) w = std::min (w, (float) (x - p.at) / F); if (! last) w = std::min (w, (float) (end - x) / F); l[o + i] += (c[(size_t) i] - l[o + i]) * w; r[o + i] += (d[(size_t) i] - r[o + i]) * w; }
    }
};

class Mixer
{
public:
    static constexpr int maxN = 512;

    void start (double rate, int64_t len, float headroom)
    {
        sr = rate; length = len; head = headroom;
        limiter.prepare (sr); wide.prepare (sr);
        ourfx::DynSet d; L = limiter.latency (d);
        for (auto& b : { &x, &y, &w, &m, &cq }) for (auto& c : *b) c.assign (maxN, 0.0f);
    }
    int addTrack (const std::string& path, bool mono)
    {
        auto t = std::make_unique<Track>(); t->src.pcm = std::make_unique<Pcm> (path, mono);
        tracks.push_back (std::move (t)); return tracks.back()->src.pcm->ok() ? (int) tracks.size() - 1 : -1;
    }
    int addFx() { fx.push_back (std::make_unique<Fx>()); return (int) fx.size() - 1; }
    bool setCommon (int f, const std::string& path) { fx[(size_t) f]->common = std::make_unique<Pcm> (path, false); return fx[(size_t) f]->common->ok(); }
    bool addWet (int t, int f, const std::string& path, bool pre) { Wet v; v.fx = f; v.pre = pre; if (! path.empty()) v.pcm = std::make_unique<Pcm> (path, false); const bool ok = path.empty() || v.pcm->ok(); tracks[(size_t) t]->wets.push_back (std::move (v)); return ok; }

    // comandi: "t2.vol", "t2.w1" (mandata verso l'effetto 1), "t2.rev", "f0.vol", "rev.time", "master.vol"...
    // catene di tracce ed effetti: "t2.c0" = tipo del primo effetto (0 = niente), "t2.p0.thr" = una sua regolazione
    void set (const std::string& key, float v)
    {
        const auto dot = key.find ('.');
        if (dot == std::string::npos || dot == 0 || dot + 1 >= key.size()) return;
        const auto who = key.substr (0, dot), k = key.substr (dot + 1);
        std::unique_ptr<Node> made;                                            // si prepara e si butta fuori dal lucchetto: il suono non aspetta
        const bool layout = k[0] == 'c' && k.size() > 1 && k[1] >= '0' && k[1] <= '9';
        if (layout && v > 0.5f) made = std::make_unique<Node> ((int) std::lrint (v), sr);
        const std::lock_guard<std::mutex> g (lock);
        const bool on = v > 0.5f;
        if (who == "master") { if (k == "vol") masterDb = v; else if (k == "lim") limOn = on; else if (k == "ceil") limCeil = v; else if (k == "mono") mono = on; else if (k == "width") ws.width = v; else if (k == "apri") ws.open = v; else if (k == "bass") ws.bass = on; else if (k == "freq") ws.freq = v; return; }
        if (who == "click") { if (k == "on") click = on; else if (k == "vol") clickDb = v; else if (k == "bpm") clickBpm = std::max (20.0f, v); else if (k == "num") clickNum = std::max (1, (int) v); else if (k == "den") clickDen = std::max (1, (int) v); return; }
        if (who[0] == 'f') room ((size_t) std::atoi (who.c_str() + 1));
        const size_t i = (size_t) std::atoi (who.c_str() + 1);
        if (layout || k == "see" || (k[0] == 'p' && k.size() > 1 && k[1] >= '0' && k[1] <= '9'))
        {
            Chain* c = who[0] == 'f' ? (i < fx.size() ? &fx[i]->chain : nullptr) : i < tracks.size() ? &tracks[i]->chain : nullptr;
            if (c == nullptr) return;
            if (k == "see") { c->see = (int) std::lrint (v); return; }
            const size_t at = (size_t) std::atoi (k.c_str() + 1), d2 = k.find ('.');
            if (at >= Chain::maxNodes) return;
            if (layout) c->n[at].swap (made);
            else if (c->n[at] && d2 != std::string::npos && d2 + 1 < k.size()) c->n[at]->set (k.substr (d2 + 1), v);
            return;
        }
        if (who[0] == 'f') { if (i >= fx.size()) return; auto& f = *fx[i]; if (k == "vol") f.db = v; else if (k == "pan") f.pan = v; else if (k == "mute") f.mute = on; else if (k == "solo") f.solo = on; return; }
        if (i >= tracks.size()) return;
        auto& t = *tracks[i];
        if (k == "vol") t.db = v; else if (k == "pan") t.pan = v; else if (k == "mute") t.mute = on; else if (k == "solo") t.solo = on;
        else if (k == "off") t.off = on; else if (k == "mono") t.mono = on; else if (k == "clean") t.src.clean = on;
        else if (k[0] == 'w' && k.size() > 1 && k[1] >= '0' && k[1] <= '9') 
        {
            const int f = std::atoi (k.c_str() + 1); const bool p = k.back() == 'p'; if (f >= 64) return; bool found = false;
            for (auto& s : t.wets) if (s.fx == f) { found = true; if (p) s.pre = on; else s.db = v; }
            if (! found) { room ((size_t) f); Wet w; w.fx = f; if (p) w.pre = on; else w.db = v; t.wets.push_back (std::move (w)); }      // mandata nata qui: l'effetto suona nell'app
        }
    }

    // suono e cassa di un Ampli NAM: si preparano fuori, qui si scambiano soltanto
    void giveAmp (const std::string& who, int at, std::unique_ptr<Tone> tone, std::unique_ptr<Cab> cab)
    {
        const std::lock_guard<std::mutex> g (lock);
        const size_t i = (size_t) std::atoi (who.c_str() + 1);
        Chain* c = who[0] == 'f' ? (i < fx.size() ? &fx[i]->chain : nullptr) : i < tracks.size() ? &tracks[i]->chain : nullptr;
        if (c == nullptr || at < 0 || at >= (int) Chain::maxNodes || ! c->n[(size_t) at] || c->n[(size_t) at]->kind != Node::amp) return;
        std::swap (c->n[(size_t) at]->tone, tone); std::swap (c->n[(size_t) at]->cab, cab);
    }
    void setExtra (int t, int k, std::unique_ptr<Pcm> f) { const std::lock_guard<std::mutex> g (lock); if (t >= 0 && t < (int) tracks.size() && f != nullptr && f->ok()) std::swap (tracks[(size_t) t]->src.extra[k], f); }
    int stem = -1;                                                         // esporta una traccia da sola: i suoi pezzi e i suoi effetti, senza volume, pan e mandate
    double sampleRate() const { return sr; }
    float headroom() const { return head; }
    // un altro suono per la traccia (strumento MIDI rifatto): si scambia senza fermare la musica
    void setPcm (int t, std::unique_ptr<Pcm> f) { const std::lock_guard<std::mutex> g (lock); if (t >= 0 && t < (int) tracks.size() && f != nullptr && f->ok()) tracks[(size_t) t]->src.pcm.swap (f); }
    // tratti puliti di una traccia, dal piu vecchio al piu nuovo; trial = la prova dei 15 secondi (null = basta)
    void setParts (int t, std::vector<Source::Part> v) { const std::lock_guard<std::mutex> g (lock); if (t >= 0 && t < (int) tracks.size()) tracks[(size_t) t]->src.parts.swap (v); }
    void setTrial (int t, std::unique_ptr<Pcm> f, int64_t at, bool on) { const std::lock_guard<std::mutex> g (lock); if (t < 0 || t >= (int) tracks.size()) return; auto& s = tracks[(size_t) t]->src; if (f != nullptr) { s.trial.f.swap (f); s.trial.at = at; } s.tryOn = on && s.trial.f != nullptr; }
    bool noClick = false;                                                  // il metronomo non finisce nel file
    // tagli di una traccia ("t0") o del suono in comune di un effetto ("f0"); vuoto = file intero
    void setCuts (const std::string& who, bool whole, std::vector<Seg> v)
    {
        std::vector<Seg> ok; for (auto& s : v) if (s.b > s.a && s.a >= 0 && s.s >= 0) ok.push_back (s);
        std::sort (ok.begin(), ok.end(), [] (const Seg& p, const Seg& q) { return p.s < q.s; });
        for (size_t i = 0; i + 1 < ok.size(); ++i) if (ok[i].e() > ok[i + 1].s) ok[i].b = ok[i].a + ok[i + 1].s - ok[i].s;   // mai due pezzi insieme
        const std::lock_guard<std::mutex> g (lock); const size_t i = (size_t) std::atoi (who.c_str() + 1);
        Cuts* c = who[0] == 'f' ? (i < fx.size() ? &fx[i]->cuts : nullptr) : i < tracks.size() ? &tracks[i]->cuts : nullptr;
        if (c != nullptr) { c->whole = whole; c->v.swap (ok); }
    }

    void seek (int64_t p) { const std::lock_guard<std::mutex> g (lock); pos = std::max<int64_t> (0, std::min (p, length)); wantReset = true; }
    void setLoop (int64_t a, int64_t b) { const std::lock_guard<std::mutex> g (lock); loopA = a; loopB = b; }
    int64_t position() const { return std::max<int64_t> (0, pos - L); }           // quello che si sente adesso
    int64_t getLength() const { return length; }
    bool finished() const { return pos >= length + L + (int64_t) (sr * 4); }
    int latency() const { return L; }

    // out: stereo alternato
    void render (float* out, int n)
    {
        const std::lock_guard<std::mutex> g (lock);
        while (n > 0)
        {
            int k = std::min (n, (int) maxN);
            if (loopB > loopA && pos < loopB) k = (int) std::min<int64_t> (k, loopB - pos);
            block (out, k);
            out += 2 * k; n -= k; pos += k;
            if (loopB > loopA && pos == loopB) pos = loopA;                    // il giro riparte senza azzerare gli effetti
        }
    }

    struct Meter { float peak = 0, red = 0; bool gate = true; };
    // livelli dall'ultima lettura: master sinistro e destro, poi tracce (picco, dB tolti, gate)
    std::vector<float> meters()
    {
        const std::lock_guard<std::mutex> g (lock);
        std::vector<float> v { mL, mR, limiter.reduction }; mL = mR = 0;
        for (auto& t : tracks) { v.push_back (t->peak); t->chain.meter (v); t->peak = 0; }
        for (auto& f : fx) { v.push_back (f->peak); f->chain.meter (v); f->peak = 0; }
        return v;
    }

    // "Ascolta il ronzio": cerca da sola i 2 secondi piu silenziosi della traccia (ma non il vuoto digitale)
    std::vector<float> hum (int t)
    {
        Source* src; { const std::lock_guard<std::mutex> g (lock); if (t < 0 || t >= (int) tracks.size()) return {}; src = &tracks[(size_t) t]->src; }
        const int len = (int) (sr * 2); std::vector<float> l ((size_t) len), r ((size_t) len); double best = 1e9; int64_t at = -1; const int64_t total = src->length(), step = std::max<int64_t> (len / 4, total / 1200);
        for (int64_t p = 0; p + len <= total; p += step)
        {
            const std::lock_guard<std::mutex> g (lock); double e = 0; bool empty = false;
            for (int k = 0; k < 8 && ! empty; ++k) { src->read (p + k * len / 8, 1024, head, l.data(), r.data()); double q = 0; for (int i = 0; i < 1024; ++i) q += (double) l[(size_t) i] * l[(size_t) i] + (double) r[(size_t) i] * r[(size_t) i]; empty = q < 1e-13; e += q; }
            if (! empty && e < best) { best = e; at = p; }
        }
        if (at < 0) return {};
        { const std::lock_guard<std::mutex> g (lock); src->read (at, len, head, l.data(), r.data()); }
        for (int i = 0; i < len; ++i) l[(size_t) i] = 0.5f * (l[(size_t) i] + r[(size_t) i]);
        const auto h = ourfx::learnHum (l.data(), len, sr); if (! h.ok()) return {};
        std::vector<float> v { h.base, h.floorDb }; v.insert (v.end(), h.amp.begin(), h.amp.end()); return v;
    }

    // "Adatta al segnale": guarda la traccia intera e propone le soglie
    std::vector<float> measure (int t)
    {
        Source* src; { const std::lock_guard<std::mutex> g (lock); if (t < 0 || t >= (int) tracks.size()) return {}; src = &tracks[(size_t) t]->src; }
        std::vector<float> lev, l (4800), r (4800);
        const int64_t len = src->length(), step = std::max<int64_t> (4800, len / 1500);
        for (int64_t p = 0; p + 4800 < len; p += step)
        {
            const std::lock_guard<std::mutex> g (lock);
            src->read (p, 4800, head, l.data(), r.data());
            double e = 0; for (int i = 0; i < 4800; ++i) { const float v = std::max (std::fabs (l[(size_t) i]), std::fabs (r[(size_t) i])); e += (double) v * v; }
            lev.push_back ((float) (10.0 * std::log10 (e / 4800 + 1.0e-12)));
        }
        if (lev.empty()) return {};
        std::sort (lev.begin(), lev.end());
        auto at = [&] (double q) { return lev[(size_t) (q * (double) (lev.size() - 1))]; };
        const float loud = at (0.95), floorDb = at (0.10);
        std::vector<float> on; for (float v : lev) if (v > loud - 24) on.push_back (v);      // solo dove si suona davvero
        const float played = on[on.size() / 2];
        return { floorDb, played, loud };
    }

private:
    struct Wet { int fx = 0; bool pre = false; float db = -100; std::unique_ptr<Pcm> pcm; Smooth g; };
    struct Track
    {
        Source src; Cuts cuts; float db = 0, pan = 0; bool mute = false, solo = false, off = false, mono = false; Chain chain; std::vector<Wet> wets; Smooth gl, gr; float peak = 0;
    };
    struct Fx { float db = 0, pan = 0, peak = 0; bool mute = false, solo = false; std::unique_ptr<Pcm> common; Cuts cuts; Chain chain; Rest rest; Smooth gl, gr; std::array<std::vector<float>, 2> b { std::vector<float> (maxN), std::vector<float> (maxN) }; };

    static void add (float* d, const float* s, Smooth& g, float to, int n) { float a, st; g.ramp (to, n, a, st); if (a == 0 && st == 0) return; for (int i = 0; i < n; ++i) { d[i] += s[i] * a; a += st; } }
    static float panL (float p) { return std::cos ((p + 1) * (float) M_PI * 0.25f) * 1.41421356f; }
    static float panR (float p) { return std::sin ((p + 1) * (float) M_PI * 0.25f) * 1.41421356f; }

    void room (size_t f) { while (fx.size() <= f && fx.size() < 64) fx.push_back (std::make_unique<Fx>()); }
    void alone (float* out, int n)
    {
        std::fill (out, out + 2 * n, 0.0f); if (stem >= (int) tracks.size()) return; auto& t = *tracks[(size_t) stem];
        t.src.step (n); t.cuts.read (t.src, pos, n, head, x[0].data(), x[1].data(), cq);
        if (t.mono) for (int i = 0; i < n; ++i) x[0][(size_t) i] = x[1][(size_t) i] = 0.5f * (x[0][(size_t) i] + x[1][(size_t) i]);
        t.chain.run (x[0].data(), x[1].data(), n, sr, y[0].data(), y[1].data());
        for (int i = 0; i < n; ++i) { out[2 * i] = x[0][(size_t) i]; out[2 * i + 1] = x[1][(size_t) i]; }
    }
    void block (float* out, int n)
    {
        if (wantReset) { wantReset = false; for (auto& t : tracks) t->chain.reset(); for (auto& f : fx) f->chain.reset(); limiter.reset(); wide.reset(); }
        if (stem >= 0) { alone (out, n); return; }
        bool anySolo = false; for (auto& t : tracks) anySolo = anySolo || (t->solo && ! t->off); bool fxSolo = false; for (auto& f : fx) fxSolo = fxSolo || f->solo;
        for (auto& c : m) std::fill (c.begin(), c.begin() + n, 0.0f);
        for (auto& f : fx) { if (f->common != nullptr) f->cuts.read (*f->common, pos, n, head, f->b[0].data(), f->b[1].data(), cq); else for (auto& c : f->b) std::fill (c.begin(), c.begin() + n, 0.0f); }

        for (auto& tp : tracks)
        {
            auto& t = *tp;
            if (t.off) { t.gl.now = t.gr.now = 0; for (auto& s : t.wets) s.g.now = 0; continue; }
            // in Solo un effetto condiviso: le tracce non si sentono dirette, ma continuano a mandargli il suono
            const bool quiet = t.mute || (anySolo && ! t.solo), noDry = quiet || (fxSolo && ! t.solo);
            t.src.step (n);
            const float v = quiet ? 0.0f : toGain (t.db);
            t.cuts.read (t.src, pos, n, head, x[0].data(), x[1].data(), cq);
            if (t.mono) for (int i = 0; i < n; ++i) x[0][(size_t) i] = x[1][(size_t) i] = 0.5f * (x[0][(size_t) i] + x[1][(size_t) i]);
            t.chain.run (x[0].data(), x[1].data(), n, sr, y[0].data(), y[1].data());
            for (int i = 0; i < n; ++i) t.peak = std::max (t.peak, std::max (std::fabs (x[0][(size_t) i]), std::fabs (x[1][(size_t) i])) * v);
            { const float d = noDry ? 0.0f : v; add (m[0].data(), x[0].data(), t.gl, d * panL (t.pan), n); add (m[1].data(), x[1].data(), t.gr, d * panR (t.pan), n); }
            for (auto& s : t.wets)
            {
                const float to = quiet || s.db <= -60 ? 0.0f : toGain (s.db) * (s.pre ? 1.0f : v);
                if (to == 0 && s.g.now == 0) { s.g.first = false; continue; }
                if (s.pcm) t.cuts.read (*s.pcm, pos, n, head, w[0].data(), w[1].data(), cq);
                const auto& from = s.pcm ? w : x;                              // effetto tutto nostro: suona qui, dalla traccia
                Smooth c = s.g; add (fx[(size_t) s.fx]->b[0].data(), from[0].data(), c, to, n); add (fx[(size_t) s.fx]->b[1].data(), from[1].data(), s.g, to, n);
            }
        }
        for (auto& f : fx) { if (! f->rest.sleeps (f->b[0].data(), f->b[1].data(), n, sr)) { f->chain.run (f->b[0].data(), f->b[1].data(), n, sr, y[0].data(), y[1].data()); f->rest.after (f->b[0].data(), f->b[1].data(), n); } const float v = f->mute || (fxSolo && ! f->solo) ? 0 : toGain (f->db); for (int i = 0; i < n; ++i) f->peak = std::max (f->peak, std::max (std::fabs (f->b[0][(size_t) i]), std::fabs (f->b[1][(size_t) i])) * v); add (m[0].data(), f->b[0].data(), f->gl, v * panL (f->pan), n); add (m[1].data(), f->b[1].data(), f->gr, v * panR (f->pan), n); }
        { const bool on = ws.width != 1 || ws.bass || ws.open > 0; if (on || wasWide) wide.process (m[0].data(), m[1].data(), n, ws); wasWide = on; }
        float a, st; gM.ramp (toGain (masterDb), n, a, st);
        for (int i = 0; i < n; ++i) { m[0][(size_t) i] *= a; m[1][(size_t) i] *= a; a += st; }
        ourfx::DynSet d; d.gate = d.lev = d.comp = false; d.lim = limOn; d.ceil = limCeil;
        limiter.process (m[0].data(), m[1].data(), n, d);
        for (int i = 0; i < n; ++i)
        {
            float l = m[0][(size_t) i], r = m[1][(size_t) i];
            if (mono) l = r = 0.5f * (l + r);
            mL = std::max (mL, std::fabs (l)); mR = std::max (mR, std::fabs (r));
            out[2 * i] = l; out[2 * i + 1] = r;
        }
        if (click && ! noClick) tick (out, n);
    }

    void tick (float* out, int n)
    {
        const double beat = sr * 60.0 / clickBpm * 4.0 / clickDen; const int dur = (int) (sr * 0.03);
        for (int i = 0; i < n; ++i)
        {
            const int64_t at = pos - L + i; if (at < 0) continue; const int64_t k = (int64_t) ((double) at / beat); const int64_t in = at - (int64_t) std::ceil ((double) k * beat); if (in < 0 || in >= dur) continue;
            const float v = 0.35f * toGain (clickDb) * std::exp (-(float) in / (float) (sr * 0.006)) * std::sin (2.0f * (float) M_PI * (k % clickNum == 0 ? 1600.0f : 1000.0f) * (float) in / (float) sr); out[2 * i] += v; out[2 * i + 1] += v;
        }
    }

    bool click = false; float clickBpm = 120, clickDb = 0; int clickNum = 4, clickDen = 4;
    std::mutex lock;
    double sr = 48000; int64_t length = 0, pos = 0, loopA = 0, loopB = 0; float head = 1; int L = 0; bool wantReset = false;
    std::vector<std::unique_ptr<Track>> tracks; std::vector<std::unique_ptr<Fx>> fx;
    std::array<std::vector<float>, 2> x, y, w, m, cq;
    ourfx::Dynamics limiter; ourfx::Wide wide; ourfx::WideSet ws { 1, 0 }; bool wasWide = false;
    float masterDb = 0, limCeil = -1, mL = 0, mR = 0; bool limOn = true, mono = false; Smooth gM;
};
}
