#include "MidiEditor.h"
#include "AudioEngine.h"
#include "Lang.h"

using namespace juce;

static bool blackKey (int p) { const int n = p % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
static Colour noteColour (int vel) { return col::green.interpolatedWith (col::orange, jlimit (0.0f, 1.0f, (float) (vel - 40) / 87.0f)); }

String MidiEditor::noteName (int p) { return MidiMessage::getMidiNoteName (p, true, true, 3); }

//==============================================================================
class MidiEditor::Canvas : public Component
{
public:
    explicit Canvas (MidiEditor& e) : ed (e) { setWantsKeyboardFocus (false); }

    void paint (Graphics& g) override
    {
        g.fillAll (col::lane);
        for (int p = ed.pitchFor (0.0f); p >= 0; --p)
        {
            const float y = ed.yFor (p);
            if (y > (float) getHeight()) break;
            if (blackKey (p)) { g.setColour (Colours::black.withAlpha (col::isLight() ? 0.07f : 0.22f)); g.fillRect (0.0f, y, (float) getWidth(), (float) ed.rowH); }
            g.setColour (col::line (p % 12 == 0 ? 0.22f : 0.06f));
            g.fillRect (0.0f, y + (float) ed.rowH - 1.0f, (float) getWidth(), 1.0f);
        }
        ed.drawTimeGrid (g, getWidth(), getHeight(), false);
        if (auto* c = ed.current())
        {
            // fuori dalla clip le note non suonano: si vede piu scuro
            g.setColour (Colours::black.withAlpha (col::isLight() ? 0.14f : 0.35f));
            const float a = ed.xFor (c->offset), b = ed.xFor (c->offset + c->length);
            if (a > 0) g.fillRect (0.0f, 0.0f, a, (float) getHeight());
            if (b < (float) getWidth()) g.fillRect (b, 0.0f, (float) getWidth() - b, (float) getHeight());
        }
        for (auto& n : ed.notes)
        {
            const auto r = box (n);
            if (r.getRight() < 0 || r.getX() > (float) getWidth() || r.getBottom() < 0 || r.getY() > (float) getHeight()) continue;
            g.setColour (noteColour (n.vel));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (n.sel ? col::text : Colours::black.withAlpha (0.5f));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, n.sel ? 2.0f : 1.0f);
            if (r.getWidth() > 30.0f && ed.rowH >= 14)
            {
                g.setColour (Colours::black.withAlpha (0.8f));
                g.setFont (FontOptions (11.0f, Font::bold));
                g.drawText (noteName (n.pitch), r.reduced (4.0f, 0.0f), Justification::centredLeft, false);
            }
        }
        if (! rubber.isEmpty())
        {
            g.setColour (col::accent.withAlpha (0.2f)); g.fillRect (rubber);
            g.setColour (col::accent); g.drawRect (rubber, 1);
        }
        const float px = ed.xFor (ed.engine.getPosition() - ed.originInProject());
        if (px >= 0 && px <= (float) getWidth()) { g.setColour (col::red); g.fillRect (px, 0.0f, 1.5f, (float) getHeight()); }
    }

    Rectangle<float> box (const Note& n) const
    {
        const float x = ed.xFor (n.start), x2 = ed.xFor (n.start + n.len);
        return { x, ed.yFor (n.pitch) + 1.0f, jmax (4.0f, x2 - x), (float) ed.rowH - 2.0f };
    }

    int noteAt (Point<float> p) const
    {
        for (int i = (int) ed.notes.size(); --i >= 0;) if (box (ed.notes[(size_t) i]).expanded (1.0f, 1.0f).contains (p)) return i;
        return -1;
    }
    bool onEdge (int i, float x) const
    {
        const auto r = box (ed.notes[(size_t) i]);
        return x > r.getRight() - jmin (col::touch ? 16.0f : 8.0f, r.getWidth() * 0.4f);
    }

    void mouseMove (const MouseEvent& e) override
    {
        const int i = noteAt (e.position);
        setMouseCursor (i >= 0 && onEdge (i, e.position.x) ? MouseCursor::LeftRightResizeCursor : ed.bPencil.getToggleState() && i < 0 ? MouseCursor::CrosshairCursor : MouseCursor::NormalCursor);
        ed.info.setText (i >= 0 ? noteName (ed.notes[(size_t) i].pitch) + "   " + TR ("dinamica") + " " + String (ed.notes[(size_t) i].vel) : noteName (ed.pitchFor (e.position.y)), dontSendNotification);
    }

    void mouseDown (const MouseEvent& e) override
    {
        ed.grabKeyboardFocus();
        drag = None; changed = false;
        if (ed.engine.isRecording() || ed.current() == nullptr) return;
        const int i = noteAt (e.position);
        if (e.mods.isPopupMenu())
        {
            if (i >= 0) { ed.notes.erase (ed.notes.begin() + i); ed.commit(); }
            return;
        }
        if (i < 0)
        {
            if (ed.bPencil.getToggleState()) { addNote (e.position); return; }
            if (! e.mods.isShiftDown() && ! e.mods.isCommandDown()) for (auto& n : ed.notes) n.sel = false;
            drag = Rubber;
            before = ed.notes;
            ed.selectionChanged();
            return;
        }
        auto& n = ed.notes[(size_t) i];
        if (e.mods.isShiftDown() || e.mods.isCommandDown()) n.sel = ! n.sel;
        else if (! n.sel) { for (auto& o : ed.notes) o.sel = false; n.sel = true; }
        ed.selectionChanged();
        before = ed.notes;
        held = i;
        drag = onEdge (i, e.position.x) ? Resize : Move;
        lastPitch = n.pitch;
        ed.engine.previewNote (ed.track, n.ch, n.pitch, n.vel);
    }

    void addNote (Point<float> p)
    {
        auto* c = ed.current();
        if (c == nullptr) return;
        for (auto& o : ed.notes) o.sel = false;
        Note n;
        n.pitch = ed.pitchFor (p.y);
        n.start = jmax (c->offset, ed.bSnap.getToggleState() ? ed.toGrid (ed.timeFor (p.x), true) : ed.timeFor (p.x));
        n.len = (int64) std::llround (ed.step());
        n.vel = ed.lastVel();
        n.sel = true;
        ed.notes.push_back (n);
        before = ed.notes;
        held = (int) ed.notes.size() - 1;
        drag = Resize;
        changed = true;
        ed.engine.previewNote (ed.track, n.ch, n.pitch, n.vel);
        ed.selectionChanged();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (drag == None) return;
        if (drag == Rubber)
        {
            rubber = Rectangle<float> (e.mouseDownPosition, e.position).toNearestInt();
            for (size_t i = 0; i < ed.notes.size(); ++i)
                ed.notes[i].sel = before[i].sel || box (ed.notes[i]).intersects (rubber.toFloat());
            ed.selectionChanged();
            return;
        }
        if (held < 0 || held >= (int) before.size() || before.size() != ed.notes.size()) return;
        if (! changed && e.getDistanceFromDragStart() < 4) return;
        const auto& h = before[(size_t) held];
        const bool snap = ed.bSnap.getToggleState() && ! e.mods.isAltDown();
        int64 dt = (int64) ((e.position.x - e.mouseDownPosition.x) / ed.pxPerSec * ed.project.sampleRate);
        const int64 minLen = (int64) (ed.project.sampleRate * 0.02);
        if (drag == Resize)
        {
            if (snap)
            {
                auto end = ed.toGrid (h.start + h.len + dt, false);
                while (end <= h.start + minLen) end += (int64) ed.step();
                dt = end - (h.start + h.len);
            }
            for (size_t i = 0; i < ed.notes.size(); ++i)
                if (before[i].sel || (int) i == held) ed.notes[i].len = jmax (minLen, before[i].len + dt);
        }
        else
        {
            if (snap) dt = ed.toGrid (h.start + dt, false) - h.start;
            int dp = ed.pitchFor (e.position.y) - ed.pitchFor (e.mouseDownPosition.y);
            const int64 first = ed.current() != nullptr ? ed.current()->offset : 0;
            for (auto& n : before) if (n.sel) { dt = jmax (dt, jmin ((int64) 0, first - n.start)); dp = jlimit (-n.pitch, 127 - n.pitch, dp); }
            for (size_t i = 0; i < ed.notes.size(); ++i)
                if (before[i].sel) { ed.notes[i].start = before[i].start + dt; ed.notes[i].pitch = before[i].pitch + dp; }
            const int p = ed.notes[(size_t) held].pitch;
            if (p != lastPitch) { lastPitch = p; ed.engine.previewNote (ed.track, h.ch, p, h.vel); }
            ed.info.setText (noteName (p), dontSendNotification);
        }
        changed = true;
        ed.repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        rubber = {};
        const bool commit = changed && (drag == Move || drag == Resize);
        drag = None; changed = false;
        if (commit) ed.commit();
        repaint();
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (ed.engine.isRecording() || ed.bPencil.getToggleState() || e.mods.isPopupMenu()) return;
        const int i = noteAt (e.position);
        if (i >= 0) { ed.notes.erase (ed.notes.begin() + i); drag = None; ed.commit(); }
        else { addNote (e.position); drag = None; changed = false; ed.commit(); }      // il doppio clic arriva quando il tasto e gia su
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (e.mods.isCommandDown()) { ed.zoom (w.deltaY > 0 ? 1.2 : 1.0 / 1.2); return; }
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) ed.scrollX -= (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY) * 400.0;
        else ed.scrollY -= w.deltaY * 300.0;
        ed.updateBars();
        ed.repaint();
    }

