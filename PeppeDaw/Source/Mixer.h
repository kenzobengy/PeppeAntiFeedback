#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"

// Funzioni che il mixer chiede alla vista del progetto
struct MixerHost
{
    virtual ~MixerHost() = default;
    virtual void modelChanged() = 0;                       // M/S/R/IN, volumi... cambiati
    virtual void markDirty() = 0;                          // salvataggio automatico a breve
    virtual void openPluginEditor (int track, int slot) = 0;
    virtual void closePluginEditors (int track) = 0;
    virtual void scanPlugins() = 0;
};

class MixerPanel : public juce::Component, private juce::Timer
{
public:
    MixerPanel (AudioEngine&, Project&, MixerHost&);
    ~MixerPanel() override;
    void refresh();            // tracce aggiunte/tolte, uscite cambiate
    void syncFromModel();      // aggiorna pulsanti e fader senza ricostruire
    void paint (juce::Graphics&) override;
    void resized() override;

    static juce::StringArray pairNames (const juce::StringArray& outs);

private:
    class Strip;
    class MasterStrip;
    void timerCallback() override;

    AudioEngine& engine;
    Project& project;
    MixerHost& host;
    juce::Viewport viewport;
    juce::Component holder;
    std::vector<std::unique_ptr<Strip>> strips;
    std::unique_ptr<MasterStrip> master;
};
