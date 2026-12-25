#pragma once
// Ampli NAM nell'app: stesso percorso del suono dell'Ampli NAM di PalcoDaw (gain, suono .nam, toni, cassa, volume)
#include "OurFx.h"
#include "NAM/get_dsp.h"
#include "NAM/slimmable.h"
#include <complex>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

namespace pm
{
struct Tone { std::unique_ptr<nam::DSP> dsp; float level = 1; bool sizes = false; double rate = 48000; };

inline std::vector<uint8_t> readAll (const std::string& path, size_t most)
{
    std::vector<uint8_t> v; FILE* f = std::fopen (path.c_str(), "rb"); if (f == nullptr) return v;
    std::fseek (f, 0, SEEK_END); const long n = std::ftell (f); std::fseek (f, 0, SEEK_SET);
    if (n > 0 && (size_t) n <= most) { v.resize ((size_t) n); if (std::fread (v.data(), 1, v.size(), f) != v.size()) v.clear(); }
    std::fclose (f); return v;
}

inline std::unique_ptr<Tone> loadTone (const std::string& path, bool full, int block, std::string& err)
{
    const auto raw = readAll (path, 64u << 20); if (raw.empty()) { err = "manca"; return {}; }
    try
    {
        const auto json = nlohmann::json::parse (raw.begin(), raw.end());
        auto t = std::make_unique<Tone>(); nam::DspLoadOptions o; o.prewarm = false; t->dsp = nam::get_dsp (json, o);
        if (t->dsp == nullptr || t->dsp->NumInputChannels() != 1 || t->dsp->NumOutputChannels() != 1) { err = "rovinato"; return {}; }
        if (auto* s = dynamic_cast<nam::SlimmableModel*> (t->dsp.get())) { t->sizes = ! s->GetSlimmableSizeBreakpoints().empty(); s->SetSlimmableSize (full ? 1.0 : 0.0); }
        const double r = t->dsp->GetExpectedSampleRate(); t->rate = r > 8000 ? r : 48000;
        if (t->dsp->HasLoudness()) t->level = ourfx::toGain ((float) std::max (-30.0, std::min (30.0, -18.0 - t->dsp->GetLoudness())));
        t->dsp->SetPrewarmOnReset (true); t->dsp->Reset (t->rate, block);
        std::vector<float> a ((size_t) block, 0.05f), b ((size_t) block); float* i[] = { a.data() }; float* q[] = { b.data() };
        for (int k = 0; k < 4; ++k) { t->dsp->process (i, q, block); for (float x : b) if (! std::isfinite (x)) { err = "rovinato"; return {}; } }
        t->dsp->Reset (t->rate, block);
        return t;
    }
    catch (...) { err = "rovinato"; }
    return {};
}

// WAV di una cassa: 16, 24, 32 bit o virgola mobile, solo il primo canale
inline bool readWav (const std::string& path, std::vector<float>& out, double& rate, double most = 10)
{
    const auto d = readAll (path, 64u << 20); if (d.size() < 44 || std::memcmp (d.data(), "RIFF", 4) != 0 || std::memcmp (d.data() + 8, "WAVE", 4) != 0) return false;
    auto u16 = [&] (size_t p) { return (uint32_t) d[p] | (uint32_t) d[p + 1] << 8; }; auto u32 = [&] (size_t p) { return u16 (p) | u16 (p + 2) << 16; };
    uint32_t kind = 0, ch = 0, bits = 0;
    for (size_t p = 12; p + 8 <= d.size();)
    {
        const size_t n = u32 (p + 4), b = p + 8;
        if (std::memcmp (&d[p], "fmt ", 4) == 0 && n >= 16 && b + 16 <= d.size()) { kind = u16 (b); ch = u16 (b + 2); rate = u32 (b + 4); bits = u16 (b + 14); if (kind == 0xfffe && n >= 26 && b + 26 <= d.size()) kind = u16 (b + 24); }
        if (std::memcmp (&d[p], "data", 4) == 0)
        {
            const size_t w = bits / 8, fr = w * ch; if (fr == 0 || rate < 8000 || ! ((kind == 1 && (w == 2 || w == 3 || w == 4)) || (kind == 3 && w == 4))) return false;
            const size_t c = std::min (n, d.size() - b) / fr; if (c < 8 || (double) c > rate * most) return false;
            out.resize (c);
            for (size_t i = 0; i < c; ++i) { const uint8_t* q = &d[b + i * fr]; if (kind == 3) std::memcpy (&out[i], q, 4); else { uint32_t v = 0; for (size_t k = 0; k < w; ++k) v |= (uint32_t) q[k] << (8 * (4 - w + k)); out[i] = (float) (int32_t) v / 2147483648.0f; } }
            return true;
        }
        p = b + n + (n & 1);
    }
    return false;
}

// convoluzione senza ritardo: i primi 256 campioni diretti, la coda a blocchi con la FFT
class Cab
{
public:
    static constexpr int P = 256, N = 512; using C = std::complex<float>;
    static std::unique_ptr<Cab> load (const std::string& path, double sr)
    {
        std::vector<float> x; double r = 0; if (! readWav (path, x, r)) return {};
        float top = 0; for (float v : x) { if (! std::isfinite (v)) return {}; top = std::max (top, std::fabs (v)); } if (top <= 0) return {};
        size_t first = 0; while (std::fabs (x[first]) < top * 0.003f) ++first; first = first > 8 ? first - 8 : 0;
        x.erase (x.begin(), x.begin() + (long) first); x.resize (std::min (x.size(), (size_t) (r * 0.17)));
        if (std::fabs (r - sr) > 1)      // sinc con finestra
        {
            const double st = r / sr, cut = std::min (1.0, sr / r) * 0.94; std::vector<float> y ((size_t) ((double) x.size() / st) + 32);
            for (size_t i = 0; i < y.size(); ++i) { const double c = (double) i * st; double s = 0; for (int k = (int) c - 31; k <= (int) c + 32; ++k) if (k >= 0 && k < (int) x.size()) { const double u = k - c, w = 0.5 + 0.5 * std::cos (M_PI * std::min (1.0, std::fabs (u) / 32.5)); s += x[(size_t) k] * w * (std::fabs (u) < 1e-9 ? cut : std::sin (M_PI * cut * u) / (M_PI * u)); } y[i] = (float) s; }
            x.swap (y);
        }
        const int n = (int) x.size(), tail = std::min (n / 8, (int) (sr * 0.01)); for (int i = 0; i < tail; ++i) x[(size_t) (n - 1 - i)] *= (float) i / (float) tail;
        double sum = 0; int count = 0;   // stesso volume con e senza cassa: media fra 100 e 4000 Hz
        for (double hz = 100; hz < 4000; hz *= 1.02) { const double w = 2 * M_PI * hz / sr; double a = 0, b = 0; for (int i = 0; i < n; ++i) { a += x[(size_t) i] * std::cos (w * i); b += x[(size_t) i] * std::sin (w * i); } sum += a * a + b * b; ++count; }
        const float g = sum > 0 ? (float) (1 / std::sqrt (sum / count)) : 1; for (float& v : x) v *= g;
        auto c = std::make_unique<Cab>(); c->set (x); return c;
    }
    void set (std::vector<float> x)
    {
        for (int i = 0; i < N / 2; ++i) tw[(size_t) i] = std::polar (1.0f, (float) (-2 * M_PI * i / N));
        const size_t parts = std::max<size_t> (1, (x.size() + P - 1) / P); x.resize (parts * P, 0.0f); std::copy (x.begin(), x.begin() + P, head.begin());
        H.assign (parts - 1, {}); X.assign (std::max<size_t> (1, parts - 1), {});
        for (size_t k = 1; k < parts; ++k) { auto& h = H[k - 1]; h.fill (0); for (int i = 0; i < P; ++i) h[(size_t) i] = x[k * P + (size_t) i]; fft (h, false); }
        reset();
    }
    void reset() { in.fill (0); tail.fill (0); for (auto& v : X) v.fill (0); fill = 0; at = 0; }
    void run (float* d, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            in[(size_t) (P + fill)] = d[i];                       // in: blocco di prima + quello in corso
            const float* z = &in[(size_t) (P + fill)]; float y = 0; for (int k = 0; k < P; ++k) y += head[(size_t) k] * z[-k];
            d[i] = y + tail[(size_t) fill];
            if (++fill == P) { fill = 0; block(); }
        }
    }
private:
    void block()
    {
        if (! H.empty())
        {
            auto& s = X[at]; for (int i = 0; i < N; ++i) s[(size_t) i] = in[(size_t) i]; fft (s, false);
            std::array<C, N> o; o.fill (0);
            for (size_t k = 0; k < H.size(); ++k) { const auto& a = X[(at + X.size() - k) % X.size()]; const auto& h = H[k]; for (size_t i = 0; i <= N / 2; ++i) o[i] += C (a[i].real() * h[i].real() - a[i].imag() * h[i].imag(), a[i].real() * h[i].imag() + a[i].imag() * h[i].real()); }
            for (size_t i = 1; i < N / 2; ++i) o[N - i] = std::conj (o[i]);
            fft (o, true); for (size_t i = 0; i < P; ++i) tail[i] = o[P + i].real() / N;
            at = (at + 1) % X.size();
        }
        std::copy (in.begin() + P, in.end(), in.begin());
    }
    void fft (std::array<C, N>& a, bool inv) const
    {
        for (int i = 1, j = 0; i < N; ++i) { int b = N >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
        for (int len = 2; len <= N; len <<= 1) for (int i = 0; i < N; i += len) for (int k = 0; k < len / 2; ++k) { C w = tw[(size_t) (k * (N / len))]; if (inv) w = std::conj (w); C& u = a[(size_t) (i + k)]; C& q = a[(size_t) (i + k + len / 2)]; const C v (q.real() * w.real() - q.imag() * w.imag(), q.real() * w.imag() + q.imag() * w.real()); q = u - v; u += v; }
    }
    std::array<C, N / 2> tw; std::array<float, P> head {}, tail {}; std::array<float, N> in {}; std::vector<std::array<C, N>> H, X; size_t at = 0; int fill = 0;
};
}
