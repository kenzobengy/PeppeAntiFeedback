#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"

class PafLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PafLookAndFeel();
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::Font (juce::FontOptions (juce::jmin (18.0f, h * 0.45f), juce::Font::bold)); }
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

class PafEditor : public juce::AudioProcessorEditor, private juce::Timer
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
