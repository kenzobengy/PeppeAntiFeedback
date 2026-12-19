#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include "Style.h"
#include "AudioEngine.h"
#include "Mixer.h"

// Vista del progetto: barre di comando + timeline + mixer (tre modi di vista)
class ProjectView : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener,
                    private juce::ChangeListener, public MixerHost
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

    // MixerHost
    void modelChanged() override;
    void markDirty() override { dirty = true; }
    void openPluginEditor (int track, int slot) override;
    void closePluginEditors (int track) override;
    void scanPlugins() override;

    // geometria della timeline (coordinate della corsia)
    static constexpr int headerW = 300, rowH = 84, rulerH = 34;
    double pxPerSec = 40.0, scrollSec = 0.0;
    juce::int64 selStart = -1, selEnd = -1;
    int selTrack = 0, selClipTrack = -1, selClip = -1;

    float xFor (juce::int64 sample) const { return (float) ((sample / project.sampleRate - scrollSec) * pxPerSec); }
    juce::int64 sampleFor (float x) const { return (juce::int64) ((x / pxPerSec + scrollSec) * project.sampleRate); }
    juce::AudioThumbnail* thumbFor (const Clip& c);
    juce::String positionText (juce::int64 sample) const;
    void setViewMode (int m);

    AudioEngine& engine;
    Project& project;

private:
    class TrackRow;
    class Ruler;
    class PluginWindow;
    class MixerWindow;
    class ScanJob;

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newStart) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }
    void updateScrollBar();
    void updateTransportButtons();
    void deleteSelectedClip();
    void deleteSelectedTrack();
    void addTrack();
    void addMarker();
    void zoom (double factor);
    double totalSeconds() const;
    void layoutContent (juce::Rectangle<int> area);
    void closePluginWindow (PluginWindow* w);
    void showExport();
    void applyTempoFields();

    // riga 1
    juce::TextButton bHome { "Menu" }, bSave { "Salva" }, bAudio { "Audio" }, bPlugins { "Plugin" }, bExport { "Esporta" };
    juce::Label nameLabel, status;
    // riga 2: trasporto e tempo
    juce::TextButton bStart { "|<" }, bPlay { "PLAY" }, bStop { "STOP" }, bRec { "REC" };
    juce::Label timeLabel, lBpm, lSig;
    juce::TextEditor bpmEd, sigEd;
    juce::TextButton bClick { "Metronomo" }, bClickRec { "Click in REC" }, bBars { "Battute" };
    juce::ComboBox countBox;
    // riga 3: viste e modifica
    juce::TextButton bViews[4];
    juce::TextButton bZoomOut { "Zoom -" }, bZoomIn { "Zoom +" }, bAddTrack { "+ Traccia" },
                     bDelTrack { "Elimina traccia" }, bDelClip { "Elimina registrazione" }, bAddMarker { "+ Marker" };

    juce::Component timelineArea;
    std::unique_ptr<Ruler> ruler;
    juce::Viewport viewport;
    juce::Component rowsHolder;
    std::vector<std::unique_ptr<TrackRow>> rows;
    juce::ScrollBar hScroll { false };

    std::unique_ptr<MixerPanel> mixer;
    juce::StretchableLayoutManager splitLayout;
    std::unique_ptr<juce::StretchableLayoutResizerBar> splitBar;
    std::unique_ptr<MixerWindow> mixerWindow;
    juce::OwnedArray<PluginWindow> pluginWindows;

    juce::Label countOverlay;
    juce::AudioThumbnailCache thumbCache { 64 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbs;
    juce::int64 lastPos = -1;
    bool dirty = false;
    int autosaveTicks = 0;
};
