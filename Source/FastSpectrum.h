#pragma once
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

// Spettro in dB di un segnale reale. FFT Stockham radix-4 su meta dei punti, numeri separati
// (reali / immaginari) cosi il compilatore usa le istruzioni vettoriali anche sui processori piccoli.
class FastSpectrum
{
public:
    void prepare (int order)
    {
        n = 1 << order; m = n / 2;
        for (auto* v : { &ar, &ai, &br, &bi }) v->assign ((size_t) m + 1, 0.0f);
        tr.clear(); ti.clear();
        const double pi2 = 6.283185307179586;
        for (int len = m; len >= 4; len /= 4)
            for (int k = 1; k <= 3; ++k)
                for (int p = 0; p < len / 4; ++p)
                {
                    tr.push_back ((float) std::cos (pi2 * p * k / len));
                    ti.push_back ((float) -std::sin (pi2 * p * k / len));
                }
        ur.resize ((size_t) m + 1); ui.resize ((size_t) m + 1); pw.assign ((size_t) m + 1, 0.0f);
        for (int k = 0; k <= m; ++k) { ur[(size_t) k] = (float) std::cos (pi2 * k / n); ui[(size_t) k] = (float) -std::sin (pi2 * k / n); }
        win.resize ((size_t) n);
        for (int i = 0; i < n; ++i) win[(size_t) i] = (float) (0.5 - 0.5 * std::cos (pi2 * i / n));
    }

    // potenza |X|^2 per i bin 0..n/2 (finestra di Hann compresa); ring = buffer circolare lungo mask + 1
    const std::vector<float>& power (const float* ring, unsigned mask, unsigned start)
    {
        for (int i = 0; i < m; ++i)
        {
            const unsigned k = start + 2u * (unsigned) i;
            ar[(size_t) i] = ring[k & mask] * win[(size_t) (2 * i)];
            ai[(size_t) i] = ring[(k + 1u) & mask] * win[(size_t) (2 * i + 1)];
        }
        float *xr = ar.data(), *xi = ai.data(), *yr = br.data(), *yi = bi.data();
        const float *wr = tr.data(), *wi = ti.data();
        int len = m, s = 1;
        for (; len >= 4; len /= 4, s *= 4)
        {
            const int q4 = len / 4;
            for (int p = 0; p < q4; ++p)
                butterfly4 (xr + s * p, xi + s * p, yr + 4 * s * p, yi + 4 * s * p, s * q4, s,
                            wr[p], wi[p], wr[p + q4], wi[p + q4], wr[p + 2 * q4], wi[p + 2 * q4]);
            wr += 3 * q4; wi += 3 * q4;
            std::swap (xr, yr); std::swap (xi, yi);
        }
        if (len == 2)
        {
            for (int q = 0; q < s; ++q)
            {
                const float r0 = xr[q], i0 = xi[q], r1 = xr[q + s], i1 = xi[q + s];
                yr[q] = r0 + r1; yi[q] = i0 + i1; yr[q + s] = r0 - r1; yi[q + s] = i0 - i1;
            }
            std::swap (xr, yr); std::swap (xi, yi);
        }
        xr[m] = xr[0]; xi[m] = xi[0];
        for (int k = 0; k <= m; ++k)
        {
            const float a = xr[k], b = xi[k], c = xr[m - k], d = -xi[m - k];
            const float er = 0.5f * (a + c), ei = 0.5f * (b + d);
            const float or_ = 0.5f * (b - d), oi = -0.5f * (a - c);
            const float u = ur[(size_t) k], v = ui[(size_t) k];
            const float re = er + u * or_ - v * oi, im = ei + u * oi + v * or_;
            pw[(size_t) k] = re * re + im * im;
        }
        return pw;
    }

    // dB = 10 log10 (potenza * scala)
    static void toDb (const std::vector<float>& p, float scale, std::vector<float>& out)
    {
        const float* in = p.data(); float* o = out.data();
        const int count = (int) std::min (p.size(), out.size());
        for (int k = 0; k < count; ++k)
        {
            const float v = in[k] * scale + 1.0e-18f;
            int32_t bits; std::memcpy (&bits, &v, 4);
            const int32_t e = (bits - 0x3f3504f3) >> 23;            // mantissa tra 0.707 e 1.414
            const int32_t mb = bits - (int32_t) ((uint32_t) e << 23);
            float f; std::memcpy (&f, &mb, 4);
            const float t = (f - 1.0f) / (f + 1.0f), t2 = t * t;
            const float ln = 2.0f * t * (1.0f + t2 * (0.33333333f + t2 * (0.2f + t2 * 0.142857143f)));
            o[k] = 4.34294482f * ln + 3.01029996f * (float) e;
        }
    }

private:
    static void butterfly4 (const float* xr, const float* xi, float* yr, float* yi, int stride, int s,
                            float w1r, float w1i, float w2r, float w2i, float w3r, float w3i)
    {
        const float *ar_ = xr, *ai_ = xi, *b_r = xr + stride, *b_i = xi + stride;
        const float *c_r = xr + 2 * stride, *c_i = xi + 2 * stride, *d_r = xr + 3 * stride, *d_i = xi + 3 * stride;
        float *y0r = yr, *y0i = yi, *y1r = yr + s, *y1i = yi + s, *y2r = yr + 2 * s, *y2i = yi + 2 * s, *y3r = yr + 3 * s, *y3i = yi + 3 * s;
        for (int q = 0; q < s; ++q)
        {
            const float pr = ar_[q] + c_r[q], pi = ai_[q] + c_i[q], mr = ar_[q] - c_r[q], mi = ai_[q] - c_i[q];
            const float sr = b_r[q] + d_r[q], si = b_i[q] + d_i[q];
            const float jr = -(b_i[q] - d_i[q]), ji = b_r[q] - d_r[q];
            y0r[q] = pr + sr; y0i[q] = pi + si;
            const float t1r = mr - jr, t1i = mi - ji, t2r = pr - sr, t2i = pi - si, t3r = mr + jr, t3i = mi + ji;
            y1r[q] = t1r * w1r - t1i * w1i; y1i[q] = t1r * w1i + t1i * w1r;
            y2r[q] = t2r * w2r - t2i * w2i; y2i[q] = t2r * w2i + t2i * w2r;
            y3r[q] = t3r * w3r - t3i * w3i; y3i[q] = t3r * w3i + t3i * w3r;
        }
    }

    int n = 0, m = 0;
    std::vector<float> ar, ai, br, bi, tr, ti, ur, ui, win, pw;
};
