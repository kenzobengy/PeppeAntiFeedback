#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "AudioEngine.h"
#include "Style.h"
#include "Lang.h"

// Esporta per Android: un brano con le tracce gia passate dai plugin, da finire di mixare su telefono o tablet
struct AndroidOptions
{
    juce::int64 start = 0, end = 0;
    juce::String title;
    juce::File file;                        // .zip
    std::vector<bool> tracks, wet;          // per traccia del progetto: la porto, con l'effetto regolabile a parte
    bool noAntiFeedback = true;
    std::vector<juce::String> colours;
};

class AndroidWorker
{
public:
    static constexpr juce::int64 maxPart = 1900LL * 1000 * 1000;            // WhatsApp e Telegram si fermano a 2 GB
    static constexpr float headroom = 4.0f;                                 // nei FLAC il suono e 12 dB piu basso: i picchi oltre lo zero non si tagliano
    AndroidWorker (AudioEngine& e, Project& p, const AndroidOptions& o) : engine (e), project (p), opt (o) {}
    bool run (std::function<void (double, juce::String)> progress, std::function<bool()> stop);
    juce::String result;
    juce::Array<juce::File> made;

    static bool hasSound (const Project&, const Track&, juce::int64 a, juce::int64 b);
    static bool isAntiFeedback (const PluginSlot&);
    static int liveFrom (const Track&, bool noAntiFeedback);                // primo posto della catena che nell'app resta regolabile
    static juce::int64 estimate (const Project&, const AndroidOptions&);    // byte, circa
private:
    AudioEngine& engine;
    Project& project;
    AndroidOptions opt;
};

class AndroidPanel : public juce::Component
{
public:
    AndroidPanel (AudioEngine&, Project&, juce::int64 selStart, juce::int64 selEnd);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (col::panel); }
private:
    void read (AndroidOptions&);
    void sync();
    void doExport();
    AudioEngine& engine;
    Project& project;
    juce::int64 selS, selE;
    juce::Label lRange, lFrom, lTo, lTracks, lWet, size, note;
    juce::ComboBox rangeBox, fromBox, toBox;
    juce::Viewport view;
    juce::Component holder;
    juce::OwnedArray<juce::ToggleButton> tr, wet;
    std::vector<int> index;
    juce::ToggleButton tAnti { TR ("Lascia fuori l'AntiFeedback (consigliato: serve solo dal vivo)") };
    juce::TextButton bExport { TR ("Esporta") }, bClose { TR ("Chiudi") };
    std::unique_ptr<juce::FileChooser> chooser;
};
