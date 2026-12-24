#include "Mixer.h"
#include "Templates.h"
#include "Lang.h"
#include "ResourceCheck.h"
#include "PluginChooser.h"

using namespace juce;

// nome della traccia negli elenchi: bianco se il colore e quello normale
static Colour nameColour (const Track& t) { return t.fx || t.midi || t.colour > 0 ? look::trackColour (t) : col::text; }

static String sendText (double db) { return db <= -59.9 ? String ("off") : String (db, 1) + " dB"; }

StringArray MixerPanel::pairNames (const StringArray& outs)
{
    StringArray r;
    for (int i = 0; i < outs.size(); i += 2)
        r.add (i + 1 < outs.size() ? "Out " + String (i + 1) + "-" + String (i + 2) : "Out " + String (i + 1));
    return r;
}

static void drawMeter (Graphics& g, Rectangle<int> r, float level)
{
    g.setColour (col::bg);
    g.fillRect (r);
    const float db = Decibels::gainToDecibels (level, -60.0f);
    const float frac = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
    const int h = (int) (r.getHeight() * frac);
    g.setColour (db > -3.0f ? col::red : db > -12.0f ? col::orange : col::green);
    g.fillRect (r.withTop (r.getBottom() - h));
    if (col::isLight()) { g.setColour (col::dim.withAlpha (0.45f)); g.drawRect (r, 1); }     // sul chiaro il contorno lo fa trovare
}

static void setupKnob (Slider& s, double minV, double maxV, double step, double def)
{
    s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (Slider::TextBoxBelow, false, 64, 18);
    s.setRange (minV, maxV, step);
    s.setDoubleClickReturnValue (true, def);
    s.setColour (Slider::rotarySliderFillColourId, col::accent);
}

int MixerPanel::numOutputs() const { return jmin (maxOutChannels, engine.getOutputNames().size()); }

void MixerPanel::ensureMatrix (Track& t) const
{
    const int n = jmax (2, numOutputs());
    if ((int) t.matrix.size() < n) t.matrix.resize ((size_t) n, -100.0f);
}

void MixerPanel::setSend (int track, int outIndex, float db)
{
    if (track < 0 || track >= (int) project.tracks.size() || outIndex < 0 || outIndex >= (int) project.outputs.size()) return;
    auto& t = project.tracks[(size_t) track];
    ensureMatrix (t);
    const auto& o = project.outputs[(size_t) outIndex];
    const float v = db <= -59.9f ? -100.0f : db;
    if (o.first < (int) t.matrix.size()) t.matrix[(size_t) o.first] = v;
    if (o.stereo && o.first + 1 < (int) t.matrix.size()) t.matrix[(size_t) o.first + 1] = v;
    engine.updateTrackFlags();
    host.markDirty();
}

void MixerPanel::setBalance (int track, int outIndex, float bal)
{
    if (track < 0 || track >= (int) project.tracks.size() || outIndex < 0 || outIndex >= (int) project.outputs.size()) return;
    project.tracks[(size_t) track].setSendBal (project.outputs[(size_t) outIndex].first, bal);
    engine.updateTrackFlags();
    host.markDirty();
}

BalanceSlider::BalanceSlider() : Slider (LinearHorizontal, NoTextBox)
{
    setRange (-1.0, 1.0, 0.01);
    setDoubleClickReturnValue (true, 0.0);
    setSliderSnapsToMousePosition (false);
    setPopupDisplayEnabled (true, false, nullptr);
    setWantsKeyboardFocus (false);
    textFromValueFunction = [] (double v) { return text (v); };
    setTooltip (TR ("Bilanciamento di questa traccia verso questa uscita: sinistra o destra. Doppio clic: centro."));
}

String BalanceSlider::text (double v)
{
    const int p = roundToInt (std::abs (v) * 100.0);
    return p < 1 ? String (TR ("Centro")) : (v < 0 ? TR ("Sinistra ") : TR ("Destra ")) + String (p) + "%";
}

void BalanceSlider::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f, 1.0f);
    g.setColour (col::dim.withAlpha (0.2f));
    g.fillRoundedRectangle (r, 4.0f);
    const float cx = r.getCentreX(), x = cx + (float) getValue() * (r.getWidth() * 0.5f - 4.0f);
    g.setColour (col::orange.withAlpha (0.45f));
    g.fillRect (jmin (cx, x), r.getY() + 3.0f, std::abs (x - cx), r.getHeight() - 6.0f);
    g.setColour (col::dim);
    g.fillRect (cx - 0.5f, r.getY() + 1.0f, 1.0f, r.getHeight() - 2.0f);
    g.setColour (std::abs (getValue()) < 0.005 ? col::dim.brighter (0.4f) : col::orange);
    g.fillRoundedRectangle (x - 3.5f, r.getY(), 7.0f, r.getHeight(), 3.0f);
}

void MixerPanel::setFxSend (int track, int fxId, float db, int pre)
{
    if (track < 0 || track >= (int) project.tracks.size()) return;
    auto& t = project.tracks[(size_t) track];
    auto* m = t.findSend (fxId);
    if (m == nullptr) { t.sends.push_back ({ fxId, -100.0f, true }); m = &t.sends.back(); }
    m->db = db <= -59.9f ? -100.0f : db;
    if (pre >= 0) m->pre = pre == 1;
    engine.updateTrackFlags();
    host.markDirty();
}

void MixerPanel::addOutput (Component* target)
{
    // uscite della scheda ancora libere: singola o coppia
    PopupMenu m;
    const int outs = numOutputs();
    auto names = engine.getOutputNames();
    for (int c = 0; c < outs; ++c)
    {
        if (project.channelUsed (c)) continue;
        m.addItem (1000 + c, "Out " + String (c + 1) + TR (" singola  (") + names[c] + ")");
        if (c + 1 < outs && ! project.channelUsed (c + 1))
            m.addItem (2000 + c, "Out " + String (c + 1) + "-" + String (c + 2) + TR (" coppia stereo"));
    }
    if (outs == 0) m.addItem (-1, TR ("Nessuna uscita attiva: controlla Audio"), false);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [this] (int r) {
        if (r < 1000) return;
        OutputDef o;
        o.first = r % 1000;
        o.stereo = r >= 2000;
        project.outputs.push_back (o);
        std::sort (project.outputs.begin(), project.outputs.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        engine.updateTrackFlags();
        host.markDirty();
        refresh();
    });
}

// due uscite singole vicine (pari + successiva) si possono unire in coppia
// copia un plugin (con le sue impostazioni) o l'EQ su un'altra traccia
void MixerPanel::copyChainItem (int fromTrack, int fromDisp, int toTrack, int toDisp)
{
    if (fromTrack < 0 || toTrack < 0 || fromTrack >= (int) project.tracks.size() || toTrack >= (int) project.tracks.size()) return;
    auto& src = project.tracks[(size_t) fromTrack];
    auto& dst = project.tracks[(size_t) toTrack];
    auto itemOf = [] (const Track& t, int d) { const int eqPos = t.eq.position; return d == eqPos ? -1 : (d < eqPos ? d : d - 1); };
    const int srcItem = itemOf (src, fromDisp);
    if (srcItem < 0)
    {
        const int keepPos = dst.eq.position;
        dst.eq = src.eq;
        dst.eq.position = keepPos;
        engine.updateTrackFlags();
        host.markDirty();
        refresh();
        return;
    }
    auto* proc = engine.getPlugin (fromTrack, srcItem);
    if (proc == nullptr) return;
    int slot = itemOf (dst, toDisp);
    if (slot < 0) slot = toDisp < 4 ? itemOf (dst, toDisp + 1) : itemOf (dst, toDisp - 1);
    PluginSlot copy = src.plugins[(size_t) srcItem];
    MemoryBlock mb;
    proc->getStateInformation (mb);
    copy.setActiveState (mb.toBase64Encoding());
    copy.params = PluginHost::snapshotParams (*proc);
    const bool bypass = copy.bypass;
    auto doCopy = [this, toTrack, slot, copy, bypass] {
        host.closePluginEditors (toTrack);
        String err;
        if (! engine.setPlugin (toTrack, slot, copy, err))
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Copia plugin"), TR ("Impossibile copiare il plugin:\n") + err);
            return;
        }
        engine.setBypass (toTrack, slot, bypass);
        host.markDirty();
        refresh();
    };
    auto& occupied = dst.plugins[(size_t) slot];
    if (occupied.activeId().isEmpty()) { doCopy(); return; }
    auto* aw = new AlertWindow (TR ("Copia plugin"), TR ("Sostituire ") + occupied.activeName() + TR (" con la copia di ") + copy.activeName() + "?",
                                MessageBoxIconType::QuestionIcon, this);
    aw->addButton (TR ("S\xc3\xac"), 1, KeyPress (KeyPress::returnKey));
    aw->addButton ("No", 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([doCopy] (int r) { if (r == 1) doCopy(); }), true);
}

void MixerPanel::choosePlugin (int track, int slot)
{
    if (track < 0 || track >= (int) project.tracks.size()) return;
    auto sp = Component::SafePointer<MixerPanel> (this);
    PluginChooser::show (engine, project.tracks[(size_t) track].midi, this,
        [sp, track, slot] (const PluginDescription& d) {
            if (sp == nullptr || track >= (int) sp->project.tracks.size()) return;
            PluginSlot ps;
            ps.id = PluginHost::idFor (d);
            ps.name = d.name;
            sp->host.closePluginEditors (track);
            String err;
            if (! sp->engine.setPlugin (track, slot, ps, err))
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Plugin"), TR ("Impossibile caricare il plugin:\n") + err);
            sp->host.markDirty();
            sp->refresh();
        },
        [sp] { if (sp != nullptr) sp->host.scanPlugins(); });
}

bool MixerPanel::anyMissingOutput() const
{
    const int n = numOutputs();
    for (auto& o : project.outputs) if (o.first + (o.stereo ? 1 : 0) >= n) return true;
    return false;
}

bool MixerPanel::canJoin (int oi) const
{
    if (oi < 0 || oi >= (int) project.outputs.size()) return false;
    const auto& o = project.outputs[(size_t) oi];
    if (o.stereo || (o.first % 2) != 0) return false;
    for (auto& o2 : project.outputs) if (! o2.stereo && o2.first == o.first + 1) return true;
    return false;
}

void MixerPanel::toggleOutputLink (int oi)
{
    if (oi < 0 || oi >= (int) project.outputs.size()) return;
    auto& o = project.outputs[(size_t) oi];
    if (o.stereo)
    {
        // apertura: due uscite singole con lo stesso volume. Il bilanciamento diventa una differenza
        // di livello tra le due, cosi si sente come prima
        for (auto& t : project.tracks)
        {
            const float b = t.sendBal (o.first);
            if (b == 0.0f) continue;
            ensureMatrix (t);
            for (int k = 0; k < 2; ++k)
                if (o.first + k < (int) t.matrix.size() && t.matrix[(size_t) (o.first + k)] > -99.0f)
                {
                    const float v = t.matrix[(size_t) (o.first + k)] + Decibels::gainToDecibels (Track::balGain (b, k == 1), -100.0f);
                    t.matrix[(size_t) (o.first + k)] = v <= -59.9f ? -100.0f : v;
                }
            t.setSendBal (o.first, 0.0f);
        }
        const OutputDef right { o.first + 1, false, o.volDb, o.name.isNotEmpty() ? o.name + " R" : String(), o.locked };
        if (o.name.isNotEmpty()) o.name += " L";
        o.stereo = false;
        project.outputs.insert (project.outputs.begin() + oi + 1, right);
        engine.updateTrackFlags();
        host.markDirty();
        refresh();
        return;
    }
    if (! canJoin (oi)) return;
    const int ch = o.first;
    int other = -1;
    for (int j = 0; j < (int) project.outputs.size(); ++j)
        if (! project.outputs[(size_t) j].stereo && project.outputs[(size_t) j].first == ch + 1) other = j;
    bool differ = false;
    for (auto& t : project.tracks) if (std::abs (t.sendDb (ch) - t.sendDb (ch + 1)) > 0.05f) differ = true;
    auto finish = [this, ch, other] (int choice) {
        if (choice == 0) return;
        for (auto& t : project.tracks)
        {
            ensureMatrix (t);
            const float l = t.sendDb (ch), r = t.sendDb (ch + 1);
            const float v = choice == 1 ? l : choice == 2 ? r : (l <= -99.0f || r <= -99.0f ? jmax (l, r) : (l + r) * 0.5f);
            if ((size_t) ch + 1 < t.matrix.size()) { t.matrix[(size_t) ch] = v; t.matrix[(size_t) ch + 1] = v; }
        }
        for (auto& od : project.outputs) if (od.first == ch && ! od.stereo) od.stereo = true;
        if (other >= 0 && other < (int) project.outputs.size()) project.outputs.erase (project.outputs.begin() + other);
        engine.updateTrackFlags();
        host.markDirty();
        refresh();
    };
    if (! differ) { finish (3); return; }
    auto* aw = new AlertWindow ("Riunisci le uscite",
                                String::fromUTF8 ("Le due uscite hanno livelli diversi su alcune tracce.\nQuale valore tengo per la coppia?"),
                                MessageBoxIconType::QuestionIcon, this);
    aw->addButton ("Sinistro", 1);
    aw->addButton ("Destro", 2);
    aw->addButton ("Media", 3);
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create (finish), true);
}

