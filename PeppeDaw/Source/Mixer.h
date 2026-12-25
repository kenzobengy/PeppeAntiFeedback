#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"
#include "TrackLook.h"
#include "Lang.h"

// Funzioni che il mixer chiede alla vista del progetto
struct MixerHost
{
    virtual ~MixerHost() = default;
    virtual void modelChanged() = 0;                       // M/S/R/IN, volumi... cambiati
    virtual void structureChanged() = 0;                   // tracce, pagine, tipi cambiati: ricostruire
    virtual void markDirty() = 0;                          // salvataggio automatico a breve
    virtual void openPluginEditor (int track, int slot) = 0;
    virtual void closePluginEditors (int track) = 0;
    virtual void openEqEditor (int track) = 0;
    virtual void scanPlugins() = 0;
    virtual void fixPlugins() = 0;                         // plugin mancanti o dell'altro sistema
    virtual void soloClick (int track, bool exclusive) = 0;
    virtual void trackMenu (int track, juce::Component* target) = 0;
    virtual void newTrackMenu (juce::Component* target) = 0;
    virtual bool cleanable (int track) const = 0;          // si puo pulire dai rientri
    virtual void cleanClick (int track) = 0;               // accende e spegne la pulizia; la prima volta apre la finestra
    virtual void fold (int track, bool inMixer) = 0;       // vista ridotta
};

// Manopola con regolazione fine (Shift o due dita), doppio clic per tornare al valore di partenza
class FineSlider : public juce::Slider
{
public:
    FineSlider() : Slider (RotaryHorizontalVerticalDrag, TextBoxBelow) {}
    void mouseDown (const juce::MouseEvent& e) override { setFine (e); Slider::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { setFine (e); Slider::mouseDrag (e); }
private:
    void setFine (const juce::MouseEvent& e)
    {
        const bool fine = e.mods.isShiftDown() || juce::Desktop::getInstance().getNumDraggingMouseSources() > 1;
        setMouseDragSensitivity (fine ? 2400 : 250);
    }
};

// Pan: l'arco parte dal centro e va verso il lato scelto
class PanKnob : public FineSlider
{
public:
    static juce::String text (double v)
    {
        const int p = juce::roundToInt (std::abs (v) * 100.0);
        return p == 0 ? juce::String ("C") : (v < 0 ? "L " : "R ") + juce::String (p);
    }
};

// Bilanciamento di una mandata stereo: cursore piccolo col centro segnato (doppio clic = centro)
class BalanceSlider : public juce::Slider
{
public:
    BalanceSlider();
    void paint (juce::Graphics&) override;
    static juce::String text (double v);
};

// Pulsante Solo: clic = si somma agli altri, Ctrl/Cmd-clic o pressione lunga = solo esclusivo
class SoloButton : public juce::TextButton, private juce::Timer
{
public:
    SoloButton() : TextButton ("S") {}
    std::function<void (bool exclusive)> onSolo;
    void mouseDown (const juce::MouseEvent& e) override
    {
        longDone = false;
        if (e.mods.isCommandDown() || e.mods.isCtrlDown()) { longDone = true; if (onSolo) onSolo (true); return; }
        startTimer (650);
        TextButton::mouseDown (e);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        stopTimer();
        if (longDone) { setState (buttonNormal); return; }
        TextButton::mouseUp (e);
    }
    void clicked() override { if (! longDone && onSolo) onSolo (false); }
private:
    void timerCallback() override { stopTimer(); longDone = true; if (onSolo) onSolo (true); }
    bool longDone = false;
};

class MixerPanel : public juce::Component, public juce::DragAndDropContainer, private juce::Timer
{
public:
    void applyGraphicsSpeed();
    MixerPanel (AudioEngine&, Project&, MixerHost&);
    ~MixerPanel() override;
    void refresh();            // tracce aggiunte/tolte, uscite cambiate
    void syncFromModel();      // aggiorna pulsanti e fader senza ricostruire
    void syncOutputs();        // Rehearsal Room: volumi delle uscite, viste per uscita e matrice
    void paint (juce::Graphics&) override;
    void resized() override;

    static juce::StringArray pairNames (const juce::StringArray& outs);
    int numOutputs() const;
    void ensureMatrix (Track& t) const;
    void setSend (int track, int outIndex, float db);
    void setBalance (int track, int outIndex, float bal);
    void setFxSend (int track, int fxId, float db, int pre);   // pre: -1 invariato, 0 POST, 1 PRE
    void addOutput (juce::Component* target);
    void removeOutput (int outIndex);
    void toggleOutputLink (int outIndex);
    void renameOutput (int outIndex);
    void moveOutput (int outIndex, int newFirst);
    bool canJoin (int outIndex) const;
    bool anyMissingOutput() const;
    void copyChainItem (int fromTrack, int fromDisp, int toTrack, int toDisp);
    void choosePlugin (int track, int slot);
    void addEffect();
    void wetOnShared (int track, int slot);  // plugin su un effetto condiviso: Mix al 100%
    void lowerSends (int fxId, float db);
    int stripWidth (int track) const;
    void fillPages (juce::PopupMenu& m);     // voci delle pagine: pulsante "Pagine..." e menu Traccia
    void pagePicked (int r);

    AudioEngine& engine;
    Project& project;
    MixerHost& host;

private:
    class Strip;
    class ChainView;
    class MasterStrip;
    class OutputView;
    class MatrixView;
    class OutputStrip;
    void timerCallback() override;
    void buildPageTabs();
    void pagesMenu();
    void renamePage (int page);
    void deletePage (int page);
    void makeBridgePages();
    void moveTracksDialog();
    bool hasPages() const { return project.mode == Mode::Rehearsal || project.mode == Mode::Bridge; }
    void updatePageClips();
    std::vector<int> visibleTracks() const;

    juce::Viewport viewport;
    juce::Component holder;
    std::vector<std::unique_ptr<Strip>> strips;
    std::unique_ptr<MasterStrip> master;
    juce::Viewport outViewport;
    juce::Component outHolder;
    std::vector<std::unique_ptr<OutputStrip>> outStrips;
    std::unique_ptr<OutputView> outputView;
    std::unique_ptr<MatrixView> matrixView;
    // Rehearsal Room: pagine e viste
    juce::OwnedArray<juce::TextButton> pageTabs;
    std::vector<int> tabPages;             // pagina di ogni linguetta (-1 = Tutte)
    std::vector<bool> tabClips;            // una traccia di quella pagina e in clip
    int chainRows() const;
    void checkChainRows();
    int shownChainRows = 0;
    juce::TextButton bPages { "Pagine..." }, bViewTracks { "Tracce" }, bViewOut { "Per uscita" }, bViewMatrix { "Matrice" },
                     bAddOut { "+ Uscita" }, bAddFx { TR ("+ Effetto condiviso") }, bAddTrack { TR ("+ Traccia") };
};
