#include "ProjectView.h"
#include "Exporter.h"

using namespace juce;

static String fmtTime (double secs)
{
    const int m = (int) (secs / 60.0);
    const double s = secs - m * 60.0;
    return String (m).paddedLeft ('0', 2) + ":" + String (s, 3).paddedLeft ('0', 6);
}

String ProjectView::positionText (int64 sample) const
{
    if (! project.showBars) return fmtTime (sample / project.sampleRate);
    const double beats = sample / project.samplesPerBeat();
    const int bar = (int) std::floor (beats / project.sigNum);
    const int beat = (int) std::floor (beats - bar * project.sigNum);
    return String (bar + 1) + "." + String (beat + 1);
}

//==============================================================================
class ProjectView::Ruler : public Component
{
public:
    explicit Ruler (ProjectView& v) : view (v) {}

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        const float laneX = (float) headerW;
        g.setColour (col::dim);
        g.setFont (FontOptions (12.0f));
        g.drawText (view.project.showBars ? "Battute" : "Tempo", 8, 0, headerW - 16, getHeight(), Justification::centredLeft);

        g.reduceClipRegion (headerW, 0, getWidth() - headerW, getHeight());
        if (view.project.showBars)
        {
            const double barSec = view.project.samplesPerBeat() * view.project.sigNum / view.project.sampleRate;
            int every = 1;
            while (barSec * every * view.pxPerSec < 60.0) every *= 2;
            const int firstBar = (int) std::floor (view.scrollSec / barSec);
            for (int b = firstBar - firstBar % every; ; b += every)
            {
                const float x = laneX + (float) ((b * barSec - view.scrollSec) * view.pxPerSec);
                if (x > (float) getWidth()) break;
                g.setColour (col::dim.withAlpha (0.7f));
                g.drawVerticalLine ((int) x, (float) getHeight() - 12.0f, (float) getHeight());
                g.drawText (String (b + 1), (int) x + 3, getHeight() - 16, 60, 14, Justification::centredLeft);
            }
        }
        else
        {
            double step = 1.0;
            for (double s : { 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 })
                if (s * view.pxPerSec >= 70.0) { step = s; break; }
            const double first = std::floor (view.scrollSec / step) * step;
            for (double t = first; ; t += step)
            {
                const float x = laneX + (float) ((t - view.scrollSec) * view.pxPerSec);
                if (x > (float) getWidth()) break;
                g.setColour (col::dim.withAlpha (0.6f));
                g.drawVerticalLine ((int) x, (float) getHeight() - 10.0f, (float) getHeight());
                g.drawText (fmtTime (t).dropLastCharacters (4), (int) x + 3, getHeight() - 16, 80, 14, Justification::centredLeft);
            }
        }
        if (view.selStart >= 0 && view.selEnd > view.selStart)
        {
            const float a = laneX + view.xFor (view.selStart), b = laneX + view.xFor (view.selEnd);
            g.setColour (col::accent.withAlpha (0.35f));
            g.fillRect (a, 0.0f, b - a, (float) getHeight());
        }
        g.setFont (FontOptions (12.0f, Font::bold));
        for (auto& m : view.project.markers)
        {
            const float x = laneX + view.xFor (m.pos);
            g.setColour (col::orange);
            g.fillRect (x - 1.0f, 0.0f, 2.0f, (float) getHeight());
            Path flag;
            flag.addTriangle (x, 0.0f, x + 10.0f, 0.0f, x, 10.0f);
            g.fillPath (flag);
            g.drawText (m.name, (int) x + 4, 1, 140, 14, Justification::centredLeft);
        }
        const float px = laneX + view.xFor (view.engine.getPosition());
        g.setColour (Colours::white);
        g.fillRect (px - 1.0f, 0.0f, 2.0f, (float) getHeight());
    }

    int markerAt (int x) const
    {
        for (int i = 0; i < (int) view.project.markers.size(); ++i)
            if (std::abs ((float) headerW + view.xFor (view.project.markers[(size_t) i].pos) - (float) x) < 7.0f) return i;
        return -1;
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (e.x < headerW) return;
        const int mk = markerAt (e.x);
        if (e.mods.isPopupMenu() && mk >= 0)
        {
            PopupMenu m;
            m.addItem (1, "Rinomina marker");
            m.addItem (2, "Elimina marker");
            m.showMenuAsync (PopupMenu::Options(), [this, mk] (int r) {
                if (mk >= (int) view.project.markers.size()) return;
                if (r == 1) rename (mk);
                if (r == 2) { view.project.markers.erase (view.project.markers.begin() + mk); view.markDirty(); view.repaint(); }
            });
            return;
        }
        downSample = mk >= 0 ? view.project.markers[(size_t) mk].pos : view.sampleFor ((float) (e.x - headerW));
        view.engine.setPosition (downSample);
        view.selStart = view.selEnd = -1;
        view.repaint();
    }
    void mouseDoubleClick (const MouseEvent& e) override
    {
        const int mk = markerAt (e.x);
        if (mk >= 0) rename (mk);
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.mouseDownPosition.x < headerW || e.mods.isPopupMenu()) return;
        const auto s = view.sampleFor ((float) jmax (0, e.x - headerW));
        view.selStart = jmax ((int64) 0, jmin (downSample, s));
        view.selEnd = jmax (downSample, s);
        view.repaint();
    }

    void rename (int mk)
    {
        auto* aw = new AlertWindow ("Marker", "Nome del marker:", MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", view.project.markers[(size_t) mk].name);
        aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, mk] (int r) {
            auto t = aw->getTextEditorContents ("n").trim();
            if (r == 1 && t.isNotEmpty() && mk < (int) view.project.markers.size())
            { view.project.markers[(size_t) mk].name = t; view.markDirty(); view.repaint(); }
        }), true);
    }

