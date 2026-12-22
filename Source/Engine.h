#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "FastSpectrum.h"
#include <vector>
#include <array>
#include <atomic>
#include <memory>

// Origine di un notch fisso nel profilo
enum class NotchSource { Auto = 0, Manuale = 1, Live = 2 };

struct NotchInfo
{
    float freq = 1000.0f;
    float depthDb = -6.0f;
    float q = 14.4f;           // circa 1/10 di ottava
    NotchSource source = NotchSource::Live;
    int count = 1;
    float needDb = 0.0f;   // taglio piu profondo servito in calibrazione
    float peakDb = 0.0f;   // altezza del picco nella misura (sweep/rumore rosa)
};

// punteggio di rischio di innesco di un notch
inline float notchRisk (int count, float needDb, float peakDb)
{
    return (float) count + (-needDb) / 3.0f + peakDb / 2.0f;
}
inline int riskLevel (float r) { return r >= 7.0f ? 2 : r >= 4.0f ? 1 : 0; } // 2 alto, 1 medio, 0 basso

struct LearnedFreq
{
    float freq = 0.0f;
    int count = 0;
    float depthDb = -6.0f;
};

struct LiveParams
{
    float sensitivity = 50.0f;  // 0..100
    float confirmMs   = 120.0f;
    float maxDepthDb  = -12.0f;
    int   numLive     = 6;
    float releaseSec  = 15.0f;  // >= 61 = mai
    bool  learn       = true;
    bool  enabled     = true;
    bool  liveDetect  = true;   // controllo inneschi attivo
};

struct CalParams
{
    int   notchLimit   = 8;
    float ceilingDb    = -6.0f;
    float testLevelDb  = -30.0f;
    float maxRampDb    = 12.0f;
    int   testSignal   = 0;   // 0 = sweep, 1 = rumore rosa, 2 = entrambi
};

enum class EngineMode { Live, CalManual, CalAuto };
enum class AutoPhase  { Idle, Silence, Sweep, Noise, Ramp, Done };

struct EngineStatus
{
    EngineMode mode = EngineMode::Live;
    AutoPhase  phase = AutoPhase::Idle;
    float phaseProgress = 0.0f;
    int   fixedCount = 0;
    int   dynamicCount = 0;
    int   calNotchLimit = 8;
    bool  warnLimit = false;
    bool  warnClip = false;
    bool  ready = false;
    float marginDb = 0.0f;
    float rampGainDb = 0.0f;
    float inputDb = -100.0f;
    int   candidates = 0;       // candidati trovati dalla misura con rumore rosa
    int   learnedRecurrent = 0;
    bool  autoFinished = false;
    int   testSignal = 0;
    int   replaced = 0;
};

class Engine
{
public:
    static constexpr int maxNotches = 80;
    static constexpr int maxFixed = 40;
    static constexpr int specPoints = 200;
    static constexpr int learnRecurrentCount = 3;

    Engine();
    ~Engine();
    void prepare (double sampleRate);
    // true = analisi subito, nello stesso giro (esportazioni, prove); false = analisi in un thread a parte
    void setOffline (bool b) { offline.store (b); }
    void reset();
    void process (float* data, int numSamples);

    void setLiveParams (const LiveParams& p);
    void setCalParams  (const CalParams& p);

    // Profilo
    void setFixedNotches (const std::vector<NotchInfo>& n);
    std::vector<NotchInfo> getFixedNotches() const;
    void removeFixedNotch (int index);
    void setFixedNotchDepth (int index, float depthDb);
    std::vector<std::pair<float,float>> getDynamicNotches() const;

    // Calibrazione
    void startManual();
    void startAuto();
    void stopCalibration();

    // Apprendimento live
    std::vector<LearnedFreq> getLearnedRecurrent() const;
    void clearLearned();

    EngineStatus getStatus() const;

    void setSpectrumEnabled (bool e) { spectrumOn.store (e); }
    bool getSpectrum (std::array<float, specPoints>& out) const;
    static float specPointFreq (int i);

private:
    struct RtNotch
    {
        bool used = false, fixed = false;
        NotchSource source = NotchSource::Live;
        float freq = 1000.0f, q = 14.4f;
        float needDb = 0.0f, peakDb = 0.0f;
        float baseDb = 0.0f, extraTarget = 0.0f, extraDb = 0.0f, curDb = 0.0f;
        double lastTrigger = 0.0;
        int count = 0;
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        bool dirty = true;
    };

