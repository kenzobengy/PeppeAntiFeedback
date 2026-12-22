#include "Engine.h"
#include <algorithm>
#include <cmath>

using Lock = juce::SpinLock::ScopedLockType;

static inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
static const float semitoneRatio = std::pow (2.0f, 1.0f / 12.0f);

class Engine::Worker : public juce::Thread
{
public:
    explicit Worker (Engine& e) : juce::Thread ("Analisi anti-Larsen"), owner (e) {}
    void run() override { owner.workerLoop (*this); }
    Engine& owner;
};

Engine::Engine() { setup (48000.0); }
Engine::~Engine() { stopWorker(); }

void Engine::stopWorker()
{
    if (worker != nullptr) { worker->stopThread (4000); worker.reset(); }
}

void Engine::startWorker()
{
    worker = std::make_unique<Worker> (*this);
    if (! worker->startThread (juce::Thread::Priority::high)) worker.reset();   // senza thread si analizza come prima
}

void Engine::prepare (double sampleRate)
{
    stopWorker();
    setup (sampleRate);
    startWorker();
}

float Engine::specPointFreq (int i)
{
    return 30.0f * std::pow (20000.0f / 30.0f, (float) i / (float) (specPoints - 1));
}

void Engine::setup (double sampleRate)
{
    Lock l (lock);
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    if (sr > 60000.0) { fftOrder = 13; hop = 1024; }
    else              { fftOrder = 12; hop = 512; }
    fftSize = 1 << fftOrder;
    fft.prepare (fftOrder);
    workerFft.prepare (fftOrder);
    ring.assign ((size_t) ringSize, 0.0f);
    noiseRing.assign ((size_t) ringSize, 0.0f);
    magDb.assign ((size_t) fftSize / 2 + 1, -120.0f);
    workerMag = magDb;
    accX.assign (magDb.size(), 0.0);
    accY.assign (magDb.size(), 0.0);
    accN.assign (magDb.size(), 0.0);
    accYmax.assign (magDb.size(), 0.0);
    ringPos = 0; hopCounter = 0; hopEnergy = 0.0f; quietHops = 0;
    frameIn = frameOut = resIn = resOut = 0u; ++epoch;

    rmsCoeff = std::exp (-1.0f / (0.3f * (float) sr));
    limRelease = std::exp (-1.0f / (0.1f * (float) sr));

    // normalizzazione rumore rosa a RMS unitario
    pk0 = pk1 = pk2 = 0; pinkNorm = 1.0f;
    double s = 0; const int n = (int) sr;
    for (int i = 0; i < n; ++i) { float v = nextPink(); s += v * v; }
    pinkNorm = (float) (1.0 / std::sqrt (s / n + 1e-12));

    const int nb = (int) magDb.size();
    for (int i = 0; i <= specPoints; ++i)
    {
        float f = 30.0f * std::pow (20000.0f / 30.0f, ((float) i - 0.5f) / (float) (specPoints - 1));
        int b = (int) std::floor (f * (float) fftSize / (float) sr);
        specBinEdges[(size_t) i] = juce::jlimit (1, nb - 1, b);
    }
    spec.fill (-120.0f);

    for (auto& nt : notches) { nt.z1 = nt.z2 = 0; nt.dirty = true; }
    for (auto& t : trackers) t.active = false;
}

void Engine::reset()
{
    Lock l (lock);
    for (auto& nt : notches) { nt.z1 = nt.z2 = 0; }
    std::fill (ring.begin(), ring.end(), 0.0f); ++epoch;
}

float Engine::nextPink()
{
    float w = rng.nextFloat() * 2.0f - 1.0f;
    pk0 = 0.99765f * pk0 + w * 0.0990460f;
    pk1 = 0.96300f * pk1 + w * 0.2965164f;
    pk2 = 0.57000f * pk2 + w * 1.0526913f;
    return (pk0 + pk1 + pk2 + w * 0.1848f) * pinkNorm;
}

void Engine::setLiveParams (const LiveParams& p) { Lock l (lock); live = p; }
void Engine::setCalParams (const CalParams& p)
{
    Lock l (lock);
    // limite abbassato: restano i notch piu a rischio
    if (lastLimit > 0 && p.notchLimit < lastLimit && countFixed() > p.notchLimit) trimFixedTo (p.notchLimit);
    lastLimit = p.notchLimit;
    cal = p;
}

int Engine::leastRiskyFixed() const
{
    int best = -1; float br = 1e9f;
    for (int i = 0; i < maxNotches; ++i)
    {
        auto& n = notches[(size_t) i];
        if (! n.used || ! n.fixed) continue;
        const float r = notchRisk (n.count, n.needDb, n.peakDb);
        if (r < br) { br = r; best = i; }
    }
    return best;
}