// sposta un'uscita su altri canali della scheda, portandosi dietro le manopole di tutte le tracce
void MixerPanel::moveOutput (int oi, int newFirst)
{
    if (oi < 0 || oi >= (int) project.outputs.size()) return;
    auto& o = project.outputs[(size_t) oi];
    const int n = o.stereo ? 2 : 1;
    for (auto& t : project.tracks)
    {
        ensureMatrix (t);
        if ((int) t.matrix.size() < newFirst + n) t.matrix.resize ((size_t) (newFirst + n), -100.0f);
        float v[2] = { t.sendDb (o.first), t.sendDb (o.first + 1) };
        for (int k = 0; k < n; ++k) if (o.first + k < (int) t.matrix.size()) t.matrix[(size_t) (o.first + k)] = -100.0f;
        for (int k = 0; k < n; ++k) t.matrix[(size_t) (newFirst + k)] = v[k];
        if (o.stereo)
        {
            const float b = t.sendBal (o.first);
            t.setSendBal (o.first, 0.0f);
            t.setSendBal (newFirst, b);
        }
    }
    o.first = newFirst;
    std::sort (project.outputs.begin(), project.outputs.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    engine.updateTrackFlags();
    host.markDirty();
    refresh();
}

void MixerPanel::renameOutput (int oi)
{
    if (oi < 0 || oi >= (int) project.outputs.size()) return;
    auto& o = project.outputs[(size_t) oi];
    auto* aw = new AlertWindow ("Rinomina uscita", "Nome dell'uscita " + String (o.stereo ? "Out " + String (o.first + 1) + "-" + String (o.first + 2) : "Out " + String (o.first + 1))
                                + " (es. Cuffia batteria). Vuoto = nome normale:", MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("n", o.name);
    aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, oi] (int r) {
        if (r != 1 || oi >= (int) project.outputs.size()) return;
        project.outputs[(size_t) oi].name = aw->getTextEditorContents ("n").trim();
        host.markDirty();
        refresh();
    }), true);
}

void MixerPanel::removeOutput (int oi)
{
    if (oi < 0 || oi >= (int) project.outputs.size()) return;
    project.outputs.erase (project.outputs.begin() + oi);
    engine.updateTrackFlags();
    host.markDirty();
    refresh();
}

void MixerPanel::addEffect()
{
    Track t;
    t.fx = true;
    t.fxId = project.nextFxId++;
    t.name = TR ("Effetto ") + String (t.fxId);
    t.input = -1;
    t.monitor = false;
    t.page = project.currentPage;
    for (auto& o : project.outputs)
    {
        const int last = o.first + (o.stereo ? 1 : 0);
        if ((int) t.matrix.size() <= last) t.matrix.resize ((size_t) last + 1, -100.0f);
        t.matrix[(size_t) o.first] = 0.0f;
        if (o.stereo) t.matrix[(size_t) o.first + 1] = 0.0f;
    }
    project.tracks.push_back (t);
    engine.addTrackChain();
    engine.rebuild();
    host.markDirty();
    host.structureChanged();
}

//==============================================================================
// Catena: EQ interno + 4 plugin. INGRESSO in alto, USCITA in basso.
// Doppio clic: apre il plugin. Clic: menu. Trascinare: sposta, o copia su un'altra traccia. ON/OFF: bypass rapido.
class MixerPanel::ChainView : public Component, public DragAndDropTarget
{
public:
    // una riga della catena (plugin o EQ)
    class Row : public Component, private Timer
    {
    public:
        Row (ChainView& c, int d) : chain (c), disp (d)
        {
            power.setClickingTogglesState (true);
            power.setColour (TextButton::buttonOnColourId, col::green.darker (0.3f));
            power.setWantsKeyboardFocus (false);
            power.onClick = [this] { chain.powerClicked (disp, power.getToggleState()); };
            addAndMakeVisible (power);
        }
        String text;
        Colour fill = col::bg, ink = col::text;
        bool showPower = false, highlight = false;
        TextButton power { "ON" };

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (0.5f, 1.0f);
            g.setColour (fill);
            g.fillRoundedRectangle (r, 4.0f);
            if (highlight) { g.setColour (col::accent); g.drawRoundedRectangle (r, 4.0f, 2.0f); }
            g.setColour (ink);
            g.setFont (FontOptions (12.5f, Font::bold));
            g.drawText (text, getLocalBounds().withTrimmedRight (showPower ? 40 : 0).reduced (6, 0), Justification::centredLeft, true);
        }
        void resized() override { power.setBounds (getLocalBounds().removeFromRight (38).reduced (2, 3)); power.setVisible (showPower); }