private:
    ProjectView& view;
    int64 downSample = 0;
};

//==============================================================================
class ProjectView::TrackRow : public Component
{
public:
    TrackRow (ProjectView& v, int idx) : view (v), index (idx)
    {
        name.setFont (FontOptions (16.0f, Font::bold));
        name.setText (track().name, false);
        name.onReturnKey = name.onFocusLost = [this] {
            auto t = name.getText().trim();
            if (t.isNotEmpty() && t != track().name) { track().name = t; view.markDirty(); view.modelChanged(); }
        };
        addAndMakeVisible (name);

        auto setupBtn = [this] (TextButton& b, Colour c, std::function<void (bool)> f) {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonOnColourId, c);
            b.onClick = [this, &b, f] { f (b.getToggleState()); view.engine.updateTrackFlags(); view.markDirty(); view.modelChanged(); };
            addAndMakeVisible (b);
        };
        setupBtn (arm, col::red, [this] (bool b) { track().arm = b; });
        setupBtn (mute, col::orange.darker (0.2f), [this] (bool b) { track().mute = b; });
        setupBtn (solo, Colour (0xffe8d44d).darker (0.2f), [this] (bool b) { track().solo = b; });
        setupBtn (mon, col::green.darker (0.2f), [this] (bool b) { track().monitor = b; });
        arm.setTooltip ("Arma la traccia per la registrazione");
        mon.setTooltip ("Ascolto dell'ingresso attraverso la Daw (passa dai plugin)");

