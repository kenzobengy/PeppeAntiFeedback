#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"
#include "Lang.h"

// Finestra "Scegli plugin": ricerca, preferiti, ultimi usati, categorie, produttori, nascosti.
// Due sezioni come in Ableton: "PalcoDaw" (i nostri) e "Plugin del computer".
// Se un plugin c'e sia VST3 sia AU, compare solo il VST3 (progetti uguali su Mac e Windows).
class PluginChooser : public juce::Component, private juce::ListBoxModel
{
public:
    static void show (AudioEngine& engine, bool instrumentsFirst, juce::Component* centre,
                      std::function<void (const juce::PluginDescription&)> onChosen, std::function<void()> onScan,
                      const juce::String& insteadOf = {});     // plugin mancante: si parte dalla sua categoria

    PluginChooser (AudioEngine&, bool instrumentsFirst, const juce::String& insteadOf = {});
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (col::panel); }

    std::function<void (const juce::PluginDescription&)> onChosen;
    std::function<void()> onScan;

    static juce::String keyOf (const juce::PluginDescription& d);
    static void addRecent (AudioEngine& engine, const juce::PluginDescription& d);

private:
    struct Entry { juce::PluginDescription desc; juce::String key, category; bool ours = false; };     // key vuota = titolo di un gruppo
    static bool isOurs (const juce::PluginDescription& d);
    void setSection (bool ours);
    int firstRow() const;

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
    static bool isAmp (const juce::PluginDescription& d);
    juce::StringArray categories() const;                  // quelle fisse piu quelle create da te
    void newCategory (const juce::String& forKey);
    void groupMenu (const juce::String& name);

    AudioEngine& engine;
    std::vector<Entry> all, shown;
    juce::StringArray favorites, recents, hidden, myCats;
    std::map<juce::String, juce::String> catOverride;
    int view = 2;            // 0 preferiti, 1 ultimi, 2 tutti, 3 categorie, 4 produttori, 5 nascosti
    juce::String group;      // categoria o produttore scelto

    juce::TextEditor search;
    juce::TextButton views[6], bOurs, bTheirs;
    bool ours = true, forMidi = false;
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
            g.drawText (TR (items[row].toRawUTF8()), 10, 0, w - 14, h, juce::Justification::centredLeft, true);
        }
        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            const auto name = items[row];
            owner.group = name;
            owner.refilter();
            if (owner.view == 3 && (e.mods.isPopupMenu() || e.getLengthOfMousePress() > 600)) owner.groupMenu (name);
        }
    } groupModel { *this };
    juce::TextButton bInsert { TR ("Inserisci") }, bScan { TR ("Cerca plugin installati...") }, bCancel { TR ("Annulla") }, bNewCat { TR ("+ Nuova categoria") };
    juce::Label hint;
};