        void mouseDown (const MouseEvent&) override { dragging = false; }
        void mouseDrag (const MouseEvent& e) override
        {
            if (dragging || e.getDistanceFromDragStart() < 8 || chain.isEmptyAt (disp)) return;
            dragging = true;
            stopTimer();
            if (auto* dc = DragAndDropContainer::findParentDragContainerFor (this))
                dc->startDragging ("catena:" + String (chain.trackIndex()) + ":" + String (disp), this);
        }
        void mouseUp (const MouseEvent& e) override
        {
            if (dragging || e.getDistanceFromDragStart() >= 8) return;
            if (e.getNumberOfClicks() >= 2) return;      // ci pensa il doppio clic
            startTimer (300);                             // aspetta un eventuale secondo tocco
        }
        void mouseDoubleClick (const MouseEvent&) override { stopTimer(); chain.openItem (disp); }
    private:
        void timerCallback() override { stopTimer(); chain.rowClicked (disp, this); }
        ChainView& chain;
        int disp;
        bool dragging = false;
    };

    ChainView (MixerPanel& m, int idx) : mixer (m), index (idx)
    {
        chainIn.setText (TR ("INGRESSO \xe2\x86\x93"), dontSendNotification);
        chainOut.setText (TR ("\xe2\x86\x93 USCITA"), dontSendNotification);
        for (auto* l : { &chainIn, &chainOut })
        {
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setColour (Label::textColourId, col::accent);
            l->setJustificationType (Justification::centred);
            l->setInterceptsMouseClicks (false, false);
            addAndMakeVisible (*l);
        }
        for (int d = 0; d < 5; ++d)
        {
            rows[d] = std::make_unique<Row> (*this, d);
            addAndMakeVisible (*rows[d]);
            up[d] = std::make_unique<ArrowButton> ("su", 0.75, col::accent);
            down[d] = std::make_unique<ArrowButton> ("giu", 0.25, col::accent);
            up[d]->setTooltip (TR ("Sposta prima nella catena (o trascina la riga)"));
            down[d]->setTooltip (TR ("Sposta dopo nella catena (o trascina la riga)"));
            up[d]->onClick = [this, d] { move (d, d - 1); };
            down[d]->onClick = [this, d] { move (d, d + 1); };
            addAndMakeVisible (*up[d]);
            addAndMakeVisible (*down[d]);
        }
        sync();
    }

    Track& track() { return mixer.project.tracks[(size_t) index]; }
    int trackIndex() const { return index; }

    // elemento visualizzato in posizione d: -1 = EQ, altrimenti indice dello slot
    int itemAt (int d)
    {
        const int eqPos = track().eq.position;
        if (d == eqPos) return -1;
        return d < eqPos ? d : d - 1;
    }
    bool isEmptyAt (int d) { const int it = itemAt (d); return it >= 0 && track().plugins[(size_t) it].activeId().isEmpty(); }

    void sync()
    {
        auto& t = track();
        for (int d = 0; d < 5; ++d)
        {
            const int it = itemAt (d);
            auto& row = *rows[d];
            if (it < 0)
            {
                row.text = t.eq.style == 0 ? TR ("EQ avanzato") : "EQ";
                row.fill = t.eq.enabled ? col::green.withAlpha (0.35f) : col::bg;
                row.ink = t.eq.enabled ? col::text : col::dim;
                row.showPower = true;
                row.power.setToggleState (t.eq.enabled, dontSendNotification);
                row.power.setButtonText (t.eq.enabled ? "ON" : "OFF");
                row.power.setTooltip (TR ("Accende o spegne l'EQ interno"));
                up[d]->setEnabled (d > 0);
                down[d]->setEnabled (d < 4);
            }
            else
            {
                auto& ps = t.plugins[(size_t) it];
                const bool loaded = mixer.engine.getPlugin (index, it) != nullptr;
                String txt = String (it + 1) + "  ";
                if (ps.activeId().isEmpty()) txt << (lang::english() ? "empty" : "vuoto");
                else
                {
                    txt << ps.activeName();
                    if (ps.disabled) txt << (PluginHost::formatOf (ps.id) == "AudioUnit" ? TR (" (solo Mac)") : TR (" (disattivato)"));
                    else if (! loaded) txt << TR (" (mancante)");
                }
                row.text = txt;
                const bool grey = ps.disabled || (ps.activeId().isNotEmpty() && ! loaded);
                row.fill = ps.activeId().isEmpty() ? col::bg : grey ? col::lift (0.02f)
                         : ps.bypass ? col::lift (0.05f) : col::accent.withAlpha (0.45f);
                row.ink = ps.bypass || grey ? col::dim : col::text;
                row.showPower = ps.activeId().isNotEmpty() && loaded;
                row.power.setToggleState (! ps.bypass, dontSendNotification);
                row.power.setButtonText (ps.bypass ? "OFF" : "ON");
                row.power.setTooltip (TR ("Bypass rapido del plugin (con una breve dissolvenza, niente clic)"));
                up[d]->setEnabled (d > 0 && ps.activeId().isNotEmpty());
                down[d]->setEnabled (d < 4 && ps.activeId().isNotEmpty());
            }
            row.resized();
            row.repaint();
            up[d]->setAlpha (up[d]->isEnabled() ? 1.0f : 0.25f);
            down[d]->setAlpha (down[d]->isEnabled() ? 1.0f : 0.25f);
        }
        resized();
    }

    void powerClicked (int d, bool on)
    {
        const int it = itemAt (d);
        if (it < 0) track().eq.enabled = on;
        else mixer.engine.setBypass (index, it, ! on);
        mixer.engine.updateTrackFlags();
        mixer.host.markDirty();
        sync();
    }

    void move (int from, int to)
    {
        if (to < 0 || to > 4) return;
        const int a = itemAt (from), b = itemAt (to);
        if (a < 0) track().eq.position = to;              // si sposta l'EQ
        else if (b < 0) track().eq.position = from;       // un plugin scavalca l'EQ
        else mixer.engine.movePlugin (index, a, b);
        mixer.engine.updateTrackFlags();
        mixer.host.markDirty();
        sync();
    }

    void openItem (int d)
    {
        const int it = itemAt (d);
        if (it < 0) { mixer.host.openEqEditor (index); return; }
        if (track().plugins[(size_t) it].activeId().isEmpty()) { mixer.choosePlugin (index, it); return; }
        if (mixer.engine.getPlugin (index, it) != nullptr) mixer.host.openPluginEditor (index, it);
        else mixer.host.fixPlugins();
    }

    void rowClicked (int d, Component* target)
    {
        const int it = itemAt (d);
        if (it < 0) { mixer.host.openEqEditor (index); return; }
        slotMenu (it, target);
    }

    void slotMenu (int s, Component* target)
    {
        auto& ps = track().plugins[(size_t) s];
        if (ps.activeId().isEmpty()) { mixer.choosePlugin (index, s); return; }
        PopupMenu m;
        const bool loaded = mixer.engine.getPlugin (index, s) != nullptr;
        m.addSectionHeader ("Slot " + String (s + 1) + ": " + ps.activeName());
        m.addItem (3, TR ("Apri finestra del plugin"), loaded);
        m.addItem (4, ps.bypass ? TR ("Riattiva (ON)") : "Bypass (OFF)", loaded);
        if (ps.disabled || ! loaded) m.addItem (6, TR ("Prova un'altra versione o scegli un sostituto..."));
        if (ps.usesAlt() || (ps.disabled && mixer.engine.plugins.isAvailable (ps.id))) m.addItem (9, TR ("Torna al plugin originale: ") + ps.name + " (" + PluginHost::formatOf (ps.id) + ")");
        m.addItem (7, TR ("Sostituisci con..."));
        m.addItem (5, TR ("Rimuovi plugin"));
        const auto presets = loaded ? PluginPresets::list (PluginPresets::describe (*mixer.engine.getPlugin (index, s)).name) : Array<File>();
        m.addSeparator();
        PopupMenu load, del;
        for (int i = 0; i < presets.size(); ++i)
        {
            load.addItem (1000 + i, presets[i].getFileNameWithoutExtension());
            del.addItem (5000 + i, presets[i].getFileNameWithoutExtension());
        }
        m.addSubMenu (TR ("Richiama un preset"), load, ! presets.isEmpty());
        m.addItem (8, TR ("Salva come preset..."), loaded);
        m.addSubMenu (TR ("Elimina un preset"), del, ! presets.isEmpty());
        auto sp = Component::SafePointer<ChainView> (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [sp, s, presets] (int r) {
            if (sp == nullptr || r == 0) return;
            auto& mx = sp->mixer;
            const int index = sp->index;
            if (r == 8) sp->savePreset (s);
            if (r >= 5000 && r - 5000 < presets.size()) presets[r - 5000].moveToTrash();
            else if (r >= 1000 && r - 1000 < presets.size())
                if (auto* p = mx.engine.getPlugin (index, s))
                {
                    String err;
                    if (PluginPresets::load (*p, presets[r - 1000], err)) mx.host.markDirty();
                    else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Preset", err);
                }
            if (r == 3) mx.host.openPluginEditor (index, s);
            if (r == 4) { mx.engine.setBypass (index, s, ! sp->track().plugins[(size_t) s].bypass); mx.host.markDirty(); sp->sync(); }
            if (r == 5) { mx.host.closePluginEditors (index); mx.engine.removePlugin (index, s); mx.host.markDirty(); sp->sync(); }
            if (r == 6) mx.host.fixPlugins();
            if (r == 9)
            {
                mx.host.closePluginEditors (index);
                auto& ps = sp->track().plugins[(size_t) s];
                const auto keep = ps.alt;
                String err;
                ps.alt = {};
                if (! mx.engine.loadSlot (index, s, err))
                {
                    ps.alt = keep;       // non si carica: resta quello che c'era
                    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Plugin"), TR ("Impossibile caricare il plugin:\n") + err);
                }
                else { ps.disabled = false; mx.host.markDirty(); }
                sp->sync();
            }
            if (r == 7) mx.choosePlugin (index, s);
        });
    }

    void savePreset (int s)
    {
        auto* aw = new AlertWindow (TR ("Salva come preset"), TR ("Nome del preset (es. Voce Peppe):"), MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", "");
        aw->addButton (TR ("Salva"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        auto sp = Component::SafePointer<ChainView> (this);
        aw->enterModalState (true, ModalCallbackFunction::create ([sp, s, aw] (int res) {
            const auto n = aw->getTextEditorContents ("n").trim();
            if (sp == nullptr || res != 1 || n.isEmpty()) return;
            auto* p = sp->mixer.engine.getPlugin (sp->index, s);
            if (p == nullptr) return;
            const auto f = PluginPresets::folder (PluginPresets::describe (*p).name).getChildFile (File::createLegalFileName (n) + ".ppreset");
            auto write = [sp, s, n] {
                if (sp == nullptr) return;
                String err;
                if (auto* q = sp->mixer.engine.getPlugin (sp->index, s))
                    if (! PluginPresets::save (*q, n, err)) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Preset", err);
            };
            if (! f.existsAsFile()) { write(); return; }
            AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Preset", TR ("Esiste gi\xc3\xa0 un preset con questo nome. Lo sostituisco?"), TR ("S\xc3\xac"), "No", sp.getComponent(),
                                          ModalCallbackFunction::create ([write] (int ok) { if (ok) write(); }));
        }), true);
    }

    // trascinamento: posizione di arrivo nella catena
    int dispAtY (int y) const
    {
        for (int d = 0; d < 5; ++d) if (y < rows[d]->getBottom()) return d;
        return 4;
    }
    bool isInterestedInDragSource (const SourceDetails& sd) override { return sd.description.toString().startsWith ("catena:"); }
    void itemDragMove (const SourceDetails& sd) override { setHighlight (dispAtY (sd.localPosition.y)); }
    void itemDragExit (const SourceDetails&) override { setHighlight (-1); }
    void itemDropped (const SourceDetails& sd) override
    {
        setHighlight (-1);
        auto parts = StringArray::fromTokens (sd.description.toString(), ":", "");
        if (parts.size() < 3) return;
        const int fromTrack = parts[1].getIntValue(), fromDisp = parts[2].getIntValue();
        const int toDisp = dispAtY (sd.localPosition.y);
        if (fromTrack == index)
        {
            // spostamento nella stessa traccia, un passo alla volta
            int d = fromDisp;
            while (d < toDisp) { move (d, d + 1); ++d; }
            while (d > toDisp) { move (d, d - 1); --d; }
            return;
        }
        mixer.copyChainItem (fromTrack, fromDisp, index, toDisp);
    }

    void paint (Graphics& g) override
    {
        g.setColour (col::accent.withAlpha (0.5f));
        g.fillRect (chainLine);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        chainIn.setBounds (r.removeFromTop (14));
        const int top = r.getY();
        const int rowH = jmin (30, (r.getHeight() - 14) / 5);
        for (int d = 0; d < 5; ++d)
        {
            auto rr = r.removeFromTop (rowH).reduced (0, 1);
            auto arrows = rr.removeFromRight (24);
            up[d]->setBounds (arrows.removeFromTop (arrows.getHeight() / 2).reduced (2, 0));
            down[d]->setBounds (arrows.reduced (2, 0));
            rows[d]->setBounds (rr);
        }
        chainLine = Rectangle<int> (0, top, 2, r.getY() - top);
        chainOut.setBounds (r.removeFromTop (14));
    }

private:
    void setHighlight (int d) { for (int k = 0; k < 5; ++k) { rows[k]->highlight = k == d; rows[k]->repaint(); } }

    MixerPanel& mixer;
    int index;
    Label chainIn, chainOut;
    std::unique_ptr<Row> rows[5];
    std::unique_ptr<ArrowButton> up[5], down[5];
    Rectangle<int> chainLine;
};

//==============================================================================
class MixerPanel::Strip : public Component
{
public:
    Strip (MixerPanel& m, int idx) : mixer (m), index (idx)
    {
        const Mode mode = mixer.project.mode;
        name.setFont (FontOptions (15.0f, Font::bold));
        name.setJustificationType (Justification::centred);
        name.setTooltip (TR ("Clic per il menu della traccia"));
        name.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (nameBtn);
        addAndMakeVisible (name);
        addAndMakeVisible (icon);
        nameBtn.onClick = [this] { mixer.host.trackMenu (index, &nameBtn); };

        // ingresso: audio oppure MIDI (dispositivo + canale)
        input.onChange = [this] { track().input = input.getSelectedId() - 2; changed(); };
        midiDev.onChange = [this] {
            const int id = midiDev.getSelectedId();
            auto devs = mixer.engine.getMidiInputs();
            track().midiDevice = id >= 2 && id - 2 < devs.size() ? devs[id - 2].identifier : String();
            changed();
        };
        midiCh.addItem (TR ("Canale: All"), 1);
        for (int c = 1; c <= 16; ++c) midiCh.addItem (TR ("Canale ") + String (c), c + 1);
        midiCh.setTooltip (TR ("All = legge tutto quello che arriva. Un canale (es. 10 per la batteria) evita di mescolare pi\xc3\xb9 strumenti."));
        midiCh.onChange = [this] { track().midiChannel = midiCh.getSelectedId() - 1; changed(); };
        midiOut.onChange = [this] {
            const int id = midiOut.getSelectedId();
            auto devs = mixer.engine.getMidiOutputs();
            track().midiOutDevice = id >= 2 && id - 2 < devs.size() ? devs[id - 2].identifier : String();
            changed();
        };
        for (auto* c : { &input, &midiDev, &midiCh, &midiOut }) addChildComponent (*c);

        chain = std::make_unique<ChainView> (mixer, index);
        addAndMakeVisible (*chain);

        output.onChange = [this] { track().output = output.getSelectedId() - 2; changed(); };
        // nel provino in Studio da Bridge o Sala prove tutto va al master: niente uscite dirette
        if (mode == Mode::Bridge || (mode == Mode::Studio && mixer.project.homeMode == Mode::Studio)) addAndMakeVisible (output);
        toMaster.setButtonText (TR ("anche al master"));
        toMaster.onClick = [this] { track().toMaster = toMaster.getToggleState(); changed (false); };
        if (mode == Mode::Studio) addChildComponent (toMaster);

        // Bridge: un solo fader, il ritorno al mixer (il volume del riascolto sta sulla timeline)
        lock.setClickingTogglesState (true);
        lock.setColour (TextButton::buttonOnColourId, col::orange.darker (0.3f));
        lock.setTooltip ("Blocca il livello del ritorno");
        lock.onClick = [this] { track().returnLock = lock.getToggleState(); fader.setEnabled (! track().returnLock); sync(); changed (false); };
        faderLabel.setText ("RITORNO", dontSendNotification);
        faderLabel.setFont (FontOptions (12.0f, Font::bold));
        faderLabel.setJustificationType (Justification::centred);
        faderLabel.setColour (Label::textColourId, col::text);
        if (mode == Mode::Bridge) { addAndMakeVisible (lock); addAndMakeVisible (faderLabel); }

        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 70, 20);
        if (mode == Mode::Bridge) fader.setRange (-12.0, 12.0, 0.1);
        else { fader.setRange (-60.0, 12.0, 0.1); fader.setSkewFactorFromMidPoint (-12.0); }
        fader.setTextValueSuffix (" dB");
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.onValueChange = [this, mode] { (mode == Mode::Bridge ? track().returnDb : track().volumeDb) = (float) fader.getValue(); changed (false); };
        if (mode == Mode::Bridge) fader.setTooltip ("Livello del ritorno al mixer: quello che torna sul canale. Doppio clic: 0 dB.");
        if (mode == Mode::Rehearsal) fader.setTooltip ("Volume della traccia: abbassa insieme tutto quello che manda alle uscite");
        addAndMakeVisible (fader);

        // Rehearsal: una manopola per ogni coppia d'uscita (due se la coppia e sbloccata).
        // Studio: solo le mandate agli effetti condivisi, se ce ne sono
        if (mode != Mode::Bridge)
        {
            knobView.setViewedComponent (&knobHolder, false);
            knobView.setScrollBarsShown (true, false);
            knobView.setScrollBarThickness (8);
            addAndMakeVisible (knobView);
            buildSends();
        }

        auto setupBtn = [this] (TextButton& b, Colour c, std::function<void (bool)> f) {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonOnColourId, c);
            b.onClick = [&b, f] { f (b.getToggleState()); };
            addAndMakeVisible (b);
        };
        setupBtn (mute, col::orange.darker (0.2f), [this] (bool v) { track().mute = v; changed(); });
        solo.setClickingTogglesState (false);
        solo.setColour (TextButton::buttonOnColourId, Colour (0xffe8d44d).darker (0.2f));
        solo.setTooltip (TR ("Solo (si somma agli altri). Ctrl/Cmd-clic o pressione lunga: solo esclusivo."));
        solo.onSolo = [this] (bool ex) { mixer.host.soloClick (index, ex); };
        addAndMakeVisible (solo);
        setupBtn (arm, col::red, [this] (bool v) { track().arm = v; changed(); });
        setupBtn (mon, col::green.darker (0.2f), [this] (bool v) { track().monitor = v; changed(); });
        mon.setTooltip (TR ("Ascolto dal vivo: spento registri senza sentire. Il Mute invece zittisce tutta la traccia."));
        mon.setVisible (mode != Mode::Bridge && ! track().fx);
        arm.setVisible (! track().fx);
        if (! track().fx) addAndMakeVisible (led);
        if (track().fx) { input.setVisible (false); fxLabel.setText (TR ("EFFETTO CONDIVISO"), dontSendNotification); }
        fxLabel.setFont (FontOptions (11.0f, Font::bold));
        fxLabel.setJustificationType (Justification::centred);
        fxLabel.setColour (Label::textColourId, col::violet);
        addChildComponent (fxLabel);

        refreshLists();
        sync();
    }

    Track& track() { return mixer.project.tracks[(size_t) index]; }

    void buildSends()
    {
        sends.clear(); sendLabels.clear(); sendMap.clear(); preBtns.clear(); preFx.clear(); bals.clear();
        auto& p = mixer.project;
        if (p.mode == Mode::Studio)
        {
            auto* s = sends.add (new PanKnob());
            setupKnob (*s, -1.0, 1.0, 0.01, 0.0);
            s->textFromValueFunction = [] (double v) { return PanKnob::text (v); };
            s->updateText();
            s->setTooltip (TR ("Pan: sinistra o destra. Doppio clic: centro."));
            s->onValueChange = [this, s] { track().pan = (float) s->getValue(); changed (false); };
            knobHolder.addAndMakeVisible (s);
            auto* l = sendLabels.add (new Label());
            l->setText ("Pan", dontSendNotification);
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setJustificationType (Justification::centred);
            l->setColour (Label::textColourId, col::text);
            knobHolder.addAndMakeVisible (l);
            sendMap.push_back ({ 2, 0 });
        }
        // una manopola per ogni uscita controllata
        for (int oi = 0; p.mode == Mode::Rehearsal && oi < (int) p.outputs.size(); ++oi)
        {
            auto* s = sends.add (new FineSlider());
            setupKnob (*s, -60.0, 6.0, 0.1, 0.0);
            s->textFromValueFunction = [] (double v) { return sendText (v); };
            s->setTooltip ("Livello verso questa uscita. Shift o due dita: fine. Doppio clic: 0 dB.");
            s->onValueChange = [this, s, oi] { mixer.setSend (index, oi, (float) s->getValue()); };
            s->setColour (Slider::rotarySliderFillColourId, col::orange);
            knobHolder.addAndMakeVisible (s);
            auto* l = sendLabels.add (new Label());
            l->setText (p.outputName (p.outputs[(size_t) oi]), dontSendNotification);
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setJustificationType (Justification::centred);
            l->setColour (Label::textColourId, col::orange);
            knobHolder.addAndMakeVisible (l);
            sendMap.push_back ({ 0, oi });
            // uscita stereo: da che lato si sente questa traccia, solo qui
            BalanceSlider* b = nullptr;
            if (p.outputs[(size_t) oi].stereo)
            {
                b = new BalanceSlider();
                b->onValueChange = [this, b, oi] { mixer.setBalance (index, oi, (float) b->getValue()); };
                knobHolder.addAndMakeVisible (b);
            }
            bals.add (b);
        }
        // mandate agli effetti condivisi (le tracce effetto non ne hanno)
        if (track().fx) return;
        for (auto& ft : p.tracks)
        {
            if (! ft.fx) continue;
            const int id = ft.fxId;
            auto* s = sends.add (new FineSlider());
            setupKnob (*s, -60.0, 6.0, 0.1, 0.0);
            s->textFromValueFunction = [] (double v) { return sendText (v); };
            s->setTooltip (TR ("Mandata all'effetto condiviso"));
            s->setColour (Slider::rotarySliderFillColourId, col::violet);
            s->onValueChange = [this, s, id] { mixer.setFxSend (index, id, (float) s->getValue(), -1); };
            knobHolder.addAndMakeVisible (s);
            auto* l = sendLabels.add (new Label());
            l->setText (ft.name, dontSendNotification);
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setJustificationType (Justification::centred);
            l->setColour (Label::textColourId, col::violet);
            knobHolder.addAndMakeVisible (l);
            sendMap.push_back ({ 1, id });
            auto* b = preBtns.add (new TextButton ("PRE"));
            b->setTooltip (TR ("PRE: la mandata non cambia col volume della traccia. POST: segue il volume."));
            b->setColour (TextButton::buttonColourId, col::violet.withAlpha (0.5f));
            b->onClick = [this, id] {
                auto* m = track().findSend (id);
                const bool pre = m == nullptr ? true : m->pre;
                mixer.setFxSend (index, id, m == nullptr ? -100.0f : m->db, pre ? 0 : 1);
                sync();
            };
            b->setWantsKeyboardFocus (false);
            knobHolder.addAndMakeVisible (b);
            preFx.push_back (id);
        }
    }

    int preferredHeight() const
    {
        // altezza che serve nella Rehearsal Room (si scorre in verticale se non basta)
        const int knobRows = ((int) sendMap.size() + 1) / 2;
        const auto& t = mixer.project.tracks[(size_t) index];
        return 6 + 24 + (t.fx ? 18 : (t.midi ? 52 : 28)) + 2 + 178 + 4 + knobRows * 86 + 4 + 170 + 60 + 8;
    }

    void refreshLists()
    {
        input.clear (dontSendNotification);
        input.addItem (TR ("In: nessuno"), 1);
        auto ins = mixer.engine.getInputNames();
        for (int i = 0; i < ins.size(); ++i)
            input.addItem (track().stereo && i + 1 < ins.size() ? "In " + String (i + 1) + "-" + String (i + 2) + " (stereo)"
                                                                : "In " + String (i + 1) + ": " + ins[i], i + 2);
        midiDev.clear (dontSendNotification);
        midiDev.addItem (TR ("MIDI: tutti i dispositivi"), 1);
        auto devs = mixer.engine.getMidiInputs();
        for (int i = 0; i < devs.size(); ++i) midiDev.addItem ("MIDI: " + devs[i].name, i + 2);
        for (auto& b : mixer.engine.getBusyMidiInputs()) { midiDev.addItem ("MIDI: " + b + TR (" (occupata da un altro programma)"), 900 + midiDev.getNumItems()); midiDev.setItemEnabled (899 + midiDev.getNumItems(), false); }
        midiOut.clear (dontSendNotification);
        midiOut.addItem (TR ("Uscita MIDI: nessuna"), 1);
        auto outsM = mixer.engine.getMidiOutputs();
        for (int i = 0; i < outsM.size(); ++i) midiOut.addItem (TR ("Uscita MIDI: ") + outsM[i].name, i + 2);
        output.clear (dontSendNotification);
        if (mixer.project.mode == Mode::Studio) output.addItem (TR ("Uscita: Master"), 1);
        else output.addItem (TR ("Uscita: nessuna"), 1);
        auto outs = mixer.engine.getOutputNames();
        for (int i = 0; i < outs.size(); ++i) output.addItem ("Out " + String (i + 1) + ": " + outs[i], i + 2);
    }

    void sync()
    {
        auto& t = track();
        name.setText ((t.midi ? "[MIDI] " : "") + t.name, dontSendNotification);
        const bool midiT = t.midi;
        input.setVisible (! midiT && ! t.fx);
        fxLabel.setVisible (t.fx);
        midiDev.setVisible (midiT);
        midiCh.setVisible (midiT);
        midiOut.setVisible (midiT);
        const int ins = mixer.engine.getInputNames().size(), outs = mixer.engine.getOutputNames().size();
        input.setSelectedId (t.input >= 0 && t.input < ins ? t.input + 2 : 1, dontSendNotification);
        int md = 1;
        auto devs = mixer.engine.getMidiInputs();
        for (int i = 0; i < devs.size(); ++i) if (devs[i].identifier == t.midiDevice) md = i + 2;
        midiDev.setSelectedId (md, dontSendNotification);
        if (t.midiDevice.isNotEmpty() && md == 1) midiDev.setText (TR ("MIDI: non collegato"), dontSendNotification);
        midiCh.setSelectedId (t.midiChannel + 1, dontSendNotification);
        int mo = 1;
        auto outsM = mixer.engine.getMidiOutputs();
        for (int i = 0; i < outsM.size(); ++i) if (outsM[i].identifier == t.midiOutDevice) mo = i + 2;
        midiOut.setSelectedId (mo, dontSendNotification);
        output.setSelectedId (t.output >= 0 && t.output < outs ? t.output + 2 : 1, dontSendNotification);
        toMaster.setToggleState (t.toMaster, dontSendNotification);
        toMaster.setVisible (mixer.project.mode == Mode::Studio && t.output >= 0);
        const bool bridge = mixer.project.mode == Mode::Bridge;
        fader.setValue (bridge ? t.returnDb : t.volumeDb, dontSendNotification);
        fader.setEnabled (! bridge || ! t.returnLock);
        fader.setAlpha (fader.isEnabled() ? 1.0f : 0.55f);
        icon.set (t);
        nameBtn.setColour (TextButton::buttonColourId, t.colour > 0 && ! t.fx ? look::trackColour (t).withAlpha (0.38f) : col::lift (0.08f));
        lock.setToggleState (t.returnLock, dontSendNotification);
        lock.setButtonText (t.returnLock ? "Bloccato" : "Blocca");
        for (int oi = 0; oi < bals.size() && oi < (int) mixer.project.outputs.size(); ++oi)
            if (bals[oi] != nullptr) bals[oi]->setValue (t.sendBal (mixer.project.outputs[(size_t) oi].first), dontSendNotification);
        for (int i = 0; i < sends.size(); ++i)
        {
            const auto [kind, v] = sendMap[(size_t) i];
            if (kind == 2) { sends[i]->setValue (t.pan, dontSendNotification); continue; }
            float db = -100.0f;
            if (kind == 0 && v < (int) mixer.project.outputs.size()) db = t.sendDb (mixer.project.outputs[(size_t) v].first);
            if (kind == 1) if (auto* m = t.findSend (v)) db = m->db;
            sends[i]->setValue (jmax (-60.0f, db), dontSendNotification);
        }
        for (int i = 0; i < preBtns.size(); ++i)
        {
            auto* m = t.findSend (preFx[(size_t) i]);
            const bool pre = m == nullptr || m->pre;
            preBtns[i]->setButtonText (pre ? "PRE" : "POST");
            preBtns[i]->setColour (TextButton::buttonColourId, pre ? col::violet.withAlpha (0.5f) : col::lift (0.1f));
        }
        mute.setToggleState (t.mute, dontSendNotification);
        solo.setToggleState (t.solo, dontSendNotification);
        arm.setToggleState (t.arm, dontSendNotification);
        mon.setToggleState (t.monitor, dontSendNotification);
        chain->sync();
        const bool rec = mixer.engine.isRecording();
        input.setEnabled (! rec);
        arm.setEnabled (! rec);
        resized();
    }

    void changed (bool syncOthers = true)
    {
        mixer.engine.updateTrackFlags();
        mixer.host.markDirty();
        if (syncOthers) mixer.host.modelChanged();
    }

    void paint (Graphics& g) override
    {
        g.setColour (mixer.engine.isRecording() && track().arm ? col::red.withAlpha (0.12f) : col::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 6.0f);
        if (col::theme == 2) { g.setColour (col::dim.withAlpha (0.6f)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.5f), 6.0f, 1.0f); }
        // colore scelto, oppure del tipo: blu audio, verde MIDI, viola effetto condiviso
        g.setColour (look::trackColour (track()));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2).removeFromTop (5.0f), 2.0f);
        drawMeter (g, meterArea, level);
        if (! inArea.isEmpty())
        {
            // quello che arriva alla traccia, prima di tutto: si muove anche col Mute o con l'altoparlante spento
            g.setColour (col::bg);
            g.fillRect (inArea);
            const float f = jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (inLevel, -60.0f) + 60.0f) / 60.0f);
            g.setColour (col::accent);
            g.fillRect (inArea.withTop (inArea.getBottom() - (int) ((float) inArea.getHeight() * f)));
            if (col::isLight()) { g.setColour (col::dim.withAlpha (0.45f)); g.drawRect (inArea, 1); }
            g.setColour (col::dim);
            g.setFont (FontOptions (9.0f, Font::bold));
            g.drawText ("IN", inArea.expanded (6, 0).withY (inArea.getBottom() + 2).withHeight (11), Justification::centred);
        }
        if (! clipArea.isEmpty())
        {
            g.setColour (clipOn ? col::red : col::bg);
            g.fillRoundedRectangle (clipArea.toFloat(), 3.0f);
            g.setColour (clipOn ? Colours::white : col::dim.withAlpha (0.6f));
            g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("CLIP", clipArea, Justification::centred);
        }
        if (track().midi)
        {
            g.setColour (midiBlink > 0 ? col::green : col::bg);
            g.fillEllipse (ledArea.toFloat());
        }
    }

    void setLevel (float l, int midiAct)
    {
        // lo stesso volume si muove anche dalla timeline
        const double v = jlimit (fader.getMinimum(), fader.getMaximum(), (double) (mixer.project.mode == Mode::Bridge ? track().returnDb : track().volumeDb));
        if (! fader.isMouseButtonDown() && std::abs (fader.getValue() - v) > 0.06) fader.setValue (v, dontSendNotification);
        if (midiAct != lastMidi) { lastMidi = midiAct; midiBlink = 4; repaint (ledArea); }
        else if (midiBlink > 0 && --midiBlink == 0) repaint (ledArea);
        if (std::abs (l - level) > 0.005f) { level = l; repaint (meterArea); }
        const bool c = mixer.engine.getClip (index);
        if (c != clipOn) { clipOn = c; repaint (clipArea); }
        if (track().fx) return;
        const float in = mixer.engine.getInputLevel (index);
        if (std::abs (in - inLevel) > 0.002f) { inLevel = in; repaint (inArea); }
        led.set (track().arm ? mixer.engine.getSignalState (index) : (int) RecLed::Off);
    }

    // la spia CLIP resta accesa: si spegne cliccandola
    void mouseDown (const MouseEvent& e) override
    {
        if (clipArea.contains (e.getPosition())) { mixer.engine.resetClip (index); clipOn = false; repaint (clipArea); }
    }

    void resized() override
    {
        const Mode mode = mixer.project.mode;
        auto r = getLocalBounds().reduced (8, 6);
        const bool small = getHeight() < 640;          // schermo piccolo (es. tablet 10")
        auto nr = r.removeFromTop (24);
        ledArea = track().midi ? nr.removeFromRight (12).withSizeKeepingCentre (10, 10) : Rectangle<int>();
        nameBtn.setBounds (nr);
        icon.setBounds (nr.withWidth (24).reduced (1));
        name.setBounds (icon.isEmpty() ? nr : nr.withTrimmedLeft (22));
        if (track().fx) fxLabel.setBounds (r.removeFromTop (18));
        else if (track().midi)
        {
            midiDev.setBounds (r.removeFromTop (26).reduced (0, 2));
            midiCh.setBounds (r.removeFromTop (26).reduced (0, 2));
        }
        else input.setBounds (r.removeFromTop (28).reduced (0, 2));
        r.removeFromTop (2);
        chain->setBounds (r.removeFromTop (small ? 14 + 5 * 22 + 14 : 14 + 5 * 30 + 14));
        if (track().midi) midiOut.setBounds (r.removeFromTop (26).reduced (0, 2));
        if (output.isVisible()) output.setBounds (r.removeFromTop (28).reduced (0, 2));
        if (mode == Mode::Studio && toMaster.isVisible()) toMaster.setBounds (r.removeFromTop (22));
        r.removeFromTop (4);

        // pulsanti M S R IN: sempre in fondo, sempre visibili
        auto bottomBtns = r.removeFromBottom (mode == Mode::Bridge ? 30 : 60);
        if (mode == Mode::Bridge)
        {
            mute.setBounds (bottomBtns.removeFromLeft (bottomBtns.getWidth() / 3).reduced (2));
            solo.setBounds (bottomBtns.removeFromLeft (bottomBtns.getWidth() / 2).reduced (2));
            led.setBounds (bottomBtns.removeFromLeft (16));
            arm.setBounds (bottomBtns.reduced (2));
        }
        else
        {
            auto b1 = bottomBtns.removeFromTop (30);
            mute.setBounds (b1.removeFromLeft (b1.getWidth() / 2).reduced (2));
            solo.setBounds (b1.reduced (2));
            if (! track().fx)
            {
                auto ar = bottomBtns.removeFromLeft (bottomBtns.getWidth() / 2);
                led.setBounds (ar.removeFromLeft (18));
                arm.setBounds (ar.reduced (2));
                mon.setBounds (bottomBtns.reduced (2));
            }
        }
        r.removeFromBottom (2);
        // spia CLIP dell'ingresso (solo tracce audio)
        clipArea = (! track().midi && ! track().fx) ? r.removeFromBottom (16).reduced (14, 1) : Rectangle<int>();
        r.removeFromBottom (2);

        const int minFader = small ? 100 : 140;       // il fader si accorcia fino a qui, poi scorrono le manopole
        if (mode == Mode::Bridge)
        {
            // il blocco sta accanto al fader che blocca
            auto lr = r.removeFromTop (22);
            lock.setBounds (lr.removeFromRight (76));
            faderLabel.setBounds (lr);
            r.removeFromTop (2);
        }
        if (mode != Mode::Bridge && ! sends.isEmpty())
        {
            // griglia di manopole: due per riga (uscite in arancione, effetti in viola)
            const int rowsN = (sends.size() + 1) / 2;
            const int room = jmax (0, r.getHeight() - minFader - 4);
            // altezza di ogni riga secondo lo spazio; sotto il minimo si scorre, cosi le manopole restano usabili
            const int kh = rowsN > 0 ? jlimit (86, 94, room / rowsN) : 94;
            const int need = rowsN * kh;
            const int shown = jmin (need, jmax (kh, room));
            const bool scroll = need > shown;
            knobView.setBounds (r.removeFromTop (shown));
            const int w = knobView.getWidth() - (scroll ? 8 : 0);
            knobHolder.setSize (w, need);
            const int cols = 2;
            const int kw = w / cols;
            int pb = 0;
            for (int i = 0; i < sends.size(); ++i)
            {
                const int cx = (i % cols) * kw, cy = (i / cols) * kh;
                sendLabels[i]->setBounds (cx, cy, kw, 13);
                if (sends[i]->getTextBoxHeight() != 15) sends[i]->setTextBoxStyle (Slider::TextBoxBelow, false, 64, 15);
                if (sendMap[(size_t) i].first == 1 && pb < preBtns.size())
                {
                    sends[i]->setBounds (cx, cy + 11, kw, kh - 28);
                    preBtns[pb++]->setBounds (cx + 12, cy + kh - 17, kw - 24, 15);
                }
                else if (auto* b = sendMap[(size_t) i].first == 0 ? bals[sendMap[(size_t) i].second] : nullptr)
                {
                    sends[i]->setBounds (cx, cy + 11, kw, kh - 28);
                    b->setBounds (cx + 6, cy + kh - 17, kw - 12, 14);
                }
                else sends[i]->setBounds (cx, cy + 11, kw, kh - 28);
            }
            r.removeFromTop (4);
        }
        meterArea = r.removeFromRight (12).withTrimmedBottom (22);
        r.removeFromRight (4);
        inArea = track().fx ? Rectangle<int>() : r.removeFromRight (6).withTrimmedBottom (22);
        r.removeFromRight (2);
        fader.setBounds (r);
    }

    static int preferredWidth (const MixerPanel&) { return 170; }