    struct Tracker
    {
        bool active = false;
        float bin = 0.0f;
        int frames = 0, misses = 0;
        float firstMag = 0.0f, lastMag = 0.0f;
        bool seen = false;
    };

    struct Cand { float bin = 0, mag = 0; };
    static constexpr int maxCands = 5;

    void setup (double sampleRate);
    void updateCoeffs (RtNotch& n);
    void runFrame();
    void detect();
    int  findCandidates (const std::vector<float>& mag, float sensitivity, Cand* out) const;
    void track (const Cand* cands, int count, float confirmMs);
    void updateSpectrum (const std::vector<float>& mag);
    bool spectrumWanted() const;
    void spectrumOf (const std::vector<float>& ring, unsigned end, FastSpectrum& fs, std::vector<float>& mag) const;

    // --- analisi dal vivo in un thread a parte: il percorso audio consegna i blocchi e riceve i candidati
    class Worker;
    std::unique_ptr<Worker> worker;
    void startWorker();
    void stopWorker();
    void workerLoop (juce::Thread& t);
    void takeResults();
    static constexpr int ringSize = 1 << 15, queueSize = 16;
    struct Frame  { unsigned end = 0; int epoch = 0; float sens = 50.0f; bool detect = false, quiet = false; };
    struct Result { int epoch = 0, count = 0; std::array<Cand, maxCands> c; };
    std::array<Frame, queueSize> frames;
    std::array<Result, queueSize> results;
    std::atomic<unsigned> frameIn { 0 }, frameOut { 0 }, resIn { 0 }, resOut { 0 };
    std::atomic<int> epoch { 0 };
    std::atomic<bool> offline { false };
    mutable std::atomic<juce::uint32> lastView { 0 };
    void onDetection (float freq);
    void liveTrigger (float freq);
    void calTrigger (float freq);
    int  findNear (float freq, bool fixedOnly) const;
    int  freeSlot() const;
    int  countFixed() const;
    int  countDynamic() const;
    void addLearned (float freq, float depth);
    void finishNoiseAnalysis();
    float nextPink();
    double now() const { return sampleCount / sr; }

    mutable juce::SpinLock lock;
    mutable juce::SpinLock specLock;

    double sr = 48000.0;
    double sampleCount = 0;
    int fftOrder = 12, fftSize = 4096, hop = 512;
    FastSpectrum fft, workerFft;                       // uno per thread
    std::vector<float> ring, noiseRing, magDb, workerMag;
    unsigned ringPos = 0;
    int hopCounter = 0, quietHops = 0;
    float hopEnergy = 0.0f;

    std::array<RtNotch, maxNotches> notches;
    std::array<Tracker, 16> trackers;

    LiveParams live;
    CalParams cal;
    EngineMode mode = EngineMode::Live;
    AutoPhase phase = AutoPhase::Idle;
    double phaseStart = 0.0;

    // stato calibrazione
    bool warnLimit = false, ready = false, autoFinished = false;
    double timeLastDetect = 0.0;
    float levelFirstDetect = -100.0f, levelLastDetect = -100.0f, levelMax = -100.0f;
    int calDetections = 0;
    float rampGainDb = 0.0f;
    double rampNextStep = 0.0, rampHoldUntil = 0.0;
    int candidates = 0, replaced = 0, lastLimit = -1;
    int leastRiskyFixed() const;
    void trimFixedTo (int n);
    float marginDb = 0.0f;

    // livelli
    float rmsSq = 0.0f, rmsCoeff = 0.999f, inputDb = -100.0f, peakHold = 0.0f;
    double clipUntil = 0.0;

    // limiter
    float limGain = 1.0f, limRelease = 0.9999f;

    // rumore rosa
    juce::Random rng;
    float pk0 = 0, pk1 = 0, pk2 = 0, pinkNorm = 1.0f;
    std::vector<double> accX, accY, accN, accYmax;
    double sweepPhase = 0.0;
    static constexpr double sweepSec = 10.0, sweepTail = 0.6;
    void startMeasure (AutoPhase p, double t);
    void endMeasure (double t);
    int accFramesXY = 0, accFramesN = 0;

    std::vector<LearnedFreq> learned;

    std::atomic<bool> spectrumOn { true };
    std::array<float, specPoints> spec {};
    std::array<int, specPoints + 1> specBinEdges {};
    bool specFresh = false;
};