        input.onChange = [this] {
            track().input = input.getSelectedId() - 2;
            view.engine.updateTrackFlags();
            view.markDirty();
            view.modelChanged();
        };
        addAndMakeVisible (input);
        refreshInputs();
        sync();
    }

    Track& track() { return view.project.tracks[(size_t) index]; }

    void refreshInputs()
    {
        input.clear (dontSendNotification);
        input.addItem ("Ingresso: nessuno", 1);
        auto names = view.engine.getInputNames();
        for (int i = 0; i < names.size(); ++i) input.addItem ("In " + String (i + 1) + ": " + names[i], i + 2);
        const int sel = track().input;
        input.setSelectedId (sel >= 0 && sel < names.size() ? sel + 2 : 1, dontSendNotification);
    }

    void sync()
    {
        auto& t = track();
        if (! name.hasKeyboardFocus (true)) name.setText (t.name, false);
        arm.setToggleState (t.arm, dontSendNotification);
        mute.setToggleState (t.mute, dontSendNotification);
        solo.setToggleState (t.solo, dontSendNotification);
        mon.setToggleState (t.monitor, dontSendNotification);
        const int n = view.engine.getInputNames().size();
        input.setSelectedId (t.input >= 0 && t.input < n ? t.input + 2 : 1, dontSendNotification);
    }

    void setLevel (float l) { if (std::abs (l - level) > 0.01f) { level = l; repaint (0, 0, headerW, getHeight()); } }

    void resized() override
    {
        auto h = getLocalBounds().removeFromLeft (headerW).reduced (8, 6);
        auto top = h.removeFromTop (34);
        solo.setBounds (top.removeFromRight (34));
        top.removeFromRight (3);
        mute.setBounds (top.removeFromRight (34));
        top.removeFromRight (3);
        arm.setBounds (top.removeFromRight (34));
        top.removeFromRight (6);
        name.setBounds (top);
        h.removeFromTop (6);
        auto bottom = h.removeFromTop (30);
        meterArea = bottom.removeFromRight (60).reduced (0, 8);
        bottom.removeFromRight (4);
        mon.setBounds (bottom.removeFromRight (40));
        bottom.removeFromRight (4);
        input.setBounds (bottom);
    }

    void paint (Graphics& g) override
    {
        const bool selected = view.selTrack == index;
        g.setColour (selected ? col::panel.brighter (0.12f) : col::panel);
        g.fillRect (0, 0, headerW, getHeight());
        g.setColour (Colours::black.withAlpha (0.4f));
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

        g.setColour (col::bg);
        g.fillRect (meterArea);
        const float db = Decibels::gainToDecibels (level, -60.0f);
        const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (db > -3.0f ? col::red : db > -12.0f ? col::orange : col::green);
        g.fillRect (meterArea.withWidth ((int) (meterArea.getWidth() * frac)));

        auto lane = getLocalBounds().withTrimmedLeft (headerW);
        g.setColour (col::lane);
        g.fillRect (lane);
        g.reduceClipRegion (lane);
        const float lx = (float) headerW;

        if (view.project.showBars)
        {
            const double barSec = view.project.samplesPerBeat() * view.project.sigNum / view.project.sampleRate;
            if (barSec * view.pxPerSec > 12.0)
            {
                const int firstBar = (int) std::floor (view.scrollSec / barSec);
                g.setColour (Colours::white.withAlpha (0.05f));
                for (int b = firstBar; ; ++b)
                {
                    const float x = lx + (float) ((b * barSec - view.scrollSec) * view.pxPerSec);
                    if (x > (float) getWidth()) break;
                    g.drawVerticalLine ((int) x, 0.0f, (float) getHeight());
                }
            }
        }

        auto& clips = track().clips;
        for (int i = 0; i < (int) clips.size(); ++i)
        {
            auto& c = clips[(size_t) i];
            const float x1 = lx + view.xFor (c.start), x2 = lx + view.xFor (c.start + c.length);
            if (x2 < lx || x1 > (float) getWidth()) continue;
            Rectangle<float> r (x1, 4.0f, jmax (2.0f, x2 - x1), (float) getHeight() - 9.0f);
            g.setColour (col::accent.withAlpha (0.25f));
            g.fillRoundedRectangle (r, 4.0f);
            if (auto* th = view.thumbFor (c))
            {
                g.setColour (col::accent);
                th->drawChannel (g, r.toNearestInt().reduced (2, 6), 0.0, c.length / view.project.sampleRate, 0, 1.0f);
            }
            const bool sel = view.selClipTrack == index && view.selClip == i;
            g.setColour (sel ? col::orange : col::accent.withAlpha (0.7f));
            g.drawRoundedRectangle (r, 4.0f, sel ? 2.5f : 1.0f);
        }

        if (view.engine.isRecording() && track().arm && track().input >= 0)
        {
            const float x1 = lx + view.xFor (view.engine.getRecordStart()), x2 = lx + view.xFor (view.engine.getPosition());
            g.setColour (col::red.withAlpha (0.35f));
            g.fillRoundedRectangle (Rectangle<float> (x1, 4.0f, jmax (2.0f, x2 - x1), (float) getHeight() - 9.0f), 4.0f);
        }
        if (view.selStart >= 0 && view.selEnd > view.selStart)
        {
            const float a = lx + view.xFor (view.selStart), b = lx + view.xFor (view.selEnd);
            g.setColour (col::accent.withAlpha (0.12f));
            g.fillRect (a, 0.0f, b - a, (float) getHeight());
        }
        g.setColour (col::orange.withAlpha (0.5f));
        for (auto& m : view.project.markers) g.fillRect (lx + view.xFor (m.pos), 0.0f, 1.0f, (float) getHeight());
        const float px = lx + view.xFor (view.engine.getPosition());
        g.setColour (Colours::white.withAlpha (0.85f));
        g.fillRect (px - 1.0f, 0.0f, 2.0f, (float) getHeight());
    }

    void mouseDown (const MouseEvent& e) override
    {
        view.selTrack = index;
        view.selClipTrack = view.selClip = -1;
        if (e.x >= headerW)
        {
            const auto s = view.sampleFor ((float) (e.x - headerW));
            auto& clips = track().clips;
            for (int i = (int) clips.size() - 1; i >= 0; --i)
                if (s >= clips[(size_t) i].start && s < clips[(size_t) i].start + clips[(size_t) i].length)
                { view.selClipTrack = index; view.selClip = i; break; }
        }
        view.repaint();
    }

    ComboBox input;
    TextButton arm { "R" }, mute { "M" }, solo { "S" }, mon { "IN" };

private:
    ProjectView& view;
    int index;
    TextEditor name;
    Rectangle<int> meterArea;
    float level = 0.0f;
};

//==============================================================================
class ProjectView::PluginWindow : public DocumentWindow
{
public:
    PluginWindow (ProjectView& o, AudioProcessor& p, int t, int s, const String& title)
        : DocumentWindow (title, col::panel, DocumentWindow::closeButton), owner (o), proc (&p), track (t), slot (s)
    {
        setUsingNativeTitleBar (true);
        AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
        if (ed == nullptr) ed = new GenericAudioProcessorEditor (p);
        setContentOwned (ed, true);
        setResizable (ed->isResizable(), false);
        setTopLeftPosition (owner.getScreenX() + 80 + 30 * slot, owner.getScreenY() + 120 + 30 * slot);
        setVisible (true);
    }
    ~PluginWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { owner.closePluginWindow (this); }

    ProjectView& owner;
    AudioProcessor* proc;
    int track, slot;
};

