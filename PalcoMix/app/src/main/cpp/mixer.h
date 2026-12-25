#pragma once
// Motore dell'app: legge le tracce del brano, applica i nostri effetti (gli stessi di PalcoDaw) e fa il mix.
#include "OurFx.h"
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
    void copy (const Biq& o) { b0 = o.b0; b1 = o.b1; b2 = o.b2; a1 = o.a1; a2 = o.a2; }
    void run (float* x, int n, int ch) { double p = z[ch][0], q = z[ch][1]; for (int i = 0; i < n; ++i) { const double v = x[i], y = b0 * v + p; p = b1 * v - a1 * y + q; q = b2 * v - a2 * y; x[i] = (float) y; } z[ch][0] = std::fabs (p) < 1e-20 ? 0 : p; z[ch][1] = std::fabs (q) < 1e-20 ? 0 : q; }
};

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

struct Smooth { float now = 0; bool first = true; void ramp (float to, int n, float& from, float& step) { if (first) { now = to; first = false; } from = now; step = (to - now) / (float) n; now = to; } };

class Mixer
{
public:
    static constexpr int maxN = 512;

    void start (double rate, int64_t len, float headroom)
    {
        sr = rate; length = len; head = headroom;
        limiter.prepare (sr); rev.prepare (sr); echo.prepare (sr);
        ourfx::DynSet d; L = limiter.latency (d);
        for (auto& b : { &x, &y, &w, &m, &ri, &ei }) for (auto& c : *b) c.assign (maxN, 0.0f);
    }
    int addTrack (const std::string& path, bool mono)
    {
        auto t = std::make_unique<Track>(); t->pcm = std::make_unique<Pcm> (path, mono); t->dyn.prepare (sr);
        t->d.gate = false; t->d.comp = false; t->d.lim = false;
        tracks.push_back (std::move (t)); return tracks.back()->pcm->ok() ? (int) tracks.size() - 1 : -1;
    }
    int addFx() { fx.push_back (std::make_unique<Fx>()); return (int) fx.size() - 1; }
    bool setCommon (int f, const std::string& path) { fx[(size_t) f]->common = std::make_unique<Pcm> (path, false); return fx[(size_t) f]->common->ok(); }
    bool addWet (int t, int f, const std::string& path, bool pre) { Wet v; v.fx = f; v.pre = pre; v.pcm = std::make_unique<Pcm> (path, false); const bool ok = v.pcm->ok(); tracks[(size_t) t]->wets.push_back (std::move (v)); return ok; }

    // comandi: "t2.vol", "t2.w1" (mandata verso l'effetto 1), "t2.rev", "f0.vol", "rev.time", "master.vol"...
    void set (const std::string& key, float v)
    {
        const std::lock_guard<std::mutex> g (lock);
        const auto dot = key.find ('.');
        if (dot == std::string::npos) return;
        const auto who = key.substr (0, dot), k = key.substr (dot + 1);
        const bool on = v > 0.5f;
        if (who == "master") { if (k == "vol") masterDb = v; else if (k == "lim") limOn = on; else if (k == "ceil") limCeil = v; else if (k == "mono") mono = on; return; }
        if (who == "rev") { if (k == "vol") revDb = v; else if (k == "mute") revMute = on; else if (k == "time") rs.time = v; else if (k == "size") rs.size = v; else if (k == "pre") rs.pre = v; else if (k == "low") rs.lowCut = v; else if (k == "high") rs.highCut = v; else if (k == "damp") rs.damp = v; return; }
        if (who == "echo") { if (k == "vol") echoDb = v; else if (k == "mute") echoMute = on; else if (k == "ms") es.ms = v; else if (k == "fb") es.feedback = v; else if (k == "low") es.lowCut = v; else if (k == "high") es.highCut = v; else if (k == "ping") es.ping = on; else if (k == "duck") es.duck = v; return; }
        const size_t i = (size_t) std::atoi (who.c_str() + 1);
        if (who[0] == 'f') { if (i >= fx.size()) return; auto& f = *fx[i]; if (k == "vol") f.db = v; else if (k == "pan") f.pan = v; else if (k == "mute") f.mute = on; return; }
        if (i >= tracks.size()) return;
        auto& t = *tracks[i]; auto& d = t.d;
        if (k == "vol") t.db = v; else if (k == "pan") t.pan = v; else if (k == "mute") t.mute = on; else if (k == "solo") t.solo = on;
        else if (k == "rev") t.toRev = v; else if (k == "echo") t.toEcho = v;
        else if (k[0] == 'w' && k.size() > 1 && k[1] >= '0' && k[1] <= '9') { const int f = std::atoi (k.c_str() + 1); for (auto& s : t.wets) if (s.fx == f) s.db = v; }
        else if (k == "eq") { t.eqOn = on; } else if (k == "lo") { t.lo = v; t.eqNew = true; } else if (k == "mi") { t.mi = v; t.eqNew = true; } else if (k == "hi") { t.hi = v; t.eqNew = true; } else if (k == "mf") { t.mf = v; t.eqNew = true; }
        else if (k == "dyn") t.dynOn = on;
        else if (k == "gate") d.gate = on; else if (k == "gthr") d.gateThr = v; else if (k == "grange") d.gateRange = v; else if (k == "grel") d.gateRel = v; else if (k == "ghold") d.gateHold = v;
        else if (k == "lev") d.lev = on; else if (k == "ltarget") d.levTarget = v; else if (k == "ldown") d.levDown = v; else if (k == "lup") d.levUp = v;
        else if (k == "comp") d.comp = on; else if (k == "thr") d.thr = v; else if (k == "ratio") d.ratio = v; else if (k == "atk") d.atk = v; else if (k == "rel") d.rel = v;
        else if (k == "lim") d.lim = on; else if (k == "ceil") d.ceil = v; else if (k == "out") d.out = v; else if (k == "mix") d.mix = v;
    }

