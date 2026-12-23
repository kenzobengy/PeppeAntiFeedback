#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "AmpModel.h"

class PampProcessor : public juce::AudioProcessor, private juce::Thread, private juce::AsyncUpdater
{
public:
    PampProcessor();
    ~PampProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void reset() override { }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Peppe Amp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    static juce::File soundsFolder();                  // Documenti/PeppeAmp

    // suono e cassa (thread dei messaggi). File() = togli
    void setSound (const juce::File&);
    void setCab (const juce::File&);
    struct Slot { juce::File file; juce::String problem; bool loading = false; };
    Slot sound() const { const juce::ScopedLock l (info); return soundInfo; }
    Slot cab() const { const juce::ScopedLock l (info); return cabInfo; }
    bool soundHasSizes() const { return sizes.load(); }

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };
    std::atomic<bool> gateOpen { true };

private:
    void run() override;
    void handleAsyncUpdate() override;
    void requestLoad (bool s, bool c);
    static juce::File findAgain (const juce::File&);
    void processMono (float* d, int n);

    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void set (double b0_, double b1_, double b2_, double a0, double a1_, double a2_)
        { b0 = (float) (b0_ / a0); b1 = (float) (b1_ / a0); b2 = (float) (b2_ / a0); a1 = (float) (a1_ / a0); a2 = (float) (a2_ / a0); }
        void shelf (double sr, double f, double db, bool high);
        void peak (double sr, double f, double q, double db);
        void run (float* d, int n)
        { for (int i = 0; i < n; ++i) { const float x = d[i], y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; d[i] = y; } }
    };
    Biquad low, mid, high, dc;
    float toneNow[3] { -1, -1, -1 };

    // suono in uso, quello nuovo in arrivo e quelli da buttare: lo scambio dura pochi istanti
    juce::SpinLock swap;
    std::unique_ptr<AmpModel> model, incoming, retired;
    bool hasIncoming = false;
    float fade = 1.0f;
    juce::dsp::Convolution conv;
    std::atomic<bool> cabReady { false };
    float cabMix = 0.0f;
    std::vector<float> mono, wet, dry;

    juce::SmoothedValue<float> gainNow, volNow;
    float gateEnv = 0.0f, gateGain = 1.0f;
    int gateHold = 0;
    double rate = 48000.0;
    int block = 512;

    juce::CriticalSection info, build;
    Slot soundInfo, cabInfo;
    std::atomic<bool> wantSound { false }, wantCab { false }, sizes { false };
    std::atomic<bool> loadedFull { false };
    std::atomic<int> newLatency { 0 };
    std::atomic<float>* pGate; std::atomic<float>* pGain; std::atomic<float>* pBass; std::atomic<float>* pMid;
    std::atomic<float>* pTreble; std::atomic<float>* pVol; std::atomic<float>* pFull; std::atomic<float>* pCab;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PampProcessor)
};
