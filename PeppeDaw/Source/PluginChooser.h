#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"

// Finestra "Scegli plugin": ricerca, preferiti, ultimi usati, categorie, produttori, nascosti.
// Se un plugin c'e sia VST3 sia AU, compare solo il VST3 (progetti uguali su Mac e Windows).
class PluginChooser : public juce::Component, private juce::ListBoxModel
{
public:
    static void show (AudioEngine& engine, bool instrumentsFirst, juce::Component* centre,
                      std::function<void (const juce::PluginDescription&)> onChosen, std::function<void()> onScan);

    PluginChooser (AudioEngine&, bool instrumentsFirst);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (col::panel); }

    std::function<void (const juce::PluginDescription&)> onChosen;
    std::function<void()> onScan;

    static juce::String keyOf (const juce::PluginDescription& d);
    static void addRecent (AudioEngine& engine, const juce::PluginDescription& d);

private:
    struct Entry { juce::PluginDescription desc; juce::String key, category; };

    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    void buildEntries();
    void refilter();
    void choose (int row);
    void entryMenu (int row);
    juce::String categoryOf (const juce::PluginDescription& d) const;
    void saveSettings();

    AudioEngine& engine;
    std::vector<Entry> all, shown;
    juce::StringArray favorites, recents, hidden;
    std::map<juce::String, juce::String> catOverride;
    int view = 2;            // 0 preferiti, 1 ultimi, 2 tutti, 3 categorie, 4 produttori, 5 nascosti
    juce::String group;      // categoria o produttore scelto

    juce::TextEditor search;
    juce::TextButton views[6];
    juce::ListBox groups, list;
    struct GroupModel : public juce::ListBoxModel
    {
        PluginChooser& owner;
        juce::StringArray items;
        explicit GroupModel (PluginChooser& o) : owner (o) {}
        int getNumRows() override { return items.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
        {
            if (sel) g.fillAll (col::accent.withAlpha (0.45f));
            g.setColour (col::text);
            g.setFont (juce::FontOptions (15.0f));
            g.drawText (items[row], 10, 0, w - 14, h, juce::Justification::centredLeft, true);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent&) override { owner.group = items[row]; owner.refilter(); }
    } groupModel { *this };
    juce::TextButton bInsert { "Inserisci" }, bScan { "Cerca plugin installati..." }, bCancel { "Annulla" };
    juce::Label hint;
};
