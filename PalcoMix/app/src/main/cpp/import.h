#pragma once
// Un file audio qualsiasi (gia decodificato da Android) diventa un file del brano: stessa frequenza, 24 bit
#include "clean.h"

namespace pm
{
struct Importer
{
    Importer (const std::string& p, bool mono, float head, double from, double to) : w (p, mono, head), step (from / to)
    {
        cut = std::min (1.0, to / from) * 0.97; half = (int) std::ceil (24 / cut); past.assign ((size_t) half * 2, 0.0f);
        table.resize ((size_t) (24 * R + 2));                                  // meta di un sinc con finestra di Kaiser
        auto i0 = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= x / (2 * k); s += t * t; } return s; };
        for (size_t i = 0; i < table.size(); ++i) { const double x = (double) i / R, q = x / 24; table[i] = (float) (q >= 1 ? 0 : (x < 1e-9 ? 1 : std::sin (M_PI * x) / (M_PI * x)) * i0 (9 * std::sqrt (1 - q * q)) / i0 (9)); }
        next = half;
    }
    bool put (const float* d, int n)                                            // stereo alternato
    {
        if (step == 1.0) { l.resize ((size_t) n); r.resize ((size_t) n); for (int i = 0; i < n; ++i) { l[(size_t) i] = d[2 * i]; r[(size_t) i] = d[2 * i + 1]; } made += n; return w.put (l.data(), r.data(), n); }
        past.insert (past.end(), d, d + 2 * n); const auto have = (int64_t) past.size() / 2; l.clear(); r.clear();
        for (; next + half + 1 < (double) have; next += step)
        {
            const auto c = (int64_t) next; double a = 0, b = 0;
            for (int64_t k = c - half + 1; k <= c + half; ++k) { const double x = std::fabs (next - (double) k) * cut * R; const auto i = (size_t) x; if (i + 1 >= table.size()) continue; const double g = table[i] + (table[i + 1] - table[i]) * (x - (double) i); a += g * past[(size_t) (2 * k)]; b += g * past[(size_t) (2 * k + 1)]; }
            l.push_back ((float) (a * cut)); r.push_back ((float) (b * cut));
        }
        const auto drop = std::max<int64_t> (0, (int64_t) next - half - 1); past.erase (past.begin(), past.begin() + 2 * drop); next -= (double) drop;
        made += (int64_t) l.size(); return l.empty() || w.put (l.data(), r.data(), (int) l.size());
    }
    int64_t finish (bool keep) { if (keep && step != 1.0) { std::vector<float> z ((size_t) (2 * half + 2) * 2, 0.0f); keep = put (z.data(), (int) z.size() / 2); } return w.close (keep && made > 0) ? made : 0; }
private:
    static constexpr int R = 512; clean::PcmWriter w; double step, cut = 1, next = 0; int half = 0; int64_t made = 0; std::vector<float> past, l, r, table;
};

// WAV 24 bit di un file del brano, per rimandarlo al computer
inline bool toWav (const std::string& in, bool mono, float head, double sr, const std::string& out)
{
    Pcm f (in, mono); FILE* o = f.ok() ? std::fopen (out.c_str(), "wb") : nullptr; if (o == nullptr) return false;
    const int ch = mono ? 1 : 2; const uint32_t data = (uint32_t) (f.length() * 3 * ch), rate = (uint32_t) sr; uint8_t h[44] = { 'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,(uint8_t) ch,0 };
    auto p32 = [&] (int at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = (uint8_t) (v >> (8 * i)); };
    p32 (4, data + 36); p32 (24, rate); p32 (28, rate * 3 * (uint32_t) ch); h[32] = (uint8_t) (3 * ch); h[34] = 24; h[36] = 'd'; h[37] = 'a'; h[38] = 't'; h[39] = 'a'; p32 (40, data);
    bool ok = std::fwrite (h, 1, 44, o) == 44; std::vector<float> l (4096), r (4096); std::vector<uint8_t> t;
    for (int64_t p = 0; p < f.length() && ok; p += 4096)
    {
        const int n = (int) std::min<int64_t> (4096, f.length() - p); f.read (p, n, head, l.data(), r.data()); t.clear();
        for (int i = 0; i < n; ++i) for (int c = 0; c < ch; ++c) { const int32_t v = (int32_t) std::lrint (ourfx::clamp ((c ? r : l)[(size_t) i], -1.0f, 1.0f) * 8388607.0f); t.push_back ((uint8_t) v); t.push_back ((uint8_t) (v >> 8)); t.push_back ((uint8_t) (v >> 16)); }
        ok = std::fwrite (t.data(), 1, t.size(), o) == t.size();
    }
    return std::fclose (o) == 0 && ok;
}
}