void Engine::trimFixedTo (int limit)
{
    while (countFixed() > limit)
    {
        const int i = leastRiskyFixed();
        if (i < 0) break;
        notches[(size_t) i] = RtNotch();
    }
}

void Engine::updateCoeffs (RtNotch& n)
{
    const float f = juce::jlimit (20.0f, (float) sr * 0.45f, n.freq);
    const float A = std::pow (10.0f, n.curDb / 40.0f);
    const float w0 = 2.0f * juce::MathConstants<float>::pi * f / (float) sr;
    const float alpha = std::sin (w0) / (2.0f * n.q);
    const float c = std::cos (w0);
    const float a0 = 1.0f + alpha / A;
    n.b0 = (1.0f + alpha * A) / a0;
    n.b1 = (-2.0f * c) / a0;
    n.b2 = (1.0f - alpha * A) / a0;
    n.a1 = (-2.0f * c) / a0;
    n.a2 = (1.0f - alpha / A) / a0;
    n.dirty = false;
}

void Engine::process (float* data, int numSamples)
{
    Lock l (lock);
    takeResults();
    const bool calibrating = mode != EngineMode::Live;
    const float ceil = dbToGain (cal.ceilingDb);
    const float testAmp = dbToGain (cal.testLevelDb);

    int pos = 0;
    while (pos < numSamples)
    {
        const int len = std::min (32, numSamples - pos);
        const float dt = (float) len / (float) sr;
        const double t = now();

        int active[maxNotches]; int nActive = 0;
        for (int i = 0; i < maxNotches; ++i)
        {
            auto& n = notches[(size_t) i];
            if (! n.used) continue;

            if (! live.liveDetect && mode == EngineMode::Live) n.extraTarget = 0.0f;
            if (live.releaseSec < 61.0f && n.extraTarget < 0.0f && t - n.lastTrigger > live.releaseSec)
                n.extraTarget = 0.0f;

            if (n.extraTarget < n.extraDb) n.extraDb = std::max (n.extraTarget, n.extraDb - 300.0f * dt);
            else                           n.extraDb = std::min (n.extraTarget, n.extraDb + 4.0f * dt);

            const float target = n.baseDb + n.extraDb;
            const float prev = n.curDb;
            if (target < n.curDb) n.curDb = std::max (target, n.curDb - 300.0f * dt);
            else                  n.curDb = std::min (target, n.curDb + 20.0f * dt);
            if (std::abs (prev - n.curDb) > 0.01f) n.dirty = true;

            if (! n.fixed && n.extraTarget >= 0.0f && n.extraDb > -0.05f && n.curDb > -0.05f)
            {
                n.used = false; n.z1 = n.z2 = 0; continue;
            }
            if (n.dirty) updateCoeffs (n);
            if (n.curDb < -0.05f) active[nActive++] = i;
        }

        const bool ramp = mode == EngineMode::CalAuto && phase == AutoPhase::Ramp;
        const float gain = ramp ? dbToGain (rampGainDb) : 1.0f;
        const bool filtering = live.enabled || calibrating;

        for (int s = 0; s < len; ++s)
        {
            float* p = data + pos + s;
            const float x = *p * gain;

            rmsSq = rmsCoeff * rmsSq + (1.0f - rmsCoeff) * x * x;
            if (std::abs (*p) > 0.89f) clipUntil = now() + 2.0;

            float y = x;
            if (filtering)
            {
                for (int k = 0; k < nActive; ++k)
                {
                    auto& n = notches[(size_t) active[k]];
                    const float o = n.b0 * y + n.z1;
                    n.z1 = n.b1 * y - n.a1 * o + n.z2;
                    n.z2 = n.b2 * y - n.a2 * o;
                    y = o;
                }
            }

            float gen = 0.0f;
            if (mode == EngineMode::CalAuto && phase == AutoPhase::Silence) y = 0.0f;
            else if (mode == EngineMode::CalAuto && phase == AutoPhase::Noise) { gen = nextPink() * testAmp; y = gen; }
            else if (mode == EngineMode::CalAuto && phase == AutoPhase::Sweep)
            {
                // sweep sinusoidale logaritmico 20 Hz -> 20 kHz con brevi dissolvenze
                const double el = now() - phaseStart;
                if (el < sweepSec)
                {
                    const double f = 20.0 * std::exp (el / sweepSec * std::log (1000.0));
                    sweepPhase += 2.0 * juce::MathConstants<double>::pi * f / sr;
                    if (sweepPhase > 6.283185307179586) sweepPhase -= 6.283185307179586;
                    const double fade = std::min (1.0, std::min (el, sweepSec - el) / 0.05);
                    gen = (float) (std::sin (sweepPhase) * fade) * testAmp * 1.41421356f;
                }
                y = gen;
            }

            if (calibrating)
            {
                const float a = std::abs (y);
                const float g = a > ceil ? ceil / a : 1.0f;
                if (g < limGain) limGain = g;
                else             limGain = g + (limGain - g) * limRelease;
                y = juce::jlimit (-ceil, ceil, y * limGain);
            }

            *p = y;
            ring[ringPos] = x;
            if (calibrating) noiseRing[ringPos] = gen;
            ringPos = (ringPos + 1u) & (unsigned) (ringSize - 1);
            hopEnergy += x * x;
            sampleCount += 1.0;
            if (++hopCounter >= hop) runFrame();
        }
        pos += len;
    }
}

