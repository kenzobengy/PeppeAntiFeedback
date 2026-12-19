#include "ProjectView.h"

using namespace juce;

static String fmtTime (double secs)
{
    const int m = (int) (secs / 60.0);
    const double s = secs - m * 60.0;
    return String (m).paddedLeft ('0', 2) + ":" + String (s, 3).paddedLeft ('0', 6);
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
        g.drawText ("Tempo", 8, 0, headerW - 16, getHeight(), Justification::centredLeft);

        g.reduceClipRegion (headerW, 0, getWidth() - headerW, getHeight());
        // passo delle tacche in base allo zoom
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
            g.drawText (fmtTime (t).dropLastCharacters (4), (int) x + 3, 2, 80, getHeight() - 10, Justification::centredLeft);
        }
        if (view.selStart >= 0 && view.selEnd > view.selStart)
        {
            const float a = laneX + view.xFor (view.selStart), b = laneX + view.xFor (view.selEnd);
            g.setColour (col::accent.withAlpha (0.35f));
            g.fillRect (a, 0.0f, b - a, (float) getHeight());
        }
        const float px = laneX + view.xFor (view.engine.getPosition());
        g.setColour (Colours::white);
        g.fillRect (px - 1.0f, 0.0f, 2.0f, (float) getHeight());
    }

    void mouseDown (const MouseEvent& e) override
    {
        if (e.x < headerW) return;
        downSample = view.sampleFor ((float) (e.x - headerW));
        view.engine.setPosition (downSample);
        view.selStart = view.selEnd = -1;
        view.repaint();
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (e.mouseDownPosition.x < headerW) return;
        const auto s = view.sampleFor ((float) jmax (0, e.x - headerW));
        view.selStart = jmax ((int64) 0, jmin (downSample, s));
        view.selEnd = jmax (downSample, s);
        view.repaint();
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
            if (t.isNotEmpty() && t != track().name) { track().name = t; view.project.save(); }
        };
        addAndMakeVisible (name);

        arm.setClickingTogglesState (true);
        arm.setColour (TextButton::buttonOnColourId, col::red);
        arm.setToggleState (track().arm, dontSendNotification);
        arm.setTooltip ("Arma la traccia per la registrazione");
        arm.onClick = [this] { track().arm = arm.getToggleState(); view.engine.updateTrackFlags(); view.project.save(); };
        addAndMakeVisible (arm);

        mute.setClickingTogglesState (true);
        mute.setColour (TextButton::buttonOnColourId, col::orange.darker (0.2f));
        mute.setToggleState (track().mute, dontSendNotification);
        mute.onClick = [this] { track().mute = mute.getToggleState(); view.engine.updateTrackFlags(); view.project.save(); };
        addAndMakeVisible (mute);

        input.onChange = [this] {
            track().input = input.getSelectedId() - 2;
            view.engine.updateTrackFlags();
            view.project.save();
        };
        addAndMakeVisible (input);
        refreshInputs();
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

    void setLevel (float l) { if (std::abs (l - level) > 0.01f) { level = l; repaint (0, 0, headerW, getHeight()); } }

    void resized() override
    {
        auto h = getLocalBounds().removeFromLeft (headerW).reduced (8, 6);
        auto top = h.removeFromTop (34);
        mute.setBounds (top.removeFromRight (40));
        top.removeFromRight (4);
        arm.setBounds (top.removeFromRight (40));
        top.removeFromRight (6);
        name.setBounds (top);
        h.removeFromTop (6);
        auto bottom = h.removeFromTop (30);
        meterArea = bottom.removeFromRight (84).reduced (0, 8);
        bottom.removeFromRight (6);
        input.setBounds (bottom);
    }

    void paint (Graphics& g) override
    {
        const bool selected = view.selTrack == index;
        g.setColour (selected ? col::panel.brighter (0.12f) : col::panel);
        g.fillRect (0, 0, headerW, getHeight());
        g.setColour (Colours::black.withAlpha (0.4f));
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

        // meter d'ingresso
        g.setColour (col::bg);
        g.fillRect (meterArea);
        const float db = Decibels::gainToDecibels (level, -60.0f);
        const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour (db > -3.0f ? col::red : db > -12.0f ? col::orange : col::green);
        g.fillRect (meterArea.withWidth ((int) (meterArea.getWidth() * frac)));

        // corsia
        auto lane = getLocalBounds().withTrimmedLeft (headerW);
        g.setColour (col::lane);
        g.fillRect (lane);
        g.reduceClipRegion (lane);
        const float lx = (float) headerW;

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

        // registrazione in corso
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
    TextButton arm { "R" }, mute { "M" };

private:
    ProjectView& view;
    int index;
    TextEditor name;
    Rectangle<int> meterArea;
    float level = 0.0f;
};