private:
    enum Drag { None, Move, Resize, Rubber };
    MidiEditor& ed;
    Drag drag = None;
    std::vector<Note> before;
    int held = -1, lastPitch = -1;
    bool changed = false;
    Rectangle<int> rubber;
};

//==============================================================================
class MidiEditor::Keys : public Component
{
public:
    explicit Keys (MidiEditor& e) : ed (e) {}
    void paint (Graphics& g) override
    {
        g.fillAll (Colours::white);
        for (int p = ed.pitchFor (0.0f); p >= 0; --p)
        {
            const float y = ed.yFor (p);
            if (y > (float) getHeight()) break;
            const Rectangle<float> r (0.0f, y, (float) getWidth(), (float) ed.rowH);
            if (p == pressed) { g.setColour (col::accent); g.fillRect (r); }
            else if (blackKey (p)) { g.setColour (Colour (0xff202020)); g.fillRect (r.withWidth (r.getWidth() * 0.62f)); }
            g.setColour (Colours::black.withAlpha (p % 12 == 0 || p % 12 == 5 ? 0.6f : 0.15f));
            g.fillRect (0.0f, r.getBottom() - 1.0f, r.getWidth(), 1.0f);
            if (p % 12 == 0)
            {
                g.setColour (Colours::black);
                g.setFont (FontOptions (11.0f, Font::bold));
                g.drawText (noteName (p), r.reduced (4.0f, 0.0f), Justification::centredRight, false);
            }
        }
    }
    void mouseDown (const MouseEvent& e) override { press (e); }
    void mouseDrag (const MouseEvent& e) override { press (e); }
    void mouseUp (const MouseEvent&) override { pressed = -1; repaint(); }
    void press (const MouseEvent& e)
    {
        const int p = ed.pitchFor (e.position.y);
        if (p == pressed) return;
        pressed = p;
        ed.engine.previewNote (ed.track, 1, p, 100);
        ed.info.setText (noteName (p), dontSendNotification);
        repaint();
    }
private:
    MidiEditor& ed;
    int pressed = -1;
};