// livello sotto il quale nessun picco puo superare la soglia piu bassa (-70 dB):
// il modulo di un bin con finestra di Hann non supera mai 2,45 volte il valore efficace
static constexpr float quietRmsSq = 1.6e-8f;            // circa -78 dB

void Engine::runFrame()
{
    hopCounter = 0;
    quietHops = hopEnergy < quietRmsSq * (float) hop ? std::min (quietHops + 1, 1000) : 0;
    hopEnergy = 0.0f;
    inputDb = 10.0f * std::log10 (rmsSq + 1e-12f);

    if (mode == EngineMode::Live)
    {
        const bool det = live.enabled && live.liveDetect;
        const bool quiet = quietHops > fftSize / hop;    // tutta la finestra e in silenzio
        const bool view = spectrumWanted();
        if (! det && ! view) return;

        if (worker != nullptr && ! offline.load())
        {
            const unsigned in = frameIn.load (std::memory_order_relaxed);
            if (in - frameOut.load (std::memory_order_acquire) < (unsigned) queueSize)
            {
                frames[in % queueSize] = { ringPos, epoch.load(), live.sensitivity, det, quiet };
                frameIn.store (in + 1u, std::memory_order_release);
                worker->notify();
            }
            return;
        }
        if (quiet && ! view) { track (nullptr, 0, live.confirmMs); return; }
        spectrumOf (ring, ringPos, fft, magDb);
        if (view) updateSpectrum (magDb);
        if (det) detect();
        return;
    }

    spectrumOf (ring, ringPos, fft, magDb);
    const int nb = (int) magDb.size();
    const float norm = 4.0f / (float) fftSize;
    const double t = now();
    if (spectrumOn.load()) updateSpectrum (magDb);

    if (mode == EngineMode::CalAuto)
    {
        const double el = t - phaseStart;
        if (phase == AutoPhase::Silence)
        {
            if (el > 0.3)
            {
                for (int k = 0; k < nb; ++k) accN[(size_t) k] += std::pow (10.0, magDb[(size_t) k] / 10.0);
                ++accFramesN;
            }
            if (el > 1.5) startMeasure (cal.testSignal == 1 ? AutoPhase::Noise : AutoPhase::Sweep, t);
            return;
        }
        if (phase == AutoPhase::Noise || phase == AutoPhase::Sweep)
        {
            const bool sweep = phase == AutoPhase::Sweep;
            if (el > (sweep ? 0.0 : 0.5))
            {
                for (int k = 0; k < nb; ++k)
                {
                    const double p = std::pow (10.0, magDb[(size_t) k] / 10.0);
                    accY[(size_t) k] += p;
                    accYmax[(size_t) k] = std::max (accYmax[(size_t) k], p);
                }
                const auto& pw = fft.power (noiseRing.data(), (unsigned) (ringSize - 1), ringPos - (unsigned) fftSize);
                for (int k = 0; k < nb; ++k) accX[(size_t) k] += (double) pw[(size_t) k] * norm * norm + 1e-18;
                ++accFramesXY;
            }
            if (el > (sweep ? sweepSec + sweepTail : 8.0))
            {
                finishNoiseAnalysis();
                if (sweep && cal.testSignal == 2) startMeasure (AutoPhase::Noise, t);
                else endMeasure (t);
            }
            return;
        }
        if (phase == AutoPhase::Ramp)
        {
            detect();
            if (phase != AutoPhase::Ramp) return;
            if (t >= rampNextStep && t >= rampHoldUntil && rampGainDb < cal.maxRampDb)
            {
                rampGainDb = std::min (cal.maxRampDb, rampGainDb + 1.0f);
                rampNextStep = t + 1.5;
            }
            if (rampGainDb >= cal.maxRampDb && t - timeLastDetect > 6.0)
            {
                marginDb = rampGainDb;
                ready = true; autoFinished = true;
                phase = AutoPhase::Done; mode = EngineMode::Live; rampGainDb = 0.0f;
            }
        }
        return;
    }

    if (mode == EngineMode::CalManual)
    {
        detect();
        if (calDetections > 0)
        {
            levelMax = std::max (levelMax, inputDb);
            marginDb = levelMax - levelFirstDetect;
            if (t - timeLastDetect > 8.0 && inputDb >= levelLastDetect + 4.0f) ready = true;
        }
    }
}

