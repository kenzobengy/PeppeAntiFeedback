#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "AudioEngine.h"
#include "Style.h"
#include "Lang.h"

struct ExportOptions
{
    juce::int64 start = 0, end = 0;
    juce::File folder;
    juce::String name;          // nome dei file (vuoto = quello del progetto)
    bool stems = true, als = true, mix = true;
    bool live10 = false;        // progetto per Ableton 10 e successivi
    bool mixMono = false;
    bool mp3 = false;
    int mp3Kbps = 320;
    int mp3Vbr = -1;            // qualita variabile di LAME (2 alta, 5 leggera), -1 = bit costanti
    bool normalize = false;     // porta il punto piu forte del mix a -1 dB
    double rate = 0.0;          // 0 = come il progetto
    int bits = 24;
    bool zip = false;           // crea anche un file ZIP della cartella
    bool useFx = false;         // Bridge: tracce registrate con i plugin, se ci sono
};

// Esegue l'esportazione (tracce separate, progetto Ableton, mix in un file) senza interfaccia
class ExportWorker
{
public:
    ExportWorker (AudioEngine&, Project&, const ExportOptions&);
    void run (std::function<void (double, juce::String)> progress, std::function<bool()> shouldStop);
    juce::String result;
    bool ok = true;
    ExportOptions opt;

private:
    bool exportStems (double outRate);
    bool exportMix (double outRate);
    bool writeAls (double outRate);
    bool exportMidi();
    void setProgress (double p) { if (progressFn) progressFn (p, {}); }
    void setStatusMessage (const juce::String& s) { if (progressFn) progressFn (-1.0, s); }
    bool threadShouldExit() { return stopFn && stopFn(); }
    AudioEngine& engine;
    Project& project;
    std::function<void (double, juce::String)> progressFn;
    std::function<bool()> stopFn;
    juce::StringArray stemFiles;
    std::vector<juce::int64> stemTracks;
    float normalizedBy = 0.0f;
    std::vector<int> midiTracks;
    juce::StringArray midiFiles;
};

// Esportazione con finestra di avanzamento
class ExportJob : public juce::ThreadWithProgressWindow
{
public:
    ExportJob (AudioEngine& e, Project& p, const ExportOptions& o)
        : ThreadWithProgressWindow (TR ("Esportazione in corso..."), true, true), worker (e, p, o) {}
    void run() override
    {
        worker.run ([this] (double p, juce::String s) { if (p >= 0) setProgress (p); if (s.isNotEmpty()) setStatusMessage (s); },
                    [this] { return threadShouldExit(); });
    }
    void threadComplete (bool userPressedCancel) override;
    std::function<void (bool, juce::String, juce::File)> onDone;
    ExportWorker worker;
};

// Finestra delle opzioni di esportazione
class ExportPanel : public juce::Component
{
public:
    ExportPanel (AudioEngine&, Project&, juce::int64 selStart, juce::int64 selEnd);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (col::panel); }

private:
    void updateEnabled();
    void doExport();
    AudioEngine& engine;
    Project& project;
    juce::int64 selS, selE;
    juce::Label lRange, lFrom, lTo, lFolder, lName, folderPath, lRate, lBits, lMix, lFormat, lKbps, lVersion, lPreset, note;
    juce::ComboBox rangeBox, fromBox, toBox, rateBox, bitsBox, mixBox, formatBox, kbpsBox, versionBox, liveBox, presetBox;
    void applyPreset (int id);
    bool settingPreset = false;
    juce::ToggleButton tStems { TR ("Tracce separate (WAV allineati)") }, tAls { TR ("Progetto Ableton (.als)") },
                       tMix { TR ("Mix completo in un file") }, tNorm { TR ("Normalizza: porta il volume al massimo senza distorcere") }, tZip { TR ("Crea anche un file ZIP della cartella") };
    void updateFolderText();
    juce::String exportName() const;
    juce::File target() const;                 // dove finira: una cartella, o un file solo se esporti soltanto il mix
    juce::TextEditor nameEd;
    bool hasFx = false;
    juce::TextButton bFolder { TR ("Scegli cartella...") }, bExport { TR ("Esporta") }, bClose { TR ("Chiudi") };
    juce::File folder;
    std::unique_ptr<juce::FileChooser> chooser;
};
