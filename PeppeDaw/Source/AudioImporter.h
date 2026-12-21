#pragma once
#include "AudioEngine.h"

// Importazione di file audio nel progetto: la copia nella cartella Audio e sempre un WAV
// alla frequenza del progetto. Il file originale non viene toccato.
struct AudioImporter
{
    enum Channels { AsIs = 0, MonoSum, LeftOnly, RightOnly, SplitLR };

    struct Info
    {
        bool ok = false;
        double rate = 0.0;
        int channels = 0;
        juce::int64 length = 0;
        juce::File decoded;          // copia temporanea (solo M4A su Windows), da cancellare
    };
    struct Result
    {
        bool ok = false;
        juce::String error;
        juce::StringArray files;     // percorsi relativi (due con SplitLR: sinistro, destro)
        juce::int64 length = 0;      // campioni alla frequenza del progetto
        double fromRate = 0.0;       // diversa da quella del progetto = convertita
    };
    using Progress = std::function<bool (double)>;   // false = annulla

    static bool canImport (const juce::File& f);
    static juce::String wildcard();
    // legge frequenza e canali (su Windows gli M4A vengono decodificati qui)
    static Info inspect (juce::AudioFormatManager& formats, const juce::File& f, Progress p = {});
    static Result import (juce::AudioFormatManager& formats, const Project& project, const juce::File& f,
                          const Info& info, Channels mode, Progress p);
    static juce::String cannotOpenText (const juce::File& f);
};
