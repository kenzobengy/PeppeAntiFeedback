#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Project.h"

// Gestione dei plugin: elenco, ricerca protetta, creazione delle istanze
class PluginHost
{
public:
    static constexpr const char* builtinId = "builtin:PeppeAntiFeedback";

    PluginHost();
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;

    void loadList();
    void saveList();

    // ricerca protetta: ogni plugin viene esaminato da un processo separato
    // progress(0..1, testo); ritorna il numero di plugin nuovi trovati
    int scan (std::function<void (double, juce::String)> progress, std::function<bool()> shouldStop);

    // modalita figlio: esamina un solo file e scrive il risultato (chiamata da Main con --peppedaw-scan)
    static int runChildScan (const juce::StringArray& args);

    std::unique_ptr<juce::AudioProcessor> create (const PluginSlot& slot, double sr, int block, juce::String& error);
    static juce::String idFor (const juce::PluginDescription& d);

private:
    juce::File dataFolder() const;
};