bool Engine::spectrumWanted() const
{
    // il grafico si calcola solo se qualcuno lo sta guardando
    return spectrumOn.load() && juce::Time::getMillisecondCounter() - lastView.load() < 1000u && lastView.load() != 0u;
}

void Engine::spectrumOf (const std::vector<float>& r, unsigned end, FastSpectrum& fs, std::vector<float>& mag) const
{
    const float norm = 4.0f / (float) fftSize;
    FastSpectrum::toDb (fs.power (r.data(), (unsigned) (ringSize - 1), end - (unsigned) fftSize), norm * norm, mag);
}

void Engine::updateSpectrum (const std::vector<float>& mag)
{
    juce::SpinLock::ScopedTryLockType sl (specLock);
    if (! sl.isLocked()) return;
    const int nb = (int) mag.size();
    for (int i = 0; i < specPoints; ++i)
    {
        int b0 = specBinEdges[(size_t) i], b1 = std::max (b0 + 1, specBinEdges[(size_t) i + 1]);
        float m = -120.0f;
        for (int b = b0; b < b1 && b < nb; ++b) m = std::max (m, mag[(size_t) b]);
        spec[(size_t) i] = std::max (m, spec[(size_t) i] - 1.5f);
    }
    specFresh = true;
}

void Engine::workerLoop (juce::Thread& t)
{
    while (! t.threadShouldExit())
    {
        const unsigned out = frameOut.load (std::memory_order_relaxed);
        if (frameIn.load (std::memory_order_acquire) == out) { t.wait (200); continue; }
        const Frame f = frames[out % queueSize];
        Result r;
        r.epoch = f.epoch;
        const bool view = spectrumWanted();
        if (! f.quiet || view)
        {
            spectrumOf (ring, f.end, workerFft, workerMag);
            if (view) updateSpectrum (workerMag);
            if (f.detect) r.count = findCandidates (workerMag, f.sens, r.c.data());
        }
        frameOut.store (out + 1u, std::memory_order_release);
        if (! f.detect) continue;
        const unsigned in = resIn.load (std::memory_order_relaxed);
        if (in - resOut.load (std::memory_order_acquire) < (unsigned) queueSize)
        {
            results[in % queueSize] = r;
            resIn.store (in + 1u, std::memory_order_release);
        }
    }
}

// percorso audio: applica i candidati pronti (pochi confronti, nessuna attesa)
void Engine::takeResults()
{
    unsigned out = resOut.load (std::memory_order_relaxed);
    const unsigned in = resIn.load (std::memory_order_acquire);
    while (out != in)
    {
        const Result& r = results[out % queueSize];
        if (r.epoch == epoch.load() && mode == EngineMode::Live && live.enabled && live.liveDetect)
            track (r.c.data(), r.count, live.confirmMs);
        ++out;
    }
    resOut.store (out, std::memory_order_release);
}

void Engine::startMeasure (AutoPhase p, double t)
{
    phase = p; phaseStart = t; accFramesXY = 0; sweepPhase = 0.0;
    std::fill (accX.begin(), accX.end(), 0.0);
    std::fill (accY.begin(), accY.end(), 0.0);
    std::fill (accYmax.begin(), accYmax.end(), 0.0);
}

void Engine::endMeasure (double t)
{
    phase = AutoPhase::Ramp; phaseStart = t;
    rampGainDb = 0.0f; rampNextStep = t + 1.5; rampHoldUntil = t; timeLastDetect = t;
}