//==============================================================================
ProjectView::ProjectView (AudioEngine& e, Project& p) : engine (e), project (p)
{
    setWantsKeyboardFocus (true);
    nameLabel.setFont (FontOptions (20.0f, Font::bold));
    status.setFont (FontOptions (14.0f));
    status.setJustificationType (Justification::centredRight);
    timeLabel.setFont (FontOptions (Font::getDefaultMonospacedFontName(), 24.0f, Font::bold));
    timeLabel.setJustificationType (Justification::centred);
    timeLabel.setColour (Label::backgroundColourId, col::bg);

    for (auto* c : { (Component*) &bHome, (Component*) &bAudio, (Component*) &bSave, (Component*) &nameLabel, (Component*) &status,
                     (Component*) &bStart, (Component*) &bPlay, (Component*) &bStop, (Component*) &bRec, (Component*) &timeLabel,
                     (Component*) &bZoomOut, (Component*) &bZoomIn, (Component*) &bAddTrack, (Component*) &bDelTrack,
                     (Component*) &bDelClip })
        addAndMakeVisible (c);

    bPlay.setColour (TextButton::buttonOnColourId, col::green.darker (0.2f));
    bRec.setColour (TextButton::buttonOnColourId, col::red);

    bHome.onClick = [this] { engine.stop(); project.save(); if (onHome) onHome(); };
    bAudio.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    bSave.onClick = [this] { project.save(); status.setText ("Progetto salvato.", dontSendNotification); };
    bStart.onClick = [this] { if (! engine.isPlaying()) { engine.setPosition (0); scrollSec = 0; updateScrollBar(); repaint(); } };
    bPlay.onClick = [this] { if (! engine.play()) deviceChanged(); updateTransportButtons(); };
    bStop.onClick = [this] {
        const bool wasRec = engine.isRecording();
        engine.stop();
        if (wasRec) refreshTracks();
        updateTransportButtons();
    };
    bRec.onClick = [this] {
        if (engine.isRecording()) return;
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

    ruler = std::make_unique<Ruler> (*this);
    addAndMakeVisible (*ruler);
    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
    hScroll.addListener (this);
    hScroll.setAutoHide (false);
    addAndMakeVisible (hScroll);

    refreshTracks();
    deviceChanged();
    startTimerHz (30);
}

ProjectView::~ProjectView()
{
    stopTimer();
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
    resized();
    updateScrollBar();
    repaint();
}

void ProjectView::deviceChanged()
{
    for (auto& r : rows) r->refreshInputs();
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
    const bool rec = engine.isRecording(), play = engine.isPlaying(), ok = engine.rateMatches();
    bPlay.setToggleState (play && ! rec, dontSendNotification);
    bRec.setToggleState (rec, dontSendNotification);
    bPlay.setEnabled (ok && ! rec);
    bRec.setEnabled (ok && ! rec);
    for (auto* b : { &bHome, &bAudio, &bAddTrack, &bDelTrack, &bDelClip }) b->setEnabled (! rec);
    for (auto& r : rows) { r->input.setEnabled (! rec); r->arm.setEnabled (! rec); }
}

double ProjectView::totalSeconds() const
{
    int64 end = engine.getPosition();
    for (auto& t : project.tracks) for (auto& c : t.clips) end = jmax (end, c.start + c.length);
    return end / project.sampleRate;
}

void ProjectView::updateScrollBar()
{
    const double laneW = jmax (100, getWidth() - headerW);
    const double visible = laneW / pxPerSec;
    hScroll.setRangeLimits (0.0, jmax (totalSeconds() + visible * 0.5, visible));
    hScroll.setCurrentRange (scrollSec, visible, dontSendNotification);
}

void ProjectView::scrollBarMoved (ScrollBar*, double newStart)
{
    scrollSec = jmax (0.0, newStart);
    repaint();
}

void ProjectView::zoom (double f)
{
    const double centre = engine.getPosition() / project.sampleRate;
    pxPerSec = jlimit (2.0, 2000.0, pxPerSec * f);
    const double visible = jmax (100, getWidth() - headerW) / pxPerSec;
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
    project.save();
    engine.rebuild();
    selTrack = (int) project.tracks.size() - 1;
    refreshTracks();
    viewport.setViewPosition (0, rowsHolder.getHeight());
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
        for (auto& c : project.tracks[(size_t) idx].clips) { thumbs.erase (c.file); project.clipFile (c).deleteFile(); }
        project.tracks.erase (project.tracks.begin() + idx);
        project.save();
        engine.rebuild();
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
        project.save();
        engine.rebuild();
        selClipTrack = selClip = -1;
        refreshTracks();
    }), true);
}

