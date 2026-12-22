#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "Project.h"
#include "ResourceCheck.h"

// Menu iniziale: nuovo progetto (con controllo risorse), apri, recenti
class StartScreen : public juce::Component, private juce::ListBoxModel
{
public:
    StartScreen();
    void setRecent (const juce::StringArray& files);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (Project)> onCreate;
    std::function<void (juce::File)> onOpen;
    std::function<void()> onAudioSettings, onReport;
    std::function<void (int)> onTheme;
    std::function<juce::StringArray()> getOutputNames;
    std::function<double()> getCardRate;
    std::function<bool()> isDebug;
    std::function<void (bool)> setDebug;
    void fillOutputs();
    void showNewPanelForShots() { showNewPanel (true); }

private:
    int getNumRows() override { return recent.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool sel) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void showNewPanel (bool show);
    void create();

    juce::StringArray recent;
    juce::Label title, subtitle, credit, recentTitle, footer;
    juce::TextButton bNew { "Nuovo progetto" }, bOpen { "Apri progetto..." }, bOpenRecent { "Apri selezionato" },
                     bAudio { "Impostazioni audio" }, bTheme { "Aspetto" }, bInfo { "Informazioni" };
    juce::ListBox recentList { "recenti", this };

    // pannello nuovo progetto
    juce::Component newPanel;
    juce::Label nTitle, lName, lFolder, lMode, modeInfo, lRate, lBits, lTracks, resInfo, folderPath;
    juce::TextEditor nameEd;
    juce::TextButton bFolder { "Scegli cartella..." }, bCreate { "Crea progetto" }, bCancel { "Annulla" },
                     bUseSuggested { "Usa consigliato" };
    juce::ComboBox modeBox, rateBox, bitsBox, outsBox;
    juce::Label lOuts;
    void updateModeInfo();
    juce::Slider tracksSl { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::File parentFolder;
    ResourceSuggestion suggestion;
    std::unique_ptr<juce::FileChooser> chooser;
};