class ProjectView::MixerWindow : public DocumentWindow
{
public:
    MixerWindow (ProjectView& o, Component& content) : DocumentWindow ("Peppe Daw - Mixer", col::bg, DocumentWindow::allButtons), owner (o)
    {
        setUsingNativeTitleBar (true);
        setContentNonOwned (&content, false);
        setResizable (true, false);
        auto saved = owner.engine.settings().getValue ("finestraMixer");
        if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
            centreWithSize (1100, 700);
        setVisible (true);
    }
    ~MixerWindow() override
    {
        owner.engine.settings().setValue ("finestraMixer", getWindowStateAsString());
        clearContentComponent();
    }
    void closeButtonPressed() override
    {
        auto sp = Component::SafePointer<ProjectView> (&owner);
        MessageManager::callAsync ([sp] { if (sp != nullptr) sp->setViewMode (0); });
    }
    ProjectView& owner;
};

class ProjectView::ScanJob : public ThreadWithProgressWindow
{
public:
    explicit ScanJob (ProjectView& v) : ThreadWithProgressWindow ("Ricerca dei plugin installati...", true, true), view (v) {}
    void run() override
    {
        found = view.engine.plugins.scan ([this] (double p, String s) { setProgress (p); setStatusMessage (s); },
                                          [this] { return threadShouldExit(); });
    }
    void threadComplete (bool) override
    {
        const int total = view.engine.plugins.known.getNumTypes();
        const int bad = view.engine.plugins.known.getBlacklistedFiles().size();
        String msg;
        msg << "Plugin disponibili: " << total << "   (nuovi: " << found << ")";
        if (bad > 0) msg << String::fromUTF8 ("\nPlugin esclusi perch\xc3\xa9 si bloccavano: ") << bad;
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Plugin", msg);
        MessageManager::callAsync ([this] { delete this; });
    }
    ProjectView& view;
    int found = 0;
};

