#include "ProjectView.h"
#include "MidiEditor.h"
#include "OurPlugins.h"
#include "Lang.h"
#include "ResourceCheck.h"
#include "CleanPanel.h"
#include "Exporter.h"
#include "AndroidExport.h"
#include "MixReturn.h"
#include "EqEditor.h"
#include "Templates.h"
#include "ProjectFiles.h"
#include "ProjectPack.h"
#include "PluginFix.h"
#include "Diag.h"

using namespace juce;

static String fmtTime (double secs)
{
    const int m = (int) (secs / 60.0);
    const double s = secs - m * 60.0;
    return String (m).paddedLeft ('0', 2) + ":" + String (s, 3).paddedLeft ('0', 6);
}

static String yes() { return TR ("S\xc3\xac"); }

String ProjectView::positionText (int64 sample) const
{
    if (! project.showBars) return fmtTime (sample / project.sampleRate);
    const double beats = sample / project.samplesPerBeat();
    const int bar = (int) std::floor (beats / project.sigNum);
    const int beat = (int) std::floor (beats - bar * project.sigNum);
    return String (bar + 1) + "." + String (beat + 1);
}

//==============================================================================
class ProjectView::RubberBand : public Component
{
public:
    RubberBand() { setInterceptsMouseClicks (false, false); }
    void paint (Graphics& g) override
    {
        if (area.isEmpty()) return;
        g.setColour (col::accent.withAlpha (0.15f));
        g.fillRect (area);
        g.setColour (col::accent);
        g.drawRect (area, 1);
    }
    Rectangle<int> area;
};

void ProjectView::setRubberBand (Rectangle<int> r)
{
    rubber->area = r;
    rubber->repaint();
}

//==============================================================================
class ProjectView::Ruler : public Component
{
public:
    explicit Ruler (ProjectView& v) : view (v) { setMouseClickGrabsKeyboardFocus (false); }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        const float laneX = (float) headerW;
        g.setColour (col::dim);
        g.setFont (FontOptions (12.0f));
        g.drawText (view.project.showBars ? TR ("Battute") : TR ("Tempo"), 8, 0, headerW - 16, getHeight(), Justification::centredLeft);

        g.reduceClipRegion (headerW, 0, getWidth() - headerW, getHeight());
        auto& p = view.project;
        if (p.loopEnd > p.loopStart)
        {
            const float a = laneX + view.xFor (p.loopStart), b = laneX + view.xFor (p.loopEnd);
            g.setColour (col::green.withAlpha (p.loopOn ? 0.45f : 0.15f));
            g.fillRect (a, 0.0f, b - a, 9.0f);
        }
        if (p.showBars)
        {
            view.drawGrid (g, laneX, (float) getWidth(), (float) getHeight() - 6.0f, (float) getHeight());
            const double barSec = p.samplesPerBeat() * p.sigNum / p.sampleRate;
            int every = 1;
            while (barSec * every * view.pxPerSec < 60.0) every *= 2;
            const int firstBar = (int) std::floor (view.scrollSec / barSec);
            for (int b = firstBar - firstBar % every; ; b += every)
            {
                const float x = laneX + (float) ((b * barSec - view.scrollSec) * view.pxPerSec);
                if (x > (float) getWidth()) break;
                g.setColour (col::line (0.35f));
                g.fillRect (x - 0.5f, (float) getHeight() - 13.0f, 1.0f, 13.0f);
                g.setColour (col::dim);
                g.drawText (String (b + 1), (int) x + 3, getHeight() - 16, 60, 14, Justification::centredLeft);
            }
        }
        else
        {
            double step = 7200.0;
            for (double s : { 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 1200.0, 3600.0 })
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
        for (auto& m : p.markers)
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
        g.setColour (col::line (1.0f));
        g.fillRect (px - 0.75f, (float) getHeight() - 9.0f, 1.5f, 9.0f);
        Path head;
        head.addTriangle (px - 6.0f, (float) getHeight() - 11.0f, px + 6.0f, (float) getHeight() - 11.0f, px, (float) getHeight() - 2.0f);
        g.fillPath (head);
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
        dragMk = -1;
        if (e.mods.isPopupMenu() && mk >= 0) { markerMenu (mk); return; }
        if (e.mods.isPopupMenu()) { rulerMenu (e.x); return; }
        ++pressToken;
        Timer::callAfterDelay (650, [sp = Component::SafePointer<Ruler> (this), token = pressToken, x = e.x, mk] {
            if (sp == nullptr || sp->pressToken != token) return;
            ++sp->pressToken;
            if (mk < 0) sp->rulerMenu (x); else if (! sp->mkMoved) { sp->dragMk = -1; sp->markerMenu (mk); }
        });
        view.grabKeyboardFocus();
        dragMk = mk;
        mkMoved = false;
        downSample = mk >= 0 ? view.project.markers[(size_t) mk].pos : view.snapped (view.sampleFor ((float) (e.x - headerW)), e.mods);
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
        if (e.getDistanceFromDragStart() > 6) ++pressToken;
        if (e.mouseDownPosition.x < headerW || e.mods.isPopupMenu()) return;
        if (dragMk >= 0 && dragMk < (int) view.project.markers.size())
        {
            // si trascina la bandierina
            if (! mkMoved && e.getDistanceFromDragStart() < 4) return;
            mkMoved = true;
            view.project.markers[(size_t) dragMk].pos = view.snapped (view.sampleFor ((float) jmax (0, e.x - headerW)), e.mods);
            view.repaint();
            return;
        }
        const auto s = view.snapped (view.sampleFor ((float) jmax (0, e.x - headerW)), e.mods);
        view.selStart = jmax ((int64) 0, jmin (downSample, s));
        view.selEnd = jmax (downSample, s);
        view.repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        ++pressToken;
        if (dragMk >= 0 && mkMoved)
        {
            auto& ms = view.project.markers;
            std::sort (ms.begin(), ms.end(), [] (const Marker& a, const Marker& b) { return a.pos < b.pos; });
            view.markDirty();
            view.repaint();
        }
        dragMk = -1;
    }
    void mouseMove (const MouseEvent& e) override
    {
        setMouseCursor (e.x >= headerW && markerAt (e.x) >= 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }

    void markerMenu (int mk)
    {
        PopupMenu m;
        m.addItem (1, TR ("Rinomina marker"));
        m.addItem (2, TR ("Elimina marker"));
        m.addItem (3, TR ("Elimina tutti i marker"), view.project.markers.size() > 1);
        m.showMenuAsync (PopupMenu::Options(), [sp = Component::SafePointer<Ruler> (this), mk] (int r) {
            if (sp == nullptr) return;
            auto& ms = sp->view.project.markers;
            if (mk >= (int) ms.size()) return;
            if (r == 1) sp->rename (mk);
            if (r == 2) ms.erase (ms.begin() + mk);
            if (r == 3) ms.clear();
            if (r >= 2) { sp->view.markDirty(); sp->view.repaint(); }
        });
    }
    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { view.scrolled (e, w); }
    void mouseMagnify (const MouseEvent& e, float f) override { view.zoomAt (f, (float) jmax (0, e.x - headerW)); }

    void rulerMenu (int x)
    {
        const auto at = view.snapped (view.sampleFor ((float) (x - headerW)), ModifierKeys());
        PopupMenu m;
        m.addItem (506, TR ("Marker qui"));
        m.addItem (507, TR ("Vedi tutto il progetto"));
        m.showMenuAsync (PopupMenu::Options(), [sp = Component::SafePointer<ProjectView> (&view), at] (int r) { if (sp != nullptr) sp->clipAction (r, at); });
    }

    void rename (int mk)
    {
        auto* aw = new AlertWindow ("Marker", TR ("Nome del marker:"), MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", view.project.markers[(size_t) mk].name);
        aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, mk] (int r) {
            auto t = aw->getTextEditorContents ("n").trim();
            if (r == 1 && t.isNotEmpty() && mk < (int) view.project.markers.size())
            { view.project.markers[(size_t) mk].name = t; view.markDirty(); view.repaint(); }
        }), true);
    }

private:
    ProjectView& view;
    int64 downSample = 0;
    int pressToken = 0, dragMk = -1;
    bool mkMoved = false;
};

//==============================================================================
class ProjectView::TrackRow : public Component
{
public:
    TrackRow (ProjectView& v, int idx) : view (v), index (idx)
    {
        name.setFont (FontOptions (16.0f, Font::bold));
        // il nome si scrive solo col doppio clic (o dal menu): un clic sulla clip non ruba piu la tastiera
        name.setText (track().name, dontSendNotification);
        name.setEditable (false, true, false);
        name.setWantsKeyboardFocus (false);
        name.setMouseClickGrabsKeyboardFocus (false);
        name.setMinimumHorizontalScale (0.7f);
        name.setTooltip (TR ("Doppio clic per cambiare il nome della traccia"));
        name.onTextChange = [this] {
            auto t = name.getText().trim();
            if (t.isEmpty()) name.setText (track().name, dontSendNotification);
            else if (t != track().name) { track().name = t; view.markDirty(); view.modelChanged(); }
        };
        setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (name);
        addAndMakeVisible (icon);

        auto setupBtn = [this] (TextButton& b, Colour c, std::function<void (bool)> f) {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonOnColourId, c);
            b.onClick = [this, &b, f] { f (b.getToggleState()); view.engine.updateTrackFlags(); view.markDirty(); view.modelChanged(); };
            addAndMakeVisible (b);
        };
        setupBtn (arm, col::red, [this] (bool b) { track().arm = b; });
        setupBtn (mute, col::orange, [this] (bool b) { track().setMute (b); });
        setupBtn (mon, col::green, [this] (bool b) { track().monitor = b; });
        solo.setColour (TextButton::buttonOnColourId, Colour (0xffe0c74a));
        solo.setTooltip (TR ("Solo (si somma agli altri). Ctrl/Cmd-clic o pressione lunga: solo esclusivo."));
        solo.onSolo = [this] (bool ex) { view.soloClick (index, ex); };
        addAndMakeVisible (solo);
        mon.setVisible (view.project.mode != Mode::Bridge && ! track().fx);
        arm.setVisible (! track().fx);
        input.setVisible (! track().fx);
        arm.setTooltip (TR ("Arma la traccia per la registrazione"));
        mon.setTooltip (TR ("Ascolto dal vivo: spento registri senza sentire. Il Mute invece zittisce tutta la traccia."));