private:
    MixerPanel& mixer;
    int index;
    Label name, faderLabel;
    TrackIcon icon;
    TextButton nameBtn;
    ComboBox input, midiDev, midiCh, midiOut, output;
    ToggleButton toMaster;
    std::unique_ptr<ChainView> chain;
    TextButton lock { "Blocca" };
    Slider fader;
    Viewport knobView;
    Component knobHolder;
    OwnedArray<FineSlider> sends;
    OwnedArray<Label> sendLabels;
    OwnedArray<BalanceSlider> bals;                 // uno per uscita (vuoto se mono)
    std::vector<std::pair<int, int>> sendMap;   // (0 = uscita, indice) oppure (1 = effetto, id)
    OwnedArray<TextButton> preBtns;
    std::vector<int> preFx;
    Label fxLabel;
    Rectangle<int> meterArea, inArea, ledArea;
    float level = 0.0f, inLevel = 0.0f;
    bool clipOn = false;
    Rectangle<int> clipArea;
    int lastMidi = 0, midiBlink = 0;

public:
    TextButton mute { "M" }, arm { "R" };
    SpeakerButton mon;
    RecLed led;
    SoloButton solo;
    int trackIndex() const { return index; }
    int heightNeeded() const { return preferredHeight(); }
};

//==============================================================================
// Rehearsal Room: tutte le tracce verso una sola uscita (come un mix in cuffia)
class MixerPanel::OutputView : public Component, private Timer
{
public:
    explicit OutputView (MixerPanel& m) : mixer (m)
    {
        pairBox.onChange = [this] { mixer.project.viewOutPair = pairBox.getSelectedId() - 1; mixer.host.markDirty(); rebuild(); };
        addAndMakeVisible (pairBox);
        title.setFont (FontOptions (15.0f, Font::bold));
        addAndMakeVisible (title);
        viewport.setViewedComponent (&holder, false);
        viewport.setScrollBarsShown (false, true);
        addAndMakeVisible (viewport);
        startTimerHz (lightGraphics (m.engine.settings()) ? 12 : 20);
    }