//==============================================================================
class MidiEditor::Velocity : public Component, public SettableTooltipClient
{
public:
    explicit Velocity (MidiEditor& e) : ed (e) { setTooltip (TR ("Dinamica: trascina una barra per rendere la nota pi\xc3\xb9 forte o pi\xc3\xb9 piano")); }
    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        ed.drawTimeGrid (g, getWidth(), getHeight(), false);
        for (auto& n : ed.notes)
        {
            const float x = ed.xFor (n.start), h = (float) (getHeight() - 8) * (float) n.vel / 127.0f;
            if (x < -8 || x > (float) getWidth()) continue;
            g.setColour (noteColour (n.vel));
            g.fillRect (x, (float) getHeight() - h, 5.0f, h);
            g.fillEllipse (x - 2.0f, (float) getHeight() - h - 4.0f, 9.0f, 9.0f);
            if (n.sel) { g.setColour (col::text); g.drawEllipse (x - 2.0f, (float) getHeight() - h - 4.0f, 9.0f, 9.0f, 1.5f); }
        }
    }
    void mouseDown (const MouseEvent& e) override
    {
        held = -1;
        if (ed.engine.isRecording()) return;
        float best = 14.0f;
        for (int i = 0; i < (int) ed.notes.size(); ++i)
        {
            const float d = std::abs (ed.xFor (ed.notes[(size_t) i].start) + 2.0f - e.position.x) - (ed.notes[(size_t) i].sel ? 0.5f : 0.0f);
            if (d < best) { best = d; held = i; }
        }
        before = ed.notes;
        mouseDrag (e);
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (held < 0 || before.size() != ed.notes.size()) return;
        const int v = jlimit (1, 127, roundToInt ((float) (getHeight() - e.y) / (float) (getHeight() - 8) * 127.0f));
        const int d = v - before[(size_t) held].vel;
        // se la nota fa parte della selezione si muovono insieme
        for (size_t i = 0; i < ed.notes.size(); ++i)
            if ((int) i == held || (before[(size_t) held].sel && before[i].sel)) ed.notes[i].vel = jlimit (1, 127, before[i].vel + d);
        ed.info.setText (TR ("dinamica") + " " + String (v), dontSendNotification);
        ed.repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (held < 0) return;
        const bool diff = before[(size_t) held].vel != ed.notes[(size_t) held].vel;
        held = -1;
        if (diff) { ed.commit(); ed.selectionChanged(); }
    }