        input.onChange = [this] {
            if (track().midi)
            {
                const int id = input.getSelectedId();
                auto devs = view.engine.getMidiInputs();
                track().midiDevice = id >= 2 && id - 2 < devs.size() ? devs[id - 2].identifier : String();
            }
            else track().input = input.getSelectedId() - 2;
            view.engine.updateTrackFlags();
            view.markDirty();
            view.modelChanged();
        };
        addAndMakeVisible (input);
        midiCh.addItem ("All", 1);
        for (int c = 1; c <= 16; ++c) midiCh.addItem ("Ch " + String (c), c + 1);
        midiCh.setTooltip (TR ("Canale MIDI: All legge tutto, oppure solo un canale (es. 10 per la batteria)"));
        midiCh.onChange = [this] { track().midiChannel = midiCh.getSelectedId() - 1; view.engine.updateTrackFlags(); view.markDirty(); view.modelChanged(); };
        addChildComponent (midiCh);
        foldBtn.setVisible (view.isStudio());
        foldBtn.setTooltip (TR ("Riduce o riapre la traccia, solo qui"));
        foldBtn.onClick = [this] { MessageManager::callAsync ([v = Component::SafePointer<ProjectView> (&view), i = index] { if (v != nullptr) v->fold (i, false); }); };
        if (view.isStudio()) addAndMakeVisible (foldBtn);
        cleanBtn.onClick = [this] { view.cleanClick (index); };
        cleanBtn.setColour (TextButton::buttonOnColourId, col::accent);
        addChildComponent (cleanBtn);
        menuBtn.getProperties().set ("piatto", true);
        input.getProperties().set ("piatto", true);
        midiCh.getProperties().set ("piatto", true);
        menuBtn.setTooltip (TR ("Menu della traccia"));
        menuBtn.onClick = [this] { view.trackMenu (index, &menuBtn); };
        addAndMakeVisible (menuBtn);
        // Bridge: volume del solo riascolto (PLAY). Nel soundcheck comanda il RITORNO nel mixer
        play.setSliderStyle (Slider::LinearHorizontal);
        play.setTextBoxStyle (Slider::TextBoxRight, false, 62, 22);
        play.setRange (-60.0, 12.0, 0.1);
        play.setSkewFactorFromMidPoint (-12.0);
        play.setTextValueSuffix (" dB");
        play.setDoubleClickReturnValue (true, 0.0);
        play.setWantsKeyboardFocus (false);
        play.setMouseClickGrabsKeyboardFocus (false);
        play.setScrollWheelEnabled (false);          // la rotella serve a scorrere le tracce
        const bool bridge = view.project.mode == Mode::Bridge;
        play.setTooltip (bridge ? String ("Volume della registrazione quando la riascolti con PLAY. Non tocca il ritorno al mixer. Doppio clic: 0 dB.")
                                : TR ("Volume della traccia, lo stesso del mixer. Doppio clic: 0 dB."));
        play.onValueChange = [this] { track().volumeDb = (float) play.getValue(); view.engine.updateTrackFlags(); view.markDirty(); };
        playLabel.setText (bridge ? String ("Riascolto") : TR ("Volume"), dontSendNotification);
        playLabel.setFont (FontOptions (13.0f));
        playLabel.setColour (Label::textColourId, col::dim);
        playLabel.setInterceptsMouseClicks (false, false);
        addChildComponent (play);
        addChildComponent (playLabel);
        refreshInputs();
        sync();
    }

    Track& track() { return view.project.tracks[(size_t) index]; }

    void refreshInputs()
    {
        input.clear (dontSendNotification);
        if (track().midi)
        {
            input.addItem (TR ("MIDI: tutti"), 1);
            auto devs = view.engine.getMidiInputs();
            for (int i = 0; i < devs.size(); ++i) input.addItem ("MIDI: " + devs[i].name, i + 2);
            for (auto& b : view.engine.getBusyMidiInputs()) { input.addItem ("MIDI: " + b + TR (" (occupata da un altro programma)"), 900 + input.getNumItems()); input.setItemEnabled (899 + input.getNumItems(), false); }
        }
        else
        {
            input.addItem (TR ("Ingresso: nessuno"), 1);
            auto names = view.engine.getInputNames();
            for (int i = 0; i < names.size(); ++i)
                input.addItem (track().stereo && i + 1 < names.size() ? "In " + String (i + 1) + "-" + String (i + 2) + " stereo"
                                                                       : "In " + String (i + 1) + ": " + names[i], i + 2);
        }
        sync();
    }

    void sync()
    {
        auto& t = track();
        if (! name.isBeingEdited()) name.setText (t.name, dontSendNotification);
        icon.set (t);
        arm.setToggleState (t.arm, dontSendNotification);
        mute.setToggleState (t.mute, dontSendNotification);
        solo.setToggleState (t.solo, dontSendNotification);
        mon.setToggleState (t.monitor, dontSendNotification);
        const bool pv = view.project.mode == Mode::Studio || (view.project.mode == Mode::Bridge && ! t.fx && ! t.midi);
        const bool tiny = view.smallRow (index), off = view.project.isOff (t);
        foldBtn.open = ! tiny;
        foldBtn.repaint();
        cleanBtn.setVisible (view.isStudio() && view.canClean (index) && (! tiny || t.hasClean()));
        cleanBtn.setToggleState (t.cleanOn && t.hasClean(), dontSendNotification);
        cleanBtn.setTooltip (t.hasClean() ? TR ("Pulisci: acceso senti la traccia pulita, spento l'originale") : TR ("Pulisci: toglie i rientri degli altri strumenti"));
        for (auto* c : { (Component*) &arm, (Component*) &mon, (Component*) &input, (Component*) &play, (Component*) &cleanBtn, (Component*) &mute, (Component*) &solo }) c->setEnabled (! off);
        for (auto* c : { (Component*) &name, (Component*) &icon, (Component*) &mute, (Component*) &solo, (Component*) &arm }) c->setAlpha (off ? 0.45f : 1.0f);
        arm.setVisible (! t.fx && ! tiny);
        mon.setVisible (view.project.mode != Mode::Bridge && ! t.fx && ! tiny);
        input.setVisible (! t.fx && ! tiny);
        play.setVisible (pv && ! tiny);
        playLabel.setVisible (pv && ! tiny);
        play.setValue (t.volumeDb, dontSendNotification);
        enablePlay();
        midiCh.setVisible (t.midi && ! tiny);
        if (t.midi)
        {
            int md = 1;
            auto devs = view.engine.getMidiInputs();
            for (int i = 0; i < devs.size(); ++i) if (devs[i].identifier == t.midiDevice) md = i + 2;
            input.setSelectedId (md, dontSendNotification);
            midiCh.setSelectedId (t.midiChannel + 1, dontSendNotification);
        }
        else
        {
            const int n = view.engine.getInputNames().size();
            input.setSelectedId (t.input >= 0 && t.input < n ? t.input + 2 : 1, dontSendNotification);
        }
        resized();
    }

    // nel soundcheck il riascolto non agisce: il fader si spegne
    void enablePlay()
    {
        const bool on = ! view.project.isOff (track()) && (view.project.mode != Mode::Bridge || ! view.engine.isSoundcheck());
        if (play.isEnabled() == on && play.getAlpha() == (on ? 1.0f : 0.4f)) return;
        play.setEnabled (on);
        play.setAlpha (on ? 1.0f : 0.4f);
        playLabel.setAlpha (on ? 1.0f : 0.4f);
    }

    void setLevel (float l, bool input)
    {
        enablePlay();
        if (input != showsInput) { showsInput = input; repaint (0, 0, headerW, getHeight()); }
        // lo stesso volume si muove anche dal mixer o dal telecomando
        const double v = jlimit (-60.0, 12.0, (double) track().volumeDb);
        if (play.isVisible() && ! play.isMouseButtonDown() && std::abs (play.getValue() - v) > 0.06) play.setValue (v, dontSendNotification);
        if (std::abs (l - level) > 0.01f) { level = l; repaint (0, 0, headerW, getHeight()); }
        const bool c = view.engine.getClip (index);
        if (c != clipOn) { clipOn = c; repaint (clipArea); }
        // anteprima della registrazione: aggiunge i picchi nuovi
        if (view.engine.isRecording() && track().arm && ! track().midi)
        {
            const int before = (int) recPeaks.size();
            const int total = view.engine.copyRecPeaks (index, before, recPeaks);
            if (total < before) { recPeaks.clear(); view.engine.copyRecPeaks (index, 0, recPeaks); }
            if ((int) recPeaks.size() != before) repaint (headerW, 0, getWidth() - headerW, getHeight());
        }
        else if (! view.engine.isRecording() && ! recPeaks.empty()) recPeaks.clear();
    }
    std::vector<float> recPeaks;
    bool clipOn = false, showsInput = true;
    Rectangle<int> clipArea;

    void resized() override
    {
        if (view.smallRow (index))
        {
            auto s = getLocalBounds().removeFromLeft (headerW).reduced (8, 4);
            foldBtn.setBounds (s.removeFromLeft (18));
            menuBtn.setBounds (s.removeFromLeft (22));
            solo.setBounds (s.removeFromRight (32)); s.removeFromRight (3);
            mute.setBounds (s.removeFromRight (32)); s.removeFromRight (3);
            if (cleanBtn.isVisible()) { cleanBtn.setBounds (s.removeFromRight (32)); s.removeFromRight (3); }
            clipArea = {};
            meterArea = s.removeFromRight (30).reduced (0, 10); s.removeFromRight (4);
            icon.setBounds (icon.isEmpty() ? Rectangle<int>() : s.removeFromLeft (24).reduced (1, 2));
            name.setBounds (s);
            return;
        }
        auto h = getLocalBounds().removeFromLeft (headerW).reduced (8, 6);
        auto top = h.removeFromTop (34);
        if (foldBtn.isVisible()) foldBtn.setBounds (top.removeFromLeft (18).reduced (0, 6));
        menuBtn.setBounds (top.removeFromLeft (24).reduced (0, 4));
        top.removeFromLeft (4);
        solo.setBounds (top.removeFromRight (34));
        top.removeFromRight (4);
        mute.setBounds (top.removeFromRight (34));
        top.removeFromRight (4);
        arm.setBounds (top.removeFromRight (34));
        top.removeFromRight (6);
        if (! icon.isEmpty()) icon.setBounds (top.removeFromLeft (26).reduced (1, 0));
        else icon.setBounds ({});
        name.setBounds (top);
        h.removeFromTop (6);
        auto bottom = h.removeFromTop (30);
        auto mr = bottom.removeFromRight (64);
        clipArea = mr.removeFromRight (12).reduced (0, 8);
        mr.removeFromRight (2);
        meterArea = mr.reduced (0, 8);
        bottom.removeFromRight (4);
        if (mon.isVisible()) { mon.setBounds (bottom.removeFromRight (40)); bottom.removeFromRight (4); }
        if (cleanBtn.isVisible()) { cleanBtn.setBounds (bottom.removeFromRight (34)); bottom.removeFromRight (4); }
        if (track().midi) { midiCh.setBounds (bottom.removeFromRight (64)); bottom.removeFromRight (4); }
        input.setBounds (bottom);
        if (play.isVisible())
        {
            h.removeFromTop (3);
            playLabel.setBounds (h.removeFromLeft (68));
            play.setBounds (h);
        }
    }

    void paint (Graphics& g) override
    {
        const bool selected = view.selTrack == index;
        g.setColour (selected ? col::panel.overlaidWith (col::line (0.055f)) : col::panel);
        g.fillRect (0, 0, headerW, getHeight());
        g.setColour (look::trackColour (track()));
        g.fillRect (0, 0, 4, getHeight() - 1);
        if (track().fx && ! view.smallRow (index))
        {
            g.setColour (col::dim);
            g.setFont (FontOptions (13.0f));
            g.drawText (TR ("Effetto condiviso"), 14, 49, headerW - 90, 24, Justification::centredLeft);
        }
        g.setColour (col::line (col::isLight() ? 0.14f : 0.07f));
        g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());

        {
            const auto bar = meterArea.toFloat().withSizeKeepingCentre ((float) meterArea.getWidth(), 5.0f);
            g.setColour (col::line (0.13f));
            g.fillRoundedRectangle (bar, 2.5f);
            const float db = Decibels::gainToDecibels (level, -60.0f);
            const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            g.setColour (showsInput ? (db > -1.0f ? col::red : col::accent) : db > -3.0f ? col::red : db > -12.0f ? col::orange : col::green);
            if (frac > 0.02f) g.fillRoundedRectangle (bar.withWidth (jmax (5.0f, bar.getWidth() * frac)), 2.5f);
        }
        if (showsInput && clipOn && ! track().midi && ! track().fx)      // spia CLIP dell'ingresso: solo quando si guarda l'ingresso
        {
            g.setColour (col::red);
            g.fillEllipse (clipArea.toFloat().withSizeKeepingCentre (9.0f, 9.0f));
        }

        auto lane = getLocalBounds().withTrimmedLeft (headerW);
        g.setColour (col::lane);
        g.fillRect (lane);
        g.reduceClipRegion (lane);
        const float lx = (float) headerW;
        auto& p = view.project;

        if (p.showBars)
        {
            view.drawGrid (g, lx, (float) getWidth(), 0.0f, (float) getHeight());
        }
        if (p.loopOn && p.loopEnd > p.loopStart)
        {
            g.setColour (col::green.withAlpha (0.05f));
            g.fillRect (lx + view.xFor (p.loopStart), 0.0f, view.xFor (p.loopEnd) - view.xFor (p.loopStart), (float) getHeight());
        }

        auto& clips = track().clips;
        for (int i = 0; i < (int) clips.size(); ++i)
        {
            auto& c = clips[(size_t) i];
            const float x1 = lx + view.xFor (c.start), x2 = lx + view.xFor (c.end());
            if (x2 < lx || x1 > (float) getWidth()) continue;
            Rectangle<float> r (x1, 4.0f, jmax (2.0f, x2 - x1), (float) getHeight() - 9.0f);
            const Colour cc = look::trackColour (track()).withAlpha (view.project.isOff (track()) ? 0.2f : track().mute ? 0.4f : 1.0f);
            g.setColour (cc.withMultipliedAlpha (col::isLight() ? 0.20f : 0.17f));
            g.fillRoundedRectangle (r, 6.0f);
            if (c.midi)
            {
                auto& notes = view.notesFor (c.file);
                g.setColour (cc);
                for (auto& n : notes)
                {
                    if (n[0] + n[1] < c.offset || n[0] > c.offset + c.length) continue;
                    const float nx = lx + view.xFor (c.start - c.offset + n[0]);
                    const float nw = jmax (2.0f, (float) (n[1] / p.sampleRate * view.pxPerSec));
                    const float ny = r.getBottom() - 4.0f - (float) (n[2] - 24) / 84.0f * (r.getHeight() - 8.0f);
                    g.fillRect (nx, jlimit (r.getY(), r.getBottom() - 3.0f, ny), nw, 3.0f);
                }
            }
            else if (auto* th = view.thumbFor (track().soundFile (c)))
            {
                g.setColour (cc);
                const double from = (double) track().soundOffset (c), s0 = from / p.sampleRate, s1 = (from + (double) c.length) / p.sampleRate;
                th->drawChannel (g, r.toNearestInt().reduced (2, view.smallRow (index) ? 2 : 6), s0, s1, 0, 1.0f);
            }
            // dissolvenze
            if (c.fadeIn > 0 || c.fadeOut > 0)
            {
                g.setColour (Colours::black.withAlpha (0.35f));
                Path fp;
                const float fi = (float) (c.fadeIn / p.sampleRate * view.pxPerSec), fo = (float) (c.fadeOut / p.sampleRate * view.pxPerSec);
                if (fi > 1) { fp.addTriangle (r.getX(), r.getY(), r.getX() + fi, r.getY(), r.getX(), r.getBottom()); }
                if (fo > 1) { fp.addTriangle (r.getRight(), r.getY(), r.getRight() - fo, r.getY(), r.getRight(), r.getBottom()); }
                g.fillPath (fp);
            }
            const bool sel = view.selClips.count ({ index, i }) > 0;
            if (sel || col::theme == 2 || r.getWidth() < 8.0f) { g.setColour (sel ? col::orange : cc); g.drawRoundedRectangle (r.reduced (sel ? 1.0f : 0.5f), 6.0f, sel ? 2.0f : 1.0f); }
            if (view.isStudio() && sel)
            {
                // maniglie delle dissolvenze
                g.setColour (col::orange);
                const float fi = (float) (c.fadeIn / p.sampleRate * view.pxPerSec), fo = (float) (c.fadeOut / p.sampleRate * view.pxPerSec);
                g.fillRect (r.getX() + fi - 4.0f, r.getY(), 8.0f, 8.0f);
                g.fillRect (r.getRight() - fo - 4.0f, r.getY(), 8.0f, 8.0f);
                // maniglie ai bordi: accorciano e riallungano
                if (r.getWidth() > 24.0f)
                    for (float hx : { r.getX() + 2.0f, r.getRight() - 8.0f })
                    {
                        const Rectangle<float> h (hx, r.getCentreY() - 14.0f, 6.0f, 28.0f);
                        g.setColour (Colours::white);
                        g.fillRoundedRectangle (h, 3.0f);
                        g.setColour (col::orange.darker (0.5f));
                        g.fillRect (h.getCentreX() - 0.5f, h.getY() + 6.0f, 1.0f, 16.0f);
                    }
            }
        }

        if (view.engine.isRecording() && track().arm && (track().input >= 0 || track().midi))
        {
            const float x1 = lx + view.xFor (view.engine.getRecordStart()), x2 = lx + view.xFor (view.engine.getPosition());
            const Rectangle<float> box (x1, 4.0f, jmax (2.0f, x2 - x1), (float) getHeight() - 9.0f);
            g.setColour (col::red.withAlpha (0.25f));
            g.fillRoundedRectangle (box, 4.0f);
            if (! recPeaks.empty())
            {
                // forma d'onda dal vivo; in rosso i punti arrivati a 0 dB
                const float mid = box.getCentreY(), half = box.getHeight() * 0.5f - 2.0f;
                const double spp = (double) AudioEngine::peakStep;
                const auto start = view.engine.getRecordStart();
                const int px0 = jmax ((int) x1, headerW), px1 = jmin ((int) x2, getWidth());
                for (int x = px0; x < px1; ++x)
                {
                    const auto sa = view.sampleFor ((float) (x - lx)) - start, sb = view.sampleFor ((float) (x + 1 - lx)) - start;
                    int ia = (int) (sa / spp), ib = jmax (ia + 1, (int) (sb / spp));
                    ia = jmax (0, ia); ib = jmin ((int) recPeaks.size(), ib);
                    if (ia >= ib) continue;
                    float pk = 0.0f;
                    for (int i = ia; i < ib; ++i) pk = jmax (pk, recPeaks[(size_t) i]);
                    const float h = jmax (0.5f, jmin (1.0f, pk) * half);
                    g.setColour (pk >= 0.999f ? col::red : col::line (0.8f));
                    g.fillRect ((float) x, mid - h, 1.0f, h * 2.0f);
                }
            }
        }
        if (view.selStart >= 0 && view.selEnd > view.selStart)
        {
            const float a = lx + view.xFor (view.selStart), b = lx + view.xFor (view.selEnd);
            g.setColour (col::accent.withAlpha (0.12f));
            g.fillRect (a, 0.0f, b - a, (float) getHeight());
        }
        g.setColour (col::orange.withAlpha (0.5f));
        for (auto& m : p.markers) g.fillRect (lx + view.xFor (m.pos), 0.0f, 1.0f, (float) getHeight());
        const float px = lx + view.xFor (view.engine.getPosition());
        g.setColour (col::line (0.95f));
        g.fillRect (px - 0.75f, 0.0f, 1.5f, (float) getHeight());
    }

    int clipAt (int x) const
    {
        const auto s = view.sampleFor ((float) (x - headerW));
        auto& clips = view.project.tracks[(size_t) index].clips;
        for (int i = (int) clips.size() - 1; i >= 0; --i)
            if (s >= clips[(size_t) i].start && s < clips[(size_t) i].end()) return i;
        return -1;
    }

    // bordo di una clip sotto il mouse o il dito: -1 sinistro, +1 destro, 0 nessuno
    int edgeAt (Point<int> pt, int& clipIndex) const
    {
        clipIndex = -1;
        if (! view.isStudio() || pt.x < headerW || pt.y < 14) return 0;
        auto& clips = view.project.tracks[(size_t) index].clips;
        auto test = [&] (int i, float inside, float outside) -> int
        {
            auto& c = clips[(size_t) i];
            const float x1 = (float) headerW + view.xFor (c.start), x2 = (float) headerW + view.xFor (c.end()), x = (float) pt.x;
            const float in = jmin (inside, (x2 - x1) * 0.25f);
            if (x >= x1 - outside && x <= x1 + in) return -1;
            if (x >= x2 - in && x <= x2 + outside) return 1;
            return 0;
        };
        // prima le clip selezionate (zona piu larga, comoda col dito), poi quella sotto il puntatore
        for (int i = (int) clips.size() - 1; i >= 0; --i)
            if (view.selClips.count ({ index, i }) > 0)
                if (const int s = test (i, 14.0f, 9.0f)) { clipIndex = i; return s; }
        const int ci = clipAt (pt.x);
        if (ci >= 0) if (const int s = test (ci, 6.0f, 0.0f)) { clipIndex = ci; return s; }
        return 0;
    }

    void mouseMove (const MouseEvent& e) override
    {
        int ci = -1;
        setMouseCursor (edgeAt (e.getPosition(), ci) != 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
    }

    // parte vuota della traccia: tasto destro o pressione lunga
    void laneMenu (int x)
    {
        drag = DragNone;
        view.setRubberBand ({});
        const bool can = ! track().midi && ! track().fx && ! view.engine.isRecording();
        const auto at = view.snapped (view.sampleFor ((float) (x - headerW)), ModifierKeys());
        PopupMenu m;
        auto sp = Component::SafePointer<ProjectView> (&view);
        const int idx = index;
        view.clipActions (m, at);
        if (! view.isStudio())
        {
            m.showMenuAsync (PopupMenu::Options(), [sp, at] (int r) { if (sp != nullptr) sp->clipAction (r, at); });
            return;
        }
        m.addSeparator();
       #if PALCO_STUDIO_FREE
        if (track().midi)
        {
            const bool ok = ! view.engine.isRecording();
            m.addItem (1, TR ("Nuova clip MIDI"), ok);
            m.addItem (2, TR ("Importa file MIDI..."), ok);
            m.showMenuAsync (PopupMenu::Options(), [sp, idx, at] (int r) {
                if (sp == nullptr) return;
                sp->clipAction (r, at);
                if (r == 1) sp->newMidiClip (idx, at);
                if (r == 2) sp->chooseMidi (idx, at);
            });
            return;
        }
       #endif
        m.addItem (1, can ? TR ("Importa audio...") : TR ("Importa audio... (solo sulle tracce audio)"), can);
        m.showMenuAsync (PopupMenu::Options(), [sp, idx, at] (int r) {
            if (sp == nullptr) return;
            sp->clipAction (r, at);
            if (r == 1) sp->chooseImport (idx, at);
        });
    }

    // menu di una registrazione: tasto destro o pressione lunga
    void clipMenu (int x)
    {
        drag = DragNone;
        view.setRubberBand ({});
        const int n = (int) view.selClips.size();
        if (n == 0) return;
        const auto at = view.snapped (view.sampleFor ((float) (x - headerW)), ModifierKeys());
        PopupMenu m;
        view.clipActions (m, at);
        m.addSeparator();
        m.addItem (1, n == 1 ? TR ("Loop su questa clip") : TR ("Loop sulle ") + String (n) + TR (" clip selezionate"), ! view.engine.isRecording());
        m.addItem (2, TR ("Togli il loop"), view.project.loopOn);
        m.addSeparator();
       #if PALCO_STUDIO_FREE
        const auto only = *view.selClips.begin();
        if (n == 1 && view.project.tracks[(size_t) only.first].clips[(size_t) only.second].midi)
        {
            m.addItem (4, TR ("Modifica le note..."), ! view.engine.isRecording());
            m.addSeparator();
        }
       #endif
        m.addItem (3, n == 1 ? TR ("Elimina...") : TR ("Elimina le ") + String (n) + TR (" clip..."), ! view.engine.isRecording());
        auto sp = Component::SafePointer<ProjectView> (&view);
        m.showMenuAsync (PopupMenu::Options(), [sp, at] (int r) {
            if (sp == nullptr) return;
            sp->clipAction (r, at);
            if (r == 1) sp->loopOnClips();
            if (r == 2) { sp->bLoop.setToggleState (false, dontSendNotification); sp->toggleLoop(); }
            if (r == 3) sp->deleteSelectedClips();
           #if PALCO_STUDIO_FREE
            if (r == 4 && ! sp->selClips.empty()) { const auto k = *sp->selClips.begin(); sp->openMidiEditor (k.first, k.second); }
           #endif
        });
    }

    void mouseDown (const MouseEvent& e) override
    {
        ++pressToken;
        view.grabKeyboardFocus();      // chiude un nome che si stava scrivendo: Canc e Spazio agiscono subito
        view.selTrack = index;
        drag = DragNone;
        if (showsInput && clipArea.expanded (6).contains (e.getPosition())) { view.engine.resetClip (index); clipOn = false; repaint (clipArea); return; }
        if (e.x < headerW) { view.repaint(); return; }
        const int ci = clipAt (e.x);
        auto& p = view.project;

        // maniglie delle dissolvenze (Studio, registrazione selezionata)
        if (view.isStudio() && ci >= 0 && view.selClips.count ({ index, ci }) > 0 && e.y < 14)
        {
            auto& c = track().clips[(size_t) ci];
            const float x1 = (float) headerW + view.xFor (c.start), x2 = (float) headerW + view.xFor (c.end());
            const float fi = (float) (c.fadeIn / p.sampleRate * view.pxPerSec), fo = (float) (c.fadeOut / p.sampleRate * view.pxPerSec);
            if (std::abs ((float) e.x - (x1 + fi)) < 8.0f) { drag = DragFadeIn; dragClip = ci; view.pushUndo(); return; }
            if (std::abs ((float) e.x - (x2 - fo)) < 8.0f) { drag = DragFadeOut; dragClip = ci; view.pushUndo(); return; }
        }

        int edgeClip = -1;
        if (! e.mods.isPopupMenu() && ! view.engine.isRecording())
            if (const int side = edgeAt (e.getPosition(), edgeClip))
            {
                view.selClips.clear();
                view.selClips.insert ({ index, edgeClip });
                drag = side < 0 ? DragTrimL : DragTrimR;
                dragClip = edgeClip;
                moved = false;
                before = track().clips[(size_t) edgeClip];
                fileLen = view.clipFileLength (before);
                grabOffset = view.sampleFor ((float) (e.x - headerW)) - (side < 0 ? before.start : before.end());
                view.repaint();
                return;
            }

        if (ci >= 0)
        {
            const std::pair<int, int> key { index, ci };
            downKey = key;
            if (e.mods.isShiftDown() || e.mods.isCommandDown())
            {
                if (view.selClips.count (key) > 0) view.selClips.erase (key); else view.selClips.insert (key);
            }
            else if (view.selClips.count (key) == 0)
            {
                view.selClips.clear();
                view.selClips.insert (key);
            }
            if (e.mods.isPopupMenu())
            {
                view.selClips.insert (key);
                view.repaint();
                clipMenu (e.x);
                return;
            }
            if (view.isStudio()) { drag = DragMove; moved = false; downSample = view.sampleFor ((float) (e.x - headerW)); }
            else if (view.project.mode == Mode::Bridge) { drag = DragRubber; moved = false; clickSeeks = false; }   // qui le clip non si spostano: si trascina il riquadro
            if (view.selClips.count (key) > 0)
                Timer::callAfterDelay (650, [sp = Component::SafePointer<TrackRow> (this), token = pressToken, x = e.x] {
                    if (sp != nullptr && sp->pressToken == token) { ++sp->pressToken; sp->clipMenu (x); }
                });
        }
        else
        {
            if (! e.mods.isShiftDown()) view.selClips.clear();
            if (e.mods.isPopupMenu()) { view.repaint(); laneMenu (e.x); return; }
            if (view.isStudio())
            {
                drag = DragRubber; moved = false; clickSeeks = true;      // clic semplice: la linea del tempo va li
                // dito (o mouse) tenuto fermo: stesso menu del tasto destro
                Timer::callAfterDelay (650, [sp = Component::SafePointer<TrackRow> (this), token = pressToken, x = e.x] {
                    if (sp != nullptr && sp->pressToken == token) { ++sp->pressToken; sp->laneMenu (x); }
                });
            }
            else if (view.project.mode == Mode::Bridge && ! e.mods.isPopupMenu()) { drag = DragRubber; moved = false; clickSeeks = true; }   // il cursore va li se non trascini
            else view.engine.setPosition (view.sampleFor ((float) (e.x - headerW)));
        }
        view.repaint();
    }

   #if PALCO_STUDIO_FREE
    // doppio clic: su una clip MIDI si aprono le note, nel vuoto di una traccia MIDI nasce una clip
    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (e.x < headerW || ! view.isStudio() || ! track().midi || e.mods.isPopupMenu() || view.engine.isRecording()) return;
        ++pressToken;
        const int ci = clipAt (e.x);
        drag = DragNone;
        view.setRubberBand ({});
        if (ci >= 0) view.openMidiEditor (index, ci);
        else view.newMidiClip (index, view.sampleFor ((float) (e.x - headerW)));
    }
   #endif

    void mouseDrag (const MouseEvent& e) override
    {
        auto& p = view.project;
        if (e.getDistanceFromDragStart() > 8) ++pressToken;
        if (drag == DragTrimL || drag == DragTrimR)
        {
            if (e.getDistanceFromDragStart() < 3 && ! moved) return;
            if (! moved) { view.pushUndo(); moved = true; }
            auto& c = track().clips[(size_t) dragClip];
            const auto want = view.snapped (view.sampleFor ((float) (e.x - headerW)) - grabOffset, e.mods);
            const int64 minLen = 256;
            c = before;
            if (drag == DragTrimL)
            {
                // a sinistra si riallunga solo fino all'inizio del file
                const int64 lo = jmax ((int64) 0, before.start - before.offset), hi = before.end() - minLen;
                const int64 ns = jlimit (jmin (lo, hi), hi, want);
                c.start = ns;
                c.offset = before.offset + (ns - before.start);
                c.length = before.end() - ns;
            }
            else c.length = jlimit (jmin (minLen, before.length), jmax (before.length, fileLen - before.offset), want - before.start);
            c.fadeIn = jmin (before.fadeIn, c.length);
            c.fadeOut = jmin (before.fadeOut, c.length - c.fadeIn);
            view.repaint();             // il motore si aggiorna quando lasci
            return;
        }
        if (drag == DragRubber)
        {
            auto ev = e.getEventRelativeTo (&view.rowsComponent());
            if (! moved && e.getDistanceFromDragStart() < 5) return;
            moved = true;
            view.selectInRubber (Rectangle<int> (ev.getMouseDownPosition(), ev.getPosition()));
            return;
        }
        if (drag == DragFadeIn || drag == DragFadeOut)
        {
            auto& c = track().clips[(size_t) dragClip];
            const auto s = view.sampleFor ((float) (e.x - headerW));
            if (drag == DragFadeIn) c.fadeIn = jlimit ((int64) 0, c.length - c.fadeOut, s - c.start);
            else c.fadeOut = jlimit ((int64) 0, c.length - c.fadeIn, c.end() - s);
            view.clipsEdited();
            return;
        }
        if (drag == DragMove && e.getDistanceFromDragStart() > 3)
        {
            if (! moved) { view.pushUndo(); moved = true; origin.clear(); for (auto& k : view.selClips) origin.push_back ({ k, p.tracks[(size_t) k.first].clips[(size_t) k.second].start }); }
            auto delta = view.sampleFor ((float) (e.x - headerW)) - downSample;
            // con la griglia si aggancia l'inizio della clip che stai tenendo
            if (! origin.empty())
            {
                auto ref = origin.front().second;
                for (auto& o : origin) if (o.first == downKey) ref = o.second;
                delta = view.snapped (ref + delta, e.mods) - ref;
            }
            int64 minStart = 0;
            for (auto& o : origin) minStart = jmin (minStart, o.second + delta);
            for (auto& o : origin)
                p.tracks[(size_t) o.first.first].clips[(size_t) o.first.second].start = o.second + delta - minStart;
            view.clipsEdited();
        }
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override { if (! view.scrolled (e, w)) Component::mouseWheelMove (e, w); }
    void mouseMagnify (const MouseEvent& e, float f) override { view.zoomAt (f, (float) jmax (0, e.x - headerW)); }

    void mouseUp (const MouseEvent& e) override
    {
        ++pressToken;
        if (drag == DragRubber)
        {
            view.setRubberBand ({});
            if (! moved && clickSeeks) { view.engine.setPosition (view.sampleFor ((float) (e.x - headerW))); view.repaint(); }
        }
        if ((drag == DragTrimL || drag == DragTrimR) && moved) view.clipsEdited();
        // spostamento su un'altra traccia (una sola registrazione, stesso tipo di traccia)
        if (drag == DragMove && moved && view.selClips.size() == 1)
        {
            auto ev = e.getEventRelativeTo (&view.rowsComponent());
            const int target = view.rowAt (ev.y);
            auto& p = view.project;
            const auto key = *view.selClips.begin();
            if (target != key.first && target >= 0 && target < (int) p.tracks.size()
                && p.tracks[(size_t) target].midi == p.tracks[(size_t) key.first].clips[(size_t) key.second].midi)
            {
                auto c = p.tracks[(size_t) key.first].clips[(size_t) key.second];
                p.tracks[(size_t) key.first].clips.erase (p.tracks[(size_t) key.first].clips.begin() + key.second);
                p.tracks[(size_t) target].clips.push_back (c);
                view.selClips.clear();
                view.selClips.insert ({ target, (int) p.tracks[(size_t) target].clips.size() - 1 });
                view.clipsEdited();
            }
        }
        drag = DragNone;
    }

    ComboBox input, midiCh;
    TextButton mute { "M" }, menuBtn { "..." };
    ArmButton arm;
    SpeakerButton mon;
    SoloButton solo;
    FoldButton foldBtn;
    CleanButton cleanBtn;

private:
    enum Drag { DragNone, DragMove, DragRubber, DragFadeIn, DragFadeOut, DragTrimL, DragTrimR };
    ProjectView& view;
    int index;
    Label name;
    TrackIcon icon;
    Slider play;
    Label playLabel;
    Rectangle<int> meterArea;
    float level = 0.0f;
    Drag drag = DragNone;
    int dragClip = -1;
    bool moved = false, clickSeeks = false;
    int64 downSample = 0;
    std::vector<std::pair<std::pair<int, int>, int64>> origin;
    std::pair<int, int> downKey { -1, -1 };
    Clip before;
    int64 fileLen = 0, grabOffset = 0;
    int pressToken = 0;
};

//==============================================================================
class ProjectView::PluginWindow : public DocumentWindow
{
public:
    // contenuto: barra con "Dimensione" + finestra del plugin
    struct Wrapper : public Component
    {
        Wrapper (AudioProcessorEditor* e, const String& k, PropertiesFile& st) : ed (e), key (k), settings (st)
        {
            if (auto* own = dynamic_cast<AudioPluginInstance*> (&e->processor); own != nullptr && OurPlugin::isOurs (own->getPluginDescription())) barH = 0;
            naturalW = jmax (100, ed->getWidth());
            naturalH = jmax (60, ed->getHeight());
            size.addItem (TR ("Dimensione: automatica"), 1);
            size.addItem (TR ("Dimensione: 100%"), 2);
            size.addItem (TR ("Ritaglia sulla grafica (se resta spazio colorato)"), 3);
            size.addItem (TR ("Dimensione: 200% (se e troppo piccola)"), 4);
           #if JUCE_MAC
            size.addItem (TR ("Scala Retina (se la grafica e a meta)"), 5);
           #endif
            size.setTooltip (TR ("Se la grafica del plugin \xc3\xa8 piccola o resta uno spazio colorato, prova le altre voci: si torna indietro quando vuoi. La scelta si ricorda per questo plugin."));
            size.setSelectedId (jlimit (1, 5, settings.getIntValue ("finestra_" + key, 1)), dontSendNotification);
            if (size.getSelectedId() == 0) size.setSelectedId (1, dontSendNotification);
            size.onChange = [this] { settings.setValue ("finestra_" + key, size.getSelectedId()); settings.saveIfNeeded(); apply(); };
            size.setWantsKeyboardFocus (false);
            addAndMakeVisible (size);
            addAndMakeVisible (ed);
            apply();
        }
        ~Wrapper() override { removeChildComponent (ed); delete ed; }

