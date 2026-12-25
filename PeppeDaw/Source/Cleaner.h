#pragma once
#include <juce_dsp/juce_dsp.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Project.h"

// Pulizia di una traccia dai rientri delle altre (es. chitarra, basso e voce dentro il panoramico della batteria).
// Le altre tracce fanno da riferimento: si calcola come ognuna arriva in quel microfono (ritardo, stanza) e si toglie.
// Se un riferimento contiene a sua volta la traccia da pulire (la batteria nel microfono della voce) prima lo si pulisce.
class TrackCleaner
{
public:
    struct Source
    {
        juce::String name;
        std::vector<Clip> clips;
        int track = -1;
        bool use = true;            // toglierla dal risultato
        bool dirty = false;         // contiene anche la traccia da pulire: si pulisce prima, di nascosto
        float loud = -200.0f;       // livello forte (dB nelle voci), per capire quando tace
    };
    // risultato dell'analisi di un pezzo: il cursore "quanto" si puo muovere senza rifare i conti
    struct Piece;

    TrackCleaner (double sampleRate, const juce::File& projectFolder);
    Source target;
    std::vector<Source> refs;
    int channels = 1;
    juce::int64 onlyFrom = 0, onlyTo = 0;       // pulire solo questo pezzo (0, 0 = tutta la traccia)
    juce::int64 begin() const;
    juce::int64 end() const;

    void guess (std::function<bool()> stop);                            // riempie dirty e use ascoltando qualche punto
    std::shared_ptr<Piece> analyse (juce::int64 from, int len, std::function<bool()> stop) const;
    static void render (const Piece&, float amount, juce::AudioBuffer<float>& out);          // 0..1
    static void original (const Piece&, juce::AudioBuffer<float>& out);
    bool cleanAll (const juce::File& out, float amount, int bits, std::function<bool (double)> progress, juce::String& error) const;
    void read (const Source&, int channel, juce::int64 start, int n, float* dst) const;       // channel -1 = somma mono
    int order() const { return fftOrder; }

private:
    void measureLoudness (Source&) const;
    double rate;
    juce::File folder;
    int fftOrder;
};