    void rebuild()
    {
        auto& p = mixer.project;
        pairBox.clear (dontSendNotification);
        for (int i = 0; i < (int) p.outputs.size(); ++i) pairBox.addItem (p.outputName (p.outputs[(size_t) i]), i + 1);
        faders.clear(); names.clear(); bals.clear(); icons.clear();
        if (p.outputs.empty()) { title.setText ("Nessuna uscita: aggiungila con \"+ Uscita\"", dontSendNotification); resized(); return; }
        const int oi = jlimit (0, (int) p.outputs.size() - 1, p.viewOutPair);
        pairBox.setSelectedId (oi + 1, dontSendNotification);
        title.setText ("Mix verso " + p.outputName (p.outputs[(size_t) oi]) + (p.outputs[(size_t) oi].stereo ? " (stereo)" : " (mono)"), dontSendNotification);
        for (int t : mixer.visibleTracks())
        {
            auto* f = faders.add (new Slider (Slider::LinearVertical, Slider::TextBoxBelow));
            f->setRange (-60.0, 6.0, 0.1);
            f->setSkewFactorFromMidPoint (-12.0);
            f->setDoubleClickReturnValue (true, 0.0);
            f->textFromValueFunction = [] (double v) { return sendText (v); };
            f->setValue (jmax (-60.0f, p.tracks[(size_t) t].sendDb (p.outputs[(size_t) oi].first)), dontSendNotification);
            f->onValueChange = [this, f, t, oi] { mixer.setSend (t, oi, (float) f->getValue()); };
            holder.addAndMakeVisible (f);
            if (p.outputs[(size_t) oi].stereo)
            {
                auto* b = bals.add (new BalanceSlider());
                b->setValue (p.tracks[(size_t) t].sendBal (p.outputs[(size_t) oi].first), dontSendNotification);
                b->onValueChange = [this, b, t, oi] { mixer.setBalance (t, oi, (float) b->getValue()); };
                holder.addAndMakeVisible (b);
            }
            auto* l = names.add (new Label());
            l->setText (p.tracks[(size_t) t].name, dontSendNotification);
            l->setJustificationType (Justification::centred);
            l->setFont (FontOptions (14.0f, Font::bold));
            l->setColour (Label::textColourId, nameColour (p.tracks[(size_t) t]));
            auto* ic = icons.add (new TrackIcon());
            ic->set (p.tracks[(size_t) t]);
            holder.addAndMakeVisible (ic);
            holder.addAndMakeVisible (l);
        }
        resized();
    }

    void paint (Graphics& g) override
    {
        g.fillAll (col::bg);
        auto& p = mixer.project;
        if (p.outputs.empty()) return;
        const auto& o = p.outputs[(size_t) jlimit (0, (int) p.outputs.size() - 1, p.viewOutPair)];
        auto m = meterArea;
        if (o.stereo)
        {
            drawMeter (g, m.removeFromLeft (m.getWidth() / 2).reduced (2, 0), mixer.engine.getChannelLevel (o.first));
            drawMeter (g, m.reduced (2, 0), mixer.engine.getChannelLevel (o.first + 1));
        }
        else drawMeter (g, m.reduced (8, 0), mixer.engine.getChannelLevel (o.first));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6);
        auto top = r.removeFromTop (32);
        pairBox.setBounds (top.removeFromLeft (160).reduced (0, 2));
        top.removeFromLeft (10);
        title.setBounds (top);
        meterArea = r.removeFromRight (40).withTrimmedBottom (20).withTrimmedTop (6);
        viewport.setBounds (r);
        const int w = 110, h = jmax (200, viewport.getMaximumVisibleHeight());
        holder.setSize ((int) faders.size() * w, h);
        for (int i = 0; i < faders.size(); ++i)
        {
            icons[i]->setBounds (i * w + 2, 5, 20, 20);
            names[i]->setBounds (icons[i]->isEmpty() ? i * w : i * w + 20, 4, icons[i]->isEmpty() ? w : w - 22, 22);
            const bool hasBal = i < bals.size();
            if (hasBal) bals[i]->setBounds (i * w + 10, 28, w - 20, 20);
            faders[i]->setBounds (i * w + 10, hasBal ? 52 : 30, w - 20, h - (hasBal ? 56 : 34));
        }
    }

private:
    void timerCallback() override { if (isShowing()) repaint (meterArea.expanded (20)); }
    MixerPanel& mixer;
    ComboBox pairBox;
    Label title;
    Viewport viewport;
    Component holder;
    OwnedArray<Slider> faders;
    OwnedArray<BalanceSlider> bals;
    OwnedArray<Label> names;
    OwnedArray<TrackIcon> icons;
    Rectangle<int> meterArea;
};

//==============================================================================
// Rehearsal Room: matrice completa tracce x uscite
class MixerPanel::MatrixView : public Component
{
public:
    explicit MatrixView (MixerPanel& m) : mixer (m)
    {
        viewport.setViewedComponent (&holder, false);
        addAndMakeVisible (viewport);
    }

    void rebuild()
    {
        knobs.clear(); headers.clear(); rowNames.clear(); bals.clear(); icons.clear();
        auto& p = mixer.project;
        nCols = (int) p.outputs.size();   // colonne di questa costruzione (le uscite possono cambiare dopo)
        for (auto& o : p.outputs)
        {
            auto* h = headers.add (new Label());
            h->setText (p.outputName (o) + (o.stereo ? "" : " mono"), dontSendNotification);
            h->setJustificationType (Justification::centred);
            h->setFont (FontOptions (12.0f, Font::bold));
            h->setColour (Label::textColourId, col::orange);
            holder.addAndMakeVisible (h);
        }
        rows = mixer.visibleTracks();
        for (int t : rows)
        {
            auto* n = rowNames.add (new Label());
            n->setText (p.tracks[(size_t) t].name, dontSendNotification);
            n->setFont (FontOptions (14.0f, Font::bold));
            n->setColour (Label::textColourId, nameColour (p.tracks[(size_t) t]));
            auto* ic = icons.add (new TrackIcon());
            ic->set (p.tracks[(size_t) t]);
            holder.addAndMakeVisible (ic);
            holder.addAndMakeVisible (n);
            for (int oi = 0; oi < (int) p.outputs.size(); ++oi)
            {
                auto* k = knobs.add (new FineSlider());
                setupKnob (*k, -60.0, 6.0, 0.1, 0.0);
                k->setColour (Slider::rotarySliderFillColourId, col::orange);
                k->textFromValueFunction = [] (double v) { return sendText (v); };
                k->setValue (jmax (-60.0f, p.tracks[(size_t) t].sendDb (p.outputs[(size_t) oi].first)), dontSendNotification);
                k->onValueChange = [this, k, t, oi] { mixer.setSend (t, oi, (float) k->getValue()); };
                holder.addAndMakeVisible (k);
                BalanceSlider* b = nullptr;
                if (p.outputs[(size_t) oi].stereo)
                {
                    b = new BalanceSlider();
                    b->setValue (p.tracks[(size_t) t].sendBal (p.outputs[(size_t) oi].first), dontSendNotification);
                    b->onValueChange = [this, b, t, oi] { mixer.setBalance (t, oi, (float) b->getValue()); };
                    holder.addAndMakeVisible (b);
                }
                bals.add (b);
            }
        }
        resized();
    }

    void paint (Graphics& g) override { g.fillAll (col::bg); }

    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        const int nameW = 150, cw = 80, rh = 86, top = 30;
        const int nOut = nCols;
        holder.setSize (nameW + nOut * cw + 10, top + (int) rows.size() * rh + 10);
        for (int c = 0; c < headers.size(); ++c) headers[c]->setBounds (nameW + c * cw, 4, cw, 22);
        for (int r = 0; r < rowNames.size(); ++r)
        {
            icons[r]->setBounds (4, top + r * rh + rh / 2 - 13, 26, 26);
            rowNames[r]->setBounds (icons[r]->isEmpty() ? 4 : 32, top + r * rh, nameW - (icons[r]->isEmpty() ? 8 : 36), rh);
            for (int c = 0; c < nOut; ++c)
            {
                if (auto* k = knobs[r * nOut + c]) k->setBounds (nameW + c * cw, top + r * rh, cw, rh - 20);
                if (auto* b = bals[r * nOut + c]) b->setBounds (nameW + c * cw + 8, top + r * rh + rh - 19, cw - 16, 15);
            }
        }
    }