        void apply()
        {
            const int id = size.getSelectedId();
            // scala mandata al plugin: solo con "Scala Retina", altrimenti decide macOS
            const float sc = id == 5 ? 2.0f : 1.0f;
            if (sc != lastScale)
            {
                lastScale = sc;
                ed->setScaleFactor (sc);
                naturalW = jmax (100, ed->getWidth());
                naturalH = jmax (60, ed->getHeight());
            }
            float f = 1.0f;
            if (id == 3) f = 0.5f;
            if (id == 4) f = 2.0f;
            if (id == 4) ed->setSize (naturalW * 2, naturalH * 2);
            else if (ed->getWidth() != naturalW) ed->setSize (naturalW, naturalH);
            // al 50% la finestra si stringe sulla parte disegnata, il plugin resta com'e
            setSize (jmax (260, (int) (naturalW * f)), (int) (naturalH * f) + barH);
        }
        void resized() override
        {
            size.setBounds (getLocalBounds().removeFromTop (barH).reduced (2).removeFromLeft (jmin (getWidth() - 4, 330)));
            ed->setTopLeftPosition (0, barH);
        }
        void childBoundsChanged (Component* c) override
        {
            // il plugin cambia grandezza da solo (es. pulsante zoom): la finestra lo segue
            if (c == ed && (size.getSelectedId() <= 2 || size.getSelectedId() == 5))
            {
                naturalW = ed->getWidth();
                naturalH = ed->getHeight();
                setSize (jmax (260, naturalW), naturalH + barH);
                if (barH == 0) if (auto* w = getParentComponent()) keepOnScreen (*w);
            }
        }
        int barH = 28;                       // i nostri effetti non ne hanno bisogno
        AudioProcessorEditor* ed;
        String key;
        PropertiesFile& settings;
        ComboBox size;
        int naturalW = 400, naturalH = 300;
        float lastScale = 1.0f;
    };

    PluginWindow (ProjectView& o, AudioProcessor& p, int t, int s, const String& title)
        : DocumentWindow (title, col::panel, DocumentWindow::closeButton), owner (o), proc (&p), track (t), slot (s)
    {
        setUsingNativeTitleBar (true);
        AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
        if (ed == nullptr) ed = new GenericAudioProcessorEditor (p);
        String key = o.project.tracks[(size_t) t].plugins[(size_t) s].activeName();
        PluginDescription d;
        if (PluginHost::describe (o.project.tracks[(size_t) t].plugins[(size_t) s].activeId(), d)) key = d.pluginFormatName + "_" + d.name;
        setContentOwned (new Wrapper (ed, File::createLegalFileName (key), o.engine.settings()), true);
        setResizable (false, false);
        setTopLeftPosition (owner.getScreenX() + 80 + 30 * slot, owner.getScreenY() + 120 + 30 * slot);
        keepOnScreen (*this);
       #if JUCE_LINUX
        setAlwaysOnTop (true);
       #endif
        setVisible (true);
        Diag::debug ("Finestra plugin aperta: " + title);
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
    MixerWindow (ProjectView& o, Component& content) : DocumentWindow (APP_NAME " - Mixer", col::bg, DocumentWindow::allButtons), owner (o)
    {
        setUsingNativeTitleBar (true);
        setContentNonOwned (&content, false);
        setResizable (true, false);
        addKeyListener (&owner);
        auto saved = owner.engine.settings().getValue ("finestraMixer");
        if (saved.isEmpty() || ! restoreWindowStateFromString (saved))
            centreWithSize (1100, 700);
        setVisible (true);
    }
    ~MixerWindow() override
    {
        removeKeyListener (&owner);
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

class ProjectView::EqWindow : public DocumentWindow
{
public:
    EqWindow (ProjectView& o, int t) : DocumentWindow (o.project.tracks[(size_t) t].name + String::fromUTF8 (" \xc2\xb7 EQ"), col::panel, DocumentWindow::closeButton),
                                       owner (o), track (t)
    {
        setUsingNativeTitleBar (true);
        auto* ed = new EqEditor (o.project.tracks[(size_t) t].eq, o.project.sampleRate, [this] {
            owner.engine.updateTrackFlags();
            owner.markDirty();
            owner.modelChanged();
        });
        setContentOwned (ed, true);
        addKeyListener (&owner);
        centreAroundComponent (&o, getWidth(), getHeight());
        setTopLeftPosition (getX() + 30 * (t % 6), getY() + 30 * (t % 6));
        keepOnScreen (*this);
       #if JUCE_LINUX
        setAlwaysOnTop (true);
       #endif
        setVisible (true);
        toFront (true);
    }
    ~EqWindow() override { removeKeyListener (&owner); }
    void closeButtonPressed() override
    {
        auto sp = Component::SafePointer<ProjectView> (&owner);
        auto* self = this;
        MessageManager::callAsync ([sp, self] { if (sp != nullptr) sp->closeEqWindow (self); });
    }
    ProjectView& owner;
    int track;
};

#if PALCO_STUDIO_FREE
// finestra delle note MIDI
class ProjectView::MidiWindow : public DocumentWindow
{
public:
    MidiWindow (ProjectView& o, int t, int c) : DocumentWindow (o.project.tracks[(size_t) t].name + String::fromUTF8 (" \xc2\xb7 ") + TR ("Note MIDI"), col::panel, DocumentWindow::closeButton), owner (o)
    {
        setUsingNativeTitleBar (true);
        MidiEditor::Host h;
        h.beforeEdit = [this] { owner.pushUndo(); };
        h.afterEdit = [this] { owner.clipsEdited(); };
        h.closed = [this] { closeButtonPressed(); };
        setContentOwned (new MidiEditor (o.engine, o.project, t, c, h), true);
        setResizable (true, false);
        setResizeLimits (640, 380, 4000, 2400);
        addKeyListener (&owner);
        centreAroundComponent (&o, getWidth(), getHeight());
        keepOnScreen (*this);
       #if JUCE_LINUX
        setAlwaysOnTop (true);
       #endif
        setVisible (true);
        toFront (true);
        getContentComponent()->grabKeyboardFocus();
    }
    ~MidiWindow() override { removeKeyListener (&owner); }
    void closeButtonPressed() override
    {
        auto sp = Component::SafePointer<ProjectView> (&owner);
        auto* self = this;
        MessageManager::callAsync ([sp, self] { if (sp != nullptr && sp->midiWindow.get() == self) sp->midiWindow.reset(); });
    }
    ProjectView& owner;
};
#endif

class ProjectView::ScanJob : public ThreadWithProgressWindow
{
public:
    explicit ScanJob (ProjectView& v) : ThreadWithProgressWindow (TR ("Ricerca dei plugin installati..."), true, true, 10000, TR ("Annulla")), view (v) {}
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
        msg << TR ("Plugin disponibili: ") << total << TR ("   (nuovi: ") << found << ")";
        if (bad > 0) msg << TR ("\nPlugin esclusi perch\xc3\xa9 si bloccavano: ") << bad;
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"), msg);
        auto sp = Component::SafePointer<ProjectView> (&view);
        MessageManager::callAsync ([this, sp] {
            if (sp != nullptr) { sp->engine.syncChains(); sp->modelChanged(); }
            delete this;
        });
    }
    ProjectView& view;
    int found = 0;
};

// lavoro in sottofondo con barra di avanzamento e Annulla
class ProjectView::WorkJob : public ThreadWithProgressWindow
{
public:
    WorkJob (const String& title, std::function<void (AudioImporter::Progress)> w, std::function<void (bool)> d)
        : ThreadWithProgressWindow (title, true, true, 10000, TR ("Annulla")), work (std::move (w)), done (std::move (d)) {}
    void run() override { work ([this] (double p) { setProgress (p); return ! threadShouldExit(); }); }
    void threadComplete (bool cancelled) override
    {
        MessageManager::callAsync ([this, cancelled] { auto d = std::move (done); delete this; d (cancelled); });
    }
    std::function<void (AudioImporter::Progress)> work;
    std::function<void (bool)> done;
};

//==============================================================================
ProjectView::ProjectView (AudioEngine& e, Project& p) : engine (e), project (p)
{
    setWantsKeyboardFocus (true);
    nameLabel.setFont (FontOptions (16.0f, Font::bold));
    status.setFont (FontOptions (14.0f));
    status.setJustificationType (Justification::centredRight);
    status.addMouseListener (this, false);         // tocco: sistema la frequenza diversa
    timeLabel.setJustificationType (Justification::centred);

    lBpm.setText ("BPM", dontSendNotification);
    lBpm.setFont (FontOptions (14.0f));
    lBpm.setJustificationType (Justification::centredRight);
    sigEd.setTooltip (TR ("Tempo (es. 4/4, 6/8)"));
    bpmEd.setInputRestrictions (6, "0123456789.,");
    sigEd.setInputRestrictions (5, "0123456789/");
    for (auto* ed : { &bpmEd, &sigEd })
    {
        ed->setFont (FontOptions (18.0f, Font::bold));
        ed->setJustification (Justification::centred);
        ed->onReturnKey = [this] { applyTempoFields(); grabKeyboardFocus(); };
        ed->onFocusLost = [this] { applyTempoFields(); };
    }

    for (auto* b : { (TextButton*) &bLoop, &bSoundcheck, &bSnap })
    {
        b->setClickingTogglesState (true);
        b->setColour (TextButton::buttonOnColourId, col::accent);
    }
    bLoop.setColour (TextButton::buttonOnColourId, col::green);
    bSoundcheck.setColour (TextButton::buttonOnColourId, col::red);
    metroBtn.set (project.metroPlay, project.metroRec);
    metroBtn.onState = [this] { project.metroPlay = metroBtn.play; project.metroRec = metroBtn.rec; markDirty(); };
    bLoop.setToggleState (project.loopOn, dontSendNotification);
    bLoop.setTooltip (TR ("Ripete il tratto selezionato sul righello o tra due marker (tasto L)"));
    bLoop.onClick = [this] { toggleLoop(); };
    bLoopMenu.setTooltip (TR ("Scegli il tratto del loop: selezione o tra due marker"));
    bLoopMenu.onClick = [this] { loopMenu(); };

    for (auto* b : { &bPlay, &bRec }) b->getProperties().set ("pieno", true);
    bRec.ink = col::red;
    bStart.setTooltip (TR ("Torna all'inizio"));
    bPlay.setTooltip (TR ("Play (barra spaziatrice)"));
    bStop.setTooltip (TR ("Stop"));
    bRec.setTooltip (TR ("Registra le tracce con il pallino acceso (tasto R)"));
    for (auto* b : { &bSplit, &bUndo, &bRedo, &bNoSolo, &bRemote, &bLoopMenu }) b->getProperties().set ("piatto", true);
    for (auto* b : { &bViews[0], &bViews[1] }) b->getProperties().set ("segmento", true);
    const char* viewNames[2] = { "Timeline", "Mixer" };
    for (int i = 0; i < 2; ++i)
    {
        bViews[i].setButtonText (viewNames[i]);
        bViews[i].setClickingTogglesState (true);
        bViews[i].onClick = [this, i] { setViewMode (i); };
    }

    // griglia (Studio)
    bSnap.setToggleState (project.gridSnap, dontSendNotification);
    bSnap.setTooltip (TR ("Blocca griglia: spostamenti, tagli e cursore si agganciano alla griglia. Tieni premuto Alt (Option sul Mac) per muoverti libero."));
    bSnap.onClick = [this] {
        project.gridSnap = bSnap.getToggleState();
        if (project.gridSnap) project.showBars = true;
        markDirty();
        repaint();
    };
    bSoundcheck.setTooltip ("Soundcheck virtuale: al mixer arrivano le registrazioni, non i microfoni");
    bSoundcheck.onClick = [this] { setSoundcheck (bSoundcheck.getToggleState()); };
    bNoSolo.onClick = [this] { clearSolos(); };
    if (project.homeMode == Mode::Bridge)
    {
        bStudio.setButtonText (project.mode == Mode::Studio ? "Torna al Bridge Mixer" : "Provino in Studio");
        bStudio.setTooltip ("Provino al volo in Studio, poi torni al live: ritorni, uscite, riascolto e soundcheck restano come li hai lasciati");
    }
    else
    {
        bStudio.setButtonText (project.mode == Mode::Studio ? "Torna in Rehearsal Room" : "Passa a Studio");
        bStudio.setTooltip ("Passa alla modalita Studio per sistemare le registrazioni, e torna quando vuoi: le impostazioni della sala restano");
    }
    bStudio.onClick = [this] { switchStudio(); };
    bSplit.onClick = [this] { splitAtPlayhead(); };
    bUndo.onClick = [this] { undoClips (false); };
    bRedo.onClick = [this] { undoClips (true); };
    bSplit.setTooltip (TR ("Divide al cursore le registrazioni selezionate (Ctrl/Cmd+E)"));
    bUndo.setTooltip (TR ("Annulla (Ctrl/Cmd+Z)"));
    bRedo.setTooltip (TR ("Ripeti (Ctrl+Y o Cmd+Shift+Z)"));
    banner.setText (String::fromUTF8 ("SOUNDCHECK VIRTUALE ATTIVO: al mixer arrivano le registrazioni, non i microfoni"), dontSendNotification);
    banner.setColour (Label::backgroundColourId, col::red);
    banner.setColour (Label::textColourId, Colours::white);
    banner.setFont (FontOptions (17.0f, Font::bold));
    banner.setJustificationType (Justification::centred);
    banner.setInterceptsMouseClicks (false, false);

    for (auto* c : { (Component*) &bSave, (Component*) &nameLabel, (Component*) &status, (Component*) &bStart, (Component*) &bPlay, (Component*) &bStop,
                     (Component*) &bRec, (Component*) &bLoop, (Component*) &bLoopMenu, (Component*) &timeLabel, (Component*) &lBpm, (Component*) &bpmEd,
                     (Component*) &sigEd, (Component*) &metroBtn, (Component*) &bViews[0], (Component*) &bViews[1],
                     (Component*) &bZoomOut, (Component*) &bZoomIn, (Component*) &bZoomAll, (Component*) &bMarker, (Component*) &bNoSolo })
        addAndMakeVisible (c);
    if (project.mode == Mode::Studio)
        for (auto* c : { &bSplit, &bUndo, &bRedo, &bSnap }) addAndMakeVisible (*c);
    // la prova di tenuta parte dal menu Audio: il pulsante compare solo mentre lavora
    bStress.setTooltip ("Prova di tenuta in corso: clic per vederla");
    bStress.setButtonText ("Prova in corso");
    bStress.setColour (TextButton::buttonColourId, col::green.darker (0.35f));
    bStress.onClick = [this] { showStress(); };
    addChildComponent (bStress);
    if (project.mode == Mode::Bridge) addAndMakeVisible (bSoundcheck);
   #if ! PALCO_STUDIO_FREE
    if (project.homeMode != Mode::Studio) addAndMakeVisible (bStudio);
   #endif
    addChildComponent (banner);

    bPlay.setColour (TextButton::buttonOnColourId, col::green);
    bRec.setColour (TextButton::buttonOnColourId, col::red);

    bSave.onClick = [this] { saveCommand ([this] (File f) { if (f != File() && onOpenFile) onOpenFile (f); }); };
    cpuBtn.setTooltip (TR ("CPU usata dal motore audio. Picchi = volte in cui l'audio e arrivato in ritardo (clic). Clic qui per azzerare."));
    cpuBtn.onClick = [this] { engine.resetXRuns(); lastXruns = 0; Diag::log ("Picchi azzerati"); };
    addAndMakeVisible (cpuBtn);
    bStart.onClick = [this] { if (! engine.isPlaying()) { engine.setPosition (0); scrollSec = 0; updateScrollBar(); repaint(); } };
    bPlay.onClick = [this] { followPlay = true; if (! engine.play()) deviceChanged(); updateTransportButtons(); };
    bStop.onClick = [this] {
        const bool wasRec = engine.isRecording() || engine.isCounting();
        engine.stop();
        if (wasRec) refreshTracks();
        updateTransportButtons();
    };
    bRec.onClick = [this] { toggleRecord(); };
    bZoomIn.onClick = [this] { zoom (1.5); };
    bZoomOut.onClick = [this] { zoom (1.0 / 1.5); };
    bZoomIn.setTooltip (TR ("Ingrandisci la timeline (") + shortcut ("+") + ")");
    bZoomOut.setTooltip (TR ("Riduci la timeline (") + shortcut ("-") + ")");
    bZoomAll.onClick = [this] { zoomAll(); };
    bZoomAll.setTooltip (TR ("Vedi tutto il progetto"));
    bMarker.onClick = [this] { addMarker(); };
    bMarker.setTooltip (TR ("Metti un marker dove sta la linea del tempo (tasto M)"));
    bRemote.setTooltip ("Telecomando Wi-Fi: regola il mixer da un tablet o da un telefono");
    bRemote.onClick = [this] { if (onRemote) onRemote(); };
   #if ! PALCO_STUDIO_FREE
    addAndMakeVisible (bRemote);
   #endif

    addAndMakeVisible (timelineArea);
    ruler = std::make_unique<Ruler> (*this);
    timelineArea.addAndMakeVisible (*ruler);
    viewport.setViewedComponent (&rowsHolder, false);
    viewport.setScrollBarsShown (true, false);
    timelineArea.addAndMakeVisible (viewport);
    rubber = std::make_unique<RubberBand>();
    rowsHolder.addAndMakeVisible (*rubber);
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
    note.setFont (FontOptions (15.0f, Font::bold));
    note.setJustificationType (Justification::centred);
    note.setColour (Label::backgroundColourId, col::accent.darker (0.6f));
    note.setColour (Label::textColourId, Colours::white);
    note.setInterceptsMouseClicks (false, false);
    addChildComponent (note);

    bpmEd.setText (String (project.bpm, project.bpm == std::floor (project.bpm) ? 0 : 2), false);
    sigEd.setText (String (project.sigNum) + "/" + String (project.sigDen), false);

    rememberFiles();
    refreshTracks();
    deviceChanged();
    engine.onMidiDevicesChanged = [this] { midiChanged(); };
    setViewMode (project.viewMode);
    noFocusOnButtons (*this);
    applyGraphicsSpeed();
    if (engine.isSoundcheck()) applySoundcheck (true);        // solo dopo un cambio di tema: pulsante e avviso
}

ProjectView::~ProjectView()
{
   #if ! PALCO_STUDIO_FREE
    stressWindow.reset();
    stress.reset();
   #endif
    engine.onMidiDevicesChanged = nullptr;
    midiMonitor.reset();
    fixWindow.reset();
    midiWindow.reset();
    stopTimer();
    if (keyTarget != nullptr) keyTarget->removeKeyListener (this);
    if (! keepSoundcheck) engine.setSoundcheck (false);
    if (project.dirty) engine.backupProject();
    eqWindows.clear();
    pluginWindows.clear();
    mixerWindow.reset();
    for (auto& t : thumbs) t.second->removeChangeListener (this);
    hScroll.removeListener (this);
    rows.clear();
}

// i pulsanti non rubano la tastiera: Spazio, R e Canc funzionano sempre
void ProjectView::noFocusOnButtons (Component& c)
{
    for (auto* ch : c.getChildren())
    {
        if (dynamic_cast<Button*> (ch) != nullptr || dynamic_cast<ComboBox*> (ch) != nullptr || dynamic_cast<Slider*> (ch) != nullptr)
            ch->setWantsKeyboardFocus (false);
        noFocusOnButtons (*ch);
    }
}

void ProjectView::parentHierarchyChanged()
{
    auto* top = getTopLevelComponent();
    if (top == keyTarget || top == this) return;
    if (keyTarget != nullptr) keyTarget->removeKeyListener (this);
    keyTarget = top;
    if (keyTarget != nullptr) keyTarget->addKeyListener (this);
}

AudioThumbnail* ProjectView::thumbFor (const String& file)
{
    auto it = thumbs.find (file);
    if (it != thumbs.end()) return it->second.get();
    auto th = std::make_unique<AudioThumbnail> (256, engine.formats, thumbCache);
    th->setSource (new FileInputSource (project.folder.getChildFile (file)));
    th->addChangeListener (this);
    auto* raw = th.get();
    thumbs[file] = std::move (th);
    return raw;
}

const std::vector<std::array<int64, 3>>& ProjectView::notesFor (const String& file)
{
    auto it = midiNotes.find (file);
    if (it != midiNotes.end()) return it->second;
    std::vector<std::array<int64, 3>> notes;
    MidiMessageSequence seq;
    if (AudioEngine::loadMidiFile (project.folder.getChildFile (file), project.sampleRate, seq))
        for (auto* e : seq)
            if (e->message.isNoteOn())
            {
                const auto st = (int64) e->message.getTimeStamp();
                const auto en = e->noteOffObject != nullptr ? (int64) e->noteOffObject->message.getTimeStamp() : st + (int64) project.sampleRate / 8;
                notes.push_back ({ st, jmax ((int64) 1, en - st), (int64) e->message.getNoteNumber() });
            }
    return midiNotes[file] = notes;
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
    updateWindowTitles();
    for (auto& r : rows) r->sync();
    mixer->syncFromModel();
    showSoloState();
    repaint();
}

// il Solo dimenticato su una traccia lontana si vede sempre: il pulsante si accende e dice cosa sta succedendo
void ProjectView::showSoloState()
{
    bool any = false;
    for (auto& t : project.tracks) any = any || t.solo;
    const auto words = any ? TR ("SOLO attivo: togli") : TR ("Togli tutti i Solo");
    auto& p = bNoSolo.getProperties();
    if (p.contains ("intero")) { p.set ("intero", words); bNoSolo.setButtonText (any ? TR ("SOLO attivo") : TR ("Togli Solo")); }
    else bNoSolo.setButtonText (words);
    if (any) p.remove ("piatto"); else p.set ("piatto", true);
    bNoSolo.setColour (TextButton::buttonColourId, any ? Colour (0xffe0c74a) : col::button());
    bNoSolo.setColour (TextButton::textColourOffId, any ? Colours::black : col::text);
    bNoSolo.repaint();
}

void ProjectView::fold (int track, bool inMixer)
{
    if (track < 0 || track >= (int) project.tracks.size()) return;
    auto& t = project.tracks[(size_t) track];
    auto& s = inMixer ? t.smallStrip : t.smallRow;
    s = ! s;
    markDirty();
    refreshTracks();
}

void ProjectView::setTrackOff (int track, bool off)
{
    if (track < 0 || track >= (int) project.tracks.size() || engine.isRecording()) return;
    if (off) { closePluginEditors (track); eqWindows.clear(); }
    MouseCursor::showWaitCursor();
    engine.setTrackOff (track, off);
    MouseCursor::hideWaitCursor();
    markDirty();
    refreshTracks();
    showNote (off ? TR ("Traccia disattivata: non suona e i suoi plugin non pesano. Le impostazioni restano salvate.") : TR ("Traccia riattivata"));
}

// il pulsante con l'aspirapolvere: la prima volta apre la finestra, poi accende e spegne
void ProjectView::cleanClick (int track)
{
    if (! canClean (track) || engine.isRecording()) { modelChanged(); return; }
    auto& t = project.tracks[(size_t) track];
    if (! t.hasClean()) { modelChanged(); showClean (track); return; }
    t.cleanOn = ! t.cleanOn;
    engine.rebuild();
    markDirty();
    modelChanged();
}

void ProjectView::refreshTracks()
{
    rows.clear();
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        rows.push_back (std::make_unique<TrackRow> (*this, i));
        rowsHolder.addAndMakeVisible (*rows.back());
        noFocusOnButtons (*rows.back());
    }
    rubber->toFront (false);
    selTrack = jlimit (0, jmax (0, (int) project.tracks.size() - 1), selTrack);
    selClips.clear();
    nameLabel.setText (project.name + "   " + Project::modeName (project.mode) + "   (" + project.formatText() + ")", dontSendNotification);
    nameLabel.setTooltip (project.folder.getFullPathName());
    mixer->refresh();
    noFocusOnButtons (*mixer);
    resized();
    updateScrollBar();
    repaint();
}

void ProjectView::deviceChanged()
{
    engine.refreshMidiDevices();
    for (auto& r : rows) r->refreshInputs();
    mixer->refresh();
    noFocusOnButtons (*mixer);
    if (engine.deviceRate() <= 0.0)
    {
        status.setColour (Label::textColourId, col::red);
        status.setText (TR ("Nessuna scheda audio attiva: sceglila in Audio. Play e Rec bloccati."), dontSendNotification);
    }
    else if (! engine.rateMatches())
    {
        status.setColour (Label::textColourId, col::red);
        status.setText (TR ("La scheda lavora a ") + String (engine.deviceRate() / 1000.0, 1) + TR (" kHz, il progetto a ")
                        + String (project.sampleRate / 1000.0, 1) + TR (" kHz. Play e Rec bloccati: tocca qui per sistemare."),
                        dontSendNotification);
    }
    else if (project.mode != Mode::Studio && engine.deviceBlock() > 256)
    {
        // dal vivo serve poco ritardo
        const double ms = engine.deviceBlock() / engine.deviceRate() * 1000.0;
        status.setColour (Label::textColourId, col::orange);
        status.setText (TR ("Attenzione: buffer ") + String (engine.deviceBlock()) + TR (" campioni (") + String (ms, 1)
                        + TR (" ms). Dal vivo meglio 128 o 256: cambialo in Audio."), dontSendNotification);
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
    bRec.setEnabled (ok);
    for (auto* b : { &bStudio, &bUndo, &bRedo, &bSplit }) b->setEnabled (! rec);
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
    scrollTo (newStart);
}

void ProjectView::zoom (double f)
{
    // attorno alla linea del tempo, se si vede; altrimenti al centro di quello che stai guardando
    const double laneW = jmax (100, timelineArea.getWidth() - headerW);
    const double x = xFor (engine.getPosition());
    zoomAt (f, (float) (x >= 0.0 && x <= laneW ? x : laneW * 0.5));
}

void ProjectView::zoomAt (double f, float x)
{
    const double laneW = jmax (100, timelineArea.getWidth() - headerW);
    const double under = x / pxPerSec + scrollSec;
    const double fit = laneW / jmax (1.0, project.endSample() / project.sampleRate * 1.03);      // tutto il progetto, anche di ore
    pxPerSec = jlimit (jmin (2.0, fit), 2000.0, pxPerSec * f);
    scrollSec = jmax (0.0, under - x / pxPerSec);
    updateScrollBar();
    repaint();
}

void ProjectView::zoomAll()
{
    const double laneW = jmax (100, timelineArea.getWidth() - headerW);
    pxPerSec = jlimit (0.001, 2000.0, laneW / jmax (1.0, project.endSample() / project.sampleRate * 1.03));
    scrollSec = 0.0;
    updateScrollBar();
    repaint();
}

void ProjectView::scrollTo (double sec)
{
    const double laneW = jmax (100, timelineArea.getWidth() - headerW);
    scrollSec = jlimit (0.0, jmax (0.0, hScroll.getMaximumRangeLimit() - laneW / pxPerSec), sec);
    // hai spostato tu la vista: non si torna indietro da soli finche la linea del tempo non rientra
    const double x = xFor (engine.getPosition());
    followPlay = x >= 0.0 && x <= laneW * 0.9;
    updateScrollBar();
    repaint();
}

// due dita sul touchpad o rotella: destra-sinistra nel tempo, con Cmd/Ctrl lo zoom
bool ProjectView::scrolled (const MouseEvent& e, const MouseWheelDetails& w)
{
    const float x = (float) jmax (0, e.x - headerW);
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        if (w.deltaY != 0.0f) zoomAt (std::pow (4.0, (double) w.deltaY), x);
        return true;
    }
    const bool shift = e.mods.isShiftDown();
    if (! shift && std::abs (w.deltaX) <= std::abs (w.deltaY)) return false;
    const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
    scrollTo (scrollSec - d * (w.isSmooth ? 600.0 : 300.0) / pxPerSec);
    return true;
}

//==============================================================================
void ProjectView::toggleRecord()
{
    if (engine.isRecording() || engine.isCounting()) { bStop.onClick(); return; }
    // chi registra si deve vedere: le tracce ridotte si riaprono
    bool opened = false;
    for (auto& t : project.tracks) if (t.arm && t.smallRow) { t.smallRow = false; opened = true; }
    if (opened) refreshTracks();
    if (! engine.record())
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, APP_NAME,
            TR ("Nessuna traccia pronta: arma almeno una traccia (R rossa) con un ingresso scelto, "
                              "e controlla che la frequenza della scheda sia uguale a quella del progetto."));
    updateTransportButtons();
}

