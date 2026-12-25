#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Look.h"
#include "Updater.h"

class SpectrumView : public juce::Component
{
public:
    void setData (const std::array<float, Engine::specPoints>& s,
                  std::vector<NotchInfo> fixed, std::vector<std::pair<float,float>> dyn);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    float xFor (float f) const;
    float yFor (float db) const;
    std::array<float, Engine::specPoints> spec {};
    std::vector<NotchInfo> fixed;
    std::vector<std::pair<float,float>> dyn;
    juce::Image grid;
};

class LevelMeter : public juce::Component
{
public:
    void setLevel (float db) { if (std::abs (db - level) > 0.5f) { level = db; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    float level = -100.0f;
};

class PafEditor : public juce::AudioProcessorEditor, public juce::MenuBarModel, private juce::Timer
{
public:
    explicit PafEditor (PafProcessor&);
    ~PafEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob
    {
        explicit Knob (bool round) : slider (round) {}
        TickSlider slider;
        juce::Label label;
        std::unique_ptr<SA> att;
    };

    struct ProfileListModel : public juce::ListBoxModel
    {
        juce::StringArray items; juce::String current;
        int getNumRows() override { return items.size(); }
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool sel) override;
    };
    struct NotchListModel : public juce::ListBoxModel
    {
        std::vector<NotchInfo> items;
        std::function<void()> onSelect;
        int getNumRows() override { return (int) items.size(); }
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool sel) override;
        void selectedRowsChanged (int) override { if (onSelect) onSelect(); }
    };

    void timerCallback() override;
    void setupKnob (Knob&, juce::Component& parent, const juce::String& id, const juce::String& text, const juce::String& unit);
    void applyTheme();                // colori delle scritte, dopo il cambio di aspetto
    void switchTheme();
    void showAbout();
    void moreMenu();
    void showPage (int p);
    void refreshProfiles();
    void refreshNotches();
    void askName (const juce::String& title, const juce::String& def, std::function<void (juce::String)> cb);
    void askConfirm (const juce::String& title, const juce::String& msg, std::function<void()> cb);
    void info (const juce::String& msg);
    void reviewLearned();
    juce::String selectedProfile() const;

    // programma aperto da solo: scheda audio, profili e rapporto nella barra dei menu. Dentro un altro programma non c'e
    bool standalone = false;
    std::unique_ptr<juce::MenuBarComponent> menuBar;     // Windows: dentro la finestra (sul Mac sta in alto nello schermo)
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int, int) override {}         // ogni voce ha la sua azione
    void hideOptionsButton();
    int barHeight() const { return menuBar == nullptr ? 0 : lnf.touch ? 36 : 27; }

    PafProcessor& proc;
    juce::SharedResourcePointer<SharedLook> look;          // prima di tutti i comandi
    PafLookAndFeel& lnf { look->lnf };

    // barra superiore
    juce::Label title;
    IconTextButton onBtn, micBtn;
    juce::TextButton moreBtn { "..." };
    Updater updater;
    std::unique_ptr<BA> micAtt;
    std::unique_ptr<BA> onAtt;
    juce::TextButton tabBtns[3];
    juce::Label profileLabel, meterLabel;
    juce::ToggleButton specToggle { "Spettro" };
    std::unique_ptr<BA> specAtt;
    LevelMeter meter;

    CardPage pages[3];
    int currentPage = 0;

    // LIVE
    IconTextButton liveBtn;
    NumberCard nLive, nFixed, nLearned;
    std::unique_ptr<BA> liveAtt;
    juce::TextButton presetBtns[4];
    Knob kSens { true }, kConfirm { true }, kDepth { true }, kNum { true }, kRelease { true };
    juce::ToggleButton learnToggle { "Memorizza gli inneschi durante il live" };
    std::unique_ptr<BA> learnAtt;
    juce::TextButton reviewBtn { "Vedi" };

    // CALIBRAZIONE
    juce::Label manTitle, autoTitle, manStatus, autoStatus, commonTitle;
    Knob kLimit { false }, kTest { false }, kRamp { false }, kCeiling { false };
    juce::TextButton manBtn, autoBtn;
    juce::Label testSigLabel;
    juce::ComboBox testSigBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> testSigAtt;

    // PROFILI
    ProfileListModel profModel;
    juce::ListBox profList { "profili", &profModel };
    NotchListModel notchModel;
    juce::ListBox notchList { "notch", &notchModel };
    juce::TextButton bNew { "Nuovo" }, bLoad { "Carica" }, bSave { "Salva" }, bRename { "Rinomina" },
                     bDelete { "Elimina" }, bImport { "Importa" }, bExport { "Esporta" };
    juce::Label profTitle, notchTitle, depthLabel;
    TickSlider notchDepth { false };
    juce::TextButton bRemoveNotch { "Togli frequenza" };
    juce::TextButton bMixerList { "Elenco inneschi" }, bReport { "Rapporto assistenza" };
    void showMixerList();
    juce::String mixerListText() const;

    SpectrumView spectrum;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String lastProfileShown = "\x01";
    int lastFixedCount = -1;
    int lastPresetShown = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PafEditor)
};
