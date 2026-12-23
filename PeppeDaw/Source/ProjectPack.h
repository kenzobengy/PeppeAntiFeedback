#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Project.h"
#include "Lang.h"
#include <functional>

// Progetto compresso da mandare a qualcuno: registrazioni in FLAC (identiche campione per campione), divise in
// file ZIP indipendenti sotto una dimensione scelta. PalcoDaw le riapre e rifa i WAV, controllandoli uno per uno.
// Gli originali non vengono mai toccati: si legge dal progetto e si scrive solo nella cartella scelta.
struct ProjectPack
{
    using Progress = std::function<bool (double)>;     // false = annulla

    static constexpr const char* manifestName = "compresso.json";   // cosa c'e dentro (nella prima parte)
    static constexpr const char* partName = "parte.json";           // quale parte e questa (in tutte)
    static constexpr const char* piecesFolder = "Audio compresso";

    // byte delle registrazioni usate dal progetto
    static juce::int64 audioBytes (const Project& p);
    // p = copia del progetto con lo stato dei plugin gia letto. zips = i file creati
    static bool create (const Project& p, const juce::File& destFolder, juce::int64 maxBytes, juce::Array<juce::File>& zips,
                        Progress progress, juce::String& error);

    // ZIP ricevuto (una parte qualsiasi): estrae tutte le parti in parent/<nome> e restituisce il .pdaw
    static bool openZip (const juce::File& anyPart, const juce::File& parent, juce::File& pdaw, Progress progress, juce::String& error);
    // cartella estratta a mano con le registrazioni ancora compresse
    static bool isPacked (const juce::File& folder) { return folder.getChildFile (manifestName).existsAsFile(); }
    static bool expandFolder (const juce::File& folder, Progress progress, juce::String& error);
};

// lavoro lungo con finestra di avanzamento e Annulla
class PackJob : public juce::ThreadWithProgressWindow
{
public:
    PackJob (const juce::String& title, std::function<void (ProjectPack::Progress)> w, std::function<void (bool)> d)
        : ThreadWithProgressWindow (title, true, true, 10000, TR ("Annulla")), work (std::move (w)), done (std::move (d)) {}
    void run() override { work ([this] (double p) { setProgress (p); return ! threadShouldExit(); }); }
    void threadComplete (bool cancelled) override
    {
        juce::MessageManager::callAsync ([this, cancelled] { auto d = std::move (done); delete this; d (cancelled); });
    }
private:
    std::function<void (ProjectPack::Progress)> work;
    std::function<void (bool)> done;
};