void ProjectView::togglePlay()
{
    if (engine.isPlaying() || engine.isCounting()) bStop.onClick(); else bPlay.onClick();
}

void ProjectView::toggleLoop()
{
    if (! bLoop.getToggleState()) { project.loopOn = false; markDirty(); repaint(); return; }
    if (selEnd > selStart && selStart >= 0) { project.loopStart = selStart; project.loopEnd = selEnd; }
    else if (project.loopEnd <= project.loopStart)
    {
        // tra il marker prima e quello dopo il cursore
        const auto pos = engine.getPosition();
        int64 a = -1, b = -1;
        for (auto& m : project.markers) { if (m.pos <= pos) a = m.pos; else if (b < 0) b = m.pos; }
        if (a < 0 && project.markers.size() >= 2) { a = project.markers[0].pos; b = project.markers[1].pos; }
        if (a < 0 || b <= a)
        {
            bLoop.setToggleState (false, dontSendNotification);
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Loop",
                TR ("Seleziona un tratto trascinando sul righello, oppure metti due marker: il loop ripete quel tratto."));
            return;
        }
        project.loopStart = a; project.loopEnd = b;
    }
    project.loopOn = true;
    markDirty();
    repaint();
}

// loop dall'inizio della prima alla fine dell'ultima clip selezionata
void ProjectView::loopOnClips()
{
    int64 a = std::numeric_limits<int64>::max(), b = 0;
    for (auto& k : selClips)
        if (k.first < (int) project.tracks.size() && k.second < (int) project.tracks[(size_t) k.first].clips.size())
        {
            auto& c = project.tracks[(size_t) k.first].clips[(size_t) k.second];
            a = jmin (a, c.start);
            b = jmax (b, c.end());
        }
    if (b <= a) return;
    project.loopStart = a;
    project.loopEnd = b;
    project.loopOn = true;
    bLoop.setToggleState (true, dontSendNotification);
    if (! engine.isPlaying()) engine.setPosition (a);       // PLAY parte da li
    markDirty();
    repaint();
}

// seleziona le registrazioni toccate dal rettangolo
void ProjectView::selectInRubber (Rectangle<int> r)
{
    setRubberBand (r);
    selClips.clear();
    const int t0 = jmax (0, rowAt (r.getY())), t1 = jmin ((int) project.tracks.size() - 1, rowAt (r.getBottom()));
    const auto s0 = sampleFor ((float) (r.getX() - headerW)), s1 = sampleFor ((float) (r.getRight() - headerW));
    for (int t = t0; t <= t1; ++t)
        for (int i = 0; i < (int) project.tracks[(size_t) t].clips.size(); ++i)
        {
            auto& c = project.tracks[(size_t) t].clips[(size_t) i];
            if (c.end() > s0 && c.start < s1) selClips.insert ({ t, i });
        }
    repaint();
}

void ProjectView::setTracksColour (int track, bool wholePage, int colour)
{
    const int page = project.tracks[(size_t) track].page;
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        auto& t = project.tracks[(size_t) i];
        if (! t.fx && (wholePage ? t.page == page : i == track)) t.colour = colour;
    }
    markDirty();
    refreshTracks();
}

// la vista nuova riparte da dove era quella vecchia (cambio di tema)
void ProjectView::takeStateFrom (ProjectView& old)
{
    pxPerSec = old.pxPerSec;
    scrollSec = old.scrollSec;
    selStart = old.selStart; selEnd = old.selEnd;
    selTrack = old.selTrack;
    undoStack = std::move (old.undoStack);
    redoStack = std::move (old.redoStack);
    clipboard = old.clipboard;
}

void ProjectView::loopMenu()
{
    PopupMenu m;
    m.addItem (1, TR ("Loop sulla selezione del righello"), selEnd > selStart && selStart >= 0);
    PopupMenu mk;
    for (int i = 0; i + 1 < (int) project.markers.size(); ++i)
        mk.addItem (100 + i, project.markers[(size_t) i].name + "  ->  " + project.markers[(size_t) i + 1].name);
    m.addSubMenu (TR ("Loop tra due marker"), mk, project.markers.size() >= 2);
    m.addItem (2, TR ("Togli il loop"), project.loopOn);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bLoop), [this] (int r) {
        if (r == 1) { project.loopStart = selStart; project.loopEnd = selEnd; project.loopOn = true; }
        else if (r >= 100) { project.loopStart = project.markers[(size_t) r - 100].pos; project.loopEnd = project.markers[(size_t) r - 99].pos; project.loopOn = true; }
        else if (r == 2) project.loopOn = false;
        else return;
        bLoop.setToggleState (project.loopOn, dontSendNotification);
        markDirty();
        repaint();
    });
}

void ProjectView::applySoundcheck (bool on)
{
    engine.setSoundcheck (on);
    bSoundcheck.setToggleState (on, dontSendNotification);
    banner.setVisible (on);
    if (on) banner.toFront (false);
    resized();
}

void ProjectView::setSoundcheck (bool on)
{
    if (! on) { applySoundcheck (false); return; }
    bSoundcheck.setToggleState (false, dontSendNotification);
    auto* aw = new AlertWindow ("Soundcheck virtuale",
                                String::fromUTF8 ("Con il soundcheck attivo, in riproduzione al mixer arrivano le registrazioni al posto dei microfoni "
                                                  "(passando dai plugin).\nAttivarlo?"),
                                MessageBoxIconType::WarningIcon, this);
    aw->addButton (yes() + ", attiva", 1);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this] (int r) {
        if (r != 1) return;
        applySoundcheck (true);
    }), true);
}

void ProjectView::soloClick (int track, bool exclusive)
{
    if (track < 0 || track >= (int) project.tracks.size() || project.isOff (project.tracks[(size_t) track])) return;
    auto& t = project.tracks[(size_t) track];
    if (exclusive)
    {
        const bool onlyThis = t.solo && std::count_if (project.tracks.begin(), project.tracks.end(), [] (auto& x) { return x.solo; }) == 1;
        for (auto& x : project.tracks) x.setSolo (false);
        t.setSolo (! onlyThis);
    }
    else t.setSolo (! t.solo);
    engine.updateTrackFlags();
    markDirty();
    modelChanged();
}

void ProjectView::clearSolos()
{
    for (auto& t : project.tracks) t.setSolo (false);
    engine.updateTrackFlags();
    markDirty();
    modelChanged();
}

void ProjectView::switchStudio()
{
    // Bridge o Rehearsal Room <-> Studio, reversibile: le impostazioni del live restano nel progetto
    engine.stop();
    engine.setSoundcheck (false);
    const bool toStudio = project.mode != Mode::Studio;

    if (project.homeMode == Mode::Bridge && toStudio)
    {
        // fotografia di plugin ed EQ del live, per poterli rimettere al ritorno
        engine.capturePluginStates();
        Array<var> snap;
        for (auto& t : project.tracks) snap.add (Project::trackSettingsToVar (t));
        project.liveSnapshot = JSON::toString (var (snap), true);
        // nel provino si ascoltano le registrazioni: ingressi dal vivo spenti (IN si riaccende a mano)
        for (auto& t : project.tracks) t.monitor = false;
    }

    auto keepMix = std::make_shared<bool> (false);
    auto finish = [this, toStudio, keepMix] {
        project.swapMix (*keepMix);          // ogni modalita ritrova i suoi volumi
        project.mode = toStudio ? Mode::Studio : project.homeMode;
        engine.refreshOff();
        markDirty();
        engine.backupProject();
        if (onRebuild) onRebuild();
    };

    if (project.homeMode == Mode::Bridge && ! toStudio && project.liveSnapshot.isNotEmpty())
    {
        auto* aw = new AlertWindow ("Ritorno al Bridge Mixer",
                                    String::fromUTF8 ("Tenere le modifiche ai plugin e all'EQ fatte in Studio?\n\n"
                                                      "No = il live torna esattamente com'era prima del provino.\n\n"
                                                      "I volumi del live tornano com'erano. Il mix dello Studio resta salvato: lo riavrai al rientro."),
                                    MessageBoxIconType::QuestionIcon, this);
        aw->addButton ("No, torna come prima", 0, KeyPress (KeyPress::returnKey), KeyPress (KeyPress::escapeKey));
        aw->addButton (yes() + ", tieni le modifiche", 1);
        aw->enterModalState (true, ModalCallbackFunction::create ([this, finish] (int r) {
            if (r == 0)
            {
                pluginWindows.clear();
                eqWindows.clear();
        midiWindow.reset();
                auto snap = JSON::parse (project.liveSnapshot);
                if (auto* arr = snap.getArray())
                    for (int i = 0; i < arr->size() && i < (int) project.tracks.size(); ++i)
                    {
                        auto& t = project.tracks[(size_t) i];
                        const auto before = t.plugins;
                        Project::trackSettingsFromVar (arr->getReference (i), t, false, true, false);
                        for (int sl = 0; sl < kSlots; ++sl)
                        {
                            engine.unloadSlot (i, sl);
                            String err;
                            if (t.plugins[(size_t) sl].activeId().isNotEmpty() && ! t.plugins[(size_t) sl].disabled) engine.loadSlot (i, sl, err);
                        }
                    }
                engine.updateTrackFlags();
            }
            project.liveSnapshot = {};
            finish();
        }), true);
        return;
    }

    if (project.homeMode == Mode::Rehearsal && ! toStudio && project.mixDiffers())
    {
        auto* aw = new AlertWindow (TR ("Ritorno alla Rehearsal Room"),
                                    TR ("Ritrovi il mix delle prove com'era. Quello dello Studio resta salvato: lo riavrai al rientro."),
                                    MessageBoxIconType::InfoIcon, this);
        aw->addButton (TR ("Torna alle prove"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Porta i volumi dello Studio"), 2);
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([finish, keepMix] (int r) {
            if (r == 0) return;
            *keepMix = r == 2;
            finish();
        }), true);
        return;
    }
    finish();
}

//==============================================================================
void ProjectView::trackMenu (int track, Component* target)
{
    if (track < 0 || track >= (int) project.tracks.size()) return;
    auto& t = project.tracks[(size_t) track];
    PopupMenu m;
    m.addSectionHeader (t.name);
    m.addItem (1, TR ("Rinomina..."));
    if (! t.midi) m.addItem (2, t.stereo ? TR ("Rendi mono") : TR ("Rendi stereo (due ingressi)"), ! engine.isRecording());
    m.addItem (3, TR ("Sposta a sinistra / in alto"), track > 0);
    m.addItem (4, TR ("Sposta a destra / in basso"), track + 1 < (int) project.tracks.size());
    m.addItem (5, TR ("Apri EQ..."));
    if (canClean (track)) m.addItem (8, TR ("Pulisci..."), ! engine.isRecording());
    const bool pagesOn = project.mode == Mode::Rehearsal || (project.mode == Mode::Bridge && project.pages.size() > 0);
    if (! t.fx)
    {
        PopupMenu c1, c2, ic;
        look::addColourItems (c1, 1000, t.colour);
        m.addSubMenu (TR ("Colore"), c1);
        if (pagesOn)
        {
            look::addColourItems (c2, 1100, -1);
            m.addSubMenu ("Colore di tutta la pagina \"" + project.pageName (t.page) + "\"", c2);
        }
        look::addIconItems (ic, 1200, t);
        m.addSubMenu (TR ("Icona"), ic);
    }
    if (pagesOn)
    {
        PopupMenu pg;
        int maxPage = jmax (0, project.pages.size() - 1);
        for (auto& x : project.tracks) maxPage = jmax (maxPage, x.page);
        for (int p = 0; p <= maxPage + (project.mode == Mode::Rehearsal ? 1 : 0); ++p)
        {
            int count = 0;
            for (auto& x : project.tracks) if (x.page == p) ++count;
            const bool full = project.tracksPerPage > 0 && count >= project.tracksPerPage && t.page != p;
            pg.addItem (100 + p, (p > maxPage ? TR ("Nuova: ") : "") + project.pageName (p) + " (" + String (count) + ")"
                        + (full ? TR (" piena") : ""), ! full, t.page == p);
        }
        m.addSubMenu ("Sposta in pagina", pg);
    }
    m.addSeparator();
    if (project.mode == Mode::Studio)
    {
        // la vista ridotta vale solo dove apri il menu: timeline o mixer
        const bool inMix = target != nullptr && mixer->isParentOf (target);
        const int k = inMix ? 30 : 20;
        PopupMenu v;
        v.addItem (k, (inMix ? t.smallStrip : t.smallRow) ? TR ("Riapri questa traccia") : TR ("Riduci questa traccia"));
        v.addItem (k + 1, TR ("Riduci le tracce vuote"));
        v.addItem (k + 2, TR ("Riduci tutte tranne questa"));
        v.addItem (k + 3, TR ("Riapri tutte"));
        m.addSubMenu (inMix ? TR ("Vista ridotta nel mixer") : TR ("Vista ridotta nella timeline"), v);
        m.addItem (26, t.off ? TR ("Riattiva traccia") : TR ("Disattiva traccia (non suona e non consuma CPU)"), ! engine.isRecording());
        m.addSeparator();
    }
    m.addItem (9, TR ("Elimina traccia..."), ! engine.isRecording());
    selTrack = track;
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [this, track] (int r) { trackPicked (track, r); });
}

void ProjectView::trackPicked (int track, int r)
{
        if (track < 0 || track >= (int) project.tracks.size()) return;
        auto& tk = project.tracks[(size_t) track];
        if (r == 1)
        {
            auto* aw = new AlertWindow (TR ("Traccia"), TR ("Nome della traccia:"), MessageBoxIconType::NoIcon, this);
            aw->addTextEditor ("n", tk.name);
            aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
            aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, track] (int res) {
                auto n = aw->getTextEditorContents ("n").trim();
                if (res == 1 && n.isNotEmpty() && track < (int) project.tracks.size()) { project.tracks[(size_t) track].name = n; markDirty(); modelChanged(); }
            }), true);
        }
        else if (r == 2) { tk.stereo = ! tk.stereo; engine.updateTrackFlags(); markDirty(); refreshTracks(); }
        else if (r == 3 || r == 4)
        {
            const int to = r == 3 ? track - 1 : track + 1;
            engine.stop();
            closePluginEditors (track);
            closePluginEditors (to);
            eqWindows.clear();
        midiWindow.reset();
            std::swap (project.tracks[(size_t) track], project.tracks[(size_t) to]);
            undoStack.clear(); redoStack.clear();       // le fotografie delle clip sono in ordine di traccia
            engine.moveTrackChain (track, to);
            engine.rebuild();
            selTrack = to;
            markDirty();
            refreshTracks();
        }
        else if (r == 5) openEqEditor (track);
        else if (r == 8) showClean (track);
        else if (r == 26) setTrackOff (track, ! tk.off);
        else if (r >= 20 && r < 34)
        {
            const bool inMix = r >= 30;
            const int what = r % 10;
            auto& mine = inMix ? tk.smallStrip : tk.smallRow;
            if (what == 0) mine = ! mine;
            else
                for (int i = 0; i < (int) project.tracks.size(); ++i)
                {
                    auto& x = project.tracks[(size_t) i];
                    auto& s = inMix ? x.smallStrip : x.smallRow;
                    if (what == 1 && x.clips.empty() && ! x.fx) s = true;
                    if (what == 2) s = i != track;
                    if (what == 3) s = false;
                }
            markDirty();
            refreshTracks();
        }
        else if (r >= 1200)
        {
            const auto keys = look::iconKeys();
            tk.icon = r == 1200 ? String() : r == 1201 ? String ("no") : keys[r - 1202];
            markDirty();
            refreshTracks();
        }
        else if (r >= 1000) setTracksColour (track, r >= 1100, r % 100);
        else if (r >= 100) { tk.page = r - 100; markDirty(); refreshTracks(); }
        else if (r == 9) { selTrack = track; deleteSelectedTrack(); }
}

void ProjectView::newTrackMenu (Component* target)
{
    PopupMenu m;
    m.addItem (1, TR ("Nuova traccia audio"));
    m.addItem (2, TR ("Nuova traccia stereo"));
    m.addItem (3, TR ("Nuova traccia MIDI"));
    auto sp = Component::SafePointer<ProjectView> (this);
    // la traccia nuova ricostruisce il mixer: si fa a menu chiuso
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [sp] (int r) {
        if (r > 0) MessageManager::callAsync ([sp, r] { if (sp != nullptr && ! sp->engine.isRecording()) sp->addTrack (r == 3, r == 2); });
    });
}

void ProjectView::addTrack (bool midi, bool stereo)
{
    Track t;
    const int n = (int) project.tracks.size();
    t.name = (midi ? "MIDI " : TR ("Traccia ")) + String (n + 1);
    project.setupTrackForMode (t, n);
    t.midi = midi;
    t.stereo = stereo && ! midi;
    if (midi) { t.input = -1; t.arm = false; t.monitor = project.mode != Mode::Studio; }
    if (project.mode == Mode::Rehearsal)
    {
        // va nella pagina attiva, se c'e posto, altrimenti nella prima libera
        t.page = project.currentPage;
        auto countIn = [this] (int p) { int c = 0; for (auto& x : project.tracks) if (x.page == p) ++c; return c; };
        while (project.tracksPerPage > 0 && countIn (t.page) >= project.tracksPerPage) ++t.page;
    }
    if (project.mode == Mode::Bridge && project.pages.size() > 0)
        t.page = project.pageAll ? project.pages.size() - 1 : project.currentPage;
    project.tracks.push_back (t);
    engine.addTrackChain();
    engine.rebuild();
    markDirty();
    selTrack = (int) project.tracks.size() - 1;
    refreshTracks();
    viewport.setViewPosition (0, rowsHolder.getHeight());
}

void ProjectView::addMarker() { addMarker (engine.getPosition()); }

void ProjectView::addMarker (int64 pos)
{
    project.markers.push_back ({ "Marker " + String ((int) project.markers.size() + 1), pos });
    std::sort (project.markers.begin(), project.markers.end(), [] (const Marker& a, const Marker& b) { return a.pos < b.pos; });
    markDirty();
    repaint();
}

void ProjectView::deleteSelectedTrack()
{
    if (selTrack < 0 || selTrack >= (int) project.tracks.size()) return;
    const auto& t = project.tracks[(size_t) selTrack];
    String msg = TR ("Eliminare la traccia \"") + t.name + "\"?";
    if (! t.clips.empty()) msg << TR ("\nVerranno eliminate anche le sue ") << (int) t.clips.size() << TR (" registrazioni.");
    auto* aw = new AlertWindow (TR ("Elimina traccia"), msg, MessageBoxIconType::QuestionIcon, this);
    aw->addButton (yes() + TR (", elimina"), 1);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    const int idx = selTrack;
    aw->enterModalState (true, ModalCallbackFunction::create ([this, idx] (int r) {
        if (r != 1 || idx >= (int) project.tracks.size()) return;
        engine.stop();
        pluginWindows.clear();
        eqWindows.clear();
        midiWindow.reset();
        if (project.tracks[(size_t) idx].fx)
        {
            const int id = project.tracks[(size_t) idx].fxId;
            for (auto& t : project.tracks)
                t.sends.erase (std::remove_if (t.sends.begin(), t.sends.end(), [id] (const FxSend& m) { return m.fxId == id; }), t.sends.end());
        }
        project.tracks.erase (project.tracks.begin() + idx);
        engine.removeTrackChain (idx);
        engine.rebuild();
        markDirty();
        undoStack.clear(); redoStack.clear();
        refreshTracks();
    }), true);
}

