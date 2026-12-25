#include "OurFx.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <string>
using namespace ourfx;
static int bad = 0;
static void ok (bool b, const char* t, double v = 0) { printf ("%s %s (%.3f)\n", b ? "ok    " : "ERRORE", t, v); bad += ! b; }
static std::vector<float> rd (const std::string& n, double at, double sec)
{
    FILE* f = fopen (("/mnt/user-data/uploads/" + n + "_take005.wav").c_str(), "rb"); unsigned char h[12]; fread (h, 1, 12, f); uint32_t z = 0; char id[5] = {};
    for (;;) { fread (id, 1, 4, f); fread (&z, 4, 1, f); if (std::string (id) == "data") break; fseek (f, z + (z & 1), SEEK_CUR); }
    fseek (f, (long) (at * 48000) * 3, SEEK_CUR); std::vector<float> v ((size_t) (sec * 48000)); for (auto& x : v) { unsigned char b[3]; fread (b, 1, 3, f); x = (float) ((int32_t) ((uint32_t) b[0] << 8 | (uint32_t) b[1] << 16 | (uint32_t) b[2] << 24) / 2147483648.0); } fclose (f); return v;
}
static double rms (const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return 10 * log10 (s / (double) (b - a) + 1e-20); }
static double pk (const std::vector<float>& v) { double m = 0; for (float x : v) m = std::max (m, (double) fabs (x)); return 20 * log10 (m + 1e-12); }
static double tone (const std::vector<float>& v, size_t a, size_t b, double f) { double c = 0, s = 0, w = 0; for (size_t i = a; i < b; ++i) { const double k = .5 - .5 * cos (6.283185307 * (double) (i - a) / (double) (b - a)); c += k * v[i] * cos (6.283185307 * f * (double) i / 48000); s += k * v[i] * sin (6.283185307 * f * (double) i / 48000); w += k; } return 20 * log10 (2 * sqrt (c * c + s * s) / w + 1e-12); }
template <class F> static double cpu (std::vector<float>& l, std::vector<float>& r, int bs, F f) { auto t = std::chrono::steady_clock::now(); for (size_t i = 0; i + (size_t) bs <= l.size(); i += (size_t) bs) f (l.data() + i, r.data() + i, bs); return std::chrono::duration<double> (std::chrono::steady_clock::now() - t).count() / ((double) l.size() / 48000) * 100; }