private:
    MixerPanel& mixer;
    Viewport viewport;
    Component holder;
    OwnedArray<FineSlider> knobs;
    OwnedArray<BalanceSlider> bals;
    OwnedArray<Label> headers, rowNames;
    OwnedArray<TrackIcon> icons;
    std::vector<int> rows;
    int nCols = 0;
};

//==============================================================================
// Rehearsal Room: fader di un'uscita (stereo per le coppie, mono per la singola), sempre a destra
class MixerPanel::OutputStrip : public Component
{
public:
    OutputStrip (MixerPanel& m, int oi) : mixer (m), index (oi)
    {
        auto& o = mixer.project.outputs[(size_t) oi];
        name.setText (mixer.project.outputName (o), dontSendNotification);
        name.setFont (FontOptions (15.0f, Font::bold));
        name.setJustificationType (Justification::centred);
        name.setColour (Label::textColourId, col::orange);
        name.setInterceptsMouseClicks (false, false);
        kind.setText (o.stereo ? "stereo" : "mono", dontSendNotification);
        kind.setFont (FontOptions (11.0f));
        kind.setJustificationType (Justification::centred);
        kind.setColour (Label::textColourId, col::dim);
        menu.onClick = [this] {
            PopupMenu pm;
            pm.addItem (2, TR ("Rinomina..."));
            pm.addItem (1, "Togli questa uscita", ! mixer.project.outputs[(size_t) index].locked);
            PopupMenu mv;
            const auto& od = mixer.project.outputs[(size_t) index];
            const int nDev = mixer.numOutputs();
            for (int c = 0; c + (od.stereo ? 1 : 0) < nDev; ++c)
            {
                bool freeCh = true;
                for (int k = 0; k <= (od.stereo ? 1 : 0); ++k)
                    for (int j = 0; j < (int) mixer.project.outputs.size(); ++j)
                    {
                        if (j == index) continue;
                        auto& o2 = mixer.project.outputs[(size_t) j];
                        if (c + k == o2.first || (o2.stereo && c + k == o2.first + 1)) freeCh = false;
                    }
                if (freeCh && c != od.first) mv.addItem (100 + c, od.stereo ? "Out " + String (c + 1) + "-" + String (c + 2) : "Out " + String (c + 1));
            }
            pm.addSubMenu ("Sposta su...", mv, mv.getNumItems() > 0 && ! od.locked);
            pm.showMenuAsync (PopupMenu::Options().withTargetComponent (&menu), [this] (int r) {
                auto& mx = mixer; const int i = index;
                if (r == 1) MessageManager::callAsync ([&mx, i] { mx.removeOutput (i); });
                if (r == 2) MessageManager::callAsync ([&mx, i] { mx.renameOutput (i); });
                if (r >= 100) MessageManager::callAsync ([&mx, i, r] { mx.moveOutput (i, r - 100); });
            });
        };
        menu.setTooltip ("Clic: rinomina, sposta o togli l'uscita");
        // lucchetto: coppia unita (chiuso) o canali separati (aperto)
        const int nDev = mixer.numOutputs();
        missing = o.first + (o.stereo ? 1 : 0) >= nDev;
        canLink = o.stereo || mixer.canJoin (oi);
        lockBtn.locked = o.stereo;
        lockBtn.setButtonText (o.stereo ? "unite" : "separate");
        lockBtn.setTooltip (o.stereo ? "Apri il lucchetto: la coppia diventa due uscite singole" : "Chiudi il lucchetto: unisce questa uscita con la successiva in una coppia");
        lockBtn.setColour (TextButton::buttonColourId, o.stereo ? col::orange.withAlpha (0.45f) : col::lift (0.08f));
        lockBtn.onClick = [this] { auto& mx = mixer; const int i = index; MessageManager::callAsync ([&mx, i] { mx.toggleOutputLink (i); }); };
        lockBtn.setWantsKeyboardFocus (false);
        if (canLink) addAndMakeVisible (lockBtn);
        if (missing)
        {
            kind.setText ("NON PRESENTE", dontSendNotification);
            kind.setColour (Label::textColourId, col::red);
            fader.setEnabled (false);
            setAlpha (0.55f);
            kind.setTooltip (String::fromUTF8 ("Questa uscita non c'\xc3\xa8 sulla scheda collegata: spostala con \"Sposta su...\" dal menu del nome"));
        }
        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 70, 20);
        fader.setRange (-60.0, 12.0, 0.1);
        fader.setSkewFactorFromMidPoint (-12.0);
        fader.setTextValueSuffix (" dB");
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.setColour (Slider::thumbColourId, col::orange);
        fader.setValue (o.volDb, dontSendNotification);
        fader.setTooltip ("Volume di tutta l'uscita (cuffia o cassa)");
        fader.onValueChange = [this] {
            if (index < (int) mixer.project.outputs.size()) mixer.project.outputs[(size_t) index].volDb = (float) fader.getValue();
            mixer.engine.updateTrackFlags();
            mixer.host.markDirty();
        };
        addAndMakeVisible (menu);
        addAndMakeVisible (name);
        addAndMakeVisible (kind);
        addAndMakeVisible (fader);
        hold.setClickingTogglesState (true);
        hold.setWantsKeyboardFocus (false);
        hold.setColour (TextButton::buttonOnColourId, col::orange.darker (0.3f));
        hold.setTooltip ("Blocca il volume di questa uscita: non si sposta per sbaglio mentre suoni");
        hold.onClick = [this] {
            if (index < (int) mixer.project.outputs.size()) mixer.project.outputs[(size_t) index].locked = hold.getToggleState();
            sync();
            mixer.host.markDirty();
        };
        addAndMakeVisible (hold);
        sync();
    }

    void sync()
    {
        if (index >= (int) mixer.project.outputs.size()) return;
        auto& o = mixer.project.outputs[(size_t) index];
        fader.setValue (o.volDb, dontSendNotification);
        fader.setEnabled (! o.locked && ! missing);
        fader.setAlpha (o.locked ? 0.55f : 1.0f);
        lockBtn.setEnabled (! o.locked);
        hold.setToggleState (o.locked, dontSendNotification);
        hold.setButtonText (o.locked ? "Bloccato" : "Blocca");
    }

    void paint (Graphics& g) override
    {
        g.setColour (col::orange.withAlpha (0.10f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 6.0f);
        g.setColour (col::orange);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2).removeFromTop (5.0f), 2.0f);
        if (index >= (int) mixer.project.outputs.size()) return;
        auto& o = mixer.project.outputs[(size_t) index];
        auto m = meterArea;
        if (o.stereo)
        {
            drawMeter (g, m.removeFromLeft (m.getWidth() / 2).reduced (1, 0), mixer.engine.getChannelLevel (o.first));
            drawMeter (g, m.reduced (1, 0), mixer.engine.getChannelLevel (o.first + 1));
        }
        else drawMeter (g, m.reduced (3, 0), mixer.engine.getChannelLevel (o.first));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (6, getHeight() < 640 ? 4 : 8);
        auto nr = r.removeFromTop (24);
        menu.setBounds (nr);
        name.setBounds (nr);
        kind.setBounds (r.removeFromTop (16));
        if (lockBtn.isVisible()) { lockBtn.setBounds (r.removeFromTop (26).reduced (2, 2)); r.removeFromTop (2); }
        hold.setBounds (r.removeFromTop (24).reduced (2, 1));
        r.removeFromTop (2);
        meterArea = r.removeFromRight (18).withTrimmedBottom (22);
        fader.setBounds (r);
    }

    void updateLevels() { repaint (meterArea); }

private:
    MixerPanel& mixer;
    int index;
    Label name, kind;
    TextButton menu, hold { "Blocca" };
    // pulsante con il disegno del lucchetto (chiuso = coppia unita, aperto = separate)
    struct LockButton : public TextButton
    {
        bool locked = true;
        void paintButton (Graphics& g, bool over, bool down) override
        {
            getLookAndFeel().drawButtonBackground (g, *this, findColour (buttonColourId), over, down);
            auto r = getLocalBounds().toFloat().reduced (4);
            auto icon = r.removeFromLeft (r.getHeight()).reduced (1);
            g.setColour (col::text);
            const float w = icon.getWidth();
            Path shackle;
            const float sx = icon.getX() + w * 0.25f, ex = icon.getX() + w * 0.75f, top = icon.getY(), mid = icon.getY() + w * 0.5f;
            shackle.startNewSubPath (sx, mid);
            shackle.lineTo (sx, top + w * 0.2f);
            shackle.quadraticTo (sx, top, (sx + ex) * 0.5f, top);
            shackle.quadraticTo (ex, top, ex, top + w * 0.2f);
            shackle.lineTo (ex, locked ? mid : top + w * 0.3f);
            if (! locked) shackle.applyTransform (AffineTransform::translation (w * 0.22f, -w * 0.08f));
            g.strokePath (shackle, PathStrokeType (1.6f));
            g.fillRoundedRectangle (icon.getX() + w * 0.12f, mid, w * 0.76f, icon.getBottom() - mid, 1.5f);
            g.setFont (FontOptions (12.0f, Font::bold));
            g.drawText (getButtonText(), r.withTrimmedLeft (3), Justification::centredLeft);
        }
    };
    LockButton lockBtn;
    bool missing = false, canLink = false;
    Slider fader;
    Rectangle<int> meterArea;
};