//==============================================================================
ProjectView::ProjectView (AudioEngine& e, Project& p) : engine (e), project (p)
{
    setWantsKeyboardFocus (true);
    nameLabel.setFont (FontOptions (20.0f, Font::bold));
    status.setFont (FontOptions (14.0f));
    status.setJustificationType (Justification::centredRight);
    timeLabel.setFont (FontOptions (Font::getDefaultMonospacedFontName(), 22.0f, Font::bold));
    timeLabel.setJustificationType (Justification::centred);
    timeLabel.setColour (Label::backgroundColourId, col::bg);

    lBpm.setText ("BPM", dontSendNotification);
    lSig.setText ("Tempo", dontSendNotification);
    for (auto* l : { &lBpm, &lSig }) { l->setFont (FontOptions (14.0f)); l->setJustificationType (Justification::centredRight); }
    bpmEd.setInputRestrictions (6, "0123456789.,");
    sigEd.setInputRestrictions (5, "0123456789/");
    for (auto* ed : { &bpmEd, &sigEd })
    {
        ed->setFont (FontOptions (18.0f, Font::bold));
        ed->setJustification (Justification::centred);
        ed->onReturnKey = ed->onFocusLost = [this] { applyTempoFields(); };
    }

    countBox.addItem ("Conteggio: nessuno", 1);
    countBox.addItem ("Conta 2", 2);
    countBox.addItem ("Conta 4", 4);
    countBox.addItem ("Conta 6", 6);
    countBox.addItem ("Conta 8", 8);
    countBox.addItem ("Conta 1 battuta", 101);
    countBox.addItem ("Conta 2 battute", 102);
    countBox.setSelectedId (project.countIn == 0 ? 1 : project.countIn, dontSendNotification);
    countBox.onChange = [this] { project.countIn = countBox.getSelectedId() == 1 ? 0 : countBox.getSelectedId(); markDirty(); };

    for (auto* b : { &bClick, &bClickRec, &bBars })
    {
        b->setClickingTogglesState (true);
        b->setColour (TextButton::buttonOnColourId, col::accent);
    }
    bClick.setToggleState (project.metroPlay, dontSendNotification);
    bClickRec.setToggleState (project.metroRec, dontSendNotification);
    bBars.setToggleState (project.showBars, dontSendNotification);
    bClick.setTooltip ("Metronomo durante la riproduzione");
    bClickRec.setTooltip ("Metronomo durante la registrazione (spegnilo se registri senza click)");
    bClick.onClick = [this] { project.metroPlay = bClick.getToggleState(); markDirty(); };
    bClickRec.onClick = [this] { project.metroRec = bClickRec.getToggleState(); markDirty(); };
    bBars.onClick = [this] { project.showBars = bBars.getToggleState(); markDirty(); repaint(); };

    const char* viewNames[4] = { "TIMELINE", "MIXER", "AFFIANCATE", "MIXER SEPARATO" };
    for (int i = 0; i < 4; ++i)
    {
        bViews[i].setButtonText (viewNames[i]);
        bViews[i].setRadioGroupId (500);
        bViews[i].setClickingTogglesState (true);
        bViews[i].onClick = [this, i] { if (bViews[i].getToggleState()) setViewMode (i); };
    }

    for (auto* c : { (Component*) &bHome, (Component*) &bSave, (Component*) &bAudio, (Component*) &bPlugins, (Component*) &bExport,
                     (Component*) &nameLabel, (Component*) &status, (Component*) &bStart, (Component*) &bPlay, (Component*) &bStop,
                     (Component*) &bRec, (Component*) &timeLabel, (Component*) &lBpm, (Component*) &bpmEd, (Component*) &lSig,
                     (Component*) &sigEd, (Component*) &bClick, (Component*) &bClickRec, (Component*) &countBox, (Component*) &bBars,
                     (Component*) &bViews[0], (Component*) &bViews[1], (Component*) &bViews[2], (Component*) &bViews[3],
                     (Component*) &bZoomOut, (Component*) &bZoomIn, (Component*) &bAddTrack, (Component*) &bDelTrack,
                     (Component*) &bDelClip, (Component*) &bAddMarker })
        addAndMakeVisible (c);

    bPlay.setColour (TextButton::buttonOnColourId, col::green.darker (0.2f));
    bRec.setColour (TextButton::buttonOnColourId, col::red);

    bHome.onClick = [this] { engine.stop(); engine.saveProject(); if (onHome) onHome(); };
    bAudio.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    bSave.onClick = [this] { engine.saveProject(); dirty = false; status.setText ("Progetto salvato.", dontSendNotification); };
    bPlugins.onClick = [this] { scanPlugins(); };
    bExport.onClick = [this] { showExport(); };
    bStart.onClick = [this] { if (! engine.isPlaying()) { engine.setPosition (0); scrollSec = 0; updateScrollBar(); repaint(); } };
    bPlay.onClick = [this] { if (! engine.play()) deviceChanged(); updateTransportButtons(); };
    bStop.onClick = [this] {
        const bool wasRec = engine.isRecording() || engine.isCounting();
        engine.stop();
        if (wasRec) refreshTracks();
        updateTransportButtons();
    };
    bRec.onClick = [this] {
        if (engine.isRecording() || engine.isCounting()) return;
        if (! engine.record())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Peppe Daw",
                String::fromUTF8 ("Nessuna traccia pronta: arma almeno una traccia (R rossa) con un ingresso scelto, "
                                  "e controlla che la frequenza della scheda sia uguale a quella del progetto."));
        updateTransportButtons();
    };
    bZoomIn.onClick = [this] { zoom (1.5); };
    bZoomOut.onClick = [this] { zoom (1.0 / 1.5); };
    bAddTrack.onClick = [this] { addTrack(); };
    bDelTrack.onClick = [this] { deleteSelectedTrack(); };
    bDelClip.onClick = [this] { deleteSelectedClip(); };
    bAddMarker.onClick = [this] { addMarker(); };

    addAndMakeVisible (timelineArea);
    ruler = std::make_unique<Ruler> (*this);
    timelineArea.addAndMakeVisible (*ruler);
    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    timelineArea.addAndMakeVisible (viewport);
    hScroll.addListener (this);
    hScroll.setAutoHide (false);
    timelineArea.addAndMakeVisible (hScroll);

    mixer = std::make_unique<MixerPanel> (engine, project, *this);
    addChildComponent (*mixer);
    splitBar = std::make_unique<StretchableLayoutResizerBar> (&splitLayout, 1, true);
    addChildComponent (*splitBar);

    countOverlay.setFont (FontOptions (120.0f, Font::bold));
    countOverlay.setJustificationType (Justification::centred);
    countOverlay.setColour (Label::textColourId, col::red);
    countOverlay.setInterceptsMouseClicks (false, false);
    addChildComponent (countOverlay);

    bpmEd.setText (String (project.bpm, project.bpm == std::floor (project.bpm) ? 0 : 2), false);
    sigEd.setText (String (project.sigNum) + "/" + String (project.sigDen), false);

    refreshTracks();
    deviceChanged();
    setViewMode (project.viewMode);
    startTimerHz (30);
}

ProjectView::~ProjectView()
{
    stopTimer();
    if (dirty) engine.saveProject();
    pluginWindows.clear();
    mixerWindow.reset();
    for (auto& t : thumbs) t.second->removeChangeListener (this);
    hScroll.removeListener (this);
    rows.clear();
}

AudioThumbnail* ProjectView::thumbFor (const Clip& c)
{
    auto it = thumbs.find (c.file);
    if (it != thumbs.end()) return it->second.get();
    auto th = std::make_unique<AudioThumbnail> (256, engine.formats, thumbCache);
    th->setSource (new FileInputSource (project.clipFile (c)));
    th->addChangeListener (this);
    auto* raw = th.get();
    thumbs[c.file] = std::move (th);
    return raw;
}

void ProjectView::applyTempoFields()
{
    auto bpm = bpmEd.getText().replaceCharacter (',', '.').getDoubleValue();
    if (bpm >= 20.0 && bpm <= 400.0) project.bpm = bpm;
    auto parts = StringArray::fromTokens (sigEd.getText(), "/", "");
    if (parts.size() == 2)
    {
        const int n = parts[0].getIntValue(), d = parts[1].getIntValue();
        if (n >= 1 && n <= 32 && (d == 1 || d == 2 || d == 4 || d == 8 || d == 16 || d == 32)) { project.sigNum = n; project.sigDen = d; }
    }
    bpmEd.setText (String (project.bpm, project.bpm == std::floor (project.bpm) ? 0 : 2), false);
    sigEd.setText (String (project.sigNum) + "/" + String (project.sigDen), false);
    markDirty();
    repaint();
}