void Engine::finishNoiseAnalysis()
{
    const int nb = (int) magDb.size();
    if (accFramesXY == 0) return;
    const float binHz = (float) sr / (float) fftSize;
    const int kmin = std::max (2, (int) (80.0f / binHz));
    const int kmax = std::min (nb - 3, (int) (12000.0f / binHz));

    std::vector<float> H ((size_t) nb, 0.0f);
    std::vector<char> valid ((size_t) nb, 0);
    for (int k = kmin; k <= kmax; ++k)
    {
        const double y = accY[(size_t) k] / accFramesXY;
        const double x = accX[(size_t) k] / accFramesXY;
        const double n = accFramesN > 0 ? accN[(size_t) k] / accFramesN : 0.0;
        if (accYmax[(size_t) k] > 4.0 * n && x > 0)
        {
            H[(size_t) k] = (float) (10.0 * std::log10 (y / x));
            valid[(size_t) k] = 1;
        }
    }

    // inviluppo medio su 1/3 di ottava (somme cumulative)
    std::vector<double> cs ((size_t) nb + 1, 0.0), cc ((size_t) nb + 1, 0.0);
    for (int k = 0; k < nb; ++k)
    {
        cs[(size_t) k + 1] = cs[(size_t) k] + (valid[(size_t) k] ? H[(size_t) k] : 0.0);
        cc[(size_t) k + 1] = cc[(size_t) k] + (valid[(size_t) k] ? 1.0 : 0.0);
    }
    const float r = std::pow (2.0f, 1.0f / 6.0f);

    struct Peak { float bin, h, excess; };
    std::vector<Peak> cands;
    for (int k = kmin + 1; k < kmax; ++k)
    {
        if (! valid[(size_t) k] || ! valid[(size_t) k - 1] || ! valid[(size_t) k + 1]) continue;
        if (H[(size_t) k] <= H[(size_t) k - 1] || H[(size_t) k] < H[(size_t) k + 1]) continue;
        int lo = std::max (0, (int) ((float) k / r)), hi = std::min (nb - 1, (int) ((float) k * r) + 1);
        double cnt = cc[(size_t) hi + 1] - cc[(size_t) lo];
        if (cnt < 3) continue;
        float env = (float) ((cs[(size_t) hi + 1] - cs[(size_t) lo]) / cnt);
        if (H[(size_t) k] - env > 4.0f)
        {
            float a = H[(size_t) k - 1], b = H[(size_t) k], c = H[(size_t) k + 1];
            float den = a - 2 * b + c;
            float p = std::abs (den) > 1e-6f ? 0.5f * (a - c) / den : 0.0f;
            cands.push_back ({ (float) k + p, b, H[(size_t) k] - env });
        }
    }
    std::sort (cands.begin(), cands.end(), [] (const Peak& a, const Peak& b) { return a.h > b.h; });

    const int allowed = std::max (1, cal.notchLimit / 2);
    for (auto& c : cands)
    {
        if (candidates >= allowed || countFixed() >= cal.notchLimit) break;
        const float f = c.bin * binHz;
        if (findNear (f, true) >= 0) continue;
        const int slot = freeSlot();
        if (slot < 0) break;
        auto& n = notches[(size_t) slot];
        n = RtNotch();
        n.used = true; n.fixed = true; n.source = NotchSource::Auto;
        n.freq = f; n.baseDb = -3.0f; n.needDb = -3.0f; n.peakDb = c.excess; n.count = 1; n.lastTrigger = now();
        ++candidates;
    }
}

void Engine::detect()
{
    const bool liveMode = mode == EngineMode::Live;
    Cand c[maxCands];
    const int n = findCandidates (magDb, liveMode ? live.sensitivity : 65.0f, c);
    track (c, n, liveMode ? live.confirmMs : 150.0f);
}