private:
    MidiEditor& ed;
    std::vector<Note> before;
    int held = -1;
};

//==============================================================================
class MidiEditor::Bars : public Component
{
public:
    explicit Bars (MidiEditor& e) : ed (e) {}
    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        ed.drawTimeGrid (g, getWidth(), getHeight(), true);
        const float px = ed.xFor (ed.engine.getPosition() - ed.originInProject());
        g.setColour (col::red);
        if (px >= 0 && px <= (float) getWidth()) g.fillRect (px, 0.0f, 1.5f, (float) getHeight());
    }
    void mouseDown (const MouseEvent& e) override
    {
        if (! ed.engine.isRecording()) ed.engine.setPosition (jmax ((int64) 0, ed.originInProject() + ed.timeFor (e.position.x)));
        repaint();
    }
private:
    MidiEditor& ed;
};

//==============================================================================
MidiEditor::MidiEditor (AudioEngine& e, Project& p, int t, int c, Host h) : engine (e), project (p), track (t), clip (c), host (std::move (h))
{
    setWantsKeyboardFocus (true);
    canvas = std::make_unique<Canvas> (*this);
    keys = std::make_unique<Keys> (*this);
    velocity = std::make_unique<Velocity> (*this);
    bars = std::make_unique<Bars> (*this);

    bPencil.setButtonText (TR ("Matita"));
    bPencil.setTooltip (TR ("Matita: ogni clic aggiunge una nota. Senza matita basta il doppio clic"));
    bSnap.setButtonText (TR ("Aggancia"));
    bSnap.setTooltip (TR ("Le note si agganciano alla griglia. Tieni premuto Alt (Option sul Mac) per muoverle libere."));
    bQuant.setButtonText (TR ("Quantizza"));
    bQuant.setTooltip (TR ("Porta l'inizio delle note scelte (o di tutte) sulla griglia"));
    bAll.setButtonText (TR ("Tutte"));
    bAll.setTooltip (TR ("Seleziona tutte le note"));
    bDel.setButtonText (TR ("Elimina"));
    bDel.setTooltip (TR ("Elimina le note scelte (Canc)"));
    for (auto* b : { &bPencil, &bSnap }) { b->setClickingTogglesState (true); b->setColour (TextButton::buttonOnColourId, col::accent); }
    bSnap.setToggleState (true, dontSendNotification);
    bQuant.onClick = [this] { quantize(); };
    bAll.onClick = [this] { selectAll(); };
    bDel.onClick = [this] { deleteSelected(); };
    gridBox.addItemList ({ "1/4", "1/8", "1/16", "1/32", TR ("1/8 terzina"), TR ("1/16 terzina") }, 1);
    gridBox.setSelectedId (3, dontSendNotification);
    gridBox.setTooltip (TR ("Passo della griglia, per disegnare e per quantizzare"));
    gridBox.onChange = [this] { repaint(); };
    lVel.setText (String (lang::english() ? "Velocity" : TR ("Dinamica")), dontSendNotification);
    lVel.setJustificationType (Justification::centredRight);
    velSl.setRange (1, 127, 1);
    velSl.setValue (100, dontSendNotification);
    velSl.setTextBoxStyle (Slider::TextBoxRight, false, 44, 24);
    velSl.setTooltip (TR ("Dinamica delle note scelte, e delle prossime che aggiungi"));
    velSl.onValueChange = [this] {
        bool any = false;
        for (auto& n : notes) if (n.sel) { n.vel = (int) velSl.getValue(); any = true; }
        if (! any) return;
        repaint();
        if (! velSl.isMouseButtonDown()) commit();
    };
    velSl.onDragEnd = [this] { for (auto& n : notes) if (n.sel) { commit(); return; } };
    info.setColour (Label::textColourId, col::dim);
    info.setJustificationType (Justification::centredLeft);
    bIn.onClick = [this] { zoom (1.4); };
    bOut.onClick = [this] { zoom (1.0 / 1.4); };
    for (auto* x : { (Component*) &bPencil, (Component*) &bSnap, (Component*) &gridBox, (Component*) &bQuant, (Component*) &bAll, (Component*) &bDel,
                     (Component*) &lVel, (Component*) &velSl, (Component*) &info, (Component*) &bOut, (Component*) &bIn,
                     (Component*) canvas.get(), (Component*) keys.get(), (Component*) velocity.get(), (Component*) bars.get(), (Component*) &hBar, (Component*) &vBar })
    {
        addAndMakeVisible (x);
        x->setWantsKeyboardFocus (false);
    }
    hBar.setAutoHide (false); vBar.setAutoHide (false);
    hBar.addListener (this); vBar.addListener (this);
    if (col::touch) rowH = 22;
    if (auto* cl = current()) file = cl->file;
    load();
    if (auto* cl = current())
        pxPerSec = jlimit (20.0, 2000.0, 820.0 / jmax (0.5, (double) cl->length / project.sampleRate));
    setSize (980, 600);
    startTimerHz (25);
}

