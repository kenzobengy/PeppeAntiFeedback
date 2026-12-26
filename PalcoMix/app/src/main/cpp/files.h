#pragma once
// Dal FLAC al suono pronto da leggere, e dal mix all'mp3 o WAV
#include "mixer.h"
#include "dr_flac.h"
#include "lame.h"
#include <functional>

namespace pm
{
// scrive <out> (24 bit, mono se serve) e <out>.pk (picchi per il disegno: 1 byte ogni 'perPeak' campioni)
inline bool unpack (const std::string& in, const std::string& out, bool mono, float head, int perPeak, const std::function<bool (float)>& progress)
{
    drflac* f = drflac_open_file (in.c_str(), nullptr);
    if (f == nullptr) return false;
    const std::string tmp = out + ".tmp";
    FILE* o = std::fopen (tmp.c_str(), "wb"); FILE* p = std::fopen ((out + ".pk").c_str(), "wb");
    bool ok = o != nullptr && p != nullptr && f->channels == 2;
    std::vector<int32_t> b (8192 * 2); std::vector<uint8_t> raw (8192 * 6);
    float peak = 0; int cnt = 0; uint64_t done = 0;
    while (ok)
    {
        const auto n = (size_t) drflac_read_pcm_frames_s32 (f, 8192, b.data());
        if (n == 0) break;
        uint8_t* q = raw.data();
        auto put = [&] (int32_t v) { *q++ = (uint8_t) ((uint32_t) v >> 8); *q++ = (uint8_t) ((uint32_t) v >> 16); *q++ = (uint8_t) ((uint32_t) v >> 24); };
        for (size_t i = 0; i < n; ++i)
        {
            const int32_t l = b[2 * i], r = b[2 * i + 1];
            put (l); if (! mono) put (r);
            peak = std::max (peak, std::max (std::fabs ((float) l), std::fabs ((float) r)));
            if (++cnt == perPeak) { std::fputc ((int) std::min (255.0f, 255.0f * std::sqrt (std::min (1.0f, peak / 2147483648.0f * head))), p); peak = 0; cnt = 0; }
        }
        const size_t bytes = (size_t) (q - raw.data());
        ok = std::fwrite (raw.data(), 1, bytes, o) == bytes;
        done += n;
        if (! progress ((float) ((double) done / (double) std::max<uint64_t> (1, f->totalPCMFrameCount)))) ok = false;
    }
    ok = ok && (f->totalPCMFrameCount == 0 || done == f->totalPCMFrameCount);
    drflac_close (f);
    if (p != nullptr) std::fclose (p);
    if (o != nullptr) ok = std::fclose (o) == 0 && ok;
    if (ok) ok = std::rename (tmp.c_str(), out.c_str()) == 0; else std::remove (tmp.c_str());
    return ok;
}

// disegno dell'onda fra i campioni a e b, 'cols' colonne da 0 a 255. Da lontano usa i picchi gia pronti, da vicino il suono vero
inline std::vector<uint8_t> wave (const std::string& path, bool mono, float head, int perPeak, int64_t a, int64_t b, int cols)
{
    std::vector<uint8_t> o ((size_t) std::max (0, cols), 0); if (b <= a || cols <= 0 || a < 0) return o;
    const double per = (double) (b - a) / cols;
    if (per >= perPeak)
    {
        FILE* f = std::fopen ((path + ".pk").c_str(), "rb"); if (f == nullptr) return o;
        const int64_t k0 = a / perPeak, k1 = (b + perPeak - 1) / perPeak; std::vector<uint8_t> k ((size_t) (k1 - k0)); fseeko (f, k0, SEEK_SET); const size_t got = std::fread (k.data(), 1, k.size(), f); std::fclose (f);
        for (size_t i = 0; i < got; ++i) { const int c = std::min (cols - 1, std::max (0, (int) (((double) ((k0 + (int64_t) i) * perPeak + perPeak / 2 - a)) / per))); o[(size_t) c] = std::max (o[(size_t) c], k[i]); }
        return o;
    }
    Pcm f (path, mono); if (! f.ok()) return o;
    std::vector<float> l (4096), r (4096), top ((size_t) cols, 0);
    for (int64_t p = a; p < b; p += 4096) { const int n = (int) std::min<int64_t> (4096, b - p); f.read (p, n, head, l.data(), r.data()); for (int i = 0; i < n; ++i) { const size_t c = (size_t) std::min (cols - 1, (int) ((double) (p + i - a) / per)); top[c] = std::max (top[c], std::max (std::fabs (l[(size_t) i]), std::fabs (r[(size_t) i]))); } }
    for (size_t i = 0; i < o.size(); ++i) o[i] = (uint8_t) std::min (255.0f, 255.0f * std::sqrt (std::min (1.0f, top[i])));
    return o;
}

// livello ogni 'frame' campioni, per "Livella i cambi di gain": due byte, (dB + 120) * 2 e quanti punti saturi
inline std::vector<uint8_t> levels (const std::string& path, bool mono, float head, int frame, const std::function<bool (float)>& progress)
{
    Pcm f (path, mono); std::vector<uint8_t> o; if (! f.ok() || frame < 100) return o;
    const int64_t n = f.length() / frame; std::vector<float> l ((size_t) frame), r ((size_t) frame); o.reserve ((size_t) (2 * n));
    for (int64_t k = 0; k < n; ++k)
    {
        f.read (k * frame, frame, head, l.data(), r.data());
        double e = 0, q = 0; int sat = 0;
        for (auto* x : { l.data(), r.data() })
        {
            int flat = 0;                                  // onda tagliata: piu campioni di fila fermi vicino al massimo
            for (int i = 0; i < frame; ++i) { const float v = x[i]; (x == l.data() ? e : q) += (double) v * v; if (std::fabs (v) > 0.985f && i > 0 && std::fabs (v - x[i - 1]) < 0.0004f) { if (++flat == 2) ++sat; } else flat = 0; }
            if (mono) break;
        }
        o.push_back ((uint8_t) ourfx::clamp ((float) (10 * std::log10 (std::max (e, q) / frame + 1e-12) + 120) * 2, 0.0f, 255.0f)); o.push_back ((uint8_t) std::min (255, sat));
        if (k % 600 == 0 && ! progress ((float) k / (float) n)) return {};
    }
    return o;
}

// kbps 0 = WAV 24 bit. norm: punto piu forte a -1 dB. Ritorna "" oppure l'errore
inline std::string bounce (Mixer& m, const std::string& out, double sr, int64_t from, int64_t to, int kbps, bool norm, const std::string& title, const std::function<bool (float)>& progress)
{
    const int64_t total = to - from; if (total <= 0) return "vuoto";
    constexpr int N = 2048; std::vector<float> b (N * 2);
    float gain = 1;
    auto pass = [&] (const std::function<bool (const float*, int)>& sink, float p0, float p1) {
        m.setLoop (0, 0); m.seek (from);
        struct Quiet { Mixer& x; Quiet (Mixer& y) : x (y) { x.noClick = true; } ~Quiet() { x.noClick = false; } } hush (m);
        int skip = m.stem >= 0 ? 0 : m.latency(); int64_t left = total;
        while (left > 0) { m.render (b.data(), N); const int s = std::min (skip, N), k = (int) std::min<int64_t> (N - s, left); skip -= s; if (k > 0 && ! sink (b.data() + 2 * s, k)) return false; left -= k; if (! progress (p0 + (p1 - p0) * (float) (1.0 - (double) left / (double) total))) return false; }
        return true;
    };
    if (norm) { float pk = 0; if (! pass ([&] (const float* d, int n) { for (int i = 0; i < 2 * n; ++i) pk = std::max (pk, std::fabs (d[i])); return true; }, 0, 0.5f)) return "annullato"; if (pk > 1e-5f) gain = toGain (-1) / pk; }
    FILE* f = std::fopen (out.c_str(), "wb+"); if (f == nullptr) return "file";
    bool ok = true;
    if (kbps > 0)
    {
        lame_t g = lame_init(); lame_set_in_samplerate (g, (int) sr); lame_set_num_channels (g, 2); const int os = sr > 48000 ? (((int) sr) % 44100 == 0 ? 44100 : 48000) : (int) sr; lame_set_out_samplerate (g, os);
        lame_set_brate (g, kbps); lame_set_quality (g, 2); lame_set_write_id3tag_automatic (g, 0);
        if (lame_init_params (g) < 0) { lame_close (g); std::fclose (f); return "mp3"; }
        std::vector<uint8_t> mp (N * 5 / 4 + 7200); std::vector<float> t (N * 2);
        ok = pass ([&] (const float* d, int n) { for (int i = 0; i < 2 * n; ++i) t[(size_t) i] = d[i] * gain; const int k = lame_encode_buffer_interleaved_ieee_float (g, t.data(), n, mp.data(), (int) mp.size()); return k >= 0 && std::fwrite (mp.data(), 1, (size_t) k, f) == (size_t) k; }, norm ? 0.5f : 0, 1);
        if (ok) { int k = lame_encode_flush (g, mp.data(), (int) mp.size()); if (k > 0) std::fwrite (mp.data(), 1, (size_t) k, f); k = (int) lame_get_lametag_frame (g, mp.data(), mp.size()); if (k > 0 && k <= (int) mp.size()) { std::fseek (f, 0, SEEK_SET); std::fwrite (mp.data(), 1, (size_t) k, f); } }
        lame_close (g);
    }
    else
    {
        const uint32_t data = (uint32_t) (total * 6), rate = (uint32_t) sr; uint8_t h[44] = { 'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0 };
        auto p32 = [&] (int at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = (uint8_t) (v >> (8 * i)); };
        p32 (4, data + 36); p32 (24, rate); p32 (28, rate * 6); h[32] = 6; h[34] = 24; h[36] = 'd'; h[37] = 'a'; h[38] = 't'; h[39] = 'a'; p32 (40, data);
        std::fwrite (h, 1, 44, f); std::vector<uint8_t> t (N * 6);
        ok = pass ([&] (const float* d, int n) { uint8_t* q = t.data(); for (int i = 0; i < 2 * n; ++i) { const int32_t v = (int32_t) std::lrint (ourfx::clamp (d[i] * gain, -1.0f, 1.0f) * 8388607.0f); *q++ = (uint8_t) v; *q++ = (uint8_t) (v >> 8); *q++ = (uint8_t) (v >> 16); } return std::fwrite (t.data(), 6, (size_t) n, f) == (size_t) n; }, norm ? 0.5f : 0, 1);
    }
    (void) title;
    ok = std::fclose (f) == 0 && ok;
    if (! ok) { std::remove (out.c_str()); return "annullato"; }
    return {};
}
}
