#pragma once
#include <juce_core/juce_core.h>
#include <vector>

// Crea un progetto Ableton Live (.als, formato Live 10) con una traccia audio per ogni file esportato.
// I file WAV devono stare nella stessa cartella del .als.
struct AlsWriter
{
    struct Note { double timeBeats, durBeats; int key, velocity; };
    struct TrackInfo
    {
        juce::String name, file;
        juce::int64 lengthSamples = 0;
        float volumeDb = 0.0f, pan = 0.0f;
        bool midi = false;
        std::vector<Note> notes;     // tracce MIDI
    };

    static bool write (const juce::File& als, const std::vector<TrackInfo>& tracks, double sampleRate,
                       double bpm, int sigNum, int sigDen);
};
