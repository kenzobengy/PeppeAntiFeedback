#include "AudioImporter.h"
#include "Lang.h"
#include "MfDecoder.h"
#include "Diag.h"
#include <numeric>

using namespace juce;

static const char* const importExts = "wav;wave;bwf;aif;aiff;aifc;mp3;flac;ogg;oga;m4a;aac;mp4;caf;wma";

bool AudioImporter::canImport (const File& f)
{
    return StringArray::fromTokens (importExts, ";", "").contains (f.getFileExtension().trimCharactersAtStart (".").toLowerCase());
}

String AudioImporter::wildcard()
{
    StringArray w;
    for (auto& e : StringArray::fromTokens (importExts, ";", "")) { w.add ("*." + e); w.add ("*." + e.toUpperCase()); }
    return w.joinIntoString (";");
}

String AudioImporter::cannotOpenText (const File& f)
{
    return "\"" + f.getFileName() + "\"\n\n"
           + TR ("Questo file su questo computer non si apre: pu\xc3\xb2 essere rovinato, protetto dalla copia "
                               "o in un formato non supportato. Convertilo in WAV o MP3 e riprova.");
}

AudioImporter::Info AudioImporter::inspect (AudioFormatManager& formats, const File& f, Progress p)
{
    Info i;
    std::unique_ptr<AudioFormatReader> r (formats.createReaderFor (f));
   #if JUCE_WINDOWS
    if (r == nullptr && f.hasFileExtension ("m4a;aac;mp4"))
    {
        auto tmp = File::createTempFile (".wav");
        std::unique_ptr<AudioFormatWriter> w;
        std::vector<std::vector<float>> split;
        int chans = 0;
        const bool ok = MfDecoder::decode (f.getFullPathName().toWideCharPointer(),
            [&] (double rate, int ch) {
                chans = ch;
                split.resize ((size_t) ch);
                std::unique_ptr<OutputStream> os (tmp.createOutputStream().release());
                if (os == nullptr) return false;
                WavAudioFormat wav;
                w.reset (wav.createWriterFor (os.get(), rate, (unsigned int) ch, 32, {}, 0));
                if (w == nullptr) return false;
                os.release();
                return true;
            },
            [&] (const float* d, int frames) {
                std::vector<const float*> ptr;
                for (int c = 0; c < chans; ++c)
                {
                    split[(size_t) c].resize ((size_t) frames);
                    for (int k = 0; k < frames; ++k) split[(size_t) c][(size_t) k] = d[k * chans + c];
                    ptr.push_back (split[(size_t) c].data());
                }
                if (p && ! p (0.0)) return false;
                return w->writeFromFloatArrays (ptr.data(), chans, frames);
            });
        w.reset();
        if (ok) { r.reset (formats.createReaderFor (tmp)); i.decoded = tmp; }
        else tmp.deleteFile();
    }
   #else
    ignoreUnused (p);
   #endif
    if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate <= 0.0 || r->numChannels < 1) return i;
    i.ok = true;
    i.rate = r->sampleRate;
    i.channels = (int) r->numChannels;
    i.length = r->lengthInSamples;
    return i;
}