//==============================================================================
// Colonna di destra: master (Studio), riascolto (Bridge) o uscite (Rehearsal)
class MixerPanel::MasterStrip : public Component
{
public:
    explicit MasterStrip (MixerPanel& m) : mixer (m)
    {
        const Mode mode = mixer.project.mode;
        title.setText (mode == Mode::Bridge ? "RIASCOLTO" : "MASTER", dontSendNotification);
        title.setColour (Label::textColourId, mode == Mode::Bridge ? col::text : col::red.brighter (0.3f));
        title.setFont (FontOptions (16.0f, Font::bold));
        title.setJustificationType (Justification::centred);
        addAndMakeVisible (title);
        for (auto* l : { &lOut, &lMon, &lMetro, &lMetroVol, &lMode })
        {
            l->setFont (FontOptions (12.0f));
            l->setColour (Label::textColourId, col::dim);
            addAndMakeVisible (*l);
        }
        lOut.setText (mode == Mode::Bridge ? "Riascolto su" : mode == Mode::Rehearsal ? "Ascolto quando passi in Studio"
                      : mixer.project.homeMode == Mode::Bridge ? "Ascolto del provino" : TR ("Uscita master"),
                      dontSendNotification);
        lMon.setText (TR ("Ascolto (cuffie / aux)"), dontSendNotification);
        lMetro.setText (TR ("Uscita metronomo"), dontSendNotification);
        lMetroVol.setText (TR ("Volume metronomo"), dontSendNotification);
        lMode.setText (TR ("Il master suona"), dontSendNotification);
        const bool fullStudio = mode == Mode::Studio && mixer.project.homeMode == Mode::Studio;
        lMon.setVisible (fullStudio);
        lMode.setVisible (fullStudio);

        out.onChange = [this] {
            auto& p = mixer.project;
            const int id = out.getSelectedId();
            if (p.mode == Mode::Studio && p.homeMode == Mode::Studio) p.masterOut = (id - 1) * 2;
            else if (p.mode == Mode::Studio && p.homeMode == Mode::Bridge) p.listenOut = (id - 1) * 2;
            else if (p.mode != Mode::Bridge) p.studioListenOut = (id - 1) * 2;
            else
            {
                if (id == 1000) { chooseOtherDevice(); return; }
                p.listenOnOtherDevice = false;
                mixer.engine.closeSecondOutput();
                p.listenOut = (id - 1) * 2;
            }
            save();
        };
        mon.onChange = [this] { mixer.project.monitorOut = mon.getSelectedId() <= 1 ? -1 : (mon.getSelectedId() - 2) * 2; save(); };
        metro.onChange = [this] { mixer.project.metroOut = metro.getSelectedId() <= 1 ? -1 : (metro.getSelectedId() - 2) * 2; save(); };
        masterMode.addItemList ({ TR ("Solo in riproduzione"), TR ("Sempre"), TR ("Spento") }, 1);
        masterMode.setTooltip (TR ("Solo in riproduzione: da fermo il master tace e senti solo le uscite dirette"));
        masterMode.onChange = [this] { mixer.project.masterMode = masterMode.getSelectedItemIndex(); save(); };
        silence.setButtonText (TR ("In Play silenzia ingressi dal vivo"));
        silence.onClick = [this] { mixer.project.silenceLiveOnPlay = silence.getToggleState(); save(); };
        for (auto* c : { (Component*) &out, (Component*) &metro }) addAndMakeVisible (c);
        if (fullStudio) { addAndMakeVisible (mon); addAndMakeVisible (masterMode); }
        if (mode != Mode::Bridge) addAndMakeVisible (silence);

        metroVol.setSliderStyle (Slider::LinearHorizontal);
        metroVol.setTextBoxStyle (Slider::TextBoxRight, false, 60, 20);
        metroVol.setRange (-40.0, 6.0, 0.5);
        metroVol.onValueChange = [this] { mixer.project.metroDb = (float) metroVol.getValue(); save(); };
        addAndMakeVisible (metroVol);

        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 70, 22);
        fader.setRange (-60.0, 12.0, 0.1);
        fader.setSkewFactorFromMidPoint (-12.0);
        fader.setTextValueSuffix (" dB");
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.onValueChange = [this] {
            if (mixer.project.mode == Mode::Bridge) mixer.project.listenDb = (float) fader.getValue();
            else mixer.project.masterDb = (float) fader.getValue();
            save();
        };
        if (mode == Mode::Rehearsal) fader.setTooltip ("Master della sala: alza o abbassa tutte le uscite in un colpo");
        addAndMakeVisible (fader);
        refreshLists();
    }

    void save() { mixer.engine.updateTrackFlags(); mixer.host.markDirty(); }

    void chooseOtherDevice()
    {
        // riascolto silenzioso su un'altra scheda (es. quella interna del computer)
        auto& p = mixer.project;
        PopupMenu menu;
        auto& types = mixer.engine.second.manager.getAvailableDeviceTypes();
        std::vector<std::pair<String, String>> items;
        for (auto* t : types)
        {
            t->scanForDevices();
            for (auto& n : t->getDeviceNames (false))
            {
                items.push_back ({ t->getTypeName(), n });
                menu.addItem ((int) items.size(), t->getTypeName() + ": " + n);
            }
        }
        if (items.empty()) menu.addItem (-1, TR ("Nessuna altra scheda trovata"), false);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&out), [this, items] (int r) {
            auto& pr = mixer.project;
            if (r <= 0 || r > (int) items.size()) { refreshLists(); return; }
            pr.listenDeviceType = items[(size_t) r - 1].first;
            pr.listenDeviceName = items[(size_t) r - 1].second;
            String err;
            if (mixer.engine.openSecondOutput (err)) pr.listenOnOtherDevice = true;
            else
            {
                pr.listenOnOtherDevice = false;
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Riascolto", TR ("Impossibile usare quella scheda:\n") + err);
            }
            refreshLists();
            save();
        });
        ignoreUnused (p);
    }

    void refreshLists()
    {
        auto pairs = MixerPanel::pairNames (mixer.engine.getOutputNames());
        out.clear (dontSendNotification);
        mon.clear (dontSendNotification);
        metro.clear (dontSendNotification);
        mon.addItem (TR ("Nessuno"), 1);
        metro.addItem (mixer.project.mode == Mode::Studio ? TR ("Come il master") : mixer.project.mode == Mode::Bridge ? "Come il riascolto" : TR ("Uscite 1-2"), 1);
        for (int i = 0; i < pairs.size(); ++i)
        {
            out.addItem (pairs[i], i + 1);
            mon.addItem (pairs[i], i + 2);
            metro.addItem (pairs[i], i + 2);
        }
        auto& p = mixer.project;
        if (p.mode == Mode::Bridge)
        {
            out.addItem (TR ("Altra scheda (es. interna)..."), 1000);
            if (p.listenOnOtherDevice) out.setText (TR ("Altra scheda: ") + p.listenDeviceName, dontSendNotification);
            else out.setSelectedId (jlimit (1, jmax (1, pairs.size()), p.listenOut / 2 + 1), dontSendNotification);
            fader.setValue (p.listenDb, dontSendNotification);
        }
        else
        {
            const int sel = p.mode == Mode::Studio ? p.studioPair() : p.studioListenOut;
            out.setSelectedId (jlimit (1, jmax (1, pairs.size()), sel / 2 + 1), dontSendNotification);
            fader.setValue (p.masterDb, dontSendNotification);
        }
        mon.setSelectedId (p.monitorOut < 0 ? 1 : p.monitorOut / 2 + 2, dontSendNotification);
        metro.setSelectedId (p.metroOut < 0 ? 1 : p.metroOut / 2 + 2, dontSendNotification);
        masterMode.setSelectedItemIndex (p.masterMode, dontSendNotification);
        silence.setToggleState (p.silenceLiveOnPlay, dontSendNotification);
        metroVol.setValue (p.metroDb, dontSendNotification);
    }

    void updateLevels()
    {
        const Mode mode = mixer.project.mode;
        float l = 0.0f, r = 0.0f;
        if (mode == Mode::Rehearsal)
            for (auto& o : mixer.project.outputs)
            {
                l = jmax (l, mixer.engine.getChannelLevel (o.first));
                r = jmax (r, mixer.engine.getChannelLevel (o.stereo ? o.first + 1 : o.first));
            }
        else
        {
            l = mode == Mode::Bridge ? mixer.engine.getListenLevel (0) : mixer.engine.getMasterLevel (0);
            r = mode == Mode::Bridge ? mixer.engine.getListenLevel (1) : mixer.engine.getMasterLevel (1);
        }
        if (std::abs (l - lvL) > 0.005f || std::abs (r - lvR) > 0.005f) { lvL = l; lvR = r; repaint (meterArea); }
    }

    void paint (Graphics& g) override
    {
        const bool isMaster = mixer.project.mode != Mode::Bridge;
        g.setColour (isMaster ? col::red.withAlpha (0.10f) : col::lift (0.06f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 6.0f);
        if (isMaster)
        {
            g.setColour (col::red);
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2).removeFromTop (5.0f), 2.0f);
        }
        auto m = meterArea;
        drawMeter (g, m.removeFromLeft (m.getWidth() / 2).reduced (1, 0), lvL);
        drawMeter (g, m.reduced (1, 0), lvR);
    }

    void resized() override
    {
        const Mode mode = mixer.project.mode;
        auto r = getLocalBounds().reduced (8, 6);
        const int lh = getHeight() < 640 ? 13 : 16, ch = getHeight() < 640 ? 24 : 28;
        title.setBounds (r.removeFromTop (24));
        lOut.setBounds (r.removeFromTop (lh));
        out.setBounds (r.removeFromTop (ch).reduced (0, 2));
        if (lMon.isVisible())
        {
            lMon.setBounds (r.removeFromTop (lh));
            mon.setBounds (r.removeFromTop (ch).reduced (0, 2));
            lMode.setBounds (r.removeFromTop (lh));
            masterMode.setBounds (r.removeFromTop (ch).reduced (0, 2));
        }
        lMetro.setBounds (r.removeFromTop (lh));
        metro.setBounds (r.removeFromTop (ch).reduced (0, 2));
        lMetroVol.setBounds (r.removeFromTop (lh));
        metroVol.setBounds (r.removeFromTop (26));
        if (mode != Mode::Bridge) silence.setBounds (r.removeFromTop (getHeight() < 640 ? 30 : 40));
        r.removeFromTop (getHeight() < 640 ? 4 : 8);
        meterArea = r.removeFromRight (22).withTrimmedBottom (24);
        fader.setBounds (r);
    }

private:
    MixerPanel& mixer;
    Label title, lOut, lMon, lMetro, lMetroVol, lMode;
    ComboBox out, mon, metro, masterMode;
    ToggleButton silence;
    Slider metroVol, fader;
    Rectangle<int> meterArea;
    float lvL = 0.0f, lvR = 0.0f;
};

void PanKnob::paint (Graphics& g)
{
    const auto lay = getLookAndFeel().getSliderLayout (*this);
    const auto r = lay.sliderBounds.toFloat().reduced (10.0f);
    const float radius = jmin (r.getWidth(), r.getHeight()) * 0.5f, lw = jmin (8.0f, radius * 0.5f), arc = radius - lw * 0.5f;
    const auto c = r.getCentre();
    const float a0 = MathConstants<float>::pi * 1.2f - MathConstants<float>::twoPi, a1 = MathConstants<float>::pi * 0.8f;
    const float a = (float) getValue() * a1;
    Path track, val;
    track.addCentredArc (c.x, c.y, arc, arc, 0.0f, a0, a1, true);
    g.setColour (findColour (Slider::rotarySliderOutlineColourId));
    g.strokePath (track, PathStrokeType (lw, PathStrokeType::curved, PathStrokeType::rounded));
    if (std::abs (getValue()) > 0.004)
    {
        val.addCentredArc (c.x, c.y, arc, arc, 0.0f, jmin (0.0f, a), jmax (0.0f, a), true);
        g.setColour (findColour (Slider::rotarySliderFillColourId));
        g.strokePath (val, PathStrokeType (lw, PathStrokeType::curved, PathStrokeType::rounded));
    }
    g.setColour (col::text);
    g.drawLine (Line<float> (c.getPointOnCircumference (arc * 0.25f, a), c.getPointOnCircumference (arc + lw * 0.3f, a)), 3.0f);
}

//==============================================================================
MixerPanel::MixerPanel (AudioEngine& e, Project& p, MixerHost& h) : engine (e), project (p), host (h)
{
    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (project.mode == Mode::Rehearsal, true);
    addAndMakeVisible (viewport);
    outViewport.setViewedComponent (&outHolder, false);
    outViewport.setScrollBarsShown (false, true);
    if (project.mode == Mode::Rehearsal) addAndMakeVisible (outViewport);
    master = std::make_unique<MasterStrip> (*this);
    addAndMakeVisible (*master);
    if (project.mode == Mode::Rehearsal)
    {
        outputView = std::make_unique<OutputView> (*this);
        matrixView = std::make_unique<MatrixView> (*this);
        addChildComponent (*outputView);
        addChildComponent (*matrixView);
        TextButton* views[3] = { &bViewTracks, &bViewOut, &bViewMatrix };
        for (int i = 0; i < 3; ++i)
        {
            views[i]->setRadioGroupId (700);
            views[i]->setClickingTogglesState (true);
            views[i]->setColour (TextButton::buttonOnColourId, col::accent);
            views[i]->onClick = [this, i] { project.rehearsalView = i; host.markDirty(); refresh(); };
            addAndMakeVisible (views[i]);
        }
        bAddOut.setTooltip ("Aggiungi un'uscita da controllare: singola o coppia stereo");
        bAddOut.onClick = [this] { addOutput (&bAddOut); };
        addAndMakeVisible (bAddOut);
    }
    if (project.mode != Mode::Bridge)
    {
        bAddFx.setTooltip (TR ("Aggiungi un effetto condiviso (es. un riverbero per pi\xc3\xb9 tracce)"));
        bAddFx.onClick = [this] { if (! engine.isRecording()) addEffect(); };
        bAddTrack.setTooltip (TR ("Aggiungi una traccia"));
        bAddTrack.onClick = [this] { if (! engine.isRecording()) host.newTrackMenu (&bAddTrack); };
        addAndMakeVisible (bAddFx);
        addAndMakeVisible (bAddTrack);
    }
    if (hasPages())
    {
        bPages.setTooltip (project.mode == Mode::Bridge ? "Pagine per vedere poche tracce alla volta: l'audio non cambia" : "Pagine facoltative per ordinare le tracce");
        bPages.onClick = [this] { pagesMenu(); };
        addAndMakeVisible (bPages);
    }
    refresh();
    startTimerHz (lightGraphics (engine.settings()) ? 12 : 20);
}

MixerPanel::~MixerPanel() { stopTimer(); }

void MixerPanel::pagesMenu()
{
    PopupMenu m;
    fillPages (m);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bPages), [this] (int r) { pagePicked (r); });
}

void MixerPanel::fillPages (PopupMenu& m)
{
    const bool bridge = project.mode == Mode::Bridge;
    const bool any = ! bridge || project.pages.size() > 0;
    const bool one = ! bridge || (any && ! project.pageAll);          // c'e una pagina scelta
    if (bridge && ! any) m.addItem (4, "Crea le pagine Voci, Batteria e Strumenti");
    m.addItem (1, "Nuova pagina");
    if (any) m.addItem (2, "Rinomina questa pagina", one);
    if (any) m.addItem (3, bridge ? "Elimina questa pagina (le tracce restano)" : "Elimina questa pagina (le tracce vanno nella prima)",
                        one && (bridge || project.pages.size() > 1));
    if (bridge && any) m.addItem (5, "Sposta le tracce nelle pagine...");
    if (! bridge)
    {
        PopupMenu per;
        per.addItem (100, "Senza limite", true, project.tracksPerPage == 0);
        for (int n : { 5, 8, 10, 12, 16, 20, 24, 32 }) per.addItem (100 + n, String (n) + " tracce", true, project.tracksPerPage == n);
        m.addSubMenu ("Tracce per pagina (" + (project.tracksPerPage == 0 ? String ("senza limite") : String (project.tracksPerPage)) + ")", per);
    }
    if (bridge && any) { m.addSeparator(); m.addItem (6, "Togli tutte le pagine"); }
}

void MixerPanel::pagePicked (int r)
{
        const bool bridge = project.mode == Mode::Bridge;
        if (r == 1)
        {
            if (! bridge) while (project.pages.size() <= project.currentPage) project.pages.add (project.pageName (project.pages.size()));
            else if (project.pages.isEmpty()) { project.pages.add ("Pagina 1"); }      // le tracce che ci sono stanno nella prima
            project.pages.add ("Pagina " + String (project.pages.size() + 1));
            project.currentPage = project.pages.size() - 1;
            project.pageAll = false;
        }
        else if (r == 2) { renamePage (project.currentPage); return; }
        else if (r == 3) deletePage (project.currentPage);
        else if (r == 4) makeBridgePages();
        else if (r == 5) { moveTracksDialog(); return; }
        else if (r == 6) { project.pages.clear(); project.pageAll = true; for (auto& t : project.tracks) t.page = 0; }
        else if (r >= 100) project.tracksPerPage = r - 100;
        else return;
        host.markDirty();
        refresh();
}