//==============================================================================
// Modifiche delle registrazioni (con annulla e ripeti)
void ProjectView::pushUndo()
{
    Snapshot s;
    for (auto& t : project.tracks) s.push_back (t.clips);
    undoStack.push_back (std::move (s));
    if (undoStack.size() > 60) undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void ProjectView::undoClips (bool again)
{
    if (busy()) return;
    // dal vivo solo da fermo: rimettere una clip durante il play cambierebbe quello che arriva al mixer
    if (! isStudio() && (engine.isPlaying() || engine.isSoundcheck()))
    {
        showNote (String::fromUTF8 ("Annulla riguarda le registrazioni e funziona da fermo, senza PLAY e SOUNDCHECK"));
        return;
    }
    if (again) redo(); else undo();
}

void ProjectView::rememberFiles()
{
    for (auto& t : project.tracks) for (auto& c : t.clips) knownFiles.insert (c.file);
}

void ProjectView::keepNewClips()
{
    for (size_t i = 0; i < project.tracks.size(); ++i)
        for (auto& c : project.tracks[i].clips)
            if (knownFiles.count (c.file) == 0)
                for (auto* stack : { &undoStack, &redoStack })
                    for (auto& s : *stack) if (i < s.size()) s[i].push_back (c);
    rememberFiles();
}

void ProjectView::undo()
{
    if (undoStack.empty() || engine.isRecording()) return;
    Snapshot cur;
    for (auto& t : project.tracks) cur.push_back (t.clips);
    redoStack.push_back (std::move (cur));
    auto s = undoStack.back();
    undoStack.pop_back();
    for (size_t i = 0; i < project.tracks.size() && i < s.size(); ++i) project.tracks[i].clips = s[i];
    selClips.clear();
    clipsEdited();
}

void ProjectView::redo()
{
    if (redoStack.empty() || engine.isRecording()) return;
    Snapshot cur;
    for (auto& t : project.tracks) cur.push_back (t.clips);
    undoStack.push_back (std::move (cur));
    auto s = redoStack.back();
    redoStack.pop_back();
    for (size_t i = 0; i < project.tracks.size() && i < s.size(); ++i) project.tracks[i].clips = s[i];
    selClips.clear();
    clipsEdited();
}

void ProjectView::clipsEdited()
{
    rememberFiles();
    engine.rebuild();
    markDirty();
    updateScrollBar();
    repaint();
}

void ProjectView::copySelection (bool cut)
{
    if (selClips.empty()) return;
    clipboard.clear();
    int firstTrack = 1 << 30;
    int64 firstStart = std::numeric_limits<int64>::max();
    for (auto& k : selClips) { firstTrack = jmin (firstTrack, k.first); firstStart = jmin (firstStart, project.tracks[(size_t) k.first].clips[(size_t) k.second].start); }
    for (auto& k : selClips)
    {
        auto c = project.tracks[(size_t) k.first].clips[(size_t) k.second];
        c.start -= firstStart;
        clipboard.push_back ({ k.first - firstTrack, c });
    }
    if (cut) deleteSelectedClips();
}

void ProjectView::paste (int64 where)
{
    if (clipboard.empty() || engine.isRecording()) return;
    pushUndo();
    const auto at = where >= 0 ? where : snapped (engine.getPosition(), ModifierKeys::currentModifiers);
    selClips.clear();
    for (auto& cc : clipboard)
    {
        const int t = selTrack + cc.trackDelta;
        if (t < 0 || t >= (int) project.tracks.size() || project.tracks[(size_t) t].midi != cc.clip.midi) continue;
        auto c = cc.clip;
        c.start += at;
        project.tracks[(size_t) t].clips.push_back (c);
        selClips.insert ({ t, (int) project.tracks[(size_t) t].clips.size() - 1 });
    }
    clipsEdited();
}

void ProjectView::duplicateSelection()
{
    if (selClips.empty() || engine.isRecording()) return;
    pushUndo();
    int64 a = std::numeric_limits<int64>::max(), b = 0;
    for (auto& k : selClips) { auto& c = project.tracks[(size_t) k.first].clips[(size_t) k.second]; a = jmin (a, c.start); b = jmax (b, c.end()); }
    std::set<std::pair<int, int>> fresh;
    for (auto& k : selClips)
    {
        auto& clips = project.tracks[(size_t) k.first].clips;
        auto c = clips[(size_t) k.second];
        c.start += b - a;
        clips.push_back (c);
        fresh.insert ({ k.first, (int) clips.size() - 1 });
    }
    selClips = fresh;
    clipsEdited();
}

// voci del tasto destro (o dito tenuto premuto) comuni a clip e spazio vuoto
void ProjectView::clipActions (PopupMenu& m, int64)
{
    const bool ok = ! engine.isRecording(), sel = ! selClips.empty();
    if (isStudio())
    {
        if (sel)
        {
            m.addItem (501, TR ("Taglia"), ok);
            m.addItem (502, TR ("Copia"));
        }
        m.addItem (503, TR ("Incolla qui"), ok && ! clipboard.empty());
        if (sel)
        {
            m.addItem (504, TR ("Duplica"), ok);
            m.addItem (505, TR ("Dividi qui"), ok);
           #if ! PALCO_STUDIO_FREE
            const auto& first = project.tracks[(size_t) selClips.begin()->first].clips[(size_t) selClips.begin()->second];
            if (! first.midi) m.addItem (509, TR ("Gain...") + (first.gainDb != 0.0f ? "  " + String (first.gainDb > 0 ? "+" : "") + String (first.gainDb, 1) + " dB" : String()), ok);
           #endif
        }
    }
    m.addItem (506, TR ("Marker qui"));
    m.addItem (507, TR ("Vedi tutto il progetto"));
    if (sel && canClean (selClips.begin()->first)) { m.addSeparator(); m.addItem (508, TR ("Pulisci..."), ok); }
}

void ProjectView::clipAction (int id, int64 at)
{
    if (id == 501) copySelection (true);
    if (id == 502) copySelection (false);
    if (id == 503) paste (at);
    if (id == 504) duplicateSelection();
    if (id == 505) splitAt (at);
    if (id == 506) addMarker (at);
    if (id == 507) zoomAll();
   #if ! PALCO_STUDIO_FREE
    if (id == 509 && ! selClips.empty()) showClipGain();
   #endif
    if (id == 508 && ! selClips.empty()) showClean (selClips.begin()->first);
}

void ProjectView::splitAtPlayhead() { splitAt (snapped (engine.getPosition(), ModifierKeys::currentModifiers)); }

void ProjectView::splitAt (int64 at)
{
    if (engine.isRecording()) return;
    std::vector<std::pair<int, int>> targets (selClips.begin(), selClips.end());
    if (targets.empty() && selTrack >= 0 && selTrack < (int) project.tracks.size())
        for (int i = 0; i < (int) project.tracks[(size_t) selTrack].clips.size(); ++i) targets.push_back ({ selTrack, i });
    bool any = false;
    for (auto& k : targets)
    {
        auto& c = project.tracks[(size_t) k.first].clips[(size_t) k.second];
        if (at > c.start + 32 && at < c.end() - 32) any = true;
    }
    if (! any) return;
    pushUndo();
    // dal fondo per non spostare gli indici
    std::sort (targets.begin(), targets.end(), [] (auto& a, auto& b) { return a > b; });
    for (auto& k : targets)
    {
        auto& clips = project.tracks[(size_t) k.first].clips;
        auto c = clips[(size_t) k.second];
        if (! (at > c.start + 32 && at < c.end() - 32)) continue;
        Clip left = c, right = c;
        left.length = at - c.start;
        left.fadeOut = 0;
        left.fadeIn = jmin (left.fadeIn, left.length);
        right.start = at;
        right.offset = c.offset + (at - c.start);
        right.length = c.end() - at;
        right.fadeIn = 0;
        right.fadeOut = jmin (right.fadeOut, right.length);
        clips[(size_t) k.second] = left;
        clips.push_back (right);
    }
    selClips.clear();
    clipsEdited();
}

void ProjectView::deleteSelectedClips()
{
    if (selClips.empty() || engine.isRecording()) return;
    auto doDelete = [this] {
        pushUndo();
        std::vector<std::pair<int, int>> v (selClips.begin(), selClips.end());
        std::sort (v.begin(), v.end(), [] (auto& a, auto& b) { return a > b; });
        for (auto& k : v)
            if (k.first < (int) project.tracks.size() && k.second < (int) project.tracks[(size_t) k.first].clips.size())
                project.tracks[(size_t) k.first].clips.erase (project.tracks[(size_t) k.first].clips.begin() + k.second);
        selClips.clear();
        clipsEdited();
    };
    if (isStudio()) { doDelete(); return; }
    auto* aw = new AlertWindow (TR ("Elimina registrazione"),
                                TR ("Eliminare ") + String ((int) selClips.size()) + (selClips.size() == 1 ? TR (" registrazione?") : TR (" registrazioni?")),
                                MessageBoxIconType::QuestionIcon, this);
    aw->addButton (yes() + TR (", elimina"), 1);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([doDelete] (int r) { if (r == 1) doDelete(); }), true);
}

//==============================================================================
// Griglia
int64 ProjectView::snapped (int64 sample, const ModifierKeys& mods) const
{
    sample = jmax ((int64) 0, sample);
    if (! isStudio() || ! project.gridSnap || mods.isAltDown()) return sample;
    return project.nearestGrid (sample);
}

void ProjectView::drawGrid (Graphics& g, float laneX, float width, float y1, float y2) const
{
    // misure marcate, battiti piu leggeri, sottomultipli sempre piu sottili.
    // Le linee troppo fitte per lo zoom attuale spariscono.
    const double px = pxPerSec / project.sampleRate;          // pixel per campione
    const double bar = project.barSamples(), beat = project.gridStep (2);
    if (bar * px <= 0.0) return;
    int every = 1;
    while (bar * every * px < 14.0) every *= 2;
    int div = project.gridDiv;
    while (div > 0 && project.gridStep (div) * px < 9.0) --div;
    const double step = project.gridStep (div);
    const double from = scrollSec * project.sampleRate;
    auto line = [&] (double pos, float w, float alpha)
    {
        const float x = laneX + (float) ((pos - from) * px);
        g.setColour (col::line (alpha * (col::theme == 0 ? 0.42f : 0.6f)));
        g.fillRect (x - w * 0.25f, y1, w * 0.5f + 0.25f, y2 - y1);
    };
    const int64 first = (int64) std::floor (from / bar);
    for (int64 b = first - first % every; ; b += every)
    {
        const double b0 = (double) b * bar;
        if (laneX + (b0 - from) * px > width) break;
        line (b0, 2.0f, 0.26f);
        if (every > 1 || div == 0) continue;
        for (int k = 1; k * step < bar - 1.0; ++k)
        {
            const double in = k * step;
            const double q = in / beat;
            if (std::abs (q - std::round (q)) < 1e-4) line (b0 + in, 1.0f, 0.15f);
            else if (div == 3 || k % 2 == 0)          line (b0 + in, 0.75f, 0.09f);
            else                                      line (b0 + in, 0.5f, 0.07f);
        }
    }
}

int64 ProjectView::clipFileLength (const Clip& c)
{
    if (c.midi) return std::numeric_limits<int64>::max() / 4;      // dopo l'ultima nota c'e solo silenzio
    auto it = fileLengths.find (c.file);
    if (it != fileLengths.end()) return it->second;
    std::unique_ptr<AudioFormatReader> r (engine.formats.createReaderFor (project.clipFile (c)));
    if (r == nullptr) return c.offset + c.length;
    return fileLengths[c.file] = r->lengthInSamples;
}

void ProjectView::showNote (const String& text)
{
    note.setText (text, dontSendNotification);
    note.setVisible (true);
    note.toFront (false);
    noteTicks = uiHz * 7;
}

//==============================================================================
// Importazione di file audio (Studio)
bool ProjectView::isInterestedInFileDrag (const StringArray& files)
{
    if (! isStudio() || engine.isRecording() || engine.isCounting()) return false;
    for (auto& f : files) if (AudioImporter::canImport (File (f))) return true;
   #if PALCO_STUDIO_FREE
    for (auto& f : files) if (File (f).hasFileExtension ("mid;midi")) return true;
   #endif
    return false;
}

void ProjectView::fileDragMove (const StringArray&, int x, int y)
{
    // mostra dove andra la clip; sotto l'ultima traccia ne nasce una nuova
    if (! timelineArea.isVisible() || ! timelineArea.getBounds().contains (x, y)) { setRubberBand ({}); return; }
    auto pt = rowsHolder.getLocalPoint (this, Point<int> (x, y));
    const int row = jlimit (0, (int) rows.size(), rowAt (pt.y));
    const int sx = headerW + (int) xFor (snapped (sampleFor ((float) jmax (0, pt.x - headerW)), ModifierKeys::currentModifiers));
    setRubberBand ({ sx, rowY (row) + 3, 120, (row < (int) rows.size() ? heightOf (row) : rowH()) - 8 });
}

void ProjectView::filesDropped (const StringArray& files, int x, int y)
{
    setRubberBand ({});
    if (! timelineArea.isVisible() || ! timelineArea.getBounds().contains (x, y))
    {
        showNote (TR ("Per importare trascina il file sulla timeline, sopra una traccia audio"));
        return;
    }
    auto pt = rowsHolder.getLocalPoint (this, Point<int> (x, y));
    const int row = rowAt (pt.y);
    const auto at = snapped (sampleFor ((float) jmax (0, pt.x - headerW)), ModifierKeys::currentModifiers);
    std::vector<File> list;
    for (auto& f : files) if (AudioImporter::canImport (File (f))) list.push_back (File (f));
   #if PALCO_STUDIO_FREE
    if (list.empty())
        for (auto& f : files)
            if (File (f).hasFileExtension ("mid;midi")) { importMidi (File (f), row >= 0 && row < (int) project.tracks.size() ? row : -1, at); return; }
   #endif
    if (list.empty()) return;
    int track = row >= 0 && row < (int) project.tracks.size() ? row : -1;
    if (track >= 0 && (project.tracks[(size_t) track].midi || project.tracks[(size_t) track].fx))
    {
        showNote (TR ("Qui non va audio: trascina il file su una traccia audio, o sotto le tracce per crearne una nuova"));
        return;
    }
    importFiles (list, track, at);
}

void ProjectView::chooseImport (int track, int64 at)
{
    chooser = std::make_unique<FileChooser> (TR ("Importa audio"), File::getSpecialLocation (File::userMusicDirectory), AudioImporter::wildcard());
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
        [this, track, at] (const FileChooser& fc) {
            std::vector<File> list;
            for (auto& f : fc.getResults()) if (f.existsAsFile()) list.push_back (f);
            if (! list.empty() && track < (int) project.tracks.size()) importFiles (list, track, at);
        });
}

void ProjectView::importFiles (std::vector<File> files, int track, int64 at)
{
    auto q = std::make_shared<ImportQueue>();
    q->files = std::move (files);
    q->track = track;
    q->at = at;
    if (q->files.size() == 1) { importNext (q); return; }
    // piu file insieme: decide l'utente
    auto* aw = new AlertWindow (TR ("Importa ") + String ((int) q->files.size()) + TR (" file"), TR ("Dove li metto?"), MessageBoxIconType::QuestionIcon, this);
    aw->addButton (TR ("Una traccia nuova per ogni file"), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Uno dopo l'altro"), 2);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this, q] (int r) {
        if (r == 0) return;
        q->eachNew = r == 1;
        importNext (q);
    }), true);
}

void ProjectView::importNext (std::shared_ptr<ImportQueue> q)
{
    if (q->files.empty()) return;
    auto f = q->files.front();
    q->files.erase (q->files.begin());
    auto info = std::make_shared<AudioImporter::Info>();
    auto sp = Component::SafePointer<ProjectView> (this);
    auto after = [sp, q, f, info] (bool cancelled) {
        if (sp == nullptr) { info->decoded.deleteFile(); return; }
        if (cancelled) { if (info->decoded != File()) info->decoded.deleteFile(); return; }
        if (! info->ok)
        {
            Diag::error ("Import non riuscito: " + f.getFileName());
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Importa audio"), AudioImporter::cannotOpenText (f));
            sp->importNext (q);
            return;
        }
        sp->importAsk (q, f, *info);
    };
   #if JUCE_WINDOWS
    if (f.hasFileExtension ("m4a;aac;mp4"))
    {
        (new WorkJob (TR ("Lettura di ") + f.getFileName(), [this, f, info] (AudioImporter::Progress p) { *info = AudioImporter::inspect (engine.formats, f, p); }, after))->launchThread();
        return;
    }
   #endif
    *info = AudioImporter::inspect (engine.formats, f);
    after (false);
}

void ProjectView::importAsk (std::shared_ptr<ImportQueue> q, File f, AudioImporter::Info info)
{
    const bool newTrack = q->eachNew || q->track < 0;
    if (info.channels < 2 || newTrack || q->track >= (int) project.tracks.size() || project.tracks[(size_t) q->track].stereo)
    {
        importRun (q, f, info, AudioImporter::AsIs, false);
        return;
    }
    auto* aw = new AlertWindow (TR ("File stereo su traccia mono"),
                                "\"" + f.getFileName() + TR ("\" \xc3\xa8 stereo, la traccia \"") + project.tracks[(size_t) q->track].name
                                + TR ("\" \xc3\xa8 mono.\nCosa faccio?"), MessageBoxIconType::QuestionIcon, this);
    aw->addComboBox ("c", { TR ("Rendi stereo la traccia"), TR ("Converti in mono (somma dei due canali)"), TR ("Usa solo il canale sinistro"),
                            TR ("Usa solo il canale destro"), TR ("Crea due tracce: L e R") });
    aw->addButton (TR ("Importa"), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, q, f, info] (int r) {
        const int c = aw->getComboBoxComponent ("c")->getSelectedItemIndex();
        if (r != 1) { if (info.decoded != File()) info.decoded.deleteFile(); importNext (q); return; }
        const AudioImporter::Channels modes[] = { AudioImporter::AsIs, AudioImporter::MonoSum, AudioImporter::LeftOnly,
                                                  AudioImporter::RightOnly, AudioImporter::SplitLR };
        importRun (q, f, info, modes[jlimit (0, 4, c)], c == 0);
    }), true);
}

void ProjectView::importRun (std::shared_ptr<ImportQueue> q, File f, AudioImporter::Info info, AudioImporter::Channels mode, bool makeStereo)
{
    auto res = std::make_shared<AudioImporter::Result>();
    auto sp = Component::SafePointer<ProjectView> (this);
    const bool conv = std::abs (info.rate - project.sampleRate) >= 0.5;
    (new WorkJob ((conv ? TR ("Importo e converto ") : TR ("Importo ")) + f.getFileName(),
        [this, f, info, mode, res] (AudioImporter::Progress p) { *res = AudioImporter::import (engine.formats, project, f, info, mode, p); },
        [sp, q, f, info, mode, makeStereo, res] (bool) {
            if (info.decoded != File()) info.decoded.deleteFile();
            if (sp == nullptr) return;
            if (! res->ok)
            {
                if (res->error.isEmpty()) return;      // annullato
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Importa audio"), res->error);
                return;
            }
            sp->importPlace (q, f, info, mode, makeStereo, *res);
        }))->launchThread();
}

int ProjectView::addImportTrack (const String& name, bool stereo, float pan)
{
    Track t;
    project.setupTrackForMode (t, (int) project.tracks.size());
    t.name = name;
    t.stereo = stereo;
    t.pan = pan;
    t.input = -1;
    t.arm = t.monitor = false;
    project.tracks.push_back (t);
    engine.addTrackChain();
    engine.rebuild();
    return (int) project.tracks.size() - 1;
}

void ProjectView::importPlace (std::shared_ptr<ImportQueue> q, File f, AudioImporter::Info info, AudioImporter::Channels mode,
                               bool makeStereo, AudioImporter::Result res)
{
    const auto name = f.getFileNameWithoutExtension();
    std::vector<int> targets;
    bool structure = false;
    if (mode == AudioImporter::SplitLR)
    {
        // L tutto a sinistra e R tutto a destra: insieme suonano come il file originale
        targets.push_back (addImportTrack (name + " L", false, -1.0f));
        targets.push_back (addImportTrack (name + " R", false, 1.0f));
        structure = true;
    }
    else if (q->eachNew || q->track < 0 || q->track >= (int) project.tracks.size())
    {
        targets.push_back (addImportTrack (name, info.channels > 1, 0.0f));
        if (! q->eachNew) q->track = targets[0];       // i file successivi seguono qui
        structure = true;
    }
    else
    {
        targets.push_back (q->track);
        if (makeStereo) { project.tracks[(size_t) q->track].stereo = true; engine.updateTrackFlags(); structure = true; }
    }
    if (structure) refreshTracks();
    pushUndo();
    selClips.clear();
    for (size_t i = 0; i < targets.size(); ++i)
    {
        Clip c;
        c.file = res.files[(int) i];
        c.start = q->at;
        c.length = res.length;
        auto& clips = project.tracks[(size_t) targets[i]].clips;
        clips.push_back (c);
        selClips.insert ({ targets[i], (int) clips.size() - 1 });
    }
    selTrack = targets[0];
    if (! q->eachNew) q->at += res.length;
    clipsEdited();
    if (structure) viewport.setViewPosition (0, jmax (0, rowY (targets.back() + 1) - viewport.getHeight()));

    auto khz = [] (double r) { return String (r / 1000.0, std::fmod (r, 1000.0) == 0.0 ? 0 : 1).replaceCharacter ('.', lang::decimal()); };
    String msg = TR ("Importato: ") + f.getFileName();
    if (std::abs (info.rate - project.sampleRate) >= 0.5) msg << TR ("   -   convertito da ") << khz (info.rate) << " a " << khz (project.sampleRate) << " kHz";
    if (info.channels > 2) msg << TR ("   -   usati i primi 2 canali su ") << info.channels;
    showNote (msg);
    importNext (q);
}

//==============================================================================
void ProjectView::openPluginEditor (int track, int slot)
{
    auto* p = engine.getPlugin (track, slot);
    if (p == nullptr) return;
    for (auto* w : pluginWindows)
        if (w->proc == p) { w->toFront (true); return; }
    auto title = project.tracks[(size_t) track].name + String::fromUTF8 (" \xc2\xb7 ") + project.tracks[(size_t) track].plugins[(size_t) slot].activeName();
    auto* w = pluginWindows.add (new PluginWindow (*this, *p, track, slot, title));
    w->toFront (true);
    keepWindowsOnTop();
}

void ProjectView::closePluginEditors (int track)
{
    for (int i = pluginWindows.size(); --i >= 0;)
        if (pluginWindows[i]->track == track) pluginWindows.remove (i);
}

void ProjectView::closePluginWindow (PluginWindow* w)
{
    auto sp = Component::SafePointer<ProjectView> (this);
    MessageManager::callAsync ([sp, w] {
        if (sp == nullptr || ! sp->pluginWindows.contains (w)) return;
        const int t = w->track, s = w->slot;
        sp->pluginWindows.removeObject (w);
        if (sp->engine.isRecording() || t >= (int) sp->project.tracks.size()) return;
        auto& slot = sp->project.tracks[(size_t) t].plugins[(size_t) s];
        const auto before = slot.activeState();
        sp->engine.capturePluginState (t, s);
        if (slot.activeState() != before) sp->markDirty();
    });
}

void ProjectView::openEqEditor (int track)
{
    if (track < 0 || track >= (int) project.tracks.size()) return;
    for (auto* w : eqWindows) if (w->track == track) { w->toFront (true); return; }
    eqWindows.add (new EqWindow (*this, track));
    keepWindowsOnTop();
}

#if PALCO_STUDIO_FREE
void ProjectView::openMidiEditor (int track, int clip)
{
    if (busy() || track < 0 || track >= (int) project.tracks.size()) return;
    if (clip < 0 || clip >= (int) project.tracks[(size_t) track].clips.size() || ! project.tracks[(size_t) track].clips[(size_t) clip].midi) return;
    if (midiWindow != nullptr)
        if (auto* ed = dynamic_cast<MidiEditor*> (midiWindow->getContentComponent()))
            if (ed->trackIndex() == track && ed->clipIndex() == clip) { midiWindow->toFront (true); return; }
    midiWindow.reset();
    midiWindow = std::make_unique<MidiWindow> (*this, track, clip);
    keepWindowsOnTop();
}