void ProjectView::modelChanged()
{
    for (auto& r : rows) r->sync();
    mixer->syncFromModel();
    repaint();
}

void ProjectView::refreshTracks()
{
    rows.clear();
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        rows.push_back (std::make_unique<TrackRow> (*this, i));
        rowsHolder.addAndMakeVisible (*rows.back());
    }
    selTrack = jlimit (0, jmax (0, (int) project.tracks.size() - 1), selTrack);
    nameLabel.setText (project.name + "   (" + project.formatText() + ")", dontSendNotification);
    mixer->refresh();
    resized();
    updateScrollBar();
    repaint();
}

void ProjectView::deviceChanged()
{
    for (auto& r : rows) r->refreshInputs();
    mixer->refresh();
    if (engine.deviceRate() <= 0.0)
    {
        status.setColour (Label::textColourId, col::red);
        status.setText ("Nessuna scheda audio attiva: sceglila in Audio. Play e Rec bloccati.", dontSendNotification);
    }
    else if (! engine.rateMatches())
    {
        status.setColour (Label::textColourId, col::red);
        status.setText ("La scheda lavora a " + String (engine.deviceRate() / 1000.0, 1) + " kHz, il progetto a "
                        + String (project.sampleRate / 1000.0, 1) + " kHz: cambiala in Audio. Play e Rec bloccati.",
                        dontSendNotification);
    }
    else
    {
        status.setColour (Label::textColourId, col::dim);
        status.setText (engine.deviceDescription(), dontSendNotification);
    }
    updateTransportButtons();
}

void ProjectView::updateTransportButtons()
{
    const bool rec = engine.isRecording() || engine.isCounting(), play = engine.isPlaying(), ok = engine.rateMatches();
    bPlay.setToggleState (play && ! rec, dontSendNotification);
    bRec.setToggleState (rec, dontSendNotification);
    bPlay.setEnabled (ok && ! rec);
    bRec.setEnabled (ok && ! rec);
    for (auto* b : { &bHome, &bAudio, &bAddTrack, &bDelTrack, &bDelClip, &bExport, &bPlugins }) b->setEnabled (! rec);
    for (auto& r : rows) { r->input.setEnabled (! rec); r->arm.setEnabled (! rec); }
}

double ProjectView::totalSeconds() const
{
    return jmax (engine.getPosition(), project.endSample()) / project.sampleRate;
}

void ProjectView::updateScrollBar()
{
    const double laneW = jmax (100, timelineArea.getWidth() - headerW);
    const double visible = laneW / pxPerSec;
    hScroll.setRangeLimits (0.0, jmax (totalSeconds() + visible * 0.5, visible));
    hScroll.setCurrentRange (scrollSec, visible, dontSendNotification);
}

void ProjectView::scrollBarMoved (ScrollBar*, double newStart)
{
    scrollSec = jmax (0.0, newStart);
    ruler->repaint();
    for (auto& r : rows) r->repaint();
}

void ProjectView::zoom (double f)
{
    const double centre = engine.getPosition() / project.sampleRate;
    pxPerSec = jlimit (2.0, 2000.0, pxPerSec * f);
    const double visible = jmax (100, timelineArea.getWidth() - headerW) / pxPerSec;
    scrollSec = jmax (0.0, centre - visible * 0.3);
    updateScrollBar();
    repaint();
}

void ProjectView::addTrack()
{
    Track t;
    t.name = "Traccia " + String ((int) project.tracks.size() + 1);
    t.input = (int) project.tracks.size();
    project.tracks.push_back (t);
    engine.addTrackChain();
    engine.rebuild();
    engine.saveProject();
    selTrack = (int) project.tracks.size() - 1;
    refreshTracks();
    viewport.setViewPosition (0, rowsHolder.getHeight());
}

void ProjectView::addMarker()
{
    const auto pos = engine.getPosition();
    project.markers.push_back ({ "Marker " + String ((int) project.markers.size() + 1), pos });
    std::sort (project.markers.begin(), project.markers.end(), [] (const Marker& a, const Marker& b) { return a.pos < b.pos; });
    markDirty();
    repaint();
}

void ProjectView::deleteSelectedTrack()
{
    if (selTrack < 0 || selTrack >= (int) project.tracks.size()) return;
    const auto& t = project.tracks[(size_t) selTrack];
    String msg = "Eliminare la traccia \"" + t.name + "\"?";
    if (! t.clips.empty()) msg << "\nVerranno eliminate anche le sue " << (int) t.clips.size() << " registrazioni.";
    auto* aw = new AlertWindow ("Elimina traccia", msg, MessageBoxIconType::QuestionIcon, this);
    aw->addButton (String::fromUTF8 ("S\xc3\xac, elimina"), 1);
    aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
    const int idx = selTrack;
    aw->enterModalState (true, ModalCallbackFunction::create ([this, idx] (int r) {
        if (r != 1 || idx >= (int) project.tracks.size()) return;
        engine.stop();
        pluginWindows.clear();
        for (auto& c : project.tracks[(size_t) idx].clips) { thumbs.erase (c.file); project.clipFile (c).deleteFile(); }
        project.tracks.erase (project.tracks.begin() + idx);
        engine.removeTrackChain (idx);
        engine.rebuild();
        engine.saveProject();
        selClipTrack = selClip = -1;
        refreshTracks();
    }), true);
}