MidiEditor::~MidiEditor() { stopTimer(); hBar.removeListener (this); vBar.removeListener (this); }

int MidiEditor::lastVel() const { return (int) velSl.getValue(); }

// la clip puo cambiare posto o tornare a un file precedente (Annulla): si ritrova da sola
Clip* MidiEditor::current()
{
    if (track < 0 || track >= (int) project.tracks.size()) return nullptr;
    auto& cl = project.tracks[(size_t) track].clips;
    if (clip >= 0 && clip < (int) cl.size() && cl[(size_t) clip].file == file) return &cl[(size_t) clip];
    for (int i = 0; i < (int) cl.size(); ++i) if (cl[(size_t) i].file == file && file.isNotEmpty()) { clip = i; return &cl[(size_t) i]; }
    if (clip >= 0 && clip < (int) cl.size() && cl[(size_t) clip].midi) return &cl[(size_t) clip];
    return nullptr;
}

void MidiEditor::load()
{
    notes.clear(); others.clear();
    auto* c = current();
    if (c == nullptr) return;
    MidiMessageSequence seq;
    if (AudioEngine::loadMidiFile (project.clipFile (*c), project.sampleRate, seq))
        for (auto* e : seq)
        {
            const auto t = (int64) e->message.getTimeStamp();
            if (e->message.isNoteOn())
            {
                Note n;
                n.start = t;
                n.len = e->noteOffObject != nullptr ? jmax ((int64) 1, (int64) e->noteOffObject->message.getTimeStamp() - t) : (int64) project.sampleRate / 8;
                n.pitch = e->message.getNoteNumber(); n.vel = e->message.getVelocity(); n.ch = e->message.getChannel();
                notes.push_back (n);
            }
            else if (! e->message.isNoteOff()) others.push_back ({ t, e->message });
        }
    repaint();
}