//==============================================================================
// Cambio di frequenza di alta qualita: filtro sinc con finestra di Kaiser, a fasi esatte
namespace
{
struct SincResampler
{
    SincResampler (double inRate, double outRate)
    {
        const int64 a = (int64) std::llround (inRate), b = (int64) std::llround (outRate);
        const int64 g = std::gcd (a, b);
        up = b / g;
        down = a / g;
        phases = (int) jmin ((int64) 4096, up);
        const double cut = jmin (1.0, outRate / inRate) * 0.955;      // sotto la meta della frequenza piu bassa
        half = (int) std::ceil (48.0 / cut);
        const int taps = 2 * half;
        table.resize ((size_t) (phases * taps));
        const double beta = 10.0, i0b = bessel (beta);
        for (int p = 0; p < phases; ++p)
        {
            const double frac = (double) p / (double) phases;
            double sum = 0.0;
            for (int k = 0; k < taps; ++k)
            {
                const double x = (double) (k - half + 1) - frac;
                const double u = x / (double) half;
                const double win = std::abs (u) >= 1.0 ? 0.0 : bessel (beta * std::sqrt (1.0 - u * u)) / i0b;
                const double s = std::abs (x) < 1e-9 ? cut : std::sin (MathConstants<double>::pi * cut * x) / (MathConstants<double>::pi * x);
                table[(size_t) (p * taps + k)] = (float) (s * win);
                sum += s * win;
            }
            for (int k = 0; k < taps; ++k) table[(size_t) (p * taps + k)] = (float) (table[(size_t) (p * taps + k)] / sum);
        }
    }
    static double bessel (double x)
    {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 60; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; if (t < s * 1e-14) break; }
        return s;
    }
    // campione d'ingresso (parte intera) e fase per il campione d'uscita n
    int64 base (int64 n) const { return n * down / up; }
    const float* coeffs (int64 n) const
    {
        const int64 rem = (n * down) % up;
        return table.data() + (size_t) (rem * phases / up) * (size_t) (2 * half);
    }
    int64 up = 1, down = 1;
    int phases = 1, half = 1;
    std::vector<float> table;
};
}

static File uniqueAudio (const Project& project, const String& base, StringArray& used)
{
    auto name = File::createLegalFileName (base).trim();
    if (name.isEmpty()) name = TR ("Audio importato");
    auto f = project.audioFolder().getChildFile (name + ".wav");
    for (int k = 2; f.exists() || used.contains (f.getFileName()); ++k) f = project.audioFolder().getChildFile (name + " (" + String (k) + ").wav");
    used.add (f.getFileName());
    return f;
}

