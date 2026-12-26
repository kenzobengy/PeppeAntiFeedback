#pragma once
// Tracce suonate da un file SF2: dalle note registrate si rifa il suono, in un file come quelli delle altre tracce
#include "clean.h"
#include "Notes.h"

namespace pm
{
inline std::vector<notes::Ev> readNotes (const std::string& path)
{
    std::vector<notes::Ev> v; FILE* f = std::fopen (path.c_str(), "rb"); if (f == nullptr) return v;
    char line[96]; while (std::fgets (line, sizeof (line), f) != nullptr) { long long at; int s, a, b; if (std::sscanf (line, "%lld %d %d %d", &at, &s, &a, &b) == 4 && at >= 0) v.push_back ({ at, (uint8_t) s, (uint8_t) (a & 127), (uint8_t) (b & 127) }); }
    std::fclose (f); return v;
}
inline std::string renderNotes (const std::string& sf2, const notes::Setup& k, const std::string& notesFile, double rate, float head, int64_t length, const std::string& out, const std::function<bool (float)>& progress)
{
    std::string err; auto font = notes::Font::open (sf2, err); if (font == nullptr) return err;
    const auto ev = readNotes (notesFile); notes::Synth s (font, k.bank, k.program, rate); s.shape (k.attack, k.release);
    notes::Filter fl; fl.semis = k.semis; fl.threshold = std::max (1, k.threshold); fl.doubleMs = k.doubleMs;
    clean::PcmWriter w (out, false, head); if (w.f == nullptr || w.k == nullptr) return "spazio";
    const float g = k.volume <= -39.9f ? 0.0f : std::pow (10.0f, k.volume * 0.05f); constexpr int N = 4096; std::vector<float> l (N), r (N); size_t e = 0;
    for (int64_t at = 0; at < length; at += N)
    {
        const int n = (int) std::min<int64_t> (N, length - at); int p = 0;
        for (; e < ev.size() && ev[e].at < at + n; ++e)
        {
            const int q = (int) (ev[e].at - at); if (q > p) { s.render (&l[(size_t) p], &r[(size_t) p], q - p, g); p = q; }
            auto x = ev[e]; if (fl.run (x, rate)) s.event (x.s, x.a, x.b);
        }
        if (p < n) s.render (&l[(size_t) p], &r[(size_t) p], n - p, g);
        if (! w.put (l.data(), r.data(), n)) return "spazio";
        if (! progress ((float) (at + n) / (float) length)) return "annullato";
    }
    return w.close (true) ? "" : "spazio";
}
}
