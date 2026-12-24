#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Project.h"

// Gestione dei plugin: elenco, ricerca protetta, creazione delle istanze
class PluginHost
{
public:
    // identificatore usato da Peppe Daw per il Peppe AntiFeedback integrato (ora plugin separato)
    static constexpr const char* oldBuiltinId = "builtin:PeppeAntiFeedback";

    PluginHost();
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;

    void loadList();
    void saveList();

    // ricerca protetta: ogni plugin viene esaminato da un processo separato
    int scan (std::function<void (double, juce::String)> progress, std::function<bool()> shouldStop);
    static int runChildScan (const juce::StringArray& args);

    std::unique_ptr<juce::AudioProcessor> create (const juce::String& id, const juce::String& state,
                                                  double sr, int block, juce::String& error);
    static juce::String idFor (const juce::PluginDescription& d);
    static bool describe (const juce::String& id, juce::PluginDescription& d);
    static juce::String formatOf (const juce::String& id);

    // plugin installato con lo stesso nome in un altro formato (es. VST3 al posto di AU)
    // lo stesso plugin, stesso formato, installato qui in un'altra posizione (progetto arrivato dall'altro sistema)
    bool findHere (const juce::PluginDescription& wanted, juce::PluginDescription& out) const;
    bool findOtherFormat (const juce::String& id, juce::PluginDescription& out) const;
    bool findByName (const juce::String& name, juce::PluginDescription& out) const;
    bool isAvailable (const juce::String& id) const;

    // fotografia dei parametri per nome, e il suo ripristino su un altro plugin
    static juce::String snapshotParams (juce::AudioProcessor& p);
    static int applyParams (juce::AudioProcessor& p, const juce::String& snapshot);

    static juce::File dataFolder();
    bool isScanning() const { return busy.load(); }

private:
    std::atomic<bool> busy { false };
};