bool ProjectView::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::spaceKey)
    {
        if (engine.isPlaying()) bStop.onClick(); else bPlay.onClick();
        return true;
    }
    if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) { deleteSelectedClip(); return true; }
    if (k == KeyPress::homeKey) { bStart.onClick(); return true; }
    return false;
}

void ProjectView::timerCallback()
{
    const auto pos = engine.getPosition();
    timeLabel.setText (fmtTime (pos / project.sampleRate), dontSendNotification);
    timeLabel.setColour (Label::textColourId, engine.isRecording() ? col::red : engine.isPlaying() ? col::green : col::text);

    for (int i = 0; i < (int) rows.size(); ++i) rows[(size_t) i]->setLevel (engine.getInputLevel (i));

    if (pos != lastPos)
    {
        lastPos = pos;
        // la vista segue il cursore durante la riproduzione
        const double laneW = jmax (100, getWidth() - headerW);
        const double x = (pos / project.sampleRate - scrollSec) * pxPerSec;
        if (engine.isPlaying() && (x > laneW * 0.9 || x < 0))
        {
            scrollSec = jmax (0.0, pos / project.sampleRate - laneW * 0.1 / pxPerSec);
        }
        updateScrollBar();
        ruler->repaint();
        for (auto& r : rows) r->repaint (headerW, 0, r->getWidth() - headerW, r->getHeight());
    }
}

void ProjectView::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::panel);
    g.fillRect (getLocalBounds().removeFromTop (118));
}

void ProjectView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (118).reduced (10, 8);

    auto row1 = top.removeFromTop (44);
    bHome.setBounds (row1.removeFromLeft (100).reduced (2));
    bSave.setBounds (row1.removeFromLeft (100).reduced (2));
    bAudio.setBounds (row1.removeFromLeft (100).reduced (2));
    row1.removeFromLeft (12);
    nameLabel.setBounds (row1.removeFromLeft (jmin (460, row1.getWidth() / 2)));
    status.setBounds (row1);

    top.removeFromTop (8);
    auto row2 = top;
    bStart.setBounds (row2.removeFromLeft (60).reduced (2));
    bPlay.setBounds (row2.removeFromLeft (100).reduced (2));
    bStop.setBounds (row2.removeFromLeft (100).reduced (2));
    bRec.setBounds (row2.removeFromLeft (100).reduced (2));
    row2.removeFromLeft (8);
    timeLabel.setBounds (row2.removeFromLeft (170).reduced (2));
    row2.removeFromLeft (8);
    bDelClip.setBounds (row2.removeFromRight (190).reduced (2));
    bDelTrack.setBounds (row2.removeFromRight (150).reduced (2));
    bAddTrack.setBounds (row2.removeFromRight (110).reduced (2));
    bZoomIn.setBounds (row2.removeFromRight (80).reduced (2));
    bZoomOut.setBounds (row2.removeFromRight (80).reduced (2));

    hScroll.setBounds (r.removeFromBottom (16).withTrimmedLeft (headerW));
    ruler->setBounds (r.removeFromTop (rulerH));
    viewport.setBounds (r);
    const int w = viewport.getMaximumVisibleWidth();
    rowsHolder.setSize (w, jmax (r.getHeight(), (int) rows.size() * rowH));
    for (int i = 0; i < (int) rows.size(); ++i) rows[(size_t) i]->setBounds (0, i * rowH, w, rowH);
    updateScrollBar();
}
