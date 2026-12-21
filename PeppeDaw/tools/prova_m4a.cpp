// prova automatica (GitHub Actions, Windows): legge prova.m4a con lo stesso codice di PalcoDaw
#include "../Source/MfDecoder.h"
#include <cstdio>
#include <cmath>
int wmain (int argc, wchar_t** argv)
{
    double rate = 0, e = 0; int ch = 0; long long frames = 0;
    const bool ok = argc > 1 && MfDecoder::decode (argv[1], [&] (double r, int c) { rate = r; ch = c; return true; },
        [&] (const float* d, int n) { for (int i = 0; i < n * ch; ++i) e += d[i] * d[i]; frames += n; return true; });
    printf ("M4A: letto %d  %.0f Hz  %d canali  %lld campioni  livello %.3f\n", (int) ok, rate, ch, frames, frames > 0 ? std::sqrt (e / (double) (frames * ch)) : 0.0);
    return ok && frames > 80000 ? 0 : 1;
}
