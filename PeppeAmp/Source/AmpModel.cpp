#include "AmpModel.h"
#include "NAM/get_dsp.h"
#include "NAM/slimmable.h"

using namespace juce;

AmpModel::AmpModel() = default;
AmpModel::~AmpModel() = default;

std::unique_ptr<AmpModel> AmpModel::load (const File& f, bool full, double sr, int blockSize, String& error)
{
    error.clear();
    if (f.getSize() <= 0 || f.getSize() > 64 * 1024 * 1024) { error = "size"; return {}; }
    MemoryBlock mb;
    if (! f.loadFileAsData (mb)) { error = "read"; return {}; }
    try
    {
        const auto* t = static_cast<const char*> (mb.getData());
        const auto json = nlohmann::json::parse (t, t + mb.getSize());
        auto m = std::make_unique<AmpModel>();
        nam::DspLoadOptions o;
        o.prewarm = false;                              // la preparazione si fa una volta sola, sotto
        m->dsp = nam::get_dsp (json, o);
        if (m->dsp == nullptr) { error = "empty"; return {}; }
        if (m->dsp->NumInputChannels() != 1 || m->dsp->NumOutputChannels() != 1) { error = "channels"; return {}; }
        if (auto* s = dynamic_cast<nam::SlimmableModel*> (m->dsp.get()))
        {
            m->sizes = ! s->GetSlimmableSizeBreakpoints().empty();
            s->SetSlimmableSize (full ? 1.0 : 0.0);
        }
        const double r = m->dsp->GetExpectedSampleRate();
        m->modelRate = r > 8000.0 ? r : 48000.0;
        // tutti i suoni allo stesso volume, se il file dichiara il suo
        if (m->dsp->HasLoudness()) m->level = Decibels::decibelsToGain ((float) jlimit (-30.0, 30.0, -18.0 - m->dsp->GetLoudness()));
        m->dsp->SetPrewarmOnReset (true);
        m->prepare (sr, blockSize);
        // un file rovinato puo dare numeri non validi: meglio accorgersene qui che nelle casse
        std::vector<float> test ((size_t) m->block, 0.05f);
        for (int k = 0; k < 4; ++k) { m->process (test.data(), m->block); for (auto x : test) if (! std::isfinite (x)) { error = "nan"; return {}; } std::fill (test.begin(), test.end(), 0.05f); }
        m->prepare (sr, blockSize);
        return m;
    }
    catch (const std::exception& e) { error = e.what(); }
    catch (...) { error = "?"; }
    if (error.isEmpty()) error = "?";
    return {};
}

void AmpModel::prepare (double sr, int blockSize)
{
    block = jmax (16, blockSize);
    convert = std::abs (sr - modelRate) > 1.0;
    int inner = block;
    lat = 0;
    if (convert)
    {
        down.prepare (sr, modelRate, block);
        inner = down.maxOut (block) + 2;
        up.prepare (modelRate, sr, inner);
        lat = (int) std::ceil (down.delay() + up.delay() * sr / modelRate) + 3;
        a.assign ((size_t) inner, 0.0f);
        b.assign ((size_t) inner, 0.0f);
        c.assign ((size_t) (up.maxOut (inner) + 2), 0.0f);
        fifo.assign ((size_t) (lat + block * 2 + (int) c.size() * 2), 0.0f);
        fifoCount = lat;
    }
    else b.assign ((size_t) inner, 0.0f);
    dsp->Reset (modelRate, inner);
}

void AmpModel::process (float* data, int n)
{
    if (! convert)
    {
        float* i[] = { data };
        float* o[] = { b.data() };
        dsp->process (i, o, n);
        FloatVectorOperations::copyWithMultiply (data, b.data(), level, n);
        return;
    }
    const int m = down.process (data, n, a.data());
    if (m > 0)
    {
        float* i[] = { a.data() };
        float* o[] = { b.data() };
        dsp->process (i, o, m);
        const int k = up.process (b.data(), m, c.data());
        std::memcpy (fifo.data() + fifoCount, c.data(), sizeof (float) * (size_t) k);
        fifoCount += k;
    }
    const int take = jmin (n, fifoCount);
    FloatVectorOperations::copyWithMultiply (data, fifo.data(), level, take);
    if (take < n) FloatVectorOperations::clear (data + take, n - take);
    std::memmove (fifo.data(), fifo.data() + take, sizeof (float) * (size_t) (fifoCount - take));
    fifoCount -= take;
}
