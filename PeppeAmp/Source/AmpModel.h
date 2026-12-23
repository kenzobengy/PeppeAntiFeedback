#pragma once
#include "Resampler.h"
#include <memory>

namespace nam { class DSP; }

// Un suono NAM pronto a suonare: motore, livello pareggiato e conversione di frequenza se serve
class AmpModel
{
public:
    AmpModel();
    ~AmpModel();

    // da un file .nam; full = versione intera, altrimenti la leggera. Errore in "error" (vuoto = ok)
    static std::unique_ptr<AmpModel> load (const juce::File& f, bool full, double sampleRate, int blockSize, juce::String& error);

    void prepare (double sampleRate, int blockSize);
    void process (float* data, int n);                 // mono, al massimo blockSize campioni
    int latency() const { return lat; }
    bool hasSizes() const { return sizes; }            // il file contiene sia Lite sia Full

private:
    std::unique_ptr<nam::DSP> dsp;
    double modelRate = 48000.0;
    float level = 1.0f;
    bool sizes = false, convert = false;
    int lat = 0, block = 0;
    StreamResampler down, up;
    std::vector<float> a, b, c, fifo;
    int fifoCount = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpModel)
};