void ProjectView::deleteSelectedClip()
{
    if (selClipTrack < 0 || selClipTrack >= (int) project.tracks.size()) return;
    auto& clips = project.tracks[(size_t) selClipTrack].clips;
    if (selClip < 0 || selClip >= (int) clips.size()) return;
    auto* aw = new AlertWindow ("Elimina registrazione",
                                "Eliminare la registrazione selezionata (" + fmtTime (clips[(size_t) selClip].length / project.sampleRate)
                                + ") dalla traccia \"" + project.tracks[(size_t) selClipTrack].name + "\"?",
                                MessageBoxIconType::QuestionIcon, this);
    aw->addButton (String::fromUTF8 ("S\xc3\xac, elimina"), 1);
    aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
    const int ti = selClipTrack, ci = selClip;
    aw->enterModalState (true, ModalCallbackFunction::create ([this, ti, ci] (int r) {
        if (r != 1 || ti >= (int) project.tracks.size()) return;
        auto& cl = project.tracks[(size_t) ti].clips;
        if (ci >= (int) cl.size()) return;
        engine.stop();
        thumbs.erase (cl[(size_t) ci].file);
        project.clipFile (cl[(size_t) ci]).deleteFile();
        cl.erase (cl.begin() + ci);
        engine.rebuild();
        engine.saveProject();
        selClipTrack = selClip = -1;
        refreshTracks();
    }), true);
}

//==============================================================================
void ProjectView::openPluginEditor (int track, int slot)
{
    auto* p = engine.getPlugin (track, slot);
    if (p == nullptr) return;
    for (auto* w : pluginWindows)
        if (w->proc == p) { w->toFront (true); return; }
    auto title = project.tracks[(size_t) track].name + " - " + String (slot + 1) + ": " + project.tracks[(size_t) track].plugins[(size_t) slot].name;
    pluginWindows.add (new PluginWindow (*this, *p, track, slot, title));
}

void ProjectView::closePluginEditors (int track)
{
    for (int i = pluginWindows.size(); --i >= 0;)
        if (pluginWindows[i]->track == track) pluginWindows.remove (i);
}

void ProjectView::closePluginWindow (PluginWindow* w)
{
    auto sp = Component::SafePointer<ProjectView> (this);
    MessageManager::callAsync ([sp, w] { if (sp != nullptr) sp->pluginWindows.removeObject (w); });
}

void ProjectView::scanPlugins()
{
    engine.stop();
    (new ScanJob (*this))->launchThread();
}

void ProjectView::showExport()
{
    engine.stop();
    updateTransportButtons();
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new ExportPanel (engine, project, selStart, selEnd));
    o.dialogTitle = "Esporta";
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

//==============================================================================
void ProjectView::setViewMode (int m)
{
    m = jlimit (0, 3, m);
    if (m != 3 && mixerWindow != nullptr)
    {
        mixerWindow.reset();
        addChildComponent (*mixer);
    }
    project.viewMode = m;
    for (int i = 0; i < 4; ++i) bViews[i].setToggleState (i == m, dontSendNotification);
    if (m == 3 && mixerWindow == nullptr)
    {
        removeChildComponent (mixer.get());
        mixer->setVisible (true);
        mixerWindow = std::make_unique<MixerWindow> (*this, *mixer);
    }
    markDirty();
    resized();
    if (isShowing()) grabKeyboardFocus();
}

bool ProjectView::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::tabKey)
    {
        setViewMode (project.viewMode == 0 ? 1 : 0);
        return true;
    }
    if (k == KeyPress::spaceKey)
    {
        if (engine.isPlaying() || engine.isCounting()) bStop.onClick(); else bPlay.onClick();
        return true;
    }
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { deleteSelectedClip(); return true; }
    if (k == KeyPress::homeKey) { bStart.onClick(); return true; }
    return false;
}