bool MidiEditor::writeNotes (AudioEngine&, Project& project, Clip& c, const std::vector<Note>& notes, const std::vector<std::pair<int64, MidiMessage>>& others)
{
    std::vector<std::pair<int64, MidiMessage>> ev (others);
    for (auto& n : notes)
    {
        ev.push_back ({ jmax ((int64) 0, n.start), MidiMessage::noteOn (jlimit (1, 16, n.ch), n.pitch, (uint8) jlimit (1, 127, n.vel)) });
        ev.push_back ({ jmax ((int64) 0, n.start) + n.len, MidiMessage::noteOff (jlimit (1, 16, n.ch), n.pitch) });
    }
    // a parita di tempo prima si chiude la nota vecchia, poi parte la nuova
    std::stable_sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.first != b.first ? a.first < b.first : (a.second.isNoteOff() && ! b.second.isNoteOff()); });
    static int counter = 0;
    const String name = "MIDI/note_" + String (Time::currentTimeMillis()) + "_" + String (++counter) + ".mid";
    project.midiFolder().createDirectory();
    if (! AudioEngine::saveMidiFile (project.folder.getChildFile (name), ev, project.sampleRate, project.bpm, project.sigNum, project.sigDen)) return false;
    c.file = name;
    // una nota oltre la fine allunga la clip fino alla battuta
    int64 last = 0;
    for (auto& n : notes) last = jmax (last, n.start + n.len);
    if (last > c.offset + c.length)
    {
        const double bar = project.barSamples();
        const double end = std::ceil (((double) (c.start - c.offset + last) - 2.0) / bar) * bar;
        c.length = jmax (last - c.offset, (int64) end - c.start);
    }
    return true;
}

void MidiEditor::commit()
{
    auto* c = current();
    if (c == nullptr || engine.isRecording()) { load(); return; }
    // due note uguali una sopra l'altra: la prima si ferma dove comincia la seconda
    std::stable_sort (notes.begin(), notes.end(), [] (auto& a, auto& b) { return a.start < b.start; });
    for (size_t i = 0; i < notes.size(); ++i)
        for (size_t k = i + 1; k < notes.size() && notes[k].start < notes[i].start + notes[i].len; ++k)
            if (notes[k].pitch == notes[i].pitch && notes[k].ch == notes[i].ch) { notes[i].len = notes[k].start - notes[i].start; break; }
    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (auto& n) { return n.len <= 0; }), notes.end());
    host.beforeEdit();
    c = current();
    if (c == nullptr || ! writeNotes (engine, project, *c, notes, others)) { load(); return; }
    file = c->file;
    host.afterEdit();
    updateBars();
    repaint();
}

void MidiEditor::removeUnusedFiles (const Project& p)
{
    auto files = p.midiFolder().findChildFiles (File::findFiles, false, "note_*.mid");
    if (files.isEmpty()) return;
    String used;
    for (auto& f : p.folder.findChildFiles (File::findFiles, false, "*.pdaw")) used << f.loadFileAsString();
    for (auto& t : p.tracks) for (auto& c : t.clips) used << c.file << "\n";
    for (auto& f : files) if (! used.contains (f.getFileName())) f.deleteFile();
}

//==============================================================================
double MidiEditor::step() const
{
    const double whole = project.samplesPerBeat() * project.sigDen;
    const double s[] = { whole / 4, whole / 8, whole / 16, whole / 32, whole / 12, whole / 24 };
    return s[jlimit (0, 5, gridBox.getSelectedItemIndex())];
}

// la griglia parte dalle battute del progetto, non dall'inizio del file
int64 MidiEditor::toGrid (int64 t, bool floor) const
{
    const auto origin = const_cast<MidiEditor*> (this)->originInProject();
    const double bar = project.barSamples(), st = step(), s = (double) jmax ((int64) 0, origin + t);
    const double b = std::floor (s / bar + 1e-9) * bar, k = (s - b) / st;
    const double r = jmin (bar, (floor ? std::floor (k + 1e-6) : std::round (k)) * st);
    return (int64) std::llround (b + r) - origin;
}