void MixerPanel::renamePage (int page)
{
    auto* aw = new AlertWindow ("Pagina", "Nome della pagina:", MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("n", project.pageName (page));
    aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, page] (int res) {
        auto t = aw->getTextEditorContents ("n").trim();
        if (res != 1 || t.isEmpty()) return;
        while (project.pages.size() <= page) project.pages.add (project.pageName (project.pages.size()));
        project.pages.set (page, t);
        host.markDirty();
        refresh();
    }), true);
}

void MixerPanel::deletePage (int page)
{
    for (auto& t : project.tracks) { if (t.page == page) t.page = 0; else if (t.page > page) --t.page; }
    project.pages.remove (page);
    project.currentPage = 0;
    if (project.mode == Mode::Bridge) project.pageAll = true;
}

// Bridge: tre pagine, con le tracce divise secondo l'icona (cioe secondo il nome)
void MixerPanel::makeBridgePages()
{
    project.pages = { TR ("Voci"), TR ("Batteria"), TR ("Strumenti") };
    for (auto& t : project.tracks) t.page = look::family (t);
    project.pageAll = true;
}

// Bridge: sposta piu tracce insieme
void MixerPanel::moveTracksDialog()
{
    struct Panel : public Component
    {
        explicit Panel (MixerPanel& m) : mixer (&m)
        {
            auto& p = m.project;
            info.setText ("Spunta le tracce, scegli la pagina e premi Sposta.", dontSendNotification);
            info.setFont (FontOptions (15.0f));
            addAndMakeVisible (info);
            for (int i = 0; i < (int) p.tracks.size(); ++i)
            {
                auto* b = ticks.add (new ToggleButton());
                holder.addAndMakeVisible (b);
                auto* ic = icons.add (new TrackIcon());
                ic->set (p.tracks[(size_t) i]);
                holder.addAndMakeVisible (ic);
            }
            view.setViewedComponent (&holder, false);
            view.setScrollBarsShown (true, false);
            addAndMakeVisible (view);
            for (int i = 0; i < p.pages.size(); ++i) box.addItem (p.pages[i], i + 1);
            box.setSelectedId (jlimit (0, p.pages.size() - 1, p.currentPage) + 1, dontSendNotification);
            bMove.onClick = [this] {
                if (mixer == nullptr) return;
                bool any = false;
                for (int i = 0; i < ticks.size() && i < (int) mixer->project.tracks.size(); ++i)
                    if (ticks[i]->getToggleState()) { mixer->project.tracks[(size_t) i].page = box.getSelectedId() - 1; ticks[i]->setToggleState (false, dontSendNotification); any = true; }
                if (! any) return;
                mixer->host.markDirty();
                mixer->refresh();
                names();
            };
            bClose.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };
            for (auto* c : { (Component*) &box, (Component*) &bMove, (Component*) &bClose }) addAndMakeVisible (c);
            names();
            setSize (460, jmin (560, 130 + 34 * ticks.size()));
        }
        void names()
        {
            auto& p = mixer->project;
            for (int i = 0; i < ticks.size() && i < (int) p.tracks.size(); ++i)
                ticks[i]->setButtonText (p.tracks[(size_t) i].name + "     (" + p.pageName (p.tracks[(size_t) i].page) + ")");
        }
        void paint (Graphics& g) override { g.fillAll (col::panel); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (14);
            info.setBounds (r.removeFromTop (26));
            auto b = r.removeFromBottom (40);
            bClose.setBounds (b.removeFromRight (90).reduced (2));
            bMove.setBounds (b.removeFromRight (100).reduced (2));
            box.setBounds (b.reduced (2, 4));
            r.removeFromBottom (8);
            view.setBounds (r);
            holder.setSize (r.getWidth() - 10, 34 * ticks.size());
            for (int i = 0; i < ticks.size(); ++i)
            {
                icons[i]->setBounds (0, i * 34 + 5, 24, 24);
                ticks[i]->setBounds (30, i * 34, holder.getWidth() - 30, 34);
            }
        }
        SafePointer<MixerPanel> mixer;
        Label info;
        OwnedArray<ToggleButton> ticks;
        OwnedArray<TrackIcon> icons;
        Component holder;
        Viewport view;
        ComboBox box;
        TextButton bMove { "Sposta" }, bClose { TR ("Chiudi") };
    };
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new Panel (*this));
    o.dialogTitle = "Tracce nelle pagine";
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = this;
    o.launchAsync();
}

std::vector<int> MixerPanel::visibleTracks() const
{
    // prima le tracce, poi gli effetti condivisi
    std::vector<int> v;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < (int) project.tracks.size(); ++i)
        {
            auto& t = project.tracks[(size_t) i];
            if (t.fx != (pass == 1)) continue;
            const bool all = project.mode == Mode::Studio || (project.mode == Mode::Bridge && (project.pageAll || project.pages.isEmpty()));
            if (all || t.page == project.currentPage) v.push_back (i);
        }
    return v;
}

void MixerPanel::buildPageTabs()
{
    pageTabs.clear();
    tabPages.clear();
    tabClips.clear();
    if (! hasPages()) return;
    const bool bridge = project.mode == Mode::Bridge;
    int maxPage = jmax (0, project.pages.size() - 1);
    if (! bridge) for (auto& t : project.tracks) maxPage = jmax (maxPage, t.page);
    else for (auto& t : project.tracks) t.page = jlimit (0, maxPage, t.page);
    project.currentPage = jlimit (0, maxPage, project.currentPage);
    if (bridge ? project.pages.isEmpty() : maxPage == 0) return;   // pagine facoltative: senza, niente linguette
    for (int p = bridge ? -1 : 0; p <= maxPage; ++p)
    {
        int count = 0;
        for (auto& t : project.tracks) if (p < 0 || t.page == p) ++count;
        auto* b = pageTabs.add (new TextButton ((p < 0 ? String (TR ("Tutte")) : project.pageName (p)) + " (" + String (count) + ")"));
        tabPages.push_back (p);
        tabClips.push_back (false);
        b->setRadioGroupId (701);
        b->setClickingTogglesState (true);
        b->setWantsKeyboardFocus (false);
        b->setColour (TextButton::buttonOnColourId, bridge ? col::accent : col::orange.darker (0.3f));
        b->setToggleState (bridge ? (project.pageAll ? p < 0 : p == project.currentPage) : p == project.currentPage, dontSendNotification);
        Component::SafePointer<MixerPanel> safe (this);
        b->onClick = [this, p, safe] {
            project.pageAll = p < 0;
            if (p >= 0) project.currentPage = p;
            host.markDirty();
            MessageManager::callAsync ([safe] { if (safe != nullptr) safe->refresh(); });
        };
        addAndMakeVisible (b);
    }
    updatePageClips();
}

// Bridge: linguetta rossa se una traccia che non si vede e andata in clip
void MixerPanel::updatePageClips()
{
    if (project.mode != Mode::Bridge || project.pageAll) return;
    for (int k = 0; k < pageTabs.size(); ++k)
    {
        const int p = tabPages[(size_t) k];
        bool c = false;
        if (p >= 0 && p != project.currentPage)
            for (int i = 0; i < (int) project.tracks.size(); ++i) c = c || (project.tracks[(size_t) i].page == p && engine.getClip (i));
        if (c == tabClips[(size_t) k]) continue;
        tabClips[(size_t) k] = c;
        pageTabs[k]->setColour (TextButton::buttonColourId, c ? col::red.darker (0.15f) : col::lift (0.08f));
        pageTabs[k]->setTooltip (c ? "Una traccia di questa pagina e andata in clip" : "");
    }
}

void MixerPanel::refresh()
{
    strips.clear();
    for (auto& t : project.tracks) if (project.mode == Mode::Rehearsal) ensureMatrix (t);
    buildPageTabs();
    const bool rehearsal = project.mode == Mode::Rehearsal;
    const int view = rehearsal ? project.rehearsalView : 0;
    if (rehearsal)
    {
        bViewTracks.setToggleState (view == 0, dontSendNotification);
        bViewOut.setToggleState (view == 1, dontSendNotification);
        bViewMatrix.setToggleState (view == 2, dontSendNotification);
        outputView->setVisible (view == 1);
        matrixView->setVisible (view == 2);
        outputView->rebuild();
        matrixView->rebuild();
    }
    viewport.setVisible (view == 0);
    if (view == 0)
        for (int i : visibleTracks())
        {
            strips.push_back (std::make_unique<Strip> (*this, i));
            holder.addAndMakeVisible (*strips.back());
        }
    outStrips.clear();
    if (rehearsal)
        for (int i = 0; i < (int) project.outputs.size(); ++i)
        {
            outStrips.push_back (std::make_unique<OutputStrip> (*this, i));
            outHolder.addAndMakeVisible (*outStrips.back());
        }
    master->refreshLists();
    // due dita sul touchpad scorrono il mixer: non devono girare quello che sta sotto il puntatore
    std::function<void (Component&)> still = [&] (Component& c) { for (auto* k : c.getChildren()) { if (auto* sl = dynamic_cast<Slider*> (k)) sl->setScrollWheelEnabled (false); still (*k); } };
    still (*this);
    resized();
    repaint();
}

void MixerPanel::syncFromModel()
{
    for (auto& s : strips) s->sync();
    master->refreshLists();
}

void MixerPanel::syncOutputs()
{
    for (auto& o : outStrips) o->sync();
    if (outputView != nullptr && outputView->isVisible()) outputView->rebuild();
    if (matrixView != nullptr && matrixView->isVisible()) matrixView->rebuild();
}

void MixerPanel::applyGraphicsSpeed() { startTimerHz (lightGraphics (engine.settings()) ? 12 : 20); }

void MixerPanel::timerCallback()
{
    if (! isShowing()) return;
    for (auto& s : strips) s->setLevel (engine.getOutputLevel (s->trackIndex()), engine.getMidiActivity (s->trackIndex()));
    master->updateLevels();
    updatePageClips();
    for (auto& o : outStrips) o->updateLevels();
}

void MixerPanel::paint (Graphics& g) { g.fillAll (col::bg); }

void MixerPanel::resized()
{
    auto r = getLocalBounds();
    if (project.mode == Mode::Rehearsal)
    {
        auto top = r.removeFromTop (38).reduced (4, 4);
        for (auto* b : { &bViewTracks, &bViewOut, &bViewMatrix }) b->setBounds (top.removeFromLeft (110).reduced (2, 0));
        top.removeFromLeft (14);
        bPages.setBounds (top.removeFromRight (100).reduced (2, 0));
        bAddFx.setBounds (top.removeFromRight (110).reduced (2, 0));
        bAddOut.setBounds (top.removeFromRight (100).reduced (2, 0));
        bAddTrack.setBounds (top.removeFromRight (110).reduced (2, 0));
        for (auto* b : pageTabs) b->setBounds (top.removeFromLeft (jmin (150, jmax (90, top.getWidth() / jmax (1, pageTabs.size())))).reduced (2, 0));
    }
    if (project.mode == Mode::Studio)
    {
        auto top = r.removeFromTop (38).reduced (4, 4);
        bAddTrack.setBounds (top.removeFromLeft (120).reduced (2, 0));
        bAddFx.setBounds (top.removeFromLeft (120).reduced (2, 0));
    }
    if (project.mode == Mode::Bridge)
    {
        auto top = r.removeFromTop (36).reduced (4, 3);
        bPages.setBounds (top.removeFromLeft (100).reduced (2, 0));
        for (auto* b : pageTabs) b->setBounds (top.removeFromLeft (jmin (150, jmax (90, top.getWidth() / jmax (1, pageTabs.size())))).reduced (2, 0));
    }
    master->setBounds (r.removeFromRight (project.mode == Mode::Rehearsal ? 210 : 190).reduced (2));
    if (project.mode == Mode::Rehearsal)
    {
        // uscite sempre a destra, prima del master (al massimo meta schermo, poi si scorre)
        const int ow = 104;
        const int want = (int) outStrips.size() * ow;
        outViewport.setBounds (r.removeFromRight (jmin (want, r.getWidth() / 2)));
        const int oh = jmax (200, outViewport.getMaximumVisibleHeight());
        outHolder.setSize (want, oh);
        for (int i = 0; i < (int) outStrips.size(); ++i) outStrips[(size_t) i]->setBounds (i * ow, 0, ow, oh);
    }
    viewport.setBounds (r);
    if (outputView) outputView->setBounds (r);
    if (matrixView) matrixView->setBounds (r);
    // le strisce occupano tutta l'altezza; sotto il minimo si scorre in verticale
    bool fxKnobs = false;
    if (project.mode == Mode::Studio) for (auto& t : project.tracks) fxKnobs = fxKnobs || t.fx;
    int h = jmax (project.mode != Mode::Studio ? 420 : fxKnobs ? 530 : 470, viewport.getMaximumVisibleHeight());
    const int w = 170;
    holder.setSize ((int) strips.size() * w, h);
    for (int i = 0; i < (int) strips.size(); ++i) strips[(size_t) i]->setBounds (i * w, 0, w, h);
}
