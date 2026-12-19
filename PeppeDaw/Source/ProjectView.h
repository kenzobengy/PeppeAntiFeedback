#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include "Style.h"
#include "AudioEngine.h"

// Vista del progetto: barra di trasporto + timeline con le tracce
class ProjectView : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener,
                    private juce::ChangeListener
{
public:
    ProjectView (AudioEngine&, Project&);
    ~ProjectView() override;

    void refreshTracks();
    void deviceChanged();
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<void()> onHome, onAudioSettings;

    // geometria della timeline (coordinate della corsia)
    static constexpr int headerW = 300, rowH = 84, rulerH = 30;
    double pxPerSec = 40.0, scrollSec = 0.0;
    juce::int64 selStart = -1, selEnd = -1;
    int selTrack = 0, selClipTrack = -1, selClip = -1;

    float xFor (juce::int64 sample) const { return (float) ((sample / project.sampleRate - scrollSec) * pxPerSec); }
    juce::int64 sampleFor (float x) const { return (juce::int64) ((x / pxPerSec + scrollSec) * project.sampleRate); }
    juce::AudioThumbnail* thumbFor (const Clip& c);

    AudioEngine& engine;
    Project& project;

private:
    class TrackRow;
    class Ruler;
    class RowsHolder : public juce::Component {};

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }
    void scrollBarMoved (juce::ScrollBar*, double newStart) override;
    void updateScrollBar();
    void updateTransportButtons();
    void deleteSelectedClip();
    void deleteSelectedTrack();
    void addTrack();
    void zoom (double factor);
    double totalSeconds() const;

    juce::TextButton bHome { "Menu" }, bAudio { "Audio" }, bSave { "Salva" };
    juce::Label nameLabel, status;
    juce::TextButton bStart { "|<" }, bPlay { "PLAY" }, bStop { "STOP" }, bRec { "REC" };
    juce::Label timeLabel;
    juce::TextButton bZoomOut { "Zoom -" }, bZoomIn { "Zoom +" }, bAddTrack { "+ Traccia" },
                     bDelTrack { "Elimina traccia" }, bDelClip { "Elimina registrazione" };

    std::unique_ptr<Ruler> ruler;
    juce::Viewport viewport;
    RowsHolder rowsHolder;
    std::vector<std::unique_ptr<TrackRow>> rows;
    juce::ScrollBar hScroll { false };

    juce::AudioThumbnailCache thumbCache { 64 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbs;
    juce::int64 lastPos = -1;
};