// clip vuota di una battuta, sulla battuta del punto scelto
void ProjectView::newMidiClip (int track, int64 at)
{
    if (busy() || track < 0 || track >= (int) project.tracks.size() || ! project.tracks[(size_t) track].midi) return;
    const double bar = project.barSamples();
    const auto b = (int64) std::floor ((double) jmax ((int64) 0, at) / bar + 1e-6);
    Clip c;
    c.midi = true;
    c.start = (int64) std::llround ((double) b * bar);
    c.length = (int64) std::llround ((double) (b + 1) * bar) - c.start;
    auto& clips = project.tracks[(size_t) track].clips;
    // se li c'e gia una clip, si apre quella
    for (int i = 0; i < (int) clips.size(); ++i)
        if (at >= clips[(size_t) i].start && at < clips[(size_t) i].end()) { openMidiEditor (track, i); return; }
    for (auto& o : clips) if (o.start > c.start && o.start < c.end()) c.length = o.start - c.start;
    for (auto& o : clips) if (o.start <= c.start && o.end() > c.start) { c.length -= o.end() - c.start; c.start = o.end(); }
    if (c.length < 256 || ! MidiEditor::writeNotes (engine, project, c, {}, {})) return;
    pushUndo();
    clips.push_back (c);
    selClips.clear();
    selClips.insert ({ track, (int) clips.size() - 1 });
    clipsEdited();
    openMidiEditor (track, (int) clips.size() - 1);
}

void ProjectView::chooseMidi (int track, int64 at)
{
    chooser = std::make_unique<FileChooser> (TR ("Importa file MIDI"), File::getSpecialLocation (File::userMusicDirectory), "*.mid;*.midi;*.MID");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, track, at] (const FileChooser& fc) {
        if (fc.getResult().existsAsFile()) importMidi (fc.getResult(), track, at);
    });
}

static bool readMidi (const File& f, MidiFile& mf, double& bpm, int& num, int& den)
{
    FileInputStream in (f);
    if (! in.openedOk() || ! mf.readFrom (in) || mf.getTimeFormat() == 0) return false;
    bpm = 0.0; num = den = 0;
    MidiMessageSequence t, s;
    mf.findAllTempoEvents (t);
    mf.findAllTimeSigEvents (s);
    if (t.getNumEvents() > 0) { const double sec = t.getEventPointer (0)->message.getTempoSecondsPerQuarterNote(); if (sec > 0.0) bpm = 60.0 / sec; }
    if (s.getNumEvents() > 0) s.getEventPointer (0)->message.getTimeSignatureInfo (num, den);
    return true;
}

void ProjectView::importMidi (const File& f, int track, int64 at)
{
    if (busy()) return;
    MidiFile mf;
    double bpm; int num, den;
    if (! readMidi (f, mf, bpm, num, den))
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Importa file MIDI"), "\"" + f.getFileName() + "\"\n\n" + TR ("Questo file MIDI non si apre."));
        return;
    }
    if (mf.getTimeFormat() < 0 || bpm <= 0.0 || std::abs (bpm - project.bpm) < 0.02) { placeMidi (f, track, at, false); return; }
    // tempi diversi: decide l'utente
    auto tempo = [] (double b) { return String (b, std::abs (b - std::round (b)) < 0.005 ? 0 : 2) + " BPM"; };
    auto* aw = new AlertWindow (TR ("Tempo diverso"), "\"" + f.getFileName() + "\": " + tempo (bpm) + "\n" + TR ("Progetto") + ": " + tempo (project.bpm) + "\n\n" + TR ("Cosa faccio?"),
                                MessageBoxIconType::QuestionIcon, this);
    aw->addButton (TR ("Adatta il file al progetto"), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Porta il progetto a") + " " + tempo (bpm), 2);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this, f, track, at] (int r) { if (r > 0) placeMidi (f, track, at, r == 2); }), true);
}

void ProjectView::placeMidi (const File& f, int track, int64 at, bool fileTempo)
{
    MidiFile mf;
    double bpm; int num, den;
    if (! readMidi (f, mf, bpm, num, den)) return;
    if (fileTempo)
    {
        project.bpm = jlimit (20.0, 400.0, bpm);
        if (num > 0 && num <= 32 && den > 0 && den <= 32) { project.sigNum = num; project.sigDen = den; }
        bpmEd.setText (String (project.bpm, project.bpm == std::floor (project.bpm) ? 0 : 2), false);
        sigEd.setText (String (project.sigNum) + "/" + String (project.sigDen), false);
    }
    // un gruppo per traccia del file; nei file con una traccia sola, uno per canale
    struct Group { String name; std::vector<MidiEditor::Note> notes; std::vector<std::pair<int64, MidiMessage>> others; };
    std::vector<Group> groups;
    const bool seconds = mf.getTimeFormat() < 0;
    if (seconds) mf.convertTimestampTicksToSeconds();
    const double k = seconds ? project.sampleRate : project.sampleRate * 60.0 / project.bpm / (double) mf.getTimeFormat();
    int withNotes = 0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (auto* e : *mf.getTrack (t)) if (e->message.isNoteOn()) { ++withNotes; break; }
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        MidiMessageSequence seq (*mf.getTrack (t));
        seq.updateMatchedPairs();
        String name;
        std::map<int, Group> by;
        for (auto* e : seq)
        {
            const auto& m = e->message;
            const auto when = (int64) std::llround (m.getTimeStamp() * k);
            if (m.isTrackNameEvent() && name.isEmpty()) name = m.getTextFromTextMetaEvent().trim();
            if (m.isMetaEvent() || m.isSysEx()) continue;
            auto& g = by[withNotes <= 1 ? m.getChannel() : 0];
            if (m.isNoteOn())
            {
                MidiEditor::Note n;
                n.start = when;
                n.len = e->noteOffObject != nullptr ? jmax ((int64) 1, (int64) std::llround (e->noteOffObject->message.getTimeStamp() * k) - when) : (int64) (project.sampleRate / 8);
                n.pitch = m.getNoteNumber(); n.vel = m.getVelocity(); n.ch = m.getChannel();
                g.notes.push_back (n);
            }
            else if (! m.isNoteOff()) g.others.push_back ({ when, m });
        }
        int count = 0;
        for (auto& g : by) if (! g.second.notes.empty()) ++count;
        for (auto& g : by)
        {
            if (g.second.notes.empty()) continue;
            g.second.name = name.isNotEmpty() ? name : f.getFileNameWithoutExtension();
            if (count > 1) g.second.name << " " << TR ("canale") << " " << g.first;
            groups.push_back (std::move (g.second));
        }
    }
    if (groups.empty())
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Importa file MIDI"), TR ("In questo file non ci sono note."));
        return;
    }
    const bool same = groups.size() == 1 && track >= 0 && track < (int) project.tracks.size() && project.tracks[(size_t) track].midi;
    std::vector<int> dests;
    for (auto& g : groups)
    {
        if (same) { dests.push_back (track); break; }
        dests.push_back (addImportTrack (g.name, false, 0.0f));
        project.tracks.back().midi = true;
    }
    pushUndo();
    selClips.clear();
    size_t gi = 0;
    for (auto& g : groups)
    {
        const int dest = dests[gi++];
        int64 last = 0;
        for (auto& n : g.notes) last = jmax (last, n.start + n.len);
        Clip c;
        c.midi = true;
        c.start = at;
        const double bar = project.barSamples();
        c.length = jmax (last, (int64) std::llround (std::ceil ((double) (at + last) / bar - 1e-6) * bar) - at);
        if (! MidiEditor::writeNotes (engine, project, c, g.notes, g.others)) continue;
        project.tracks[(size_t) dest].clips.push_back (c);
        selClips.insert ({ dest, (int) project.tracks[(size_t) dest].clips.size() - 1 });
    }
    clipsEdited();
    refreshTracks();
    bool silent = false;
    for (auto& s : selClips)
    {
        bool any = project.tracks[(size_t) s.first].midiOutDevice.isNotEmpty();
        for (auto& pl : project.tracks[(size_t) s.first].plugins) any = any || pl.id.isNotEmpty();
        silent = silent || ! any;
    }
    if (silent) showNote (TR ("Note importate. Per sentirle scegli uno strumento sulla traccia, nel mixer"));
}
#endif

void ProjectView::remoteSyncEqWindows()
{
    for (auto* w : eqWindows)
        if (auto* ed = dynamic_cast<EqEditor*> (w->getContentComponent())) ed->refreshFromModel();
}

void ProjectView::applyGraphicsSpeed()
{
    uiHz = lightGraphics (engine.settings()) ? 14 : 30;
    startTimerHz (uiHz);
}

void ProjectView::mouseUp (const MouseEvent& e)
{
    if (e.eventComponent == &status && engine.deviceRate() > 0.0 && ! engine.rateMatches()) fixRate();
}

// scheda e progetto a frequenze diverse: spiega e propone le due strade
void ProjectView::fixRate()
{
    const double card = engine.deviceRate(), proj = project.sampleRate;
    if (card <= 0.0) { if (onAudioSettings) onAudioSettings(); return; }
    auto khz = [] (double r) { return String (r / 1000.0, std::fmod (r, 1000.0) > 0.0 ? 1 : 0).replaceCharacter ('.', lang::decimal()) + " kHz"; };
    bool empty = ! engine.isRecording() && ! engine.isCounting();
    for (auto& t : project.tracks) if (! t.clips.empty()) empty = false;
    String msg;
    msg << TR ("La scheda audio lavora a ") << khz (card) << TR (", il progetto a ") << khz (proj) << TR (".\nPer suonare devono essere uguali.\n\n");
    if (empty) msg << TR ("Il progetto non ha registrazioni: si pu\xc3\xb2 cambiare senza problemi.");
    else msg << TR ("Il progetto contiene gi\xc3\xa0 registrazioni a ") << khz (proj) << TR (": va cambiata la scheda (con un mixer digitale, controlla anche la frequenza impostata sul mixer).");
    auto* aw = new AlertWindow (TR ("Frequenze diverse"), msg, MessageBoxIconType::WarningIcon, this);
    if (empty) aw->addButton (TR ("Porta il progetto a ") + khz (card), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Prova a cambiare la scheda"), 2);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<ProjectView> sp (this);
    aw->enterModalState (true, ModalCallbackFunction::create ([sp, card, khz] (int res) {
        if (res == 0 || sp == nullptr) return;
        auto& v = *sp;
        if (res == 1)
        {
            v.engine.stop();
            const double k = card / v.project.sampleRate;
            v.project.sampleRate = card;
            v.project.loopStart = (int64) std::llround ((double) v.project.loopStart * k);
            v.project.loopEnd = (int64) std::llround ((double) v.project.loopEnd * k);
            for (auto& m : v.project.markers) m.pos = (int64) std::llround ((double) m.pos * k);
            v.engine.setPosition (0);
            v.engine.rebuild();
            v.engine.updateTrackFlags();
            v.markDirty();
        }
        else v.engine.applyProjectRate();
        v.deviceChanged();
        v.updateTransportButtons();
        v.repaint();
        if (! v.engine.rateMatches())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Frequenza"),
                TR ("La scheda non accetta ") + khz (v.project.sampleRate) + TR (".\nScegli un'altra scheda o un'altra frequenza in Audio."), "OK", sp.getComponent());
    }), true);
}

// Controllo MIDI: cosa arriva da ogni tastiera o batteria, e quali sono occupate da altri programmi
struct MidiPanel : public Component, private Timer
{
    explicit MidiPanel (AudioEngine& e) : engine (e)
    {
        again.setButtonText (TR ("Ricollega tutto"));
        again.onClick = [this] { engine.reopenMidi(); };
        addAndMakeVisible (again);
        setSize (620, 340);
        startTimerHz (10);
    }
    void timerCallback() override { repaint(); }
    void resized() override { again.setBounds (getLocalBounds().reduced (14).removeFromBottom (36).removeFromRight (170)); }
    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        auto r = getLocalBounds().reduced (14);
        r.removeFromBottom (46);
        g.setColour (col::dim);
        g.setFont (FontOptions (14.0f));
        g.drawFittedText (TR ("Suona: qui si vede se le note arrivano al programma e da quale dispositivo."), r.removeFromTop (28), Justification::centredLeft, 2);
        const auto list = engine.getMidiReport();
        if (list.empty()) { g.setColour (col::text); g.setFont (FontOptions (16.0f)); g.drawText (TR ("Nessuna tastiera MIDI collegata"), r, Justification::centred); return; }
        for (auto& m : list)
        {
            auto row = r.removeFromTop (48);
            if (row.getHeight() < 40) break;
            g.setColour (col::lift (0.05f));
            g.fillRoundedRectangle (row.reduced (0, 2).toFloat(), 5.0f);
            row.reduce (10, 5);
            g.setColour (m.open ? col::green : col::red);
            g.fillEllipse (row.removeFromLeft (12).withSizeKeepingCentre (10, 10).toFloat());
            row.removeFromLeft (8);
            g.setColour (col::text);
            g.setFont (FontOptions (15.0f, Font::bold));
            g.drawText (m.name, row.removeFromTop (19), Justification::centredLeft);
            g.setColour (col::dim);
            g.setFont (FontOptions (13.0f));
            const auto t = ! m.open ? TR ("Occupata da un altro programma: chiudilo e si collega da sola")
                           : m.notes + m.others > 0 ? TR ("Note arrivate: ") + String (m.notes) + (m.last.isNotEmpty() ? "   -   " + m.last : String())
                           : m.sync > 0 ? TR ("Collegata, ma finora manda solo la sincronia: nessuna nota") : TR ("Collegata, nessuna nota arrivata");
            g.drawText (t, row, Justification::centredLeft);
        }
    }
    AudioEngine& engine;
    TextButton again;
};

void ProjectView::showMidiPanel()
{
    if (midiMonitor == nullptr)
    {
        DialogWindow::LaunchOptions o;
        o.content.setOwned (new MidiPanel (engine));
        o.dialogTitle = TR ("Controllo MIDI");
        o.dialogBackgroundColour = col::panel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.componentToCentreAround = this;
        midiMonitor.reset (o.create());
    }
    keepOnScreen (*midiMonitor);
    midiMonitor->setVisible (true);
    midiMonitor->toFront (true);
}

void ProjectView::midiChanged()
{
    for (auto& r : rows) r->refreshInputs();
    mixer->refresh();
    noFocusOnButtons (*mixer);
}

void ProjectView::showStress()
{
   #if ! PALCO_STUDIO_FREE
    if (stress == nullptr)
    {
        stress = std::make_unique<StressTest> (engine);
        DialogWindow::LaunchOptions o;
        auto* sp = new StressPanel (*stress);
        sp->onRateMismatch = [this] { fixRate(); };
        o.content.setOwned (sp);
        o.dialogTitle = "Prova di tenuta";
        o.dialogBackgroundColour = col::panel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.componentToCentreAround = this;
        stressWindow.reset (o.create());       // non blocca il resto: durante la prova si lavora
    }
    keepOnScreen (*stressWindow);
    stressWindow->setVisible (true);
    stressWindow->toFront (true);
   #endif
}

void ProjectView::setRemoteStatus (bool on, int clients)
{
    bRemote.setButtonText (on && clients > 0 ? "Telecomando " + String (clients) : String ("Telecomando"));
    bRemote.setColour (TextButton::buttonColourId, on ? (clients > 0 ? col::green.darker (0.35f) : col::orange.darker (0.5f)) : col::lift (0.08f));
}

void ProjectView::closeEqWindow (EqWindow* w) { eqWindows.removeObject (w); }

// finestre di plugin ed EQ sopra PalcoDaw, ma non sopra gli altri programmi
void ProjectView::keepWindowsOnTop()
{
    const bool fg = Process::isForegroundProcess();
    wasForeground = fg;
   #if JUCE_LINUX
    // su Linux cambiare "sempre davanti" ricrea la finestra e la grafica del plugin sparisce: si decide una volta sola, alla nascita
    return;
   #endif
    // anche Esporta, Pulisci, avvisi e barre di avanzamento: davanti a PalcoDaw, mai davanti agli altri programmi
    auto& desk = Desktop::getInstance();
    Array<Component::SafePointer<Component>> others;
    for (int i = 0; i < desk.getNumComponents(); ++i)
        if (auto* w = dynamic_cast<TopLevelWindow*> (desk.getComponent (i))) others.add (w);
    if (! fg)
        for (auto& w : others) if (w != nullptr && w->isAlwaysOnTop()) { w->getProperties().set ("sopra", true); w->setAlwaysOnTop (false); }
    for (auto* w : pluginWindows) if (w->isAlwaysOnTop() != fg) w->setAlwaysOnTop (fg);
    for (auto* w : eqWindows) if (w->isAlwaysOnTop() != fg) w->setAlwaysOnTop (fg);
    if (midiWindow != nullptr && midiWindow->isAlwaysOnTop() != fg) midiWindow->setAlwaysOnTop (fg);
    if (fixWindow != nullptr && fixWindow->isAlwaysOnTop() != fg) fixWindow->setAlwaysOnTop (fg);
    // al ritorno, una finestra che aspetta una risposta non deve restare nascosta dietro a quella di un plugin
    if (fg)
        for (auto& w : others)
            if (w != nullptr && ! w->isAlwaysOnTop() && w->isVisible() && (w->getProperties().contains ("sopra") || w->isCurrentlyModal (false)))
            { w->getProperties().remove ("sopra"); w->setAlwaysOnTop (true); }
}

void ProjectView::updateWindowTitles()
{
    for (auto* w : pluginWindows)
        if (w->track < (int) project.tracks.size())
            w->setName (project.tracks[(size_t) w->track].name + String::fromUTF8 (" \xc2\xb7 ") + project.tracks[(size_t) w->track].plugins[(size_t) w->slot].activeName());
    for (auto* w : eqWindows)
        if (w->track < (int) project.tracks.size()) w->setName (project.tracks[(size_t) w->track].name + String::fromUTF8 (" \xc2\xb7 EQ"));
}

//==============================================================================
// Barra dei menu. Ogni voce porta con se la sua azione: funziona uguale nella barra del Mac e nella finestra di Windows
String ProjectView::shortcut (const char* key, bool shift)
{
   #if JUCE_MAC
    return String (shift ? "Cmd+Shift+" : "Cmd+") + key;
   #else
    return String (shift ? "Ctrl+Shift+" : "Ctrl+") + key;
   #endif
}

// voci fatte coi numeri (colori, icone, pagine, modelli): l'azione riceve il numero scelto
static void withActions (PopupMenu& m, std::function<void (int)> f)
{
    for (PopupMenu::MenuItemIterator it (m, true); it.next();)
    {
        auto& i = it.getItem();
        if (i.itemID == 0 || i.isSeparator || i.isSectionHeader || i.subMenu != nullptr) continue;
        const int id = i.itemID;
        i.action = [f, id] { f (id); };
    }
}

void ProjectView::setShowBars (bool on)
{
    project.showBars = on;
    if (! on && project.gridSnap) { project.gridSnap = false; bSnap.setToggleState (false, dontSendNotification); }
    markDirty();
    repaint();
}

void ProjectView::openFolder()
{
    if (project.untitled)
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Cartella"),
            TR ("Il progetto non \xc3\xa8 ancora salvato: premi Salva per scegliere nome e cartella."));
    else project.folder.revealToUser();
}