AudioImporter::Result AudioImporter::import (AudioFormatManager& formats, const Project& project, const File& f,
                                             const Info& info, Channels mode, Progress progress)
{
    Result res;
    res.fromRate = info.rate;
    const auto src = info.decoded != File() ? info.decoded : f;
    std::unique_ptr<AudioFormatReader> r (formats.createReaderFor (src));
    if (! info.ok || r == nullptr) { res.error = cannotOpenText (f); return res; }
    if (! project.audioFolder().createDirectory()) { res.error = TR ("Impossibile creare la cartella Audio del progetto."); return res; }

    const bool sameRate = std::abs (info.rate - project.sampleRate) < 0.5;
    const auto base = f.getFileNameWithoutExtension();
    StringArray used;
    std::vector<File> outFiles;
    auto fail = [&] (const String& e) { for (auto& o : outFiles) o.deleteFile(); res.error = e; res.files.clear(); return res; };

    // WAV gia pronto: semplice copia
    if (sameRate && mode == AsIs && info.channels <= 2 && info.decoded == File() && f.hasFileExtension ("wav;wave;bwf"))
    {
        outFiles.push_back (uniqueAudio (project, base, used));
        if (! f.copyFileTo (outFiles[0])) return fail (TR ("Impossibile copiare il file nella cartella del progetto (spazio su disco?)."));
        res.files.add ("Audio/" + outFiles[0].getFileName());
        res.length = info.length;
        res.ok = true;
        return res;
    }

    const int inCh = jmin (2, info.channels);
    const int outCh = mode == AsIs ? inCh : 1;
    const int numFiles = mode == SplitLR ? 2 : 1;
    std::vector<std::unique_ptr<AudioFormatWriter>> writers;
    WavAudioFormat wav;
    for (int k = 0; k < numFiles; ++k)
    {
        outFiles.push_back (uniqueAudio (project, base + (numFiles == 2 ? (k == 0 ? " L" : " R") : ""), used));
        std::unique_ptr<OutputStream> os (outFiles.back().createOutputStream().release());
        if (os == nullptr) return fail (TR ("Impossibile scrivere nella cartella del progetto."));
        auto* w = wav.createWriterFor (os.get(), project.sampleRate, (unsigned int) outCh, project.bits, {}, 0);
        if (w == nullptr) return fail (TR ("Impossibile creare il file WAV."));
        os.release();
        writers.emplace_back (w);
    }

    // canali d'uscita ricavati da quelli letti
    auto writeOut = [&] (const float* l, const float* rr, int n) -> bool
    {
        if (mode == SplitLR) { const float* a[] = { l }; const float* b[] = { rr };
                               return writers[0]->writeFromFloatArrays (a, 1, n) && writers[1]->writeFromFloatArrays (b, 1, n); }
        if (mode == MonoSum)
        {
            std::vector<float> m ((size_t) n);
            for (int i = 0; i < n; ++i) m[(size_t) i] = 0.5f * (l[i] + rr[i]);
            const float* a[] = { m.data() };
            return writers[0]->writeFromFloatArrays (a, 1, n);
        }
        const float* a[] = { mode == RightOnly ? rr : l, rr };
        return writers[0]->writeFromFloatArrays (a, outCh, n);
    };

    const int block = 16384;
    const String diskErr = TR ("Errore nella scrittura del file (spazio su disco?).");
    if (sameRate)
    {
        AudioBuffer<float> b (2, block);
        for (int64 pos = 0; pos < info.length; pos += block)
        {
            const int n = (int) jmin ((int64) block, info.length - pos);
            b.clear();
            r->read (&b, 0, n, pos, true, true);
            if (! writeOut (b.getReadPointer (0), b.getReadPointer (inCh > 1 ? 1 : 0), n)) { writers.clear(); return fail (diskErr); }
            if (progress && ! progress ((double) pos / (double) info.length)) { writers.clear(); return fail ({}); }
        }
        res.length = info.length;
    }
    else
    {
        SincResampler rs (info.rate, project.sampleRate);
        const int taps = 2 * rs.half;
        res.length = jmax ((int64) 1, (int64) std::llround ((double) info.length * project.sampleRate / info.rate));
        AudioBuffer<float> in;
        std::vector<float> o[2];
        o[0].resize ((size_t) block); o[1].resize ((size_t) block);
        for (int64 pos = 0; pos < res.length; pos += block)
        {
            const int n = (int) jmin ((int64) block, res.length - pos);
            const int64 first = rs.base (pos) - rs.half + 1, last = rs.base (pos + n - 1) + rs.half;
            const int need = (int) (last - first + 1);
            in.setSize (2, need, false, false, true);
            in.clear();
            const int64 a = jmax ((int64) 0, first), e = jmin (info.length, last + 1);
            if (e > a) r->read (&in, (int) (a - first), (int) (e - a), a, true, true);
            for (int c = 0; c < inCh; ++c)
            {
                const float* d = in.getReadPointer (c);
                for (int i = 0; i < n; ++i)
                {
                    const float* x = d + (rs.base (pos + i) - rs.half + 1 - first);
                    const float* h = rs.coeffs (pos + i);
                    float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
                    int k = 0;
                    for (; k + 4 <= taps; k += 4) { s0 += x[k] * h[k]; s1 += x[k + 1] * h[k + 1]; s2 += x[k + 2] * h[k + 2]; s3 += x[k + 3] * h[k + 3]; }
                    for (; k < taps; ++k) s0 += x[k] * h[k];
                    o[c][(size_t) i] = s0 + s1 + s2 + s3;
                }
            }
            if (! writeOut (o[0].data(), o[inCh > 1 ? 1 : 0].data(), n)) { writers.clear(); return fail (diskErr); }
            if (progress && ! progress ((double) pos / (double) res.length)) { writers.clear(); return fail ({}); }
        }
    }
    writers.clear();
    for (auto& o : outFiles) res.files.add ("Audio/" + o.getFileName());
    res.ok = true;
    Diag::log ("Importato " + f.getFileName() + "  (" + String (info.rate) + " Hz, " + String (info.channels) + " canali)");
    return res;
}
