#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <map>
#include <set>
#include "Style.h"
#include "AudioEngine.h"
#include "Mixer.h"
#include "AudioImporter.h"
#if ! PALCO_STUDIO_FREE
 #include "StressTest.h"
#endif
#include "Buttons.h"
#include "Lang.h"

// Vista del progetto: barre di comando + timeline + mixer (quattro modi di vista)
class ProjectView : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener,
                    private juce::ChangeListener, public MixerHost, public juce::KeyListener,
                    public juce::FileDragAndDropTarget
{
public:
    ProjectView (AudioEngine&, Project&);
    ~ProjectView() override;

    void refreshTracks();
    void deviceChanged();
    void midiChanged();
    void showMidiPanel();
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyPressed (const juce::KeyPress& k, juce::Component*) override { return keyPressed (k); }
    void parentHierarchyChanged() override;
    void checkPluginsAfterOpen();

    std::function<void()> onHome, onAudioSettings, onRebuild, onReport, onRemote;

    // telecomando Wi-Fi (RemoteControl.cpp), sempre sul thread dei messaggi
    juce::String remoteState();
    juce::String remoteLevels();
    juce::String remoteCommand (const juce::var& v);
    juce::String remoteParamList (int track, int slot, const juce::StringArray& favourites);
    juce::String remoteParamChanges (int track, int slot, std::vector<float>& last);
    void remoteFlushEngine();
    void remoteFlushUi();
    void setRemoteStatus (bool on, int clients);
    void showStress();
   #if PALCO_STUDIO_FREE
    bool stressRunning() const { return false; }
   #else
    bool stressRunning() const { return stress != nullptr && stress->isRunning(); }
   #endif
    std::function<void (int)> onLanguage;                 // StudioFree: cambio di lingua
    std::function<void (int)> onTheme;                    // cambio di tema: la finestra si ricostruisce, l'audio no
    void takeStateFrom (ProjectView& old);                // zoom, posizione e "annulla" passano alla vista nuova
    bool keepSoundcheck = false;
    void fixRate();
    void applyGraphicsSpeed();
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void (juce::File)> onOpenFile;

    // barra dei menu: riempie le voci di un menu ("File", "Modifica", "Traccia", "Audio", "Vista", "Aiuto")
    void fillMenu (const juce::String& name, juce::PopupMenu& m);
    // voci in comune con il menu iniziale, che non dipendono dal progetto
    static juce::String shortcut (const char* key, bool shift = false);

    // MixerHost
    void modelChanged() override;
    void structureChanged() override { refreshTracks(); }
    void markDirty() override { project.dirty = true; }
    // Salva: per un progetto nuovo chiede nome e cartella; onSaved riceve il nuovo file (se cambia)
    void saveCommand (std::function<void (juce::File)> onSaved);
    void openPluginEditor (int track, int slot) override;
    void closePluginEditors (int track) override;
    void openEqEditor (int track) override;
    void scanPlugins() override;
    void fixPlugins() override;
    void soloClick (int track, bool exclusive) override;
    void trackMenu (int track, juce::Component* target) override;
    void newTrackMenu (juce::Component* target) override;
    bool cleanable (int track) const override { return canClean (track); }
    void cleanClick (int track) override;
    void fold (int track, bool inMixer) override;
    void setTrackOff (int track, bool off);
    // righe della timeline: altezza piena o ridotta
    bool smallRow (int i) const { return project.mode == Mode::Studio && project.tracks[(size_t) i].smallRow; }
    int heightOf (int i) const { return smallRow (i) ? 36 : rowH(); }
    int rowY (int i) const { int y = 0; for (int k = 0; k < i && k < (int) project.tracks.size(); ++k) y += heightOf (k); return y; }
    int rowAt (int y) const
    {
        if (y < 0) return -1;
        int e = 0;
        for (int k = 0; k < (int) project.tracks.size(); ++k) { e += heightOf (k); if (y < e) return k; }
        return (int) project.tracks.size();
    }

    // geometria della timeline (coordinate della corsia)
    static constexpr int headerW = 300, rulerH = 34;
    // Bridge e Studio: riga piu alta, per il fader del riascolto o del volume
    int rowH() const { return project.mode == Mode::Rehearsal ? 84 : 108; }
    double pxPerSec = 40.0, scrollSec = 0.0;
    juce::int64 selStart = -1, selEnd = -1;
    int selTrack = 0;
    std::set<std::pair<int, int>> selClips;   // (traccia, registrazione)

    float xFor (juce::int64 sample) const { return (float) ((sample / project.sampleRate - scrollSec) * pxPerSec); }
    juce::int64 sampleFor (float x) const { return (juce::int64) ((x / pxPerSec + scrollSec) * project.sampleRate); }
    juce::AudioThumbnail* thumbFor (const juce::String& file);
    const std::vector<std::array<juce::int64, 3>>& notesFor (const juce::String& file);   // inizio, durata, nota
    juce::String positionText (juce::int64 sample) const;
    void setViewMode (int m);
    bool isStudio() const { return project.mode == Mode::Studio; }
    juce::Component& rowsComponent() { return rowsHolder; }

    // modifiche (Studio)
    void pushUndo();
    void undo();
    void redo();
    void copySelection (bool cut);
    void paste (juce::int64 at = -1);
    void duplicateSelection();
    void zoomAll();
    void zoomAt (double f, float laneX);
    bool scrolled (const juce::MouseEvent& e, const juce::MouseWheelDetails& w);   // vero = gestito qui
    void scrollTo (double sec);
    void addMarker (juce::int64 at);
    void clipActions (juce::PopupMenu& m, juce::int64 at);
    void clipAction (int id, juce::int64 at);
    bool followPlay = true;                               // la vista insegue la linea del tempo
    void splitAtPlayhead();
    void splitAt (juce::int64 at);
    void deleteSelectedClips();
    void clipsEdited();
    void loopOnClips();                                   // loop sulle clip selezionate
    void selectInRubber (juce::Rectangle<int> r);
    void setTracksColour (int track, bool wholePage, int colour);
    void setRubberBand (juce::Rectangle<int> r);
    // griglia: aggancia il punto se "Blocca griglia" e acceso (Alt tenuto premuto = libero)
    juce::int64 snapped (juce::int64 sample, const juce::ModifierKeys& mods) const;
    void drawGrid (juce::Graphics& g, float laneX, float width, float y1, float y2) const;
    juce::int64 clipFileLength (const Clip& c);      // durata del file della clip (per riallungarla)

    // importazione di file audio (Studio)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override { setRubberBand ({}); }
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void chooseImport (int track, juce::int64 at);
    void showNote (const juce::String& text);

   #if PALCO_STUDIO_FREE
    // editor delle note MIDI e importazione dei .mid
    void openMidiEditor (int track, int clip);
    void newMidiClip (int track, juce::int64 at);
    void chooseMidi (int track, juce::int64 at);
    void importMidi (const juce::File& f, int track, juce::int64 at);
   #endif

    AudioEngine& engine;
    Project& project;

    friend class CleanPanel;
private:
    class TrackRow;
    class Ruler;
    class PluginWindow;
    class MixerWindow;
    class EqWindow;
    class ScanJob;
    class WorkJob;
    class RubberBand;
    class MidiWindow;

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newStart) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }
    void updateScrollBar();
    void updateTransportButtons();
    void deleteSelectedTrack();
    void addTrack (bool midi, bool stereo);
    void addMarker();
    void zoom (double factor);
    double totalSeconds() const;
    void layoutContent (juce::Rectangle<int> area);
    void closePluginWindow (PluginWindow* w);
    void showExport();
    void showAndroidExport();
    void applyTempoFields();
    void toggleRecord();
    void togglePlay();
    void toggleLoop();
    void setShowBars (bool on);
    void openFolder();
    void undoClips (bool again);                     // Ctrl/Cmd+Z: solo le registrazioni, mai plugin, EQ o volumi
    void keepNewClips();                             // le registrazioni appena fatte restano anche annullando modifiche di prima
    void rememberFiles();
    std::set<juce::String> knownFiles;
    void trackPicked (int track, int r);
    bool busy() const { return engine.isRecording() || engine.isCounting(); }
    void loopMenu();
    void setSoundcheck (bool on);
    void applySoundcheck (bool on);
    juce::String remoteTouched();
    void remoteSyncEqWindows();
    bool remoteEngineStale = false, remoteUiStale = false;
    void fillTemplates (juce::PopupMenu& m, const juce::Array<juce::File>& files);
    void templatePicked (int r, const juce::Array<juce::File>& files);
    void saveAs();
   #if ! PALCO_STUDIO_FREE
    void bringMixBack();                                    // mix fatto sul tablet: si apre in una copia del progetto
    void showClipGain();
   #endif
    bool canClean (int track) const;
    void showClean (int track);
    void applyClean (int track, const juce::String& name, const juce::File& wav, juce::int64 start, juce::int64 length);
    void showSoloState();
    void addCleanedTrack (int from, const juce::String& name, const juce::File& wav, juce::int64 start, juce::int64 length);
    int projectBits() const { return project.bits; }
    double projectRate() const { return project.sampleRate; }
    juce::File audioFolder() const { return project.audioFolder(); }
    void askNameAndPlace (const juce::String& title, const juce::File& where, const juce::String& name, std::function<void (juce::File, juce::String)> done);
    void collectAll();
    void packProject (juce::int64 maxBytes);
    void showInfo();
    void switchStudio();
    void clearSolos();
    void noFocusOnButtons (juce::Component& c);

    // riga 1: Salva, trasporto, tempo e metronomo (gli altri comandi sono nella barra dei menu)
    juce::TextButton bSave { TR ("Salva") };
    TwoPartLabel nameLabel { 15.5f, true };
    juce::Label status;
    CpuButton cpuBtn;
    int uiHz = 30;
    int cpuTicks = 0, lastXruns = 0;
    SymbolButton bStart { "M6 5H8.4V19H6Z M19 5V19L9 12Z", false }, bPlay { "M7 4.5L19.5 12L7 19.5Z", false }, bStop { "M6 6H18V18H6Z", false },
                 bRec { "M12 5.5a6.5 6.5 0 1 0 0.01 0Z", false }, bLoop { "M17 2L21 6L17 10 M3 11V9A3 3 0 0 1 6 6H21 M7 22L3 18L7 14 M21 13V15A3 3 0 0 1 18 18H3", true };
    juce::TextButton bLoopMenu { "..." };
    TwoPartLabel timeLabel { 23.0f, false };
    juce::Label lBpm;
    juce::TextEditor bpmEd, sigEd;
    MetroButton metroBtn;
    // riga 2: vista e strumenti della modalita
    juce::TextButton bViews[2];
    LensButton bZoomOut { false }, bZoomIn { true };
    IconButton bZoomAll { "M2 5V19 M22 5V19 M6 12H18 M9 8.5L5.5 12L9 15.5 M15 8.5L18.5 12L15 15.5" }, bMarker { "M6 22V3 M6 4H19L15.5 8.5L19 13H6" };
    juce::TextButton bSplit { TR ("Dividi") }, bUndo { lang::undoWord() }, bRedo { TR ("Ripeti") }, bSoundcheck { "SOUNDCHECK" },
                     bNoSolo { TR ("Togli tutti i Solo") }, bStudio { "Passa a Studio" };
    juce::TextButton bSnap { TR ("Blocca griglia") };
    juce::Label banner;
    int topH = 100;                                  // altezza delle due righe

    juce::Component timelineArea;
    std::unique_ptr<Ruler> ruler;
    juce::Viewport viewport;
    juce::Component rowsHolder;
    std::unique_ptr<RubberBand> rubber;
    std::vector<std::unique_ptr<TrackRow>> rows;
    juce::ScrollBar hScroll { false };

    std::unique_ptr<MixerPanel> mixer;
    juce::StretchableLayoutManager splitLayout;
    std::unique_ptr<juce::StretchableLayoutResizerBar> splitBar;
    std::unique_ptr<MixerWindow> mixerWindow;
    juce::OwnedArray<PluginWindow> pluginWindows;
    juce::OwnedArray<EqWindow> eqWindows;
    void closeEqWindow (EqWindow* w);
    std::unique_ptr<juce::DocumentWindow> midiWindow;
    void placeMidi (const juce::File& f, int track, juce::int64 at, bool fileTempo);
    void keepWindowsOnTop();
    void updateWindowTitles();
    bool wasForeground = false;
   #if ! PALCO_STUDIO_FREE
    std::unique_ptr<StressTest> stress;          // prova di tenuta (Bridge)
   #endif
    std::unique_ptr<juce::DialogWindow> stressWindow;
    std::unique_ptr<juce::DialogWindow> midiMonitor;
    std::unique_ptr<juce::DialogWindow> fixWindow;    // plugin da sistemare (non blocca il programma)
    juce::TextButton bStress { "Prova di tenuta" };
    juce::TextButton bRemote { "Telecomando" };

    struct ImportQueue { std::vector<juce::File> files; int track = -1; juce::int64 at = 0; bool eachNew = false; };
    void importFiles (std::vector<juce::File> files, int track, juce::int64 at);
    void importNext (std::shared_ptr<ImportQueue> q);
    void importAsk (std::shared_ptr<ImportQueue> q, juce::File f, AudioImporter::Info info);
    void importRun (std::shared_ptr<ImportQueue> q, juce::File f, AudioImporter::Info info, AudioImporter::Channels mode, bool makeStereo);
    void importPlace (std::shared_ptr<ImportQueue> q, juce::File f, AudioImporter::Info info, AudioImporter::Channels mode, bool makeStereo, AudioImporter::Result res);
    int addImportTrack (const juce::String& name, bool stereo, float pan);
    std::map<juce::String, juce::int64> fileLengths;
    juce::Label note;
    int noteTicks = 0;

    juce::Label countOverlay;
    juce::AudioThumbnailCache thumbCache { 64 };
    std::map<juce::String, std::unique_ptr<juce::AudioThumbnail>> thumbs;
    std::map<juce::String, std::vector<std::array<juce::int64, 3>>> midiNotes;
    juce::int64 lastPos = -1;
    juce::uint32 lastPluginRead = 0;
    int autosaveTicks = 0;
    juce::Component* keyTarget = nullptr;

    using Snapshot = std::vector<std::vector<Clip>>;
    std::vector<Snapshot> undoStack, redoStack;
    struct ClipCopy { int trackDelta; Clip clip; };
    std::vector<ClipCopy> clipboard;
    std::unique_ptr<juce::FileChooser> chooser;
};
