#pragma once
// Pulisci: toglie da una traccia i rientri delle altre. Stesso metodo di PalcoDaw (Cleaner.cpp), qui senza JUCE
#include "mixer.h"
#include <complex>
#include <condition_variable>
#include <functional>
#include <map>
#include <thread>

namespace pm
{
namespace clean
{
template <class T> T lim (T a, T b, T v) { return v < a ? a : v > b ? b : v; }
inline void v_add (float* d, const float* s, int n) { for (int i = 0; i < n; ++i) d[i] += s[i]; }
inline void v_sub (float* d, const float* s, int n) { for (int i = 0; i < n; ++i) d[i] -= s[i]; }
inline void v_mul (float* d, float g, int n) { for (int i = 0; i < n; ++i) d[i] *= g; }
inline void v_sma (float* d, const float* s, float g, int n) { for (int i = 0; i < n; ++i) d[i] -= s[i] * g; }
inline float v_max (const float* s, int n) { float m = n > 0 ? s[0] : 0; for (int i = 1; i < n; ++i) m = std::max (m, s[i]); return m; }
using cf = std::complex<float>;

// tabella frequenza x tempo
struct Spec
{
    int F = 0, T = 0;
    std::vector<float> re, im;
    void size (int f, int t) { F = f; T = t; re.assign ((size_t) f * (size_t) t, 0.0f); im = re; }
    float* r (int f) { return re.data() + (size_t) f * (size_t) T; }
    float* i (int f) { return im.data() + (size_t) f * (size_t) T; }
    const float* r (int f) const { return re.data() + (size_t) f * (size_t) T; }
    const float* i (int f) const { return im.data() + (size_t) f * (size_t) T; }
};
struct Map2
{
    int F = 0, T = 0;
    std::vector<float> v;
    void size (int f, int t) { F = f; T = t; v.assign ((size_t) f * (size_t) t, 0.0f); }
    float* row (int f) { return v.data() + (size_t) f * (size_t) T; }
    const float* row (int f) const { return v.data() + (size_t) f * (size_t) T; }
};

// trasformata reale: N campioni come N/2 numeri complessi
struct Fft
{
    explicit Fft (int order) : n (1 << (order - 1)), tw ((size_t) n), ex ((size_t) n + 1), rev ((size_t) n), z ((size_t) n)
    {
        for (int i = 0; i < n; ++i) { const double a = -2.0 * M_PI * i / n; tw[(size_t) i] = { (float) std::cos (a), (float) std::sin (a) }; int r = 0; for (int b = 0; b < order - 1; ++b) if (i & (1 << b)) r |= 1 << (order - 2 - b); rev[(size_t) i] = r; }
        for (int i = 0; i <= n; ++i) { const double a = -M_PI * i / n; ex[(size_t) i] = { (float) std::cos (a), (float) std::sin (a) }; }
    }
    // x: 2n campioni; re, im: n + 1 numeri
    void forward (const float* x, float* re, float* im)
    {
        for (int i = 0; i < n; ++i) z[(size_t) rev[(size_t) i]] = { x[2 * i], x[2 * i + 1] };
        run (false);
        for (int k = 0; k <= n; ++k)
        {
            const cf a = z[(size_t) (k % n)], b = std::conj (z[(size_t) ((n - k) % n)]), e = 0.5f * (a + b), d = a - b, o { 0.5f * d.imag(), -0.5f * d.real() }, w = ex[(size_t) k];
            re[k] = e.real() + w.real() * o.real() - w.imag() * o.imag(); im[k] = e.imag() + w.real() * o.imag() + w.imag() * o.real();
        }
    }
    void inverse (const float* re, const float* im, float* x)
    {
        for (int k = 0; k < n; ++k)
        {
            const cf a { re[k], im[k] }, b { re[n - k], -im[n - k] }, e = a + b, d = a - b, w = ex[(size_t) k];
            const cf o { d.real() * w.real() + d.imag() * w.imag(), d.imag() * w.real() - d.real() * w.imag() };       // d * conj(w)
            z[(size_t) rev[(size_t) k]] = { 0.5f * (e.real() - o.imag()), 0.5f * (e.imag() + o.real()) };
        }
        run (true);
        const float g = 1.0f / (float) n;
        for (int i = 0; i < n; ++i) { x[2 * i] = z[(size_t) i].real() * g; x[2 * i + 1] = z[(size_t) i].imag() * g; }
    }
private:
    void run (bool back)
    {
        const float sg = back ? -1.0f : 1.0f;
        for (int h = 1; h < n; h *= 2)
        {
            const int st = n / (2 * h);
            for (int a = 0; a < n; a += 2 * h)
                for (int k = 0; k < h; ++k)
                {
                    const cf w = tw[(size_t) (k * st)]; cf& p = z[(size_t) (a + k)]; cf& q = z[(size_t) (a + k + h)];
                    const float wi = w.imag() * sg, tr = q.real() * w.real() - q.imag() * wi, ti = q.real() * wi + q.imag() * w.real();
                    q = { p.real() - tr, p.imag() - ti }; p = { p.real() + tr, p.imag() + ti };
                }
        }
    }
    int n; std::vector<cf> tw, ex; std::vector<int> rev; std::vector<cf> z;
};

struct Stft
{
    explicit Stft (int order) : fft (order), W (1 << order), H (W / 4), win ((size_t) W), buf ((size_t) W), re ((size_t) W / 2 + 1), im (re)
    {
        for (int i = 0; i < W; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * (float) M_PI * (float) i / (float) W);
    }
    static int frames (int n, int h) { return n / h + 4; }
    // il primo quadro comincia 3 passi prima dell'inizio: ogni campione e coperto quattro volte
    void forward (const float* x, int n, Spec& s)
    {
        const int T = frames (n, H), F = W / 2 + 1; s.size (F, T); const float g = 2.0f / (float) W;
        for (int t = 0; t < T; ++t)
        {
            const int a = (t - 3) * H;
            for (int i = 0; i < W; ++i) buf[(size_t) i] = (a + i >= 0 && a + i < n) ? x[a + i] * win[(size_t) i] * g : 0.0f;
            fft.forward (buf.data(), re.data(), im.data());
            for (int f = 0; f < F; ++f) { s.r (f)[t] = re[(size_t) f]; s.i (f)[t] = im[(size_t) f]; }
        }
    }
    void inverse (const Spec& s, float* x, int n)
    {
        std::fill (x, x + n, 0.0f); const float g = (float) W * 0.5f / 1.5f;
        for (int t = 0; t < s.T; ++t)
        {
            for (int f = 0; f < s.F; ++f) { re[(size_t) f] = s.r (f)[t]; im[(size_t) f] = s.i (f)[t]; }
            im[0] = im[(size_t) W / 2] = 0;
            fft.inverse (re.data(), im.data(), buf.data());
            const int a = (t - 3) * H;
            for (int i = std::max (0, -a); i < W && a + i < n; ++i) x[a + i] += buf[(size_t) i] * win[(size_t) i] * g;
        }
    }
    Fft fft; int W, H; std::vector<float> win, buf, re, im;
};

// media mobile, ai bordi specchiata
inline void box1 (const float* in, float* out, int n, int k)
{
    const int h = k / 2;
    auto at = [&] (int i) { if (i < 0) i = -1 - i; if (i >= n) i = 2 * n - 1 - i; return in[lim (0, n - 1, i)]; };
    const float g = 1.0f / (float) k;
    for (int i = 0; i < n; ++i)
    {
        if (i >= h && i + h < n) { float s = 0.0f; for (int j = -h; j <= h; ++j) s += in[i + j]; out[i] = s * g; }
        else { float s = 0.0f; for (int j = -h; j <= h; ++j) s += at (i + j); out[i] = s * g; }
    }
}
inline void smooth (Map2& m, int kf, int kt)
{
    std::vector<float> tmp ((size_t) m.T);
    if (kt > 1) for (int f = 0; f < m.F; ++f) { box1 (m.row (f), tmp.data(), m.T, kt); std::copy (tmp.begin(), tmp.end(), m.row (f)); }
    if (kf > 1)
    {
        Map2 o; o.size (m.F, m.T);
        const int h = kf / 2;
        for (int f = 0; f < m.F; ++f)
        {
            float* d = o.row (f);
            for (int j = -h; j <= h; ++j)
            {
                int q = f + j; if (q < 0) q = -1 - q; if (q >= m.F) q = 2 * m.F - 1 - q;
                v_add (d, m.row (lim (0, m.F - 1, q)), m.T);
            }
            v_mul (d, 1.0f / (float) kf, m.T);
        }
        m.v.swap (o.v);
    }
}
inline void power (const Spec& s, Map2& m)
{
    m.size (s.F, s.T);
    for (size_t k = 0; k < m.v.size(); ++k) m.v[k] = s.re[k] * s.re[k] + s.im[k] * s.im[k];
}

// somma di a * conj(b), scritta a corsie perche il compilatore la faccia in parallelo
inline void cdot (const float* ar, const float* ai, const float* br, const float* bi, int n, double& re, double& im)
{
    float r[8] {}, q[8] {};
    int i = 0;
    for (; i + 8 <= n; i += 8)
        for (int k = 0; k < 8; ++k)
        {
            r[k] += ar[i + k] * br[i + k] + ai[i + k] * bi[i + k];
            q[k] += ai[i + k] * br[i + k] - ar[i + k] * bi[i + k];
        }
    double sr = 0.0, si = 0.0;
    for (int k = 0; k < 8; ++k) { sr += r[k]; si += q[k]; }
    for (; i < n; ++i) { sr += ar[i] * br[i] + ai[i] * bi[i]; si += ai[i] * br[i] - ar[i] * bi[i]; }
    re = sr; im = si;
}

// A h = q con A hermitiana definita positiva (Cholesky)
inline bool solve (std::vector<std::complex<double>>& A, std::vector<std::complex<double>>& q, int D)
{
    auto a = [&] (int i, int j) -> std::complex<double>& { return A[(size_t) (i * D + j)]; };
    for (int j = 0; j < D; ++j)
    {
        double d = a (j, j).real();
        for (int k = 0; k < j; ++k) d -= std::norm (a (j, k));
        if (! (d > 0.0)) return false;
        d = std::sqrt (d);
        a (j, j) = d;
        for (int i = j + 1; i < D; ++i)
        {
            auto s = a (i, j);
            for (int k = 0; k < j; ++k) s -= a (i, k) * std::conj (a (j, k));
            a (i, j) = s / d;
        }
    }
    for (int i = 0; i < D; ++i) { auto s = q[(size_t) i]; for (int k = 0; k < i; ++k) s -= a (i, k) * q[(size_t) k]; q[(size_t) i] = s / a (i, i).real(); }
    for (int i = D; --i >= 0;) { auto s = q[(size_t) i]; for (int k = i + 1; k < D; ++k) s -= std::conj (a (k, i)) * q[(size_t) k]; q[(size_t) i] = s / a (i, i).real(); }
    return true;
}

// Come arrivano i riferimenti in Y: minimi quadrati ripesati (dove il resto e forte, cioe sui colpi, il peso e basso).
// parts[m] = quello che di Y viene dal riferimento m
inline bool fit (const Spec& Y, const std::vector<const Spec*>& refs, int taps, int tapsHigh, int splitBin, int lastBin,
          std::vector<Spec>& parts, const std::function<bool()>& stop, int rounds = 4)
{
    const int F = Y.F, T = Y.T, M = (int) refs.size();
    parts.resize ((size_t) M);
    for (auto& p : parts) p.size (F, T);
    if (M == 0) return true;
    Spec R = Y;
    Map2 P;
    std::vector<float> wr ((size_t) T), wi ((size_t) T), w ((size_t) T), sr ((size_t) T), si ((size_t) T);
    std::vector<std::complex<double>> A, q;
    for (int it = 0; it < rounds; ++it)
    {
        power (R, P);
        smooth (P, 5, 3);
        for (int f = 0; f < std::min (F, lastBin); ++f)
        {
            if ((f & 63) == 0 && stop && stop()) return false;
            const int L = f < splitBin ? taps : tapsHigh, D = M * L;
            const float* p = P.row (f);
            double mean = 0.0;
            for (int t = 0; t < T; ++t) mean += p[t];
            mean /= T;
            // un passo di pesi normalizzati attorno a 1: conti in virgola mobile corta senza problemi
            const float lo = (float) (1.0e-3 * mean) + 1.0e-16f;
            for (int t = 0; t < T; ++t) w[(size_t) t] = lo / std::max (p[t], lo);
            A.assign ((size_t) (D * D), {});
            q.assign ((size_t) D, {});
            double tr = 0.0;
            for (int a = 0; a < D; ++a)
            {
                const int la = a % L; auto& X = *refs[(size_t) (a / L)];
                const float* xr = X.r (f); const float* xi = X.i (f);
                for (int t = la; t < T; ++t) { wr[(size_t) t] = xr[t - la] * w[(size_t) t]; wi[(size_t) t] = xi[t - la] * w[(size_t) t]; }
                for (int b = 0; b <= a; ++b)
                {
                    const int lb = b % L, s = std::max (la, lb); auto& Z = *refs[(size_t) (b / L)];
                    double re, im;
                    cdot (wr.data() + s, wi.data() + s, Z.r (f) + s - lb, Z.i (f) + s - lb, T - s, re, im);     // S(a,b) = somma w xa conj(xb)
                    // serve A(b,a) = S(a,b); A(a,b) = conj
                    A[(size_t) (a * D + b)] = { re, -im };
                    A[(size_t) (b * D + a)] = { re, im };
                    if (a == b) tr += re;
                }
                double re, im;
                cdot (Y.r (f) + la, Y.i (f) + la, wr.data() + la, wi.data() + la, T - la, re, im);              // somma w y conj(xa)
                q[(size_t) a] = { re, im };
            }
            const double reg = 1.0e-3 * tr / D + 1.0e-18;
            for (int a = 0; a < D; ++a) A[(size_t) (a * D + a)] += reg;
            if (! solve (A, q, D)) continue;
            const bool last = it == rounds - 1;
            std::copy (Y.r (f), Y.r (f) + T, R.r (f));
            std::copy (Y.i (f), Y.i (f) + T, R.i (f));
            for (int m = 0; m < M; ++m)
            {
                std::fill (sr.begin(), sr.end(), 0.0f); std::fill (si.begin(), si.end(), 0.0f);
                for (int l = 0; l < L; ++l)
                {
                    const float hr = (float) q[(size_t) (m * L + l)].real(), hi = (float) q[(size_t) (m * L + l)].imag();
                    const float* xr = refs[(size_t) m]->r (f); const float* xi = refs[(size_t) m]->i (f);
                    float* dr = sr.data() + l; float* di = si.data() + l;
                    for (int t = 0; t < T - l; ++t) { dr[t] += hr * xr[t] - hi * xi[t]; di[t] += hr * xi[t] + hi * xr[t]; }
                }
                v_sub (R.r (f), sr.data(), T);
                v_sub (R.i (f), si.data(), T);
                if (last) { std::copy (sr.begin(), sr.end(), parts[(size_t) m].r (f)); std::copy (si.begin(), si.end(), parts[(size_t) m].i (f)); }
            }
        }
    }
    return true;
}

class Cleaner
{
public:
    struct Source { std::string path; bool mono = false, use = true, dirty = false; float loud = -200.0f; };
    struct Piece
    {
        int order = 12, len = 0, pad = 0, lastBin = 0;
        struct Chan { Spec Y; Spec S; Map2 ipow; };
        std::vector<Chan> ch; std::vector<std::vector<float>> dry;
    };
    Cleaner (double r, float headroom, int64_t length) : rate (r), head (headroom), to (length), fftOrder (r > 100000.0 ? 14 : r > 50000.0 ? 13 : 12) {}
    Source target; std::vector<Source> refs; int channels = 1;
    double rate; float head; int64_t from_ = 0, to;                       // tratto da pulire
    int64_t begin() const { return from_; }
    int64_t end() const { return to; }
    void guess (const std::function<bool()>& stop);
    std::shared_ptr<Piece> analyse (int64_t from, int len, const std::function<bool()>& stop) const;
    static void render (const Piece&, float amount, std::vector<std::vector<float>>& out);
    std::string cleanAll (const std::string& out, float amount, int threads, const std::function<bool (float)>& progress) const;
    void read (const Source& s, int channel, int64_t start, int n, float* dst) const
    {
        thread_local std::map<std::string, std::unique_ptr<Pcm>> open; thread_local std::vector<float> q;
        auto& p = open[s.path]; if (p == nullptr) p = std::make_unique<Pcm> (s.path, s.mono);
        q.resize ((size_t) n);
        if (! p->ok()) { std::fill (dst, dst + n, 0.0f); return; }
        if (channel == 1) p->read (start, n, head, q.data(), dst); else p->read (start, n, head, dst, q.data());
        if (channel < 0) for (int i = 0; i < n; ++i) dst[i] = 0.5f * (dst[i] + q[(size_t) i]);
    }
private:
    void measureLoudness (Source&) const;
    int fftOrder;
};

// quanto e forte la traccia quando suona davvero, nella zona della voce e degli strumenti
inline void Cleaner::measureLoudness (Source& s) const
{
    Stft st (fftOrder);
    std::vector<float> x ((size_t) st.W);
    Spec S;
    std::vector<float> e;
    const int64_t b = begin(), len = end() - b;
    const int f0 = (int) (150.0 * st.W / rate), f1 = (int) (4000.0 * st.W / rate);
    for (int k = 0; k < 900; ++k)
    {
        read (s, -1, b + (int64_t) ((k + 0.5) / 900.0 * (double) len), st.W, x.data());
        st.forward (x.data(), st.W, S);
        double p = 0.0;
        for (int f = f0; f < f1; ++f) p += S.r (f)[3] * S.r (f)[3] + S.i (f)[3] * S.i (f)[3];
        if (p > 1.0e-13) e.push_back (10.0f * (float) std::log10 (p));
    }
    std::sort (e.begin(), e.end());
    s.loud = e.empty() ? -200.0f : e[(size_t) ((double) (e.size() - 1) * 0.95)];
}

inline std::shared_ptr<Cleaner::Piece> Cleaner::analyse (int64_t from, int len, const std::function<bool()>& stop) const
{
    Stft st (fftOrder);
    auto pc = std::make_shared<Piece>();
    pc->order = fftOrder; pc->len = len; pc->pad = st.W * 2;
    const int n = len + 2 * pc->pad;
    const auto bin = [&] (double hz) { return std::min (st.W / 2 + 1, (int) (hz * st.W / rate)); };
    const int split = bin (6000.0), last = bin (18000.0);
    pc->lastBin = last;
    std::vector<float> x ((size_t) n);

    // riferimenti: quelli che qui hanno del suono
    std::vector<Spec> clean, dirty;
    std::vector<const Source*> dirtySrc;
    for (auto& s : refs)
    {
        if (! s.use) continue;
        read (s, -1, from - pc->pad, n, x.data());
        if (v_max (x.data(), n) < 1.0e-5f) continue;
        Spec S; st.forward (x.data(), n, S);
        if (s.dirty) { dirty.push_back (std::move (S)); dirtySrc.push_back (&s); } else clean.push_back (std::move (S));
        if (stop && stop()) return {};
    }
    const int M = (int) (clean.size() + dirty.size());
    const int L = M <= 4 ? 6 : M <= 7 ? 4 : 3, LH = M <= 4 ? 4 : 2;

    std::vector<Spec> Y ((size_t) channels);
    bool silent = true;
    for (int c = 0; c < channels; ++c)
    {
        read (target, channels == 1 ? -1 : c, from - pc->pad, n, x.data());
        silent = silent && v_max (x.data(), n) < 1.0e-5f;
        pc->dry.emplace_back (x.begin() + pc->pad, x.begin() + pc->pad + len);
        st.forward (x.data(), n, Y[(size_t) c]);
    }
    if (silent || M == 0) return pc;

    std::vector<Spec> parts;
    std::vector<const Spec*> all;
    for (auto& s : dirty) all.push_back (&s);
    for (auto& s : clean) all.push_back (&s);

    if (! dirty.empty())
    {
        // primo giro: la traccia da pulire, gia un po' ripulita, dice quanto ce n'e nei riferimenti sporchi
        if (! fit (Y[0], all, L, LH, split, last, parts, stop, 3)) return {};
        Spec D0 = Y[0];
        for (auto& p : parts) { v_sub (D0.re.data(), p.re.data(), (int) D0.re.size()); v_sub (D0.im.data(), p.im.data(), (int) D0.im.size()); }
        std::vector<const Spec*> back { &D0 };
        for (auto& s : clean) back.push_back (&s);
        for (size_t d = 0; d < dirty.size(); ++d)
        {
            if (! fit (dirty[d], back, 4, 3, split, last, parts, stop, 3)) return {};
            auto& V = dirty[d];
            Spec B = std::move (parts[0]);
            for (size_t k = 1; k < parts.size(); ++k) { v_add (B.re.data(), parts[k].re.data(), (int) B.re.size()); v_add (B.im.data(), parts[k].im.data(), (int) B.im.size()); }
            Map2 pb, pv; power (B, pb); power (V, pv); smooth (pb, 3, 3); smooth (pv, 3, 3);
            for (size_t k = 0; k < V.re.size(); ++k)
            {
                const float m = lim (0.03f, 1.0f, 1.0f - 1.5f * pb.v[k] / std::max (pv.v[k], 1.0e-16f));
                V.re[k] = (V.re[k] - B.re[k]) * m; V.im[k] = (V.im[k] - B.im[k]) * m;
            }
            // quando il cantante tace, nel suo microfono non deve restare niente
            std::vector<float> e ((size_t) V.T);
            for (int t = 0; t < V.T; ++t) { double p = 1.0e-16; for (int f = bin (150.0); f < bin (4000.0); ++f) p += V.r (f)[t] * V.r (f)[t] + V.i (f)[t] * V.i (f)[t]; e[(size_t) t] = 10.0f * (float) std::log10 (p); }
            for (int t = 0; t < V.T; ++t)
            {
                float mx = -300.0f;
                for (int j = std::max (0, t - 4); j <= std::min (V.T - 1, t + 4); ++j) mx = std::max (mx, e[(size_t) j]);
                const float g = lim (0.0f, 1.0f, (mx - (dirtySrc[d]->loud - 32.0f) + 6.0f) / 6.0f);
                if (g < 1.0f) for (int f = 0; f < V.F; ++f) { V.r (f)[t] *= g; V.i (f)[t] *= g; }
            }
        }
    }
    for (int c = 0; c < channels; ++c)
    {
        if (! fit (Y[(size_t) c], all, L, LH, split, last, parts, stop)) return {};
        Piece::Chan o;
        o.S = std::move (parts[0]);
        power (o.S, o.ipow);
        for (size_t k = 1; k < parts.size(); ++k)
        {
            Map2 q; power (parts[k], q);
            v_add (o.ipow.v.data(), q.v.data(), (int) q.v.size());
            v_add (o.S.re.data(), parts[k].re.data(), (int) o.S.re.size());
            v_add (o.S.im.data(), parts[k].im.data(), (int) o.S.im.size());
        }
        smooth (o.ipow, 3, 5);
        o.Y = std::move (Y[(size_t) c]);
        pc->ch.push_back (std::move (o));
    }
    return pc;
}

inline void Cleaner::render (const Piece& p, float a, std::vector<std::vector<float>>& out)
{
    out = p.dry;
    if (p.ch.empty() || a <= 0.0f) return;
    a = lim (0.0f, 1.0f, a);
    // 0.25 = leggera, 0.5 = media, 1 = forte
    const float amt = std::min (1.0f, 0.4f + 1.2f * a);
    const float over = a < 0.25f ? 0.0f : a < 0.5f ? 0.7f * (a - 0.25f) / 0.25f : 0.7f + 0.9f * (a - 0.5f) / 0.5f;
    const float floorG = a < 0.25f ? 1.0f : a < 0.5f ? std::pow (0.35f, (a - 0.25f) / 0.25f) : 0.35f * std::pow (0.12f / 0.35f, (a - 0.5f) / 0.5f);
    Stft st (p.order);
    std::vector<float> x ((size_t) (p.len + 2 * p.pad));
    for (size_t c = 0; c < p.ch.size(); ++c)
    {
        auto& h = p.ch[c];
        Spec R = h.Y;
        v_sma (R.re.data(), h.S.re.data(), amt, (int) R.re.size());
        v_sma (R.im.data(), h.S.im.data(), amt, (int) R.im.size());
        if (over > 0.0f)
        {
            Map2 r, m; power (R, r); smooth (r, 3, 1);
            m.size (r.F, r.T);
            for (size_t k = 0; k < m.v.size(); ++k)
            {
                const float i = amt * amt * h.ipow.v[k];
                m.v[k] = std::sqrt (lim (floorG * floorG, 1.0f, 1.0f - over * i / std::max (r.v[k] + i, 1.0e-16f)));
            }
            smooth (m, 3, 3);
            for (size_t k = 0; k < m.v.size(); ++k) { R.re[k] *= m.v[k]; R.im[k] *= m.v[k]; }
        }
        st.inverse (R, x.data(), (int) x.size());
        std::copy (x.begin() + p.pad, x.begin() + p.pad + p.len, out[c].begin());
    }
}

// Chi contiene cosa: si guardano i colpi (salti nelle frequenze alte) della traccia da pulire e si cerca se compaiono uguali
// nelle altre. Una chitarra o un basso presi in diretta non li hanno; un microfono in sala si.
inline void Cleaner::guess (const std::function<bool()>& stop)
{
    const int ord = fftOrder - 1, W = 1 << ord, H = W / 4;
    Stft st (ord);
    const int f0 = (int) (5000.0 * W / rate), f1 = std::min (W / 2, (int) (14000.0 * W / rate)), nb = f1 - f0;
    const int n = (int) (rate * 60.0);         // con tanti colpi il caso pesa poco
    const int64_t b = begin(), len = end() - b;
    struct Acc { double sim = 0, chance = 0, level = 0; int num = 0; };
    std::vector<Acc> acc (refs.size());
    std::vector<float> x ((size_t) n);
    for (int k = 0; k < 8; ++k)
    {
        const int64_t at = b + (int64_t) ((k + 0.5) / 8.0 * (double) std::max ((int64_t) 0, len - n));
        read (target, -1, at, n, x.data());
        Spec Y; st.forward (x.data(), n, Y);
        const int T = Y.T;
        std::vector<double> e ((size_t) T);
        for (int f = f0; f < f1; ++f) for (int t = 0; t < T; ++t) e[(size_t) t] += Y.r (f)[t] * Y.r (f)[t] + Y.i (f)[t] * Y.i (f)[t];
        auto srt = e; std::sort (srt.begin(), srt.end());
        const double hi = srt[(size_t) (T * 3 / 4)];
        std::vector<int> on;
        for (int t = 2; t < T; ++t) if (e[(size_t) t] > 5.0 * e[(size_t) (t - 2)] && e[(size_t) t] > hi && e[(size_t) t] > 1.0e-12) on.push_back (t);
        if (on.size() < 12) continue;
        double yOn = 0; for (int t : on) yOn += e[(size_t) t];
        for (size_t m = 0; m < refs.size(); ++m)
        {
            if (stop && stop()) return;
            read (refs[m], -1, at, n, x.data());
            if (v_max (x.data(), n) < 1.0e-5f) continue;
            Spec X; st.forward (x.data(), n, X);
            auto coh = [&] (int d) {
                double s = 0;
                for (int f = f0; f < f1; ++f)
                {
                    double cr = 0, ci = 0, py = 0, px = 0;
                    for (int t : on)
                    {
                        const int u = ((t + d) % T + T) % T;
                        const double a = Y.r (f)[t], bb = Y.i (f)[t], c = X.r (f)[u], dd = X.i (f)[u];
                        cr += a * c + bb * dd; ci += bb * c - a * dd; py += a * a + bb * bb; px += c * c + dd * dd;
                    }
                    s += (cr * cr + ci * ci) / (py * px + 1.0e-30);
                }
                return s / nb;
            };
            double best = 0, bg = 0, xOn = 0;
            for (int d = -6; d <= 6; ++d) { best = std::max (best, coh (d)); bg = std::max (bg, coh (d + 197)); }
            for (int f = f0; f < f1; ++f) for (int t : on) xOn += X.r (f)[t] * X.r (f)[t] + X.i (f)[t] * X.i (f)[t];
            auto& a = acc[m]; const int w = (int) on.size(); a.sim += best * w; a.chance += bg * w; a.level += w * 10.0 * std::log10 (xOn / yOn + 1.0e-12); a.num += w;
        }
    }
    for (size_t m = 0; m < refs.size(); ++m)
    {
        auto& a = acc[m];
        if (a.num == 0) continue;
        a.sim /= a.num; a.chance /= a.num; a.level /= a.num;
        refs[m].dirty = a.sim > a.chance * 1.6 + 0.002 && a.level > -45.0;
    }
    for (auto& s : refs) { if (stop && stop()) return; measureLoudness (s); }
}


// scrive il tratto pulito in un file come quelli delle tracce (24 bit, senza intestazione), con i picchi per il disegno
struct PcmWriter
{
    PcmWriter (const std::string& p, bool m, float h) : path (p), mono (m), head (h), f (std::fopen ((p + ".tmp").c_str(), "wb")), k (std::fopen ((p + ".pk").c_str(), "wb")) {}
    ~PcmWriter() { close (false); }
    bool put (const float* l, const float* r, int n)
    {
        if (f == nullptr || k == nullptr) return false;
        raw.clear(); const float g = 8388608.0f / head;
        auto one = [&] (float v) { const int32_t x = (int32_t) std::lrint (std::max (-8388608.0f, std::min (8388607.0f, v * g))); raw.push_back ((uint8_t) x); raw.push_back ((uint8_t) (x >> 8)); raw.push_back ((uint8_t) (x >> 16)); };
        for (int i = 0; i < n; ++i) { one (l[i]); if (! mono) one (r[i]); peak = std::max (peak, std::max (std::fabs (l[i]), std::fabs (r[i]))); if (++cnt == 2048) { std::fputc ((int) std::min (255.0f, 255.0f * std::sqrt (std::min (1.0f, peak))), k); peak = 0; cnt = 0; } }
        return std::fwrite (raw.data(), 1, raw.size(), f) == raw.size();
    }
    bool close (bool keep) { if (f == nullptr) return false; const bool ok = std::fclose (f) == 0 && keep; f = nullptr; if (k != nullptr) std::fclose (k); k = nullptr; if (ok) return std::rename ((path + ".tmp").c_str(), path.c_str()) == 0; std::remove ((path + ".tmp").c_str()); std::remove ((path + ".pk").c_str()); return false; }
    std::string path; bool mono; float head; FILE* f; FILE* k; std::vector<uint8_t> raw; float peak = 0; int cnt = 0;
};

inline std::string Cleaner::cleanAll (const std::string& out, float amount, int threads, const std::function<bool (float)>& progress) const
{
    const int64_t b = begin(), total = end() - b; if (total <= 0) return "vuoto";
    const int seg = (int) (rate * 20.0), lap = seg / 4, hop = seg - lap, count = (int) (total / hop) + 1;      // pezzi da 20 secondi: 5 sono in comune col pezzo dopo e si incrociano dolcemente
    PcmWriter w (out, channels == 1, head); if (w.f == nullptr || w.k == nullptr) return "spazio";
    std::mutex mx; std::condition_variable cv; std::map<int, std::vector<std::vector<float>>> ready; int next = 0, written = 0; std::atomic<bool> stop { false }, broke { false };
    auto work = [&] {
        for (;;)
        {
            int k; { std::unique_lock<std::mutex> l (mx); cv.wait (l, [&] { return stop || next < written + threads * 2 || next >= count; }); if (stop || next >= count) return; k = next++; }
            std::vector<std::vector<float>> o;
            try { auto p = analyse (b + (int64_t) k * hop - lap, seg, [&] { return stop.load(); }); if (p == nullptr) return; render (*p, amount, o); }
            catch (const std::bad_alloc&) { broke = true; stop = true; cv.notify_all(); return; }
            { std::lock_guard<std::mutex> l (mx); ready.emplace (k, std::move (o)); } cv.notify_all();
        }
    };
    std::vector<std::thread> pool; for (int i = 0; i < threads; ++i) pool.emplace_back (work);
    std::vector<std::vector<float>> tail ((size_t) channels, std::vector<float> ((size_t) lap)), mix ((size_t) channels, std::vector<float> ((size_t) hop)); std::string err;
    for (int k = 0; k < count && err.empty(); ++k)
    {
        std::vector<std::vector<float>> o;
        {
            std::unique_lock<std::mutex> l (mx);
            while (ready.find (k) == ready.end() && err.empty()) { cv.wait_for (l, std::chrono::milliseconds (200)); l.unlock(); if (broke) err = "memoria"; else if (! progress ((float) k / (float) count)) err = "annullato"; l.lock(); }
            if (! err.empty()) break;
            o = std::move (ready[k]); ready.erase (k); written = k + 1;
        }
        cv.notify_all();
        const int m = (int) std::min<int64_t> (hop, total - (int64_t) k * hop), from = lap;                       // il pezzo k comincia 'lap' prima del suo posto
        for (int c = 0; c < channels && m > 0; ++c)
            for (int i = 0; i < m; ++i) mix[(size_t) c][(size_t) i] = o[(size_t) c][(size_t) (from + i)];
        // gli ultimi 'lap' campioni del posto precedente sono stati tenuti da parte: si incrociano con l'inizio di questo pezzo
        if (k > 0) for (int c = 0; c < channels; ++c) for (int i = 0; i < lap; ++i) { const float g = ((float) i + 0.5f) / (float) lap; tail[(size_t) c][(size_t) i] += (o[(size_t) c][(size_t) i] - tail[(size_t) c][(size_t) i]) * g; }
        const int hold = m == hop ? lap : 0;
        if (k > 0 && ! w.put (tail[0].data(), tail.back().data(), lap)) err = "spazio";
        if (m > hold && err.empty() && ! w.put (mix[0].data(), mix.back().data(), m - hold)) err = "spazio";
        if (hold > 0) for (int c = 0; c < channels; ++c) std::copy (mix[(size_t) c].begin() + hop - lap, mix[(size_t) c].end(), tail[(size_t) c].begin()); 
        if (err.empty() && ! progress ((float) (k + 1) / (float) count)) err = "annullato";
    }
    { std::lock_guard<std::mutex> l (mx); stop = true; } cv.notify_all(); for (auto& t : pool) t.join();
    if (! w.close (err.empty()) && err.empty()) err = "spazio";
    return err;
}
}
}
