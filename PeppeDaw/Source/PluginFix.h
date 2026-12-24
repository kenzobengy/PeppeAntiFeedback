#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"
#include "Lang.h"

// Plugin mancanti o dell'altro sistema (es. AU del Mac aperto su Windows):
// prova reversibile di un'altra versione, poi decide l'utente. La finestra non blocca il programma:
// durante la prova si puo premere PLAY, aprire i plugin e ascoltare
class PluginFixPanel : public juce::Component
{
public:
    PluginFixPanel (AudioEngine&, Project&, std::function<void()> onChange,
                    std::function<void (int track, int slot)> openEditor, std::function<void (int track)> closeEditors);
    std::function<void()> onClose;
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (col::panel); }
    bool isEmpty() const { return items.empty(); }

    // ci sono plugin non caricati (esclusi quelli lasciati disattivati apposta)?
    static bool anyProblem (AudioEngine&, const Project&, bool includeDisabled);

private:
    struct Item
    {
        int track, slot;
        juce::String origId, trackName;   // per ritrovarlo se intanto le tracce si spostano
        juce::PluginDescription other;   // stessa versione in un altro formato, se c'e
        bool hasOther = false;
        juce::PluginDescription chosen;   // scelto a mano
        bool hasChosen = false;
        PluginVariant backupAlt;
        bool backupDisabled = false;
        bool tried = false;
        juce::String result;
        std::unique_ptr<juce::Label> label, resultLabel;
        std::unique_ptr<juce::ComboBox> action, decision;
        std::unique_ptr<juce::TextButton> open;
    };
    PluginSlot* locate (Item&);
    void tryAll();
    void confirm();
    void close();

    AudioEngine& engine;
    Project& project;
    std::function<void()> notify;
    std::function<void (int, int)> openEditor;
    std::function<void (int)> closeEditors;
    std::vector<std::unique_ptr<Item>> items;
    juce::Label title, warning;
    juce::Viewport viewport;
    juce::Component holder;
    juce::TextButton bTry { TR ("Prova") }, bConfirm { TR ("Conferma") }, bClose { TR ("Chiudi") };
    bool stage2 = false;
};
