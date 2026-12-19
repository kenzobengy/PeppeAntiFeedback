#pragma once
#include <juce_core/juce_core.h>
#include <vector>

// Una registrazione su una traccia
struct Clip
{
    juce::String file;           // percorso relativo alla cartella del progetto
    juce::int64 start = 0;       // posizione in campioni
    juce::int64 length = 0;      // durata in campioni
};

struct Track
{
    juce::String name;
    int input = -1;              // canale d'ingresso (indice tra gli ingressi attivi), -1 = nessuno
    bool arm = false;
    bool mute = false;
    std::vector<Clip> clips;
};

// Progetto: frequenza e bit sono scelti alla creazione e restano fissi
struct Project
{
    juce::String name;
    juce::File folder;
    double sampleRate = 48000.0;
    int bits = 24;               // 16, 24 o 32 (float)
    std::vector<Track> tracks;
    int takeCounter = 0;

    juce::File projectFile() const { return folder.getChildFile (name + ".pdaw"); }
    juce::File audioFolder() const { return folder.getChildFile ("Audio"); }
    juce::File clipFile (const Clip& c) const { return folder.getChildFile (c.file); }

    bool save() const;
    static bool load (const juce::File& f, Project& out);
    static juce::String bitsText (int b) { return b == 32 ? "32 bit float" : juce::String (b) + " bit"; }
    juce::String formatText() const
    {
        return juce::String (sampleRate / 1000.0, sampleRate == 44100.0 || sampleRate == 88200.0 ? 1 : 0) + " kHz / " + bitsText (bits);
    }
};
