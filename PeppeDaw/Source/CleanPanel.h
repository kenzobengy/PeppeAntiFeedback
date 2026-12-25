#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <thread>
#include "Lang.h"
#include "Cleaner.h"
#include "AudioEngine.h"
#include "Style.h"

class ProjectView;

// Finestra "Pulisci": chi togliere, quanto, prova prima/dopo e creazione della traccia pulita
class CleanPanel : public juce::Component, private juce::Timer
{
public:
    CleanPanel (ProjectView&, AudioEngine&, Project&, int track);
    ~CleanPanel() override;
    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    Project& project;
    struct Row : juce::Component
    {
        juce::ToggleButton use, dirty;
        void resized() override { auto r = getLocalBounds(); use.setBounds (r.removeFromLeft (juce::jmin (230, r.getWidth() / 3))); dirty.setBounds (r); }
    };
    void run (std::function<void()> work, std::function<void()> done);
    void timerCallback() override;
    void takeTicks();
    void ticksChanged();
    void listen();
    void stopListening();
    void hearNew();
    void create (bool newTrack);
    void scan();                    // ascolta le tracce per capire chi contiene cosa
    bool restore();                 // rimette quello che c'era l'ultima volta
    void remember();                // lo salva nel progetto
    juce::int64 selA = 0, selB = 0;
    juce::ToggleButton only;
    bool known = false;             // la scansione e gia stata fatta
    void setBusy (const juce::String& text);

    juce::Component::SafePointer<ProjectView> view;
    AudioEngine& engine;
    int track;
    juce::String trackName;
    std::shared_ptr<TrackCleaner> cleaner;
    std::shared_ptr<TrackCleaner::Piece> piece;
    juce::OwnedArray<Row> rows;
    juce::Component holder;
    juce::Viewport port;
    juce::Label intro, status, lLess, lMore, lHow;
    juce::Slider knob;
    juce::TextButton bListen, bBefore { TR ("Prima") }, bAfter { TR ("Dopo") }, bCreate { TR ("Crea una traccia nuova") }, bApply { TR ("Pulisci la traccia") }, bAgain { TR ("Rifai l'ascolto") }, bClose { TR ("Chiudi") };
    std::thread worker;
    std::atomic<bool> stopWork { false };
    bool busy = false, listening = false, knownTracks = false;
    juce::int64 trialAt = 0;
};
