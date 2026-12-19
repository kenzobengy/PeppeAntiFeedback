#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <array>

// Una registrazione su una traccia
struct Clip
{
    juce::String file;           // percorso relativo alla cartella del progetto
    juce::int64 start = 0;       // posizione in campioni
    juce::int64 length = 0;      // durata in campioni
};

// Uno slot della catena plugin
struct PluginSlot
{
    juce::String id;             // "" = vuoto, "builtin:PeppeAntiFeedback" oppure XML della PluginDescription
    juce::String name;
    juce::String state;          // stato del plugin (base64)
    bool bypass = false;
};

struct Track
{
    juce::String name;
    int input = -1;              // ingresso (indice tra gli ingressi attivi), -1 = nessuno
    int output = -1;             // -1 = master, altrimenti uscita diretta (indice tra le uscite attive)
    bool arm = false, mute = false, solo = false, monitor = false;
    float volumeDb = 0.0f;
    float pan = 0.0f;            // -1 sinistra ... +1 destra
    std::array<PluginSlot, 4> plugins;
    std::vector<Clip> clips;
};

struct Marker
{
    juce::String name;
    juce::int64 pos = 0;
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

    // master e ascolto
    float masterDb = 0.0f;
    int masterOut = 0;           // prima uscita della coppia (indice tra le uscite attive)
    int monitorOut = -1;         // coppia d'ascolto aggiuntiva (cuffie/aux), -1 = nessuna

    // tempo, metronomo, conteggio
    double bpm = 120.0;
    int sigNum = 4, sigDen = 4;
    bool metroPlay = false;      // metronomo in riproduzione
    bool metroRec = true;        // metronomo durante la registrazione
    float metroDb = -6.0f;
    int metroOut = -1;           // -1 = sul master, altrimenti coppia d'uscita
    int countIn = 0;             // 0 nessuno, 2/4/6/8 battiti, 101/102 = 1/2 battute
    bool showBars = true;        // righello in battute
    std::vector<Marker> markers;

    // vista
    int viewMode = 0;            // 0 timeline, 1 mixer, 2 affiancate, 3 mixer separato
    float splitRatio = 0.55f;

    juce::File projectFile() const { return folder.getChildFile (name + ".pdaw"); }
    juce::File audioFolder() const { return folder.getChildFile ("Audio"); }
    juce::File clipFile (const Clip& c) const { return folder.getChildFile (c.file); }

    double beatsPerBar() const   { return (double) sigNum; }
    double samplesPerBeat() const
    {
        // nei tempi in ottavi il battito e l'ottavo
        return sampleRate * 60.0 / bpm * (4.0 / (double) sigDen);
    }
    int countInBeats() const
    {
        if (countIn == 101) return sigNum;
        if (countIn == 102) return sigNum * 2;
        return countIn;
    }
    juce::int64 endSample() const
    {
        juce::int64 e = 0;
        for (auto& t : tracks) for (auto& c : t.clips) e = juce::jmax (e, c.start + c.length);
        return e;
    }

    bool save() const;
    static bool load (const juce::File& f, Project& out);
    static juce::String bitsText (int b) { return b == 32 ? "32 bit float" : juce::String (b) + " bit"; }
    juce::String formatText() const
    {
        return juce::String (sampleRate / 1000.0, sampleRate == 44100.0 || sampleRate == 88200.0 ? 1 : 0) + " kHz / " + bitsText (bits);
    }
};