int Engine::findCandidates (const std::vector<float>& mag, float s, Cand* out) const
{
    const float papr = 30.0f - 0.15f * s;
    const float absTh = -50.0f - 0.2f * s;

    const int nb = (int) mag.size();
    const float binHz = (float) sr / (float) fftSize;
    const int kmin = std::max (8, (int) (60.0f / binHz));
    const int kmax = std::min (nb - 8, (int) (std::min (16000.0f, (float) sr * 0.45f) / binHz));

    double sum = 0;
    for (int k = kmin; k <= kmax; ++k) sum += mag[(size_t) k];
    const float mean = (float) (sum / (kmax - kmin + 1));

    auto around = [&] (float bin) {
        int c = (int) std::round (bin);
        float m = -200.0f;
        for (int b = c - 2; b <= c + 2; ++b) if (b > 0 && b < nb) m = std::max (m, mag[(size_t) b]);
        return m;
    };

    int count = 0;                                       // i piu forti, in ordine
    for (int k = kmin; k <= kmax; ++k)
    {
        const float m = mag[(size_t) k];
        if (m < absTh || m - mean < papr) continue;
        if (m <= mag[(size_t) k - 1] || m < mag[(size_t) k + 1]) continue;

        float side = -200.0f;
        for (int d = 4; d <= 6; ++d) side = std::max ({ side, mag[(size_t) (k - d)], mag[(size_t) (k + d)] });
        if (m - side < 10.0f) continue;

        bool musical = false;
        for (int mult = 2; mult <= 3 && ! musical; ++mult)
        {
            if (k * mult >= nb - 3) break;
            float h = around ((float) (k * mult));
            if (h > m - 30.0f && h - mean > papr * 0.6f) musical = true;
        }
        if (! musical && k / 2 >= kmin)
        {
            float h = around ((float) k / 2.0f);
            if (h > m - 20.0f && h - mean > papr * 0.6f) musical = true;
        }
        if (! musical)
        {
            // segnale ricco di armoniche: altri picchi forti entro mezza ottava
            const int lo = std::max (kmin, (int) ((float) k / 1.414f)), hi = std::min (kmax, (int) ((float) k * 1.414f));
            int others = 0;
            for (int j = lo; j <= hi && others < 2; ++j)
            {
                if (std::abs (j - k) <= 3) continue;
                const float mj = mag[(size_t) j];
                if (mj > mag[(size_t) j - 1] && mj >= mag[(size_t) j + 1]
                    && mj > m - 12.0f && mj - mean > papr * 0.5f) ++others;
            }
            musical = others >= 2;
        }
        if (musical) continue;

        float a = mag[(size_t) k - 1], b = m, c = mag[(size_t) k + 1];
        float den = a - 2 * b + c;
        float p = std::abs (den) > 1e-6f ? 0.5f * (a - c) / den : 0.0f;
        int at = count;
        while (at > 0 && out[at - 1].mag < m) --at;
        if (at >= maxCands) continue;
        for (int j = std::min (count, maxCands - 1); j > at; --j) out[j] = out[j - 1];
        out[at] = { (float) k + p, m };
        count = std::min (count + 1, maxCands);
    }
    return count;
}

void Engine::track (const Cand* cands, int count, float confirmMs)
{
    const float binHz = (float) sr / (float) fftSize;

    for (auto& t : trackers) t.seen = false;
    for (int ci = 0; ci < count; ++ci)
    {
        const Cand& c = cands[ci];
        Tracker* tr = nullptr;
        for (auto& t : trackers) if (t.active && std::abs (t.bin - c.bin) <= 1.5f) { tr = &t; break; }
        if (tr != nullptr)
        {
            tr->frames++; tr->lastMag = c.mag; tr->bin = 0.7f * tr->bin + 0.3f * c.bin; tr->seen = true; tr->misses = 0;
        }
        else
        {
            for (auto& t : trackers)
                if (! t.active) { t.active = true; t.bin = c.bin; t.frames = 1; t.misses = 0;
                                  t.firstMag = t.lastMag = c.mag; t.seen = true; break; }
        }
    }

    const int confirmFrames = std::max (2, (int) std::ceil (confirmMs / 1000.0f * (float) sr / (float) hop));
    for (auto& t : trackers)
    {
        if (! t.active) continue;
        if (! t.seen) { if (++t.misses > 2) t.active = false; continue; }
        if (t.frames >= confirmFrames)
        {
            if (t.lastMag >= t.firstMag - 2.0f) onDetection (t.bin * binHz);
            t.frames = 0; t.firstMag = t.lastMag;
        }
    }
}

void Engine::onDetection (float freq)
{
    if (mode == EngineMode::Live) liveTrigger (freq);
    else calTrigger (freq);
}

int Engine::findNear (float freq, bool fixedOnly) const
{
    int best = -1; float bestR = semitoneRatio;
    for (int i = 0; i < maxNotches; ++i)
    {
        auto& n = notches[(size_t) i];
        if (! n.used || (fixedOnly && ! n.fixed)) continue;
        float r = n.freq > freq ? n.freq / freq : freq / n.freq;
        if (r < bestR) { bestR = r; best = i; }
    }
    return best;
}

int Engine::freeSlot() const
{
    for (int i = 0; i < maxNotches; ++i) if (! notches[(size_t) i].used) return i;
    return -1;
}

int Engine::countFixed() const
{
    int c = 0; for (auto& n : notches) if (n.used && n.fixed) ++c; return c;
}

int Engine::countDynamic() const
{
    int c = 0; for (auto& n : notches) if (n.used && ! n.fixed) ++c; return c;
}