    void seek (int64_t p) { const std::lock_guard<std::mutex> g (lock); pos = std::max<int64_t> (0, std::min (p, length)); wantReset = true; }
    void setLoop (int64_t a, int64_t b) { const std::lock_guard<std::mutex> g (lock); loopA = a; loopB = b; }
    int64_t position() const { return std::max<int64_t> (0, pos - 2 * L); }           // quello che si sente adesso
    int64_t getLength() const { return length; }
    bool finished() const { return pos >= length + 2 * L + (int64_t) (sr * 4); }
    int latency() const { return 2 * L; }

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
        for (auto& t : tracks) { v.push_back (t->peak); v.push_back (t->dynOn ? t->dyn.reduction : 0.0f); v.push_back (t->dyn.gateOpen ? 1.0f : 0.0f); t->peak = 0; }
        return v;
    }

    // "Adatta al segnale": guarda la traccia intera e propone le soglie
    std::vector<float> measure (int t)
    {
        Pcm* src; { const std::lock_guard<std::mutex> g (lock); if (t < 0 || t >= (int) tracks.size()) return {}; src = tracks[(size_t) t]->pcm.get(); }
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
        std::unique_ptr<Pcm> pcm; float db = 0, pan = 0; bool mute = false, solo = false, eqOn = true, eqNew = true, dynOn = false; float lo = 0, mi = 0, hi = 0, mf = 1000, toRev = -100, toEcho = -100;
        Biq eq[3]; ourfx::DynSet d; ourfx::Dynamics dyn; std::vector<Wet> wets; Smooth gl, gr, gRev, gEcho; float peak = 0;
    };
    struct Fx { float db = 0, pan = 0; bool mute = false; std::unique_ptr<Pcm> common; Smooth gl, gr; std::array<std::vector<float>, 2> b { std::vector<float> (maxN), std::vector<float> (maxN) }; };

    static void add (float* d, const float* s, Smooth& g, float to, int n) { float a, st; g.ramp (to, n, a, st); if (a == 0 && st == 0) return; for (int i = 0; i < n; ++i) { d[i] += s[i] * a; a += st; } }
    static float panL (float p) { return std::cos ((p + 1) * (float) M_PI * 0.25f) * 1.41421356f; }
    static float panR (float p) { return std::sin ((p + 1) * (float) M_PI * 0.25f) * 1.41421356f; }

    void block (float* out, int n)
    {
        if (wantReset) { wantReset = false; for (auto& t : tracks) { t->dyn.reset(); for (auto& e : t->eq) e.z[0][0] = e.z[0][1] = e.z[1][0] = e.z[1][1] = 0; } limiter.reset(); rev.reset(); echo.reset(); }
        bool anySolo = false; for (auto& t : tracks) anySolo = anySolo || t->solo;
        for (auto& c : m) std::fill (c.begin(), c.begin() + n, 0.0f);
        for (auto& c : ri) std::fill (c.begin(), c.begin() + n, 0.0f);
        for (auto& c : ei) std::fill (c.begin(), c.begin() + n, 0.0f);
        for (auto& f : fx) { if (f->common != nullptr) f->common->read (pos - L, n, head, f->b[0].data(), f->b[1].data()); else for (auto& c : f->b) std::fill (c.begin(), c.begin() + n, 0.0f); }

        for (auto& tp : tracks)
        {
            auto& t = *tp;
            const bool quiet = t.mute || (anySolo && ! t.solo);
            const float v = quiet ? 0.0f : toGain (t.db);
            t.pcm->read (pos, n, head, x[0].data(), x[1].data());
            if (t.eqNew) { t.eqNew = false; t.eq[0].copy (Biq::shelf (sr, 120, t.lo, false)); t.eq[1].copy (Biq::peak (sr, t.mf, 0.8, t.mi)); t.eq[2].copy (Biq::shelf (sr, 8000, t.hi, true)); }
            if (t.eqOn) { const float gain[3] = { t.lo, t.mi, t.hi }; for (int k = 0; k < 3; ++k) if (std::fabs (gain[k]) > 0.05f) for (int c = 0; c < 2; ++c) t.eq[k].run (x[(size_t) c].data(), n, c); }
            // la Dinamica ritarda di L: spenta ritarda soltanto, cosi le tracce restano allineate
            auto d = t.d; d.ahead = true; if (! t.dynOn) { d.gate = d.lev = d.comp = d.lim = false; d.out = 0; d.mix = 1; }
            t.dyn.process (x[0].data(), x[1].data(), n, d);
            for (int i = 0; i < n; ++i) t.peak = std::max (t.peak, std::max (std::fabs (x[0][(size_t) i]), std::fabs (x[1][(size_t) i])) * v);
            add (m[0].data(), x[0].data(), t.gl, v * panL (t.pan), n); add (m[1].data(), x[1].data(), t.gr, v * panR (t.pan), n);
            const float a = v * toGain (t.toRev <= -60 ? -120 : t.toRev), b = v * toGain (t.toEcho <= -60 ? -120 : t.toEcho);
            { Smooth s = t.gRev; add (ri[0].data(), x[0].data(), s, a, n); add (ri[1].data(), x[1].data(), t.gRev, a, n); }
            { Smooth s = t.gEcho; add (ei[0].data(), x[0].data(), s, b, n); add (ei[1].data(), x[1].data(), t.gEcho, b, n); }
            for (auto& s : t.wets)
            {
                const float to = quiet || s.db <= -60 ? 0.0f : toGain (s.db) * (s.pre ? 1.0f : v);
                if (to == 0 && s.g.now == 0) { s.g.first = false; continue; }
                s.pcm->read (pos - L, n, head, w[0].data(), w[1].data());
                Smooth c = s.g; add (fx[(size_t) s.fx]->b[0].data(), w[0].data(), c, to, n); add (fx[(size_t) s.fx]->b[1].data(), w[1].data(), s.g, to, n);
            }
        }
        for (auto& f : fx) { const float v = f->mute ? 0 : toGain (f->db); add (m[0].data(), f->b[0].data(), f->gl, v * panL (f->pan), n); add (m[1].data(), f->b[1].data(), f->gr, v * panR (f->pan), n); }
        rs.mix = 1; es.mix = 1;
        rev.process (ri[0].data(), ri[1].data(), n, rs); echo.process (ei[0].data(), ei[1].data(), n, es);
        { const float v = revMute ? 0 : toGain (revDb); Smooth s = gRev; add (m[0].data(), ri[0].data(), s, v, n); add (m[1].data(), ri[1].data(), gRev, v, n); }
        { const float v = echoMute ? 0 : toGain (echoDb); Smooth s = gEcho; add (m[0].data(), ei[0].data(), s, v, n); add (m[1].data(), ei[1].data(), gEcho, v, n); }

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
    }

    std::mutex lock;
    double sr = 48000; int64_t length = 0, pos = 0, loopA = 0, loopB = 0; float head = 1; int L = 0; bool wantReset = false;
    std::vector<std::unique_ptr<Track>> tracks; std::vector<std::unique_ptr<Fx>> fx;
    std::array<std::vector<float>, 2> x, y, w, m, ri, ei;
    ourfx::Dynamics limiter; ourfx::Reverb rev; ourfx::Echo echo; ourfx::RevSet rs; ourfx::EchoSet es;
    float masterDb = 0, limCeil = -1, revDb = 0, echoDb = 0, mL = 0, mR = 0; bool limOn = true, mono = false, revMute = false, echoMute = false; Smooth gM, gRev, gEcho;
};
}