void ProjectView::fillMenu (const String& name, PopupMenu& m)
{
    Component::SafePointer<ProjectView> sp (this);
    int next = 1;
    auto add = [&next, sp] (PopupMenu& menu, const String& text, std::function<void (ProjectView&)> f, bool enabled = true, bool ticked = false, const String& keys = {}) {
        PopupMenu::Item i (text);
        i.itemID = next++;
        i.isEnabled = enabled;
        i.isTicked = ticked;
        i.shortcutKeyDescription = keys;
        i.action = [sp, f] { if (sp != nullptr) f (*sp.getComponent()); };
        menu.addItem (std::move (i));
    };
    const bool ok = ! busy(), studio = isStudio();

    if (name == "File")
    {
        add (m, TR ("Salva"), [] (ProjectView& v) { v.bSave.onClick(); }, ok, false, shortcut ("S"));
        add (m, TR ("Salva con nome..."), [] (ProjectView& v) { v.saveAs(); }, ok);
        add (m, TR ("Raccogli tutto..."), [] (ProjectView& v) { v.collectAll(); }, ok);
        add (m, TR ("Cartella del progetto"), [] (ProjectView& v) { v.openFolder(); });
        m.addSeparator();
        add (m, TR ("Esporta..."), [] (ProjectView& v) { v.showExport(); }, ok);
        add (m, TR ("Esporta per Android..."), [] (ProjectView& v) { v.showAndroidExport(); }, ok && project.mode != Mode::Bridge);
       #if ! PALCO_STUDIO_FREE
        add (m, TR ("Riporta il mix dal tablet..."), [] (ProjectView& v) { v.bringMixBack(); }, ok && project.mode != Mode::Bridge && ! project.untitled);
       #endif
        if (! studio)
        {
            PopupMenu t;
            const auto files = Templates::list (project.mode);
            fillTemplates (t, files);
            withActions (t, [sp, files] (int r) { if (sp != nullptr) sp.getComponent()->templatePicked (r, files); });
            m.addSubMenu ("Modelli", t, ok);
        }
        m.addSeparator();
        add (m, TR ("Torna al menu iniziale"), [] (ProjectView& v) { v.engine.stop(); if (v.onHome) v.onHome(); }, ok);
    }
    else if (name == TR ("Modifica"))
    {
        const bool still = ok && (studio || (! engine.isPlaying() && ! engine.isSoundcheck()));
        const bool sel = ! selClips.empty() && ok;
        add (m, studio ? lang::undoWord() : String ( "Annulla (solo registrazioni)"), [] (ProjectView& v) { v.undoClips (false); }, still && ! undoStack.empty(), false, shortcut ("Z"));
        add (m, TR ("Ripeti"), [] (ProjectView& v) { v.undoClips (true); }, still && ! redoStack.empty(), false,
            #if JUCE_MAC
             shortcut ("Z", true));
            #else
             shortcut ("Y"));
            #endif
        m.addSeparator();
        if (studio)
        {
            add (m, TR ("Taglia"), [] (ProjectView& v) { v.copySelection (true); }, sel, false, shortcut ("X"));
            add (m, TR ("Copia"), [] (ProjectView& v) { v.copySelection (false); }, sel, false, shortcut ("C"));
            add (m, TR ("Incolla"), [] (ProjectView& v) { v.paste(); }, ok && ! clipboard.empty(), false, shortcut ("V"));
            add (m, TR ("Dividi al cursore"), [] (ProjectView& v) { v.splitAtPlayhead(); }, ok, false, shortcut ("E"));
           #if PALCO_STUDIO_FREE
            bool midiSel = false;
            if (selClips.size() == 1) { const auto k = *selClips.begin(); midiSel = project.tracks[(size_t) k.first].clips[(size_t) k.second].midi; }
            add (m, TR ("Modifica le note..."), [] (ProjectView& v) { const auto k = *v.selClips.begin(); v.openMidiEditor (k.first, k.second); }, ok && midiSel, false, TR ("doppio clic"));
           #endif
        }
        add (m, studio ? TR ("Elimina") : "Elimina registrazione...", [] (ProjectView& v) { v.deleteSelectedClips(); }, sel, false, TR ("Canc"));
    }
    else if (name == TR ("Traccia"))
    {
        add (m, TR ("Nuova traccia audio"), [] (ProjectView& v) { v.addTrack (false, false); }, ok);
        add (m, TR ("Nuova traccia stereo"), [] (ProjectView& v) { v.addTrack (false, true); }, ok);
        add (m, TR ("Nuova traccia MIDI"), [] (ProjectView& v) { v.addTrack (true, false); }, ok);
        if (selTrack >= 0 && selTrack < (int) project.tracks.size())
        {
            // si lavora sulla traccia scelta: il nome si legge qui
            auto& t = project.tracks[(size_t) selTrack];
            const int track = selTrack;
            auto picked = [sp, track] (int r) { if (sp != nullptr) sp.getComponent()->trackPicked (track, r); };
            m.addSeparator();
            m.addSectionHeader (TR ("Traccia scelta: ") + t.name);
            if (! t.fx)
            {
                PopupMenu c, i;
                look::addColourItems (c, 1000, t.colour);
                withActions (c, picked);
                m.addSubMenu (TR ("Colore"), c);
                look::addIconItems (i, 1200, t);
                withActions (i, picked);
                m.addSubMenu (TR ("Icona"), i);
            }
            if (studio && ! t.midi && ! t.fx)
                add (m, TR ("Importa audio al cursore..."), [track] (ProjectView& v) { v.chooseImport (track, v.engine.getPosition()); }, ok);
           #if PALCO_STUDIO_FREE
            if (t.midi) add (m, TR ("Nuova clip MIDI al cursore"), [track] (ProjectView& v) { v.newMidiClip (track, v.engine.getPosition()); }, ok);
            add (m, TR ("Importa file MIDI al cursore..."), [track] (ProjectView& v) { v.chooseMidi (track, v.engine.getPosition()); }, ok);
           #endif
            if (canClean (track)) add (m, TR ("Pulisci..."), [track] (ProjectView& v) { v.showClean (track); }, ok);
            add (m, TR ("Elimina traccia..."), [track] (ProjectView& v) { v.selTrack = track; v.deleteSelectedTrack(); }, ok);
        }
        m.addSeparator();
        if (! studio)
        {
            PopupMenu p;
            mixer->fillPages (p);
            withActions (p, [sp] (int r) { if (sp != nullptr) sp.getComponent()->mixer->pagePicked (r); });
            m.addSubMenu ("Pagine", p);
        }
        add (m, TR ("Nuovo marker al cursore"), [] (ProjectView& v) { v.addMarker(); }, true, false, "M");
    }
    else if (name == "Audio")
    {
        add (m, TR ("Scheda audio..."), [] (ProjectView& v) { if (v.onAudioSettings) v.onAudioSettings(); }, ok);
        add (m, TR ("Controllo MIDI..."), [] (ProjectView& v) { v.showMidiPanel(); });
        m.addSeparator();
        const int bad = engine.plugins.known.getBlacklistedFiles().size();
        add (m, TR ("Cerca plugin nuovi"), [] (ProjectView& v) { v.scanPlugins(); }, ok);
        add (m, TR ("Ricerca completa dei plugin"), [] (ProjectView& v) { v.engine.plugins.known.clear(); v.scanPlugins(); }, ok);
        add (m, TR ("Riprova i plugin esclusi (") + String (bad) + ")", [] (ProjectView& v) { v.engine.plugins.known.clearBlacklistedFiles(); v.scanPlugins(); }, ok && bad > 0);
        m.addSeparator();
        PopupMenu c;
        const std::pair<int, String> counts[] = { { 0, TR ("Nessuno") }, { 2, TR ("Conta 2") }, { 4, TR ("Conta 4") }, { 6, TR ("Conta 6") }, { 8, TR ("Conta 8") }, { 101, TR ("Conta 1 battuta") }, { 102, TR ("Conta 2 battute") } };
        for (auto& p : counts)
        {
            const int n = p.first;
            add (c, p.second, [n] (ProjectView& v) { v.project.countIn = n; v.markDirty(); }, ok, project.countIn == n);
        }
        m.addSubMenu (TR ("Conteggio prima di registrare"), c);
        if (project.mode == Mode::Bridge)
        {
            m.addSeparator();
            PopupMenu r, s;
            const String recs[] = { "Pulito (senza plugin)", TR ("Con i plugin"), "Entrambe le versioni" };
            for (int i = 0; i < 3; ++i) add (r, recs[i], [i] (ProjectView& v) { v.project.recMode = i; v.markDirty(); }, ok, project.recMode == i);
            m.addSubMenu ("Registra", r);
            const char* sc[] = { "Zitte", "Dal vivo" };
            for (int i = 0; i < 2; ++i) add (s, sc[i], [i] (ProjectView& v) { v.project.soundcheckOthers = i; v.markDirty(); }, true, project.soundcheckOthers == i);
            m.addSubMenu ("Soundcheck: tracce non in Solo", s);
            add (m, "Prova di tenuta...", [] (ProjectView& v) { v.showStress(); });
        }
    }
    else if (name == TR ("Vista"))
    {
        const String names[] = { "Timeline", "Mixer", TR ("Affiancate"), TR ("Mixer separato") };
        for (int i = 0; i < 4; ++i) add (m, names[i], [i] (ProjectView& v) { v.setViewMode (i); }, true, project.viewMode == i, i < 2 ? "Tab" : "");
        m.addSeparator();
        add (m, TR ("Battute sul righello"), [] (ProjectView& v) { v.setShowBars (! v.project.showBars); }, true, project.showBars);
        if (studio)
        {
            PopupMenu g;
            const String div[] = { TR ("Battuta"), "1/2", "1/4", "1/8", "1/16" };
            for (int i = 0; i < 5; ++i) add (g, div[i], [i] (ProjectView& v) { v.project.gridDiv = i; v.markDirty(); v.repaint(); }, true, project.gridDiv == i);
            m.addSubMenu (TR ("Griglia"), g);
        }
        add (m, TR ("Ingrandisci"), [] (ProjectView& v) { v.zoom (1.5); }, true, false, shortcut ("+"));
        add (m, TR ("Riduci"), [] (ProjectView& v) { v.zoom (1.0 / 1.5); }, true, false, shortcut ("-"));
        add (m, TR ("Vedi tutto il progetto"), [] (ProjectView& v) { v.zoomAll(); });
        m.addSeparator();
        PopupMenu th;
        const bool can = ok && ! stressRunning();
        const String themes[] = { TR ("Scuro"), TR ("Chiaro"), TR ("Sole (contrasto massimo)") };
        for (int i = 0; i < 3; ++i) add (th, themes[i], [i] (ProjectView& v) { if (v.onTheme) v.onTheme (i); }, can, col::theme == i);
        m.addSubMenu (can ? TR ("Aspetto") : TR ("Aspetto (non durante una registrazione o una prova)"), th);
       #if PALCO_STUDIO_FREE
        PopupMenu lg;
        const int cur = engine.settings().getIntValue ("lingua", 0);
        const String langs[] = { TR ("Come il sistema"), "Italiano", "English" };
        for (int i = 0; i < 3; ++i) add (lg, langs[i], [i] (ProjectView& v) { if (v.onLanguage) v.onLanguage (i); }, can, cur == i);
        m.addSubMenu ("Lingua / Language", lg, can);
       #endif
        add (m, TR ("Grafica leggera (per computer lenti)"), [] (ProjectView& v) {
            v.engine.settings().setValue ("grafica_leggera", lightGraphics (v.engine.settings()) ? 0 : 1);
            v.engine.settings().saveIfNeeded();
            v.applyGraphicsSpeed();
            v.mixer->applyGraphicsSpeed();
        }, true, lightGraphics (engine.settings()));
        PopupMenu w;
        const int n = pluginWindows.size() + eqWindows.size();
        for (auto* x : pluginWindows) { Component::SafePointer<Component> c (x); add (w, x->getName(), [c] (ProjectView&) { if (c != nullptr) c.getComponent()->toFront (true); }); }
        for (auto* x : eqWindows) { Component::SafePointer<Component> c (x); add (w, x->getName(), [c] (ProjectView&) { if (c != nullptr) c.getComponent()->toFront (true); }); }
        w.addSeparator();
        add (w, TR ("Porta davanti tutte"), [] (ProjectView& v) { for (auto* x : v.pluginWindows) x->toFront (false); for (auto* x : v.eqWindows) x->toFront (false); }, n > 0);
        add (w, TR ("Chiudi tutte"), [] (ProjectView& v) { v.pluginWindows.clear(); v.eqWindows.clear(); }, n > 0);
        m.addSubMenu (TR ("Finestre di plugin ed EQ aperte (") + String (n) + ")", w);
    }
    else if (name == TR ("Aiuto"))
    {
        add (m, TR ("Informazioni"), [] (ProjectView& v) { v.showInfo(); });
        add (m, TR ("Crea rapporto per l'assistenza"), [] (ProjectView& v) { if (v.onReport) v.onReport(); });
    }
}

void ProjectView::scanPlugins()
{
    engine.stop();
    (new ScanJob (*this))->launchThread();
}

void ProjectView::fixPlugins()
{
    if (fixWindow != nullptr && fixWindow->isVisible()) { fixWindow->toFront (true); return; }
    if (engine.isRecording())
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"), TR ("Prima ferma la registrazione."));
        return;
    }
    fixWindow.reset();
    engine.stop();
    auto* panel = new PluginFixPanel (engine, project, [this] { markDirty(); modelChanged(); },
                                      [this] (int t, int s) { openPluginEditor (t, s); }, [this] (int t) { closePluginEditors (t); });
    if (panel->isEmpty())
    {
        delete panel;
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"), TR ("Tutti i plugin del progetto sono caricati."));
        return;
    }
    panel->onClose = [this] {
        auto sp = Component::SafePointer<ProjectView> (this);
        MessageManager::callAsync ([sp] { if (sp != nullptr) sp->fixWindow.reset(); });
    };
    DialogWindow::LaunchOptions o;
    o.content.setOwned (panel);
    o.dialogTitle = TR ("Plugin da sistemare");
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.componentToCentreAround = this;
    fixWindow.reset (o.create());
    keepOnScreen (*fixWindow);
    fixWindow->setVisible (true);
    fixWindow->toFront (true);
    keepWindowsOnTop();
}

void ProjectView::checkPluginsAfterOpen()
{
    if (PluginFixPanel::anyProblem (engine, project, false)) fixPlugins();
    // uscite del progetto che questa scheda non ha
    if (project.homeMode == Mode::Rehearsal && mixer->anyMissingOutput())
    {
        String names;
        const int n = engine.getOutputNames().size();
        for (auto& o : project.outputs) if (o.first + (o.stereo ? 1 : 0) >= n) names << "  " << project.outputName (o) << "\n";
        auto* aw = new AlertWindow ("Uscite non presenti",
            String::fromUTF8 ("Questa scheda ha ") + String (n) + String::fromUTF8 (" uscite. Queste uscite del progetto non ci sono:\n") + names
            + String::fromUTF8 ("\nLe trovi in grigio a destra nel mixer: dal menu del nome usa \"Sposta su...\" per sentirle su un'uscita che hai.\n"
                                "Per non toccare il progetto originale puoi prima salvarne una copia con un nuovo nome."),
            MessageBoxIconType::WarningIcon, this);
        aw->addButton ("Salva come nuovo progetto...", 1);
        aw->addButton ("Continua", 0, KeyPress (KeyPress::returnKey), KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this] (int r) { if (r == 1) saveAs(); }), true);
    }
}

// "Pulisci": toglie da una traccia i rientri delle altre
bool ProjectView::canClean (int track) const
{
    if (project.mode == Mode::Bridge || track < 0 || track >= (int) project.tracks.size()) return false;
    auto& t = project.tracks[(size_t) track];
    return ! t.midi && ! t.fx && ! t.clips.empty();
}

void ProjectView::showClean (int track)
{
    if (! canClean (track) || engine.isRecording()) return;
    engine.stop();
    updateTransportButtons();
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new CleanPanel (*this, engine, project, track));
    o.dialogTitle = TR ("Pulisci: ") + project.tracks[(size_t) track].name;
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

// la versione pulita entra nella traccia stessa: ogni clip ricorda dove sta nel file pulito
void ProjectView::applyClean (int track, const String& name, const File& wav, int64 start, int64 length)
{
    if (track < 0 || track >= (int) project.tracks.size() || project.tracks[(size_t) track].name != name) return;
    engine.stop();
    pushUndo();
    auto& t = project.tracks[(size_t) track];
    std::set<String> before, after;
    for (auto& c : t.clips) if (c.cleanFile.isNotEmpty()) before.insert (c.cleanFile);
    const auto rel = wav.getRelativePathFrom (project.folder).replaceCharacter ('\\', '/');
    const int64 a = start, b = start + length;
    std::vector<Clip> out;
    for (auto c : t.clips)
    {
        if (c.midi || c.end() <= a || c.start >= b) { out.push_back (c); continue; }
        // solo la parte scelta: la clip si divide ai bordi
        if (c.start < a)
        {
            auto l = c; l.length = a - c.start; l.fadeOut = 0; l.fadeIn = jmin (l.fadeIn, l.length);
            out.push_back (l);
            c.offset += a - c.start; c.length -= a - c.start; c.start = a; c.fadeIn = 0;
        }
        Clip rest; bool more = false;
        if (c.end() > b)
        {
            rest = c; more = true;
            rest.offset += b - c.start; rest.length = c.end() - b; rest.start = b; rest.fadeIn = 0; rest.fadeOut = jmin (rest.fadeOut, rest.length);
            c.length = b - c.start; c.fadeOut = 0; c.fadeIn = jmin (c.fadeIn, c.length);
        }
        c.cleanFile = rel;
        c.cleanShift = c.start - a - c.offset;
        c.cleanFrom = c.offset;
        c.cleanTo = c.offset + c.length;
        out.push_back (c);
        if (more) out.push_back (rest);
    }
    t.clips = out;
    t.cleanOn = true;
    selClips.clear();
    for (auto& c : t.clips) if (c.cleanFile.isNotEmpty()) after.insert (c.cleanFile);
    // la pulizia di prima non serve piu: si libera lo spazio (l'originale non si tocca)
    for (auto& f : before)
    {
        if (after.count (f) > 0) continue;
        bool used = false;
        for (auto& x : project.tracks) for (auto& c : x.clips) used = used || c.cleanFile == f || c.file == f;
        if (used) continue;
        for (auto* st : { &undoStack, &redoStack }) for (auto& s : *st) for (auto& tr : s) for (auto& c : tr) if (c.cleanFile == f) c.cleanFile = {};
        for (auto& k : clipboard) if (k.clip.cleanFile == f) k.clip.cleanFile = {};
        thumbs.erase (f);
        project.folder.getChildFile (f).moveToTrash();
    }
    clipsEdited();
    modelChanged();
    showNote (TR ("Fatto: ora senti la traccia pulita. Il pulsante con l'aspirapolvere la accende e la spegne."));
}

void ProjectView::addCleanedTrack (int from, const String& name, const File& wav, int64 start, int64 length)
{
    if (engine.isRecording()) engine.stop();
    if (from < 0 || from >= (int) project.tracks.size() || project.tracks[(size_t) from].name != name) from = (int) project.tracks.size() - 1;
    // la traccia nuova nasce uguale alla prima (volume, pan, EQ, mandate, plugin) e le sta sotto
    engine.stop();
    engine.capturePluginStates();
    Track t = project.tracks[(size_t) from];
    const auto plugs = t.plugins;
    for (auto& p : t.plugins) p = {};
    t.name = name + TR (" pulita");
    t.arm = t.monitor = t.mute = t.solo = false;
    t.input = -1;
    t.clips.clear();
    t.cleanOn = false;
    t.cleanSetup = {};
    t.other = {};
    Clip c;
    c.file = wav.getRelativePathFrom (project.folder).replaceCharacter ('\\', '/');
    c.start = start;
    c.length = length;
    t.clips.push_back (c);
    const int at = from + 1;
    for (int i = at; i < (int) project.tracks.size(); ++i) closePluginEditors (i);
    eqWindows.clear();
    midiWindow.reset();
    project.tracks[(size_t) from].setMute (true);              // l'originale resta, zitto: se no si sentirebbero tutte e due
    project.tracks.insert (project.tracks.begin() + at, t);
    engine.addTrackChain();
    engine.moveTrackChain ((int) project.tracks.size() - 1, at);
    undoStack.clear(); redoStack.clear();                   // le fotografie delle clip sono in ordine di traccia
    engine.rebuild();
    for (int s = 0; s < kSlots; ++s)
        if (plugs[(size_t) s].id.isNotEmpty())
        {
            String err;
            if (engine.setPlugin (at, s, plugs[(size_t) s], err) && plugs[(size_t) s].bypass) engine.setBypass (at, s, true);
        }
    engine.updateTrackFlags();
    selTrack = at;
    selClips.clear();
    markDirty();
    refreshTracks();
    AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Pulisci"),
        TR ("Fatto: la traccia pulita \xc3\xa8 sotto l'originale. L'originale \xc3\xa8 rimasta com'era, con il Mute acceso: usa M per confrontarle."));
}

void ProjectView::showExport()
{
    engine.stop();
    updateTransportButtons();
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new ExportPanel (engine, project, selStart, selEnd));
    o.dialogTitle = TR ("Esporta");
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

void ProjectView::showAndroidExport()
{
    engine.stop();
    updateTransportButtons();
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new AndroidPanel (engine, project, selStart, selEnd));
    o.dialogTitle = TR ("Esporta per Android");
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

void ProjectView::fillTemplates (PopupMenu& m, const Array<File>& files)
{
    m.addSectionHeader ("Modelli " + Project::modeName (project.mode));
    m.addItem (1, "Salva le impostazioni attuali come modello...");
    m.addSeparator();
    for (int i = 0; i < files.size(); ++i)
    {
        PopupMenu sub;
        sub.addItem (1000 + i * 10 + 1, "Richiama tutto");
        sub.addItem (1000 + i * 10 + 2, "Richiama solo i volumi");
        sub.addItem (1000 + i * 10 + 3, "Richiama solo plugin ed EQ");
        sub.addSeparator();
        sub.addItem (1000 + i * 10 + 9, "Elimina il modello");
        m.addSubMenu (files[i].getFileNameWithoutExtension(), sub);
    }
    if (files.isEmpty()) m.addItem (-1, "Nessun modello salvato", false);
}

void ProjectView::templatePicked (int r, const Array<File>& files)
{
        if (r == 1)
        {
            auto* aw = new AlertWindow ("Nuovo modello", "Nome del modello (es. Serata piano bar):", MessageBoxIconType::NoIcon, this);
            aw->addTextEditor ("n", "");
            aw->addButton (TR ("Salva"), 1, KeyPress (KeyPress::returnKey));
            aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([this, aw] (int res) {
                auto n = aw->getTextEditorContents ("n").trim();
                if (res != 1 || n.isEmpty()) return;
                String err;
                if (Templates::save (engine, project, n, err)) status.setText ("Modello \"" + n + "\" salvato.", dontSendNotification);
                else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Modelli", err);
            }), true);
            return;
        }
        if (r < 1000) return;
        const int i = (r - 1000) / 10, what = (r - 1000) % 10;
        if (i >= files.size()) return;
        if (what == 9)
        {
            files[i].deleteFile();
            status.setText ("Modello eliminato.", dontSendNotification);
            return;
        }
        closePluginEditors (-1);
        pluginWindows.clear();
        eqWindows.clear();
        midiWindow.reset();
        String rep;
        const auto w = what == 1 ? Templates::What::All : what == 2 ? Templates::What::Volumes : Templates::What::PluginsEq;
        const int before = (int) project.tracks.size();
        Templates::apply (engine, project, files[i], w, rep);
        markDirty();
        if ((int) project.tracks.size() != before || w == Templates::What::All) refreshTracks(); else modelChanged();
        status.setText (rep, dontSendNotification);
}

void ProjectView::saveCommand (std::function<void (File)> onSaved)
{
    engine.stop();
    if (! project.untitled)
    {
        engine.saveProject();
        project.dirty = false;
        AudioEngine::backupFile().deleteFile();
        status.setText (TR ("Progetto salvato in ") + project.folder.getFullPathName(), dontSendNotification);
        if (onSaved) onSaved ({});
        return;
    }
    // primo salvataggio: nome e cartella scelti adesso
    dawDocumentsFolder().createDirectory();
    askNameAndPlace (TR ("Salva il progetto"), dawDocumentsFolder(), Project::modeName (project.mode) + " " + Time::getCurrentTime().formatted ("%d-%m-%Y"),
        [this, onSaved] (File dir, String n) {
            File pdaw;
            String err;
            project.untitled = false;   // la copia non e piu "senza nome"
            const bool ok = ProjectFiles::copyTo (engine, project, dir, n, pdaw, err);
            project.untitled = true;
            if (! ok) { AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Salva"), err); return; }
            project.dirty = false;
            AudioEngine::backupFile().deleteFile();
            Diag::log ("Progetto nuovo salvato: " + pdaw.getFullPathName());
            if (onSaved) onSaved (pdaw);
        });
}

// una finestra sola: il nome si scrive in alto e il posto si sceglie sotto
void ProjectView::askNameAndPlace (const String& title, const File& where, const String& name, std::function<void (File, String)> done)
{
    chooser = std::make_unique<FileChooser> (title, where.getChildFile (File::createLegalFileName (name)));
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles, [done] (const FileChooser& fc) {
        const auto f = fc.getResult();
        if (f == File()) return;
        const auto n = (f.hasFileExtension ("pdaw") ? f.getFileNameWithoutExtension() : f.getFileName()).trim();
        if (n.isNotEmpty() && f.getParentDirectory().isDirectory()) done (f.getParentDirectory(), n);
    });
}

void ProjectView::saveAs()
{
    engine.stop();
    askNameAndPlace (TR ("Salva con nome"), project.folder.getParentDirectory(), project.name + TR (" copia"), [this] (File dir, String n) {
            File pdaw;
            String err;
            if (! ProjectFiles::copyTo (engine, project, dir, n, pdaw, err))
            {
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Salva con nome"), err);
                return;
            }
            if (onOpenFile) onOpenFile (pdaw);
    });
}

#if ! PALCO_STUDIO_FREE
// gain delle sole registrazioni scelte: vale prima dei plugin, si annulla come un taglio
void ProjectView::showClipGain()
{
    struct Box : Component
    {
        ProjectView& v; Slider s; Label l; std::vector<std::pair<std::pair<int, int>, float>> was; bool pushed = false; float base;
        Box (ProjectView& o) : v (o)
        {
            for (auto& k : v.selClips) { auto& c = v.project.tracks[(size_t) k.first].clips[(size_t) k.second]; if (! c.midi) was.push_back ({ k, c.gainDb }); }
            base = was.empty() ? 0.0f : was[0].second;
            l.setText (was.size() > 1 ? TR ("Gain: cambia insieme tutte le registrazioni scelte") : TR ("Gain di questa registrazione"), dontSendNotification); l.setFont (FontOptions (15.0f)); addAndMakeVisible (l);
            s.setSliderStyle (Slider::LinearHorizontal); s.setTextBoxStyle (Slider::TextBoxRight, false, 90, 30); s.setRange (-24.0, 24.0, 0.1); s.setTextValueSuffix (" dB"); s.setDoubleClickReturnValue (true, 0.0);
            s.setValue (base, dontSendNotification);
            s.onValueChange = [this] { set(); };
            addAndMakeVisible (s); setSize (460, 84);
        }
        void set()
        {
            if (was.empty()) return;
            if (! pushed) { v.pushUndo(); pushed = true; }
            const float d = (float) s.getValue() - base;
            for (auto& [k, g] : was) if (k.first < (int) v.project.tracks.size() && k.second < (int) v.project.tracks[(size_t) k.first].clips.size()) v.project.tracks[(size_t) k.first].clips[(size_t) k.second].gainDb = jlimit (-24.0f, 24.0f, g + d);
            if (! s.isMouseButtonDown()) v.clipsEdited(); else { v.markDirty(); v.repaint(); }
        }
        void resized() override { auto r = getLocalBounds().reduced (10, 6); l.setBounds (r.removeFromTop (28)); s.setBounds (r); }
    };
    auto b = std::make_unique<Box> (*this);
    auto* raw = b.get();
    b->s.onDragEnd = [raw] { raw->set(); if (raw->pushed) raw->v.clipsEdited(); };
    CallOutBox::launchAsynchronously (std::move (b), Rectangle<int> (Desktop::getMousePosition(), Desktop::getMousePosition()).withSizeKeepingCentre (2, 2), nullptr);
}