void Engine::liveTrigger (float freq)
{
    const double t = now();
    int idx = findNear (freq, false);
    if (idx >= 0)
    {
        auto& n = notches[(size_t) idx];
        const float floorExtra = std::min (0.0f, live.maxDepthDb - n.baseDb);
        n.extraTarget = std::max (floorExtra, std::min (n.extraTarget, 0.0f) - 3.0f);
        n.lastTrigger = t; n.count++;
        if (! n.fixed) { n.freq = 0.7f * n.freq + 0.3f * freq; n.dirty = true; }
        if (live.learn) addLearned (freq, n.baseDb + n.extraTarget);
        return;
    }

    // rispetta il numero massimo di filtri live
    while (countDynamic() >= live.numLive)
    {
        int oldest = -1; double ot = 1e300;
        for (int i = 0; i < maxNotches; ++i)
            if (notches[(size_t) i].used && ! notches[(size_t) i].fixed && notches[(size_t) i].lastTrigger < ot)
            { ot = notches[(size_t) i].lastTrigger; oldest = i; }
        if (oldest < 0) break;
        notches[(size_t) oldest].used = false;
    }
    const int slot = freeSlot();
    if (slot < 0) return;
    auto& n = notches[(size_t) slot];
    n = RtNotch();
    n.used = true; n.fixed = false; n.source = NotchSource::Live;
    n.freq = freq; n.extraTarget = std::max (-6.0f, live.maxDepthDb);
    n.lastTrigger = t; n.count = 1;
    if (live.learn) addLearned (freq, n.extraTarget);
}

void Engine::calTrigger (float freq)
{
    const double t = now();
    if (calDetections == 0) { levelFirstDetect = inputDb; levelMax = inputDb; }
    ++calDetections;
    levelLastDetect = inputDb; timeLastDetect = t; ready = false;

    int idx = findNear (freq, true);
    if (idx >= 0)
    {
        auto& n = notches[(size_t) idx];
        n.baseDb = std::max (-18.0f, n.baseDb - 3.0f);
        n.needDb = std::min (n.needDb, n.baseDb);
        n.count++; n.lastTrigger = t;
    }
    else
    {
        int slot = -1;
        if (countFixed() < std::min (cal.notchLimit, maxFixed)) slot = freeSlot();
        else
        {
            // limite pieno: sostituisce il notch meno a rischio, se lo e meno di uno nuovo
            const int w = leastRiskyFixed();
            if (w >= 0 && notchRisk (notches[(size_t) w].count, notches[(size_t) w].needDb, notches[(size_t) w].peakDb)
                              <= notchRisk (1, -9.0f, 0.0f))
            { slot = w; ++replaced; }
        }
        if (slot >= 0)
        {
            auto& n = notches[(size_t) slot];
            n = RtNotch();
            n.used = true; n.fixed = true;
            n.source = mode == EngineMode::CalAuto ? NotchSource::Auto : NotchSource::Manuale;
            n.freq = freq; n.baseDb = -9.0f; n.needDb = -9.0f; n.count = 1; n.lastTrigger = t;
        }
    }
    if (idx < 0 && countFixed() >= std::min (cal.notchLimit, maxFixed) && findNear (freq, true) < 0)
    {
        warnLimit = true;
        if (mode == EngineMode::CalAuto)
        {
            marginDb = rampGainDb; autoFinished = true;
            phase = AutoPhase::Done; mode = EngineMode::Live; rampGainDb = 0.0f;
            return;
        }
    }

    if (mode == EngineMode::CalAuto)
    {
        rampGainDb = std::max (-12.0f, rampGainDb - 3.0f);
        rampHoldUntil = t + 2.0; rampNextStep = t + 2.0;
    }
}

void Engine::addLearned (float freq, float depth)
{
    for (auto& l : learned)
    {
        float r = l.freq > freq ? l.freq / freq : freq / l.freq;
        if (r < semitoneRatio)
        {
            l.freq = (l.freq * (float) l.count + freq) / (float) (l.count + 1);
            l.count++; l.depthDb = std::min (l.depthDb, depth);
            return;
        }
    }
    if (learned.size() < 64) learned.push_back ({ freq, 1, depth });
}

std::vector<LearnedFreq> Engine::getLearnedRecurrent() const
{
    Lock l (lock);
    std::vector<LearnedFreq> out;
    for (auto& x : learned) if (x.count >= learnRecurrentCount) out.push_back (x);
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.freq < b.freq; });
    return out;
}

void Engine::clearLearned() { Lock l (lock); learned.clear(); }

void Engine::setFixedNotches (const std::vector<NotchInfo>& list)
{
    Lock l (lock);
    for (auto& n : notches) if (n.fixed) { n = RtNotch(); }
    for (auto& ni : list)
    {
        if (countFixed() >= maxFixed) break;
        const int slot = freeSlot();
        if (slot < 0) break;
        auto& n = notches[(size_t) slot];
        n = RtNotch();
        n.used = true; n.fixed = true; n.source = ni.source;
        n.freq = ni.freq; n.baseDb = ni.depthDb; n.q = ni.q; n.count = ni.count;
        n.needDb = ni.needDb; n.peakDb = ni.peakDb;
        n.lastTrigger = now();
    }
}