void ProjectView::timerCallback()
{
    const auto pos = engine.getPosition();
    timeLabel.setText (positionText (pos) + (project.showBars ? "   " + fmtTime (pos / project.sampleRate).dropLastCharacters (4) : String()),
                       dontSendNotification);
    timeLabel.setColour (Label::textColourId, engine.isRecording() ? col::red : engine.isPlaying() ? col::green : col::text);

    const bool counting = engine.isCounting();
    if (counting)
    {
        countOverlay.setText (String (engine.countBeatsLeft()), dontSendNotification);
        countOverlay.toFront (false);
    }
    if (countOverlay.isVisible() != counting) { countOverlay.setVisible (counting); updateTransportButtons(); }
    if (! counting && bRec.getToggleState() != engine.isRecording()) updateTransportButtons();

    for (int i = 0; i < (int) rows.size(); ++i) rows[(size_t) i]->setLevel (engine.getInputLevel (i));

    if (pos != lastPos)
    {
        lastPos = pos;
        const double laneW = jmax (100, timelineArea.getWidth() - headerW);
        const double x = (pos / project.sampleRate - scrollSec) * pxPerSec;
        if (engine.isPlaying() && (x > laneW * 0.9 || x < 0))
            scrollSec = jmax (0.0, pos / project.sampleRate - laneW * 0.1 / pxPerSec);
        updateScrollBar();
        ruler->repaint();
        for (auto& r : rows) r->repaint (headerW, 0, r->getWidth() - headerW, r->getHeight());
    }

    if (dirty && ++autosaveTicks > 60 && ! engine.isRecording())
    {
        autosaveTicks = 0;
        dirty = false;
        engine.saveProject();
    }
}

void ProjectView::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::panel);
    g.fillRect (getLocalBounds().removeFromTop (162));
}

void ProjectView::layoutContent (Rectangle<int> area)
{
    const int mode = project.viewMode;
    timelineArea.setVisible (mode != 1);
    if (mode != 3) mixer->setVisible (mode == 1 || mode == 2);
    splitBar->setVisible (mode == 2);

    if (mode == 0 || mode == 3) timelineArea.setBounds (area);
    else if (mode == 1) mixer->setBounds (area);
    else
    {
        splitLayout.setItemLayout (0, -0.15, -0.85, -project.splitRatio);
        splitLayout.setItemLayout (1, 8, 8, 8);
        splitLayout.setItemLayout (2, -0.15, -0.85, -(1.0 - project.splitRatio));
        Component* comps[] = { &timelineArea, splitBar.get(), mixer.get() };
        splitLayout.layOutComponents (comps, 3, area.getX(), area.getY(), area.getWidth(), area.getHeight(), false, true);
        if (area.getWidth() > 0) project.splitRatio = (float) timelineArea.getWidth() / (float) area.getWidth();
    }

    auto r = timelineArea.getLocalBounds();
    hScroll.setBounds (r.removeFromBottom (16).withTrimmedLeft (headerW));
    ruler->setBounds (r.removeFromTop (rulerH));
    viewport.setBounds (r);
    const int w = viewport.getMaximumVisibleWidth();
    rowsHolder.setSize (w, jmax (r.getHeight(), (int) rows.size() * rowH));
    for (int i = 0; i < (int) rows.size(); ++i) rows[(size_t) i]->setBounds (0, i * rowH, w, rowH);
    updateScrollBar();
}

void ProjectView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (162).reduced (10, 6);

    auto row1 = top.removeFromTop (44);
    for (auto* b : { &bHome, &bSave, &bAudio, &bPlugins, &bExport }) b->setBounds (row1.removeFromLeft (96).reduced (2));
    row1.removeFromLeft (12);
    nameLabel.setBounds (row1.removeFromLeft (jmin (420, row1.getWidth() / 2)));
    status.setBounds (row1);

    top.removeFromTop (4);
    auto row2 = top.removeFromTop (48);
    bStart.setBounds (row2.removeFromLeft (48).reduced (2));
    bPlay.setBounds (row2.removeFromLeft (76).reduced (2));
    bStop.setBounds (row2.removeFromLeft (76).reduced (2));
    bRec.setBounds (row2.removeFromLeft (76).reduced (2));
    row2.removeFromLeft (4);
    timeLabel.setBounds (row2.removeFromLeft (150).reduced (2));
    row2.removeFromLeft (6);
    lBpm.setBounds (row2.removeFromLeft (34));
    bpmEd.setBounds (row2.removeFromLeft (60).reduced (2, 6));
    lSig.setBounds (row2.removeFromLeft (44));
    sigEd.setBounds (row2.removeFromLeft (58).reduced (2, 6));
    row2.removeFromLeft (6);
    bClick.setBounds (row2.removeFromLeft (96).reduced (2));
    bClickRec.setBounds (row2.removeFromLeft (106).reduced (2));
    countBox.setBounds (row2.removeFromLeft (150).reduced (2, 6));
    bBars.setBounds (row2.removeFromLeft (76).reduced (2));

    top.removeFromTop (4);
    auto row3 = top.removeFromTop (44);
    const int vws[4] = { 110, 95, 115, 150 };
    for (int i = 0; i < 4; ++i) bViews[i].setBounds (row3.removeFromLeft (vws[i]).reduced (2));
    row3.removeFromLeft (10);
    bAddMarker.setBounds (row3.removeFromLeft (96).reduced (2));
    bAddTrack.setBounds (row3.removeFromLeft (96).reduced (2));
    bDelTrack.setBounds (row3.removeFromLeft (130).reduced (2));
    bDelClip.setBounds (row3.removeFromLeft (170).reduced (2));
    bZoomIn.setBounds (row3.removeFromRight (76).reduced (2));
    bZoomOut.setBounds (row3.removeFromRight (76).reduced (2));

    layoutContent (r);
    countOverlay.setBounds (r);
}