void ProjectView::bringMixBack()
{
    engine.stop();
    updateTransportButtons();
    chooser = std::make_unique<FileChooser> (TR ("Scegli il file arrivato dal tablet (.palcomix)"), File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads"), "*.palcomix;*.zip");
    auto sp = Component::SafePointer<ProjectView> (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp] (const FileChooser& fc) {
        if (sp == nullptr || fc.getResult() == File()) return;
        auto say = [] (const String& t) { AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Riporta il mix dal tablet"), t); };
        auto mix = std::make_shared<MixReturn>(); String err; StringArray other;
        if (! mix->open (fc.getResult(), err)) { say (err); return; }
        if (! mix->fits (sp->project, other)) { say (TR ("Questo mix \xc3\xa8 del progetto \"") + mix->projectName() + TR ("\": apri quello e riprova.")); return; }
        auto go = [sp, mix, say] {
            if (sp == nullptr) return;
            sp->askNameAndPlace (TR ("Copia del progetto con il mix del tablet"), sp->project.folder.getParentDirectory(), sp->project.name + TR (" - mix tablet"), [sp, mix, say] (File dir, String n) {
                if (sp == nullptr) return;
                File pdaw; String e; Project p; StringArray notes;
                MouseCursor::showWaitCursor();
                const bool ok = ProjectFiles::copyTo (sp->engine, sp->project, dir, n, pdaw, e) && Project::load (pdaw, p) && mix->apply (p, notes, e) && p.saveTo (pdaw, false);
                MouseCursor::hideWaitCursor();
                if (! ok) { say (e.isNotEmpty() ? e : TR ("Impossibile aprire il progetto.")); return; }
                notes.removeDuplicates (false);
                auto open = sp->onOpenFile;
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Mix riportato"), TR ("Si apre la copia \"") + n + TR ("\". Il progetto di prima non \xc3\xa8 cambiato.") + (notes.isEmpty() ? String() : TR ("\n\nDa sapere:\n") + "- " + notes.joinIntoString ("\n- ")));
                if (open) open (pdaw);
            });
        };
        if (other.isEmpty()) { go(); return; }
        auto* aw = new AlertWindow (TR ("Riporta il mix dal tablet"), TR ("Dopo l'esportazione queste tracce hanno cambiato nome o posto: ") + other.joinIntoString (", ") + TR (".\nSe hai spostato le tracce il mix finirebbe su quelle sbagliate."), MessageBoxIconType::QuestionIcon, sp);
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey)); aw->addButton (TR ("Continua"), 1);
        aw->enterModalState (true, ModalCallbackFunction::create ([go] (int r) { if (r == 1) go(); }), true);
    });
}
#endif

void ProjectView::collectAll()
{
    engine.stop();
    auto* aw = new AlertWindow (TR ("Raccogli tutto e salva"),
                                TR ("Copia il progetto con tutte le registrazioni in un'altra cartella (anche una chiavetta USB), "
                                                  "con l'elenco dei plugin usati, per aprirlo su un altro computer Windows o Mac."),
                                MessageBoxIconType::InfoIcon, this);
    const auto bytes = ProjectPack::audioBytes (project);
    const bool big = bytes > (int64) 900 << 20;
    if (bytes > 0)
        aw->addTextBlock (TR ("Registrazioni: ") + File::descriptionOfSizeInBytes (bytes)
                          + (big ? TR (". \xc3\x88 un progetto grande: per mandarlo a qualcuno conviene dividerlo in parti.") : String (".")));
    aw->addComboBox ("zip", { TR ("Solo la cartella"), TR ("Cartella e anche un file ZIP"), TR ("Da mandare: compresso e diviso in parti") }, TR ("Come"));
    aw->addComboBox ("mb", { TR ("Parti da 900 MB al massimo"), TR ("Parti da 1900 MB (Telegram)"), TR ("Parti da 450 MB"), TR ("Parti da 95 MB"), TR ("Parti da 24 MB (e-mail)") }, TR ("Dimensione"));
    auto* how = aw->getComboBoxComponent ("zip");
    auto* mb = aw->getComboBoxComponent ("mb");
    if (big) how->setSelectedItemIndex (2, dontSendNotification);
    mb->setEnabled (how->getSelectedItemIndex() == 2);
    mb->setTooltip (TR ("Le registrazioni si comprimono senza perdere niente: chi riceve il progetto riottiene gli stessi identici file."));
    how->onChange = [how, mb] { mb->setEnabled (how->getSelectedItemIndex() == 2); };
    aw->addButton (TR ("Scegli la cartella..."), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this, aw] (int r) {
        if (r != 1) return;
        const int kind = aw->getComboBoxComponent ("zip")->getSelectedItemIndex();
        const bool zip = kind == 1;
        if (kind == 2)
        {
            const int sizes[] = { 900, 1900, 450, 95, 24 };
            packProject ((int64) sizes[jlimit (0, 4, aw->getComboBoxComponent ("mb")->getSelectedItemIndex())] * 1000000);
            return;
        }
        chooser = std::make_unique<FileChooser> (TR ("Dove copiare il progetto"), File::getSpecialLocation (File::userDesktopDirectory));
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this, zip] (const FileChooser& fc) {
            auto dir = fc.getResult();
            if (! dir.isDirectory()) return;
            auto folder = ProjectFiles::uniqueFolder (dir, project.name);
            File pdaw;
            String err;
            if (! ProjectFiles::copyTo (engine, project, dir, folder.getFileName(), pdaw, err))
            {
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Raccogli tutto"), err);
                return;
            }
            String msg = TR ("Progetto copiato in:\n") + pdaw.getParentDirectory().getFullPathName();
            if (zip)
            {
                auto z = pdaw.getParentDirectory().getSiblingFile (pdaw.getParentDirectory().getFileName() + ".zip");
                if (ProjectFiles::zipFolder (pdaw.getParentDirectory(), z, err)) msg << TR ("\n\nFile ZIP:\n") << z.getFullPathName();
                else msg << TR ("\n\nZIP non creato: ") << err;
            }
            msg << TR ("\n\nIl progetto aperto resta questo.");
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Raccogli tutto"), msg);
            pdaw.getParentDirectory().revealToUser();
        });
    }), true);
}

void ProjectView::packProject (int64 maxBytes)
{
    chooser = std::make_unique<FileChooser> (TR ("Dove mettere i file da mandare"), File::getSpecialLocation (File::userDesktopDirectory));
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this, maxBytes] (const FileChooser& fc) {
        const auto dir = fc.getResult();
        if (! dir.isDirectory()) return;
        engine.capturePluginStates();
        struct Result { Project copy; Array<File> zips; String error; bool ok = false; };
        auto res = std::make_shared<Result>();
        res->copy = project;
        auto* job = new PackJob (TR ("Preparo i file da mandare..."),
            [res, dir, maxBytes] (ProjectPack::Progress p) { res->ok = ProjectPack::create (res->copy, dir, maxBytes, res->zips, p, res->error); },
            [res, dir] (bool) {
                if (! res->ok)
                {
                    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Raccogli tutto"), res->error);
                    return;
                }
                String msg;
                for (auto& z : res->zips) msg << z.getFileName() << "   (" << File::descriptionOfSizeInBytes (z.getSize()) << ")\n";
                msg << TR ("\nManda tutti i file. Chi li riceve li mette nella stessa cartella e in PalcoDaw preme Apri e sceglie uno qualsiasi dei file, senza estrarlo: le registrazioni tornano identiche.")
                    << TR ("\n\nIl progetto aperto resta questo.");
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Raccogli tutto"), msg);
                dir.revealToUser();
            });
        job->launchThread();
    });
}

void ProjectView::showInfo()
{
    String s;
    s << APP_NAME " " << DAW_VERSION_TEXT << "\n"
      << String::fromUTF8 ("\xc2\xa9 2026 Giuseppe Madonia\n") << "MP3: LAME (lame.sourceforge.io)\n" << (PALCO_STUDIO_FREE ? "\n" : "SF2: TinySoundFont, Bernhard Schelling (MIT)\n\n")
      << TR ("Progetto: ") << (project.untitled ? String (TR ("nuovo, non ancora salvato")) : project.name) << "\n"
      << TR ("Cartella: ") << (project.untitled ? String ("-") : project.folder.getFullPathName()) << "\n"
      << TR ("Modalit\xc3\xa0: ") << Project::modeName (project.mode) << "\n"
      << TR ("Formato: ") << project.formatText() << "\n\n"
      << (project.mode == Mode::Bridge ? "Bridge Mixer: nel mixer il fader e il ritorno al mixer; sulla timeline il fader Riascolto e il volume delle registrazioni con PLAY. M e S valgono per riascolto e soundcheck.\n\n"
          : project.mode == Mode::Rehearsal ? "Rehearsal Room: tracce, effetti condivisi (viola), uscite (arancio) e master (rosso) a destra.\n\n"
          : TR ("Studio: bordi della clip = accorcia, quadratini arancioni = dissolvenze. Tasto destro (o dito fermo) nel vuoto = importa audio.\n\n"))
     #if PALCO_STUDIO_FREE
      << TR ("Traccia MIDI: doppio clic su una clip = note, nel vuoto = clip nuova.\n\n")
     #endif
      << TR ("Tasti: Spazio play/stop, R registra/ferma, Canc elimina, Tab timeline/mixer, L loop,\n") << shortcut ("Z") << TR (" annulla sulle clip, ") << shortcut ("+") << (lang::english() ? " and " : " e ") << shortcut ("-") << " zoom\n\n"
      << TR ("Diagnostica: ") << (Diag::isDebug() ? TR ("modalita debug ACCESA") : TR ("registro normale")) << "\n"
      << TR ("Registri in: ") << Diag::folder().getFullPathName();
    auto* aw = new AlertWindow (TR ("Informazioni"), s, MessageBoxIconType::InfoIcon, this);
    aw->addButton ("OK", 0, KeyPress (KeyPress::returnKey), KeyPress (KeyPress::escapeKey));
    aw->addButton (Diag::isDebug() ? TR ("Spegni debug") : TR ("Accendi debug"), 1);
    aw->addButton (TR ("Crea rapporto per l'assistenza"), 2);
    aw->enterModalState (true, ModalCallbackFunction::create ([this] (int r) {
        if (r == 1) Diag::setDebug (! Diag::isDebug());
        if (r == 2 && onReport) onReport();
    }), true);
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
    for (int i = 0; i < 2; ++i) bViews[i].setToggleState (i == m, dontSendNotification);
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
    // Tab: sempre e subito timeline <-> mixer, come in Ableton (un nome che stavi scrivendo viene confermato)
    if (k.getKeyCode() == KeyPress::tabKey && ! k.getModifiers().isCommandDown())
    {
        if (auto* f = Component::getCurrentlyFocusedComponent()) f->giveAwayKeyboardFocus();
        setViewMode (project.viewMode == 0 ? 1 : 0);
        return true;
    }
    // mentre si scrive in un campo di testo i tasti restano al campo
    if (auto* f = Component::getCurrentlyFocusedComponent())
        if (dynamic_cast<TextEditor*> (f) != nullptr) return false;

    const auto mods = k.getModifiers();
    const bool cmd = mods.isCommandDown();
    const auto ch = CharacterFunctions::toLowerCase (k.getTextCharacter());
    const int raw = k.getKeyCode();
    const int code = raw >= 'a' && raw <= 'z' ? raw - 32 : raw;     // maiuscole o minuscole secondo il sistema
    if (code == KeyPress::spaceKey) { togglePlay(); return true; }
    if (! cmd && (ch == 'r' || code == 'R')) { toggleRecord(); return true; }
    if (! cmd && (ch == 'l' || code == 'L')) { bLoop.setToggleState (! bLoop.getToggleState(), dontSendNotification); toggleLoop(); return true; }
    if (! cmd && (ch == 'm' || code == 'M')) { addMarker(); return true; }
    if (code == KeyPress::deleteKey || code == KeyPress::backspaceKey) { deleteSelectedClips(); return true; }
    if (code == KeyPress::homeKey) { bStart.onClick(); return true; }
    if (cmd && (code == 'S' || ch == 's')) { bSave.onClick(); return true; }
    if (cmd && (code == '+' || code == '=' || ch == '+' || ch == '=' || code == KeyPress::numberPadAdd)) { zoom (1.5); return true; }
    if (cmd && (code == '-' || ch == '-' || code == KeyPress::numberPadSubtract)) { zoom (1.0 / 1.5); return true; }
    if (cmd && (code == 'Z' || ch == 'z')) { undoClips (mods.isShiftDown()); return true; }
    if (cmd && (code == 'Y' || ch == 'y')) { undoClips (true); return true; }
    if (isStudio() && cmd)
    {
        if (code == 'X' || ch == 'x') { copySelection (true); return true; }
        if (code == 'C' || ch == 'c') { copySelection (false); return true; }
        if (code == 'V' || ch == 'v') { paste(); return true; }
        if (code == 'E' || ch == 'e') { splitAtPlayhead(); return true; }
    }
    return false;
}

void ProjectView::timerCallback()
{
    engine.midiTick();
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
    if (bPlay.getToggleState() != (engine.isPlaying() && ! engine.isRecording())) updateTransportButtons();

    // una barra sola: PLAY = quello che va al mix; REC e fermo con R acceso = ingresso. Nel Bridge sempre l'ingresso
    for (int i = 0; i < (int) rows.size() && i < (int) project.tracks.size(); ++i)
    {
        const bool bridge = project.mode == Mode::Bridge, armed = project.tracks[(size_t) i].arm && ! project.tracks[(size_t) i].fx;
        const bool rec = engine.isRecording(), play = engine.isPlaying() && ! rec;
        const bool input = bridge || (armed && ! play);
        const bool off = ! input && ! play && ! rec && project.mode == Mode::Studio;
        rows[(size_t) i]->setLevel (off ? 0.0f : input ? engine.getInputLevel (i) : engine.getOutputLevel (i), input);
    }

    if (pos != lastPos)
    {
        lastPos = pos;
        const double laneW = jmax (100, timelineArea.getWidth() - headerW);
        const double x = (pos / project.sampleRate - scrollSec) * pxPerSec;
        if (x >= 0 && x <= laneW * 0.9) followPlay = true;
        if (engine.isPlaying() && followPlay && (x > laneW * 0.9 || x < 0))
            scrollSec = jmax (0.0, pos / project.sampleRate - laneW * 0.1 / pxPerSec);
        updateScrollBar();
        ruler->repaint();
        for (auto& r : rows) r->repaint (headerW, 0, r->getWidth() - headerW, r->getHeight());
    }

    // backup silenzioso ogni 2 secondi circa se ci sono modifiche (il progetto salvato non si tocca)
    if (engine.takeNewRecordings()) { keepNewClips(); markDirty(); refreshTracks(); }
    if (project.dirty && ++autosaveTicks > 2 * uiHz && ! engine.isRecording())
    {
        // mai interrogare i plugin mentre si suona: qualcuno (Kontakt, Guitar Rig) si inceppa. Le loro impostazioni
        // si leggono quando chiudi la finestra, quando salvi e ogni tanto da fermo
        autosaveTicks = 0;
        const auto now = Time::getMillisecondCounter();
        const bool plugins = ! engine.liveInUse() && now - lastPluginRead > 30000;
        if (plugins) lastPluginRead = now;
        engine.backupProject (plugins);
    }
    if (status.getTooltip() != status.getText()) status.setTooltip (status.getText());      // lo spazio e poco: il testo intero si legge fermandosi sopra
    if (noteTicks > 0 && --noteTicks == 0) note.setVisible (false);
    if (Process::isForegroundProcess() != wasForeground) keepWindowsOnTop();
    if (cpuTicks == 0 && bStress.isVisible() != stressRunning()) { bStress.setVisible (stressRunning()); resized(); }
    // indicatore CPU, due volte al secondo
    if (++cpuTicks >= uiHz / 2)
    {
        cpuTicks = 0;
        const double cpu = engine.getCpuLoad() * 100.0;
        const int x = engine.getXRuns();
        cpuBtn.setButtonText ("CPU " + String ((int) std::round (cpu)) + "%" + (x >= 0 ? TR ("   picchi ") + String (x) : String()));
        cpuBtn.load = (float) cpu / 100.0f;
        cpuBtn.repaint();
        if (x > lastXruns) { Diag::log ("Picchi audio: " + String (x) + "  (CPU " + String (cpu, 1) + "%)"); lastXruns = x; }
        if (cpu > 90.0) Diag::debug ("CPU alta: " + String (cpu, 1) + "%");
    }
    const String shown = (project.untitled ? String (TR ("Senza titolo")) : project.name) + (project.dirty ? " *" : "")
                         + "   " + Project::modeName (project.mode) + "   (" + project.formatText() + ")";
    if (nameLabel.getText() != shown) nameLabel.setText (shown, dontSendNotification);
}

void ProjectView::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::panel);
    g.fillRect (getLocalBounds().removeFromTop (topH));
    g.setColour (col::line (0.08f));
    g.fillRect (0, topH - 1, getWidth(), 1);
    g.fillRect (0, bViews[0].getY() - 5, getWidth(), 1);
    // fondo unico per la scelta Timeline / Mixer
    g.setColour (col::theme == 0 ? col::bg : col::line (0.08f));
    g.fillRoundedRectangle (bViews[0].getBounds().getUnion (bViews[1].getBounds()).expanded (3).toFloat(), 10.0f);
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
    rowsHolder.setSize (w, jmax (r.getHeight(), rowY ((int) rows.size())));
    for (int i = 0; i < (int) rows.size(); ++i) rows[(size_t) i]->setBounds (0, rowY (i), w, heightOf (i));
    rubber->setBounds (rowsHolder.getLocalBounds());
    updateScrollBar();
}

void ProjectView::resized()
{
    auto r = getLocalBounds();
    const bool compact = getHeight() < 860;          // schermi piccoli (tablet): righe piu basse
    const int h1 = compact ? 40 : 46, h2 = compact ? 36 : 42, gap = 4;
    const bool narrow = getWidth() < 1380;           // finestra stretta: nome e avvisi in una riga sottile, cosi il trasporto resta intero
    const int thin = narrow ? 20 : 0;
    topH = h1 + h2 + gap + 20 + thin;
    auto top = r.removeFromTop (topH).reduced (10, 7);
    auto info = top.removeFromTop (thin);

    // mette i pulsanti di una riga; se non c'e spazio li stringe tutti in proporzione
    struct Item { Component* c; int w; int dy; };
    auto widthOf = [] (std::initializer_list<Item> items) { int t = 0; for (auto& it : items) if (it.c->isVisible()) t += it.w; return t; };
    auto place = [widthOf] (Rectangle<int>& row, std::initializer_list<Item> items)
    {
        const int total = widthOf (items);
        const float k = total > 0 ? jmin (1.0f, (float) row.getWidth() / (float) total) : 1.0f;
        for (auto& it : items)
            if (it.c->isVisible()) it.c->setBounds (row.removeFromLeft (roundToInt (it.w * k)).reduced (2, it.dy));
    };

    auto row1 = top.removeFromTop (h1);
    const std::initializer_list<Item> transport { { &bStart, 48, 0 }, { &bStop, 48, 0 }, { &bPlay, 62, 0 }, { &bRec, 48, 0 }, { &bLoop, 48, 0 }, { &bLoopMenu, 28, 0 },
        { &timeLabel, 186, 0 }, { &lBpm, 36, 0 }, { &bpmEd, 58, 3 }, { &sigEd, 54, 3 }, { &metroBtn, 60, 0 } };
    if (narrow)
    {
        nameLabel.setBounds (info.removeFromLeft (info.getWidth() / 2));
        status.setBounds (info);
        cpuBtn.setBounds (row1.removeFromRight (jmin (150, jmax (90, row1.getWidth() - 780))).reduced (2, 2));
        bSave.setBounds (row1.removeFromLeft (72).reduced (2, 0));
        row1.removeFromLeft (8);
        place (row1, transport);
    }
    else
    {
        // trasporto al centro, nome a sinistra, avvisi a destra
        auto mid = row1.withSizeKeepingCentre (widthOf (transport), row1.getHeight());
        auto left = row1.withRight (mid.getX() - 10), right = row1.withLeft (mid.getRight() + 10);
        place (mid, transport);
        bSave.setBounds (left.removeFromLeft (72).reduced (2, 0));
        left.removeFromLeft (10);
        nameLabel.setBounds (left);
        cpuBtn.setBounds (right.removeFromRight (150).reduced (2, 2));
        status.setBounds (right);
    }

    top.removeFromTop (gap + 4);
    auto row2 = top.removeFromTop (h2);
    bZoomIn.setBounds (row2.removeFromRight (44).reduced (2, 0));
    bZoomOut.setBounds (row2.removeFromRight (44).reduced (2, 0));
    bZoomAll.setBounds (row2.removeFromRight (44).reduced (2, 0));
    bMarker.setBounds (row2.removeFromRight (44).reduced (2, 0));
    row2.removeFromRight (6);
    row2.removeFromLeft (4);
    // tablet in verticale: nomi piu corti, cosi si leggono interi
    const bool studio = project.mode == Mode::Studio;
    const int full2 = studio ? 1000 : bStress.isVisible() ? 880 : 744;
    const bool tight = row2.getWidth() < full2;
    auto shorter = [tight] (TextButton& b, const String& brief) {
        auto& p = b.getProperties();
        if (tight) { if (! p.contains ("intero")) p.set ("intero", b.getButtonText()); b.setButtonText (brief); }
        else if (p.contains ("intero")) { b.setButtonText (p["intero"].toString()); p.remove ("intero"); }
    };
    shorter (bNoSolo, std::any_of (project.tracks.begin(), project.tracks.end(), [] (auto& t) { return t.solo; }) ? TR ("SOLO attivo") : TR ("Togli Solo"));
    if (bStudio.isVisible()) shorter (bStudio, studio ? "Torna" : "Provino");
    shorter (bSnap, TR ("Griglia"));
    shorter (bStress, "Prova...");
    // a destra le azioni che portano altrove
    if (bStudio.isVisible()) bStudio.setBounds (row2.removeFromRight (tight ? 80 : studio ? 200 : 140).reduced (2, 0));
    if (bRemote.isVisible()) bRemote.setBounds (row2.removeFromRight (tight ? 108 : 118).reduced (2, 0));
    auto seg = row2.removeFromLeft (tight ? 164 : 196);
    bViews[0].setBounds (seg.removeFromLeft (seg.getWidth() * 55 / 100).reduced (1, 2));
    bViews[1].setBounds (seg.reduced (1, 2));
    row2.removeFromLeft (12);
    if (studio) place (row2, { { &bSplit, tight ? 68 : 78, 0 }, { &bUndo, tight ? 76 : 84, 0 }, { &bRedo, tight ? 68 : 78, 0 }, { &bSnap, tight ? 78 : 128, 0 }, { &bNoSolo, tight ? 96 : 146, 0 } });
    else        place (row2, { { &bSoundcheck, tight ? 120 : 130, 0 }, { &bNoSolo, tight ? 96 : 146, 0 }, { &bStress, tight ? 82 : 136, 0 } });
    repaint (0, 0, getWidth(), topH);

    if (banner.isVisible()) banner.setBounds (r.removeFromTop (32));
    layoutContent (r);
    countOverlay.setBounds (r);
    note.setBounds (r.withSizeKeepingCentre (jmin (760, r.getWidth() - 20), 40).withY (r.getBottom() - 70));
}