std::vector<NotchInfo> Engine::getFixedNotches() const
{
    Lock l (lock);
    std::vector<NotchInfo> out;
    for (auto& n : notches)
        if (n.used && n.fixed)
            out.push_back ({ n.freq, n.baseDb, n.q, n.source, n.count, n.needDb, n.peakDb });
    // ordinati per rischio (dal piu alto), a parita per frequenza
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) {
        const float ra = notchRisk (a.count, a.needDb, a.peakDb), rb = notchRisk (b.count, b.needDb, b.peakDb);
        return std::abs (ra - rb) > 0.01f ? ra > rb : a.freq < b.freq; });
    return out;
}

void Engine::removeFixedNotch (int index)
{
    auto list = getFixedNotches();
    if (index < 0 || index >= (int) list.size()) return;
    list.erase (list.begin() + index);
    setFixedNotches (list);
}

void Engine::setFixedNotchDepth (int index, float depthDb)
{
    auto list = getFixedNotches();
    if (index < 0 || index >= (int) list.size()) return;
    Lock l (lock);
    for (auto& n : notches)
        if (n.used && n.fixed && std::abs (n.freq - list[(size_t) index].freq) < 0.01f)
        { n.baseDb = depthDb; break; }
}

std::vector<std::pair<float,float>> Engine::getDynamicNotches() const
{
    Lock l (lock);
    std::vector<std::pair<float,float>> out;
    for (auto& n : notches) if (n.used && ! n.fixed) out.push_back ({ n.freq, n.curDb });
    return out;
}

void Engine::startManual()
{
    Lock l (lock);
    ++epoch;
    for (auto& n : notches) { if (n.used && ! n.fixed) n.used = false; n.extraTarget = 0.0f; }
    for (auto& t : trackers) t.active = false;
    mode = EngineMode::CalManual; phase = AutoPhase::Idle;
    warnLimit = ready = autoFinished = false;
    calDetections = 0; levelMax = levelFirstDetect = levelLastDetect = -100.0f; marginDb = 0.0f;
    rampGainDb = 0.0f; candidates = 0; replaced = 0; limGain = 1.0f;
}

void Engine::startAuto()
{
    Lock l (lock);
    ++epoch;
    for (auto& n : notches) { if (n.used && ! n.fixed) n.used = false; n.extraTarget = 0.0f; }
    for (auto& t : trackers) t.active = false;
    mode = EngineMode::CalAuto; phase = AutoPhase::Silence; phaseStart = now();
    warnLimit = ready = autoFinished = false;
    calDetections = 0; levelMax = levelFirstDetect = levelLastDetect = -100.0f; marginDb = 0.0f;
    rampGainDb = 0.0f; candidates = 0; replaced = 0; limGain = 1.0f;
    std::fill (accN.begin(), accN.end(), 0.0); accFramesN = 0; accFramesXY = 0;
}

void Engine::stopCalibration()
{
    Lock l (lock);
    ++epoch;
    mode = EngineMode::Live; phase = AutoPhase::Idle; rampGainDb = 0.0f;
}

EngineStatus Engine::getStatus() const
{
    Lock l (lock);
    EngineStatus s;
    s.mode = mode; s.phase = phase;
    const double el = now() - phaseStart;
    s.phaseProgress = phase == AutoPhase::Silence ? (float) (el / 1.5)
                    : phase == AutoPhase::Sweep   ? (float) (el / (sweepSec + sweepTail))
                    : phase == AutoPhase::Noise   ? (float) (el / 8.0) : 0.0f;
    s.testSignal = cal.testSignal; s.replaced = replaced;
    s.fixedCount = countFixed(); s.dynamicCount = countDynamic();
    s.calNotchLimit = cal.notchLimit;
    s.warnLimit = warnLimit; s.warnClip = now() < clipUntil;
    s.ready = ready; s.marginDb = marginDb; s.rampGainDb = rampGainDb;
    s.inputDb = inputDb; s.candidates = candidates; s.autoFinished = autoFinished;
    int rec = 0; for (auto& x : learned) if (x.count >= learnRecurrentCount) ++rec;
    s.learnedRecurrent = rec;
    return s;
}

bool Engine::getSpectrum (std::array<float, specPoints>& out) const
{
    lastView.store (juce::jmax (1u, juce::Time::getMillisecondCounter()));
    Lock l (specLock);
    out = spec;
    return true;
}