void MidiEditor::quantize()
{
    if (engine.isRecording()) return;
    bool any = false, diff = false;
    for (auto& n : notes) any = any || n.sel;
    const int64 first = current() != nullptr ? current()->offset : 0;
    for (auto& n : notes)
        if (! any || n.sel) { const auto s = jmax (first, toGrid (n.start, false)); diff = diff || s != n.start; n.start = s; }
    if (diff) commit();
}

void MidiEditor::selectAll() { for (auto& n : notes) n.sel = true; selectionChanged(); }

void MidiEditor::deleteSelected()
{
    const auto n = notes.size();
    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (auto& x) { return x.sel; }), notes.end());
    if (notes.size() != n) commit();
}

void MidiEditor::selectionChanged()
{
    int sum = 0, count = 0;
    for (auto& n : notes) if (n.sel) { sum += n.vel; ++count; }
    if (count > 0) velSl.setValue (sum / count, dontSendNotification);
    repaint();
}

void MidiEditor::zoom (double f)
{
    const double mid = (scrollX + canvas->getWidth() * 0.5) / pxPerSec;
    pxPerSec = jlimit (10.0, 3000.0, pxPerSec * f);
    scrollX = mid * pxPerSec - canvas->getWidth() * 0.5;
    updateBars();
    repaint();
}

void MidiEditor::updateBars()
{
    auto* c = current();
    const double w = jmax (10, canvas->getWidth()), h = jmax (10, canvas->getHeight());
    double end = c != nullptr ? (double) c->length / project.sampleRate : 1.0;
    end += project.barSamples() / project.sampleRate * 2.0;              // spazio per allungare
    const double total = jmax (w, end * pxPerSec), tall = 128.0 * rowH;
    scrollX = jlimit (0.0, total - w, scrollX);
    scrollY = jlimit (0.0, jmax (0.0, tall - h), scrollY);
    hBar.setRangeLimits (0.0, total); hBar.setCurrentRange (scrollX, w, dontSendNotification);
    vBar.setRangeLimits (0.0, tall);  vBar.setCurrentRange (scrollY, h, dontSendNotification);
}

void MidiEditor::scrollBarMoved (ScrollBar* b, double s)
{
    (b == &hBar ? scrollX : scrollY) = s;
    repaint();
}

void MidiEditor::drawTimeGrid (Graphics& g, int w, int h, bool numbers)
{
    const auto origin = (double) originInProject();
    const double bar = project.barSamples(), px = pxPerSec / project.sampleRate;
    if (bar * px < 1.0) return;
    const double from = (double) timeFor (0.0f) + origin;
    double st = step();
    while (st * px < 7.0 && st < bar) st *= 2.0;
    const double beat = project.samplesPerBeat();
    int every = 1;
    while (bar * every * px < 40.0) every *= 2;
    for (int64 b = jmax ((int64) 0, (int64) std::floor (from / bar)); ; ++b)
    {
        const float x0 = xFor ((int64) ((double) b * bar - origin));
        if (x0 > (float) w) break;
        g.setColour (col::line (0.45f));
        g.fillRect (x0 - 0.75f, 0.0f, 1.5f, (float) h);
        if (numbers)
        {
            if (b % every != 0) continue;
            g.setColour (col::text);
            g.setFont (FontOptions (13.0f, Font::bold));
            g.drawText (String (b + 1), (int) x0 + 4, 0, 60, h, Justification::centredLeft, false);
            continue;
        }
        if (st >= bar) continue;
        for (double s = st; s < bar - 1.0; s += st)
        {
            const double m = std::fmod (s + 1.0, beat);
            g.setColour (col::line (m < 2.0 ? 0.24f : 0.1f));
            g.fillRect (x0 + (float) (s * px) - 0.5f, 0.0f, 1.0f, (float) h);
        }
    }
}

void MidiEditor::timerCallback()
{
    auto* c = current();
    if (c == nullptr) { stopTimer(); if (host.closed) host.closed(); return; }
    if (c->file != file) { file = c->file; load(); updateBars(); }       // Annulla o Ripeti dal progetto
    const auto pos = engine.getPosition();
    if (pos != lastPos) { lastPos = pos; canvas->repaint(); bars->repaint(); }
}

