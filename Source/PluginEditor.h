#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class PafLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PafLookAndFeel();
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::Font (juce::FontOptions (juce::jmin (18.0f, h * 0.45f), juce::Font::bold)); }
    // barra dei menu (solo programma aperto da solo)
    bool touch = false;
    juce::Font getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) override { return juce::Font (juce::FontOptions (touch ? 18.0f : 15.5f)); }
    int getMenuBarItemWidth (juce::MenuBarComponent& b, int i, const juce::String& t) override
    { return juce::GlyphArrangement::getStringWidthInt (getMenuBarFont (b, i, t), t) + (touch ? 36 : 24); }
    void drawMenuBarBackground (juce::Graphics& g, int w, int h, bool, juce::MenuBarComponent&) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight, int& idealWidth, int& idealHeight) override
    {
        LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator, standardMenuItemHeight, idealWidth, idealHeight);
        if (touch && ! isSeparator) idealHeight = juce::jmax (idealHeight, 38);
    }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
};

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
        juce::Slider slider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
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
    void setupKnob (Knob&, juce::Component& parent, const juce::String& id, const juce::String& text);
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
    PafLookAndFeel lnf;

    // barra superiore
    juce::Label title, credit;
    juce::TextButton onBtn { "ON" };
    juce::TextButton micBtn { "MIC" };
    std::unique_ptr<BA> micAtt;
    std::unique_ptr<BA> onAtt;
    juce::TextButton tabBtns[3];
    juce::Label profileLabel;
    juce::ToggleButton specToggle { "Spettro" };
    std::unique_ptr<BA> specAtt;
    LevelMeter meter;

    juce::Component pages[3];
    int currentPage = 0;

    // LIVE
    juce::TextButton liveBtn;
    std::unique_ptr<BA> liveAtt;
    juce::Label liveModeInfo;
    juce::TextButton presetBtns[4];
    Knob kSens, kConfirm, kDepth, kNum, kRelease;
    juce::ToggleButton learnToggle { "Memorizza gli inneschi durante il live (crea o migliora il profilo)" };
    std::unique_ptr<BA> learnAtt;
    juce::Label liveInfo, learnedInfo;
    juce::TextButton reviewBtn { "Inneschi memorizzati" };

    // CALIBRAZIONE
    juce::Label manTitle, autoTitle, manStatus, autoStatus, commonTitle;
    Knob kLimit, kTest, kRamp, kCeiling;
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
    juce::Label profTitle, notchTitle;
    juce::Slider notchDepth { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::TextButton bRemoveNotch { "Elimina frequenza" };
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