int main()
{
    const auto voce = rd ("Voce", 1200, 40), basso = rd ("Basso", 1200, 40), pano = rd ("Pano_Batteria", 1200, 40);
    {   // tutto spento = identico, solo in ritardo
        for (bool ah : { false, true }) { Dynamics d; d.prepare (48000); DynSet s; s.gate = s.comp = s.lim = s.lev = false; s.ahead = ah; auto l = voce, r = voce; cpu (l, r, 333, [&] (float* a, float* b, int n) { d.process (a, b, n, s); });
            const size_t L = (size_t) d.latency (s); double e = 0; for (size_t i = L; i < 480000; ++i) e = std::max (e, (double) fabs (l[i] - voce[i - L])); ok (e < 1e-6, ah ? "Dinamica spenta: identica col ritardo dichiarato" : "Dinamica spenta dal vivo: identica, zero ritardo", e);
            // mix 0 = pulito allineato
            Dynamics q; q.prepare (48000); DynSet t; t.ahead = ah; t.mix = 0; l = voce; r = voce; cpu (l, r, 128, [&] (float* a, float* b, int n) { q.process (a, b, n, t); }); e = 0; for (size_t i = L; i < 480000; ++i) e = std::max (e, (double) fabs (l[i] - voce[i - L])); ok (e < 1e-6, "Mix a zero: naturale e allineato", e); }
    }
    {   // il tetto non si supera mai
        for (bool ah : { false, true }) { Dynamics d; d.prepare (48000); DynSet s; s.ahead = ah; s.ceil = -6; s.out = 18; auto l = pano, r = pano; const double c = cpu (l, r, 128, [&] (float* a, float* b, int n) { d.process (a, b, n, s); }); ok (pk (l) <= -5.99, ah ? "limiter con anticipo sotto il tetto di -6 dB" : "limiter dal vivo sotto il tetto di -6 dB", pk (l)); printf ("       CPU Dinamica %.2f%%\n", c); }
    }
    {   // urlo finto: la stessa voce, 12 dB piu forte a meta
        auto v = voce; for (auto& x : v) x *= 0.5f; for (size_t i = 960000; i < 1200000; ++i) v[i] *= 4; auto l = v, r = v; Dynamics d; d.prepare (48000); DynSet s; s.gateThr = -45; s.lev = true; s.levTarget = -30; s.levDown = 14; s.comp = false; cpu (l, r, 128, [&] (float* a, float* b, int n) { d.process (a, b, n, s); });
        const double prima = rms (v, 980000, 1200000) - rms (v, 700000, 950000), dopo = rms (l, 980000, 1200000) - rms (l, 700000, 950000); ok (dopo < prima - 5, "il livellatore avvicina l'urlo", dopo); printf ("       distacco urlo prima %.1f dB, dopo %.1f dB\n", prima, dopo);
    }
    {   // gate su rumore basso
        std::vector<float> l (480000), r; for (size_t i = 0; i < l.size(); ++i) l[i] = (i < 96000 ? 0.2f : 0.0005f) * (float) sin (i * 0.05); r = l; const auto in = l; Dynamics d; d.prepare (48000); DynSet s; s.gateThr = -50; s.comp = false; cpu (l, r, 64, [&] (float* a, float* b, int n) { d.process (a, b, n, s); }); ok (fabs (rms (l, 300000, 400000) - rms (in, 300000, 400000) + 12) < 0.3, "gate: abbassa di 12 dB nelle pause", rms (l, 300000, 400000) - rms (in, 300000, 400000)); }
    {   // riverbero
        for (float t : { 0.6f, 1.6f, 4.0f }) { Reverb v; v.prepare (48000); RevSet s; s.mix = 1; s.time = t; s.damp = 0; s.pre = 0; s.lowCut = 20; s.highCut = 18000; std::vector<float> l (48000 * 6), r; l[0] = 1; r = l; cpu (l, r, 256, [&] (float* a, float* b, int n) { v.process (a, b, n, s); });
            const double d1 = rms (l, (size_t) (48000 * 0.1 * t), (size_t) (48000 * 0.2 * t)), d2 = rms (l, (size_t) (48000 * 0.6 * t), (size_t) (48000 * 0.7 * t)), rt = 0.5 * t * 60 / (d1 - d2); ok (fabs (rt - t) < 0.25 * t, "riverbero: la durata e quella scritta", rt); }
        Reverb v; v.prepare (48000); RevSet s; s.mix = 1; auto l = voce, r = voce; const double c = cpu (l, r, 128, [&] (float* a, float* b, int n) { v.process (a, b, n, s); }); printf ("       CPU Riverbero %.2f%%, livello %.1f dB rispetto alla voce, picco %.1f\n", c, rms (l, 480000, l.size()) - rms (voce, 480000, voce.size()), pk (l)); double lr = 0, ll = 0, rr = 0; for (size_t i = 480000; i < l.size(); ++i) { lr += l[i] * r[i]; ll += l[i] * l[i]; rr += r[i] * r[i]; } ok (fabs (lr / sqrt (ll * rr)) < 0.35, "riverbero davvero stereo (somiglianza tra i lati)", lr / sqrt (ll * rr));
        Reverb z; z.prepare (48000); s.time = 10; std::vector<float> a (48000 * 60), b; for (size_t i = 0; i < a.size(); ++i) a[i] = 0.3f * (float) ((rand() % 2001) - 1000) / 1000; b = a; cpu (a, b, 512, [&] (float* p, float* q, int n) { z.process (p, q, n, s); }); ok (std::isfinite (a.back()) && pk (a) < 20, "riverbero lungo: non scappa", pk (a)); }
    {   // delay
        Echo e; e.prepare (48000); EchoSet s; s.mix = 1; s.ms = 500; s.feedback = 0.5f; s.lowCut = 20; s.highCut = 20000; std::vector<float> l (144000), r; l[100] = 1; r = l; cpu (l, r, 100, [&] (float* a, float* b, int n) { e.process (a, b, n, s); }); size_t at = 0; for (size_t i = 0; i < 40000; ++i) if (fabs (l[i]) > fabs (l[at])) at = i; ok (at == 24100, "delay: tempo esatto (500 ms)", (double) at - 100);
        s.mix = 0.25f; auto a = voce, b = voce; const double c = cpu (a, b, 128, [&] (float* p, float* q, int n) { s.ms = 300 + 200 * (float) ((rand() >> 6) & 1); e.process (p, q, n, s); }); double j = 0, j0 = 0; for (size_t i = 1; i < a.size(); ++i) { j = std::max (j, (double) fabs (a[i] - a[i - 1])); j0 = std::max (j0, (double) fabs (voce[i] - voce[i - 1])); } ok (j < j0 * 1.6, "delay: cambiando tempo niente clic", j / j0); printf ("       CPU Delay %.2f%%\n", c);
        Echo t; t.prepare (48000); s = {}; s.throwOnly = true; s.mix = 1; a = voce; b = voce; cpu (a, b, 128, [&] (float* p, float* q, int n) { t.process (p, q, n, s); }); ok (pk (a) < -80, "LANCIA: senza premere non prende niente", pk (a)); }
    {   // ronzio: vero basso + ronzio aggiunto
        const double f0 = 50.03; auto nota = rd ("Basso", 1300, 40); std::vector<float> pausa (48000 * 4), hum (nota.size() + pausa.size()); const double am[5] = { 0.004, 0.0015, 0.003, 0.0004, 0.0012 };
        for (size_t i = 0; i < hum.size(); ++i) for (int k = 0; k < 5; ++k) hum[i] += (float) (am[k] * sin (6.283185307179586 * f0 * (k + 1) * (double) i / 48000 + k));
        std::vector<float> in (hum.size()), pul (hum.size()); for (size_t i = 0; i < in.size(); ++i) { pul[i] = i < pausa.size() ? 0.0f : nota[i - pausa.size()]; in[i] = pul[i] + hum[i] + 1e-5f * (float) ((rand() % 2001) - 1000) / 1000; }
        const auto h = learnHum (in.data(), (int) pausa.size(), 48000); ok (fabs (h.base - f0) < 0.015, "ronzio: frequenza esatta trovata", h.base);
        HumRemover q; q.prepare (48000); auto l = in, r = in; const double c = cpu (l, r, 128, [&] (float* a, float* b, int n) { q.process (a, b, n, h, 1); }); std::vector<float> res (in.size()); for (size_t i = 0; i < in.size(); ++i) res[i] = l[i] - pul[i];
        printf ("       ronzio %.1f dB -> in pausa %.1f, sotto le note %.1f; CPU %.2f%%\n", rms (hum, 0, 96000), rms (res, 96000, 190000), rms (res, 240000, res.size()), c); ok (rms (res, 96000, 190000) < rms (hum, 0, 96000) - 20, "ronzio: tolto in pausa", 0); ok (rms (res, 240000, res.size()) < rms (hum, 0, 96000) - 10, "ronzio: tolto anche sotto le note", 0);
    }
    {   // sul basso vero
        double best = 0; std::vector<float> p; auto t = rd ("Basso", 420, 140); for (size_t i = 0; i + 192000 < t.size(); i += 48000) { const double v = rms (t, i, i + 192000); if (v < best) { best = v; p.assign (t.begin() + (long) i, t.begin() + (long) i + 192000); } }
        const auto h = learnHum (p.data(), (int) p.size(), 48000); HumRemover q; q.prepare (48000); auto l = p; l.insert (l.end(), p.begin(), p.end()); l = p; q.process (l.data(), nullptr, (int) l.size(), h, 1); int k = 0; for (float a : h.amp) k += a > 0;
        printf ("basso vero: pausa %.1f dB, base %.3f Hz, %d multipli; 50 Hz %.1f -> %.1f, 150 Hz %.1f -> %.1f, 250 Hz %.1f -> %.1f\n", best, h.base, k, tone (p, 96000, 192000, h.base), tone (l, 96000, 192000, h.base), tone (p, 96000, 192000, 3 * h.base), tone (l, 96000, 192000, 3 * h.base), tone (p, 96000, 192000, 5 * h.base), tone (l, 96000, 192000, 5 * h.base)); }
    printf (bad ? "%d ERRORI\n" : "tutto a posto\n", bad); return bad;
}