bool MidiEditor::keyPressed (const KeyPress& k)
{
    const int code = k.getKeyCode();
    const bool cmd = k.getModifiers().isCommandDown();
    if (code == KeyPress::deleteKey || code == KeyPress::backspaceKey) { deleteSelected(); return true; }
    if (cmd && (code == 'A' || code == 'a')) { selectAll(); return true; }
    if (cmd && (code == '+' || code == '=' || code == KeyPress::numberPadAdd)) { zoom (1.4); return true; }
    if (cmd && (code == '-' || code == KeyPress::numberPadSubtract)) { zoom (1.0 / 1.4); return true; }
    if (code == KeyPress::upKey || code == KeyPress::downKey || code == KeyPress::leftKey || code == KeyPress::rightKey)
    {
        // frecce: un semitono (con Maiusc un'ottava), oppure un passo di griglia
        const int dp = (code == KeyPress::upKey ? 1 : code == KeyPress::downKey ? -1 : 0) * (k.getModifiers().isShiftDown() ? 12 : 1);
        const int64 dt = (int64) std::llround (code == KeyPress::rightKey ? step() : code == KeyPress::leftKey ? -step() : 0.0);
        const int64 first = current() != nullptr ? current()->offset : 0;
        bool any = false;
        for (auto& n : notes) if (n.sel) { any = true; if (n.pitch + dp < 0 || n.pitch + dp > 127 || n.start + dt < first) return true; }
        if (! any || engine.isRecording()) return true;
        for (auto& n : notes) if (n.sel) { n.pitch += dp; n.start += dt; if (dp != 0) engine.previewNote (track, n.ch, n.pitch, n.vel); }
        commit();
        return true;
    }
    // un editor di note non deve toccare le clip del progetto
    if (cmd && (code == 'X' || code == 'C' || code == 'V' || code == 'E' || code == 'x' || code == 'c' || code == 'v' || code == 'e')) return true;
    return false;
}

void MidiEditor::paint (Graphics& g) { g.fillAll (col::panel); }

void MidiEditor::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (col::touch ? 48 : 40).reduced (6, 4);
    bIn.setBounds (top.removeFromRight (42).reduced (2, 0));
    bOut.setBounds (top.removeFromRight (42).reduced (2, 0));
    struct I { Component* c; int w; };
    const I items[] = { { &bPencil, 80 }, { &bSnap, 90 }, { &gridBox, 112 }, { &bQuant, 100 }, { &bAll, 66 }, { &bDel, 82 }, { &lVel, 78 }, { &velSl, 170 }, { &info, 130 } };
    int total = 0;
    for (auto& i : items) total += i.w;
    const float k = jmin (1.0f, (float) top.getWidth() / (float) total);
    for (auto& i : items) i.c->setBounds (top.removeFromLeft (roundToInt ((float) i.w * k)).reduced (2, 0));
    const int keysW = 62, velH = jmin (90, r.getHeight() / 4);
    auto bottom = r.removeFromBottom (16);
    vBar.setBounds (r.removeFromRight (16));
    hBar.setBounds (bottom.withTrimmedLeft (keysW).withTrimmedRight (16));
    auto rr = r.removeFromTop (24);
    bars->setBounds (rr.withTrimmedLeft (keysW));
    auto v = r.removeFromBottom (velH);
    velocity->setBounds (v.withTrimmedLeft (keysW).withTrimmedTop (2));
    keys->setBounds (r.removeFromLeft (keysW));
    canvas->setBounds (r);
    if (! scrolled && canvas->getHeight() > 50)
    {
        // si apre sulle note che ci sono, oppure intorno al Do centrale
        scrolled = true;
        int lo = 127, hi = 0;
        for (auto& n : notes) { lo = jmin (lo, n.pitch); hi = jmax (hi, n.pitch); }
        const int mid = notes.empty() ? 60 : (lo + hi) / 2;
        scrollY = (127 - mid) * rowH - canvas->getHeight() * 0.5;
    }
    updateBars();
}
