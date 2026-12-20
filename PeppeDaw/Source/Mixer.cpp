#include "Mixer.h"

using namespace juce;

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
        m.addItem (1000 + c, "Out " + String (c + 1) + " singola  (" + names[c] + ")");
        if (c + 1 < outs && ! project.channelUsed (c + 1))
            m.addItem (2000 + c, "Out " + String (c + 1) + "-" + String (c + 2) + " coppia stereo");
    }
    if (outs == 0) m.addItem (-1, "Nessuna uscita attiva: controlla Audio", false);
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
    t.name = "Effetto " + String (t.fxId);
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
// Catena: EQ interno + 4 plugin, con l'ordine visibile (INGRESSO in alto, USCITA in basso)
class MixerPanel::ChainView : public Component
{
public:
    ChainView (MixerPanel& m, int idx) : mixer (m), index (idx)
    {
        chainIn.setText (String::fromUTF8 ("INGRESSO \xe2\x86\x93"), dontSendNotification);
        chainOut.setText (String::fromUTF8 ("\xe2\x86\x93 USCITA"), dontSendNotification);
        for (auto* l : { &chainIn, &chainOut })
        {
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setColour (Label::textColourId, col::accent);
            l->setJustificationType (Justification::centred);
            addAndMakeVisible (*l);
        }
        for (int d = 0; d < 5; ++d)
        {
            rowBtn[d].onClick = [this, d] { rowClicked (d); };
            up[d] = std::make_unique<ArrowButton> ("su", 0.75, col::accent);
            down[d] = std::make_unique<ArrowButton> ("giu", 0.25, col::accent);
            up[d]->setTooltip ("Sposta prima nella catena");
            down[d]->setTooltip ("Sposta dopo nella catena");
            up[d]->onClick = [this, d] { move (d, d - 1); };
            down[d]->onClick = [this, d] { move (d, d + 1); };
            addAndMakeVisible (rowBtn[d]);
            addAndMakeVisible (*up[d]);
            addAndMakeVisible (*down[d]);
        }
        eqPower.setClickingTogglesState (true);
        eqPower.setColour (TextButton::buttonOnColourId, col::green.darker (0.3f));
        eqPower.setTooltip ("Accende o spegne l'EQ interno");
        eqPower.onClick = [this] {
            track().eq.enabled = eqPower.getToggleState();
            mixer.engine.updateTrackFlags();
            mixer.host.markDirty();
            sync();
        };
        addAndMakeVisible (eqPower);
        sync();
    }

    Track& track() { return mixer.project.tracks[(size_t) index]; }

    // elemento visualizzato in posizione d: -1 = EQ, altrimenti indice dello slot
    int itemAt (int d)
    {
        const int eqPos = track().eq.position;
        if (d == eqPos) return -1;
        return d < eqPos ? d : d - 1;
    }

    void sync()
    {
        auto& t = track();
        for (int d = 0; d < 5; ++d)
        {
            const int it = itemAt (d);
            auto& b = rowBtn[d];
            if (it < 0)
            {
                String txt = "EQ ";
                txt << (t.eq.style == 0 ? "grafico" : "manopole");
                b.setButtonText (txt);
                b.setColour (TextButton::buttonColourId, t.eq.enabled ? col::green.withAlpha (0.35f) : col::bg);
                b.setColour (TextButton::textColourOffId, t.eq.enabled ? col::text : col::dim);
                up[d]->setEnabled (d > 0);
                down[d]->setEnabled (d < 4);
                eqRow = d;
            }
            else
            {
                auto& ps = t.plugins[(size_t) it];
                const bool loaded = mixer.engine.getPlugin (index, it) != nullptr;
                String txt = String (it + 1) + "  ";
                if (ps.activeId().isEmpty()) txt << "vuoto";
                else
                {
                    txt << ps.activeName();
                    if (ps.disabled) txt << (PluginHost::formatOf (ps.id) == "AudioUnit" ? " (solo Mac)" : " (disattivato)");
                    else if (! loaded) txt << " (mancante)";
                }
                b.setButtonText (txt);
                const bool grey = ps.disabled || (ps.activeId().isNotEmpty() && ! loaded);
                b.setColour (TextButton::buttonColourId, ps.activeId().isEmpty() ? col::bg
                                                         : grey ? col::panel.brighter (0.02f)
                                                         : ps.bypass ? col::panel.brighter (0.05f) : col::accent.withAlpha (0.45f));
                b.setColour (TextButton::textColourOffId, ps.bypass || grey ? col::dim : col::text);
                up[d]->setEnabled (d > 0 && ps.activeId().isNotEmpty());
                down[d]->setEnabled (d < 4 && ps.activeId().isNotEmpty());
            }
            up[d]->setAlpha (up[d]->isEnabled() ? 1.0f : 0.25f);
            down[d]->setAlpha (down[d]->isEnabled() ? 1.0f : 0.25f);
        }
        eqPower.setToggleState (t.eq.enabled, dontSendNotification);
        eqPower.setButtonText (t.eq.enabled ? "ON" : "OFF");
        resized();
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

    void rowClicked (int d)
    {
        const int it = itemAt (d);
        if (it < 0) { mixer.host.openEqEditor (index); return; }
        slotMenu (it, &rowBtn[d]);
    }

    void slotMenu (int s, Component* target)
    {
        auto& ps = track().plugins[(size_t) s];
        PopupMenu m, choose;
        auto types = mixer.engine.plugins.known.getTypes();
        std::sort (types.begin(), types.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
        const bool midiTrack = track().midi;
        int item = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            // sulle tracce MIDI prima gli strumenti
            if (pass == 1 && item > 0) choose.addSeparator();
            for (int i = 0; i < types.size(); ++i)
            {
                const bool instr = types[i].isInstrument;
                if ((pass == 0) != (midiTrack ? instr : ! instr)) continue;
                choose.addItem (100 + i, types[i].name + "  (" + types[i].manufacturerName + ", " + types[i].pluginFormatName
                                + (instr ? ", strumento)" : ")"));
                ++item;
            }
        }
        if (types.isEmpty()) choose.addItem (-1, "Nessun plugin trovato: usa \"Cerca plugin installati\"", false);
        choose.addSeparator();
        choose.addItem (2, "Cerca plugin installati...");

        const bool loaded = mixer.engine.getPlugin (index, s) != nullptr;
        if (ps.activeId().isEmpty())
        {
            m.addSectionHeader ("Slot " + String (s + 1) + ": scegli un plugin");
            m.addSubMenu ("Inserisci plugin", choose);
        }
        else
        {
            m.addSectionHeader ("Slot " + String (s + 1) + ": " + ps.activeName());
            m.addItem (3, "Apri finestra del plugin", loaded);
            m.addItem (4, ps.bypass ? "Riattiva (togli bypass)" : "Bypass (escludi)", loaded);
            if (ps.disabled || ! loaded) m.addItem (6, "Prova un'altra versione o scegli un sostituto...");
            m.addSubMenu ("Sostituisci con", choose);
            m.addItem (5, "Rimuovi plugin");
        }

        auto sp = Component::SafePointer<ChainView> (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [sp, s, types] (int r) {
            if (sp == nullptr || r == 0) return;
            auto& mx = sp->mixer;
            const int index = sp->index;
            if (r == 2) { mx.host.scanPlugins(); return; }
            if (r == 3) { mx.host.openPluginEditor (index, s); return; }
            if (r == 4) { mx.engine.setBypass (index, s, ! sp->track().plugins[(size_t) s].bypass); mx.host.markDirty(); sp->sync(); return; }
            if (r == 5) { mx.host.closePluginEditors (index); mx.engine.removePlugin (index, s); mx.host.markDirty(); sp->sync(); return; }
            if (r == 6) { mx.host.fixPlugins(); return; }
            if (r < 100 || r - 100 >= types.size()) return;
            PluginSlot slot;
            slot.id = PluginHost::idFor (types[r - 100]);
            slot.name = types[r - 100].name;
            mx.host.closePluginEditors (index);
            String err;
            if (! mx.engine.setPlugin (index, s, slot, err))
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Plugin", "Impossibile caricare il plugin:\n" + err);
            mx.host.markDirty();
            sp->sync();
        });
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
        const int rowH = jmin (28, (r.getHeight() - 14) / 5);
        for (int d = 0; d < 5; ++d)
        {
            auto rr = r.removeFromTop (rowH).reduced (0, 1);
            auto arrows = rr.removeFromRight (20);
            up[d]->setBounds (arrows.removeFromTop (arrows.getHeight() / 2).reduced (3, 1));
            down[d]->setBounds (arrows.reduced (3, 1));
            if (d == eqRow) eqPower.setBounds (rr.removeFromRight (38).reduced (1));
            rowBtn[d].setBounds (rr);
        }
        chainLine = Rectangle<int> (0, top, 2, r.getY() - top);
        chainOut.setBounds (r.removeFromTop (14));
    }

private:
    MixerPanel& mixer;
    int index;
    int eqRow = 0;
    Label chainIn, chainOut;
    TextButton rowBtn[5], eqPower { "OFF" };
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
        name.setTooltip ("Clic per il menu della traccia");
        name.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (nameBtn);
        addAndMakeVisible (name);
        nameBtn.onClick = [this] { mixer.host.trackMenu (index, &nameBtn); };

        // ingresso: audio oppure MIDI (dispositivo + canale)
        input.onChange = [this] { track().input = input.getSelectedId() - 2; changed(); };
        midiDev.onChange = [this] {
            const int id = midiDev.getSelectedId();
            auto devs = mixer.engine.getMidiInputs();
            track().midiDevice = id >= 2 && id - 2 < devs.size() ? devs[id - 2].identifier : String();
            changed();
        };
        midiCh.addItem ("Canale: All", 1);
        for (int c = 1; c <= 16; ++c) midiCh.addItem ("Canale " + String (c), c + 1);
        midiCh.setTooltip (String::fromUTF8 ("All = legge tutto quello che arriva. Un canale (es. 10 per la batteria) evita di mescolare pi\xc3\xb9 strumenti."));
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
        toMaster.setButtonText ("anche al master");
        toMaster.onClick = [this] { track().toMaster = toMaster.getToggleState(); changed (false); };
        if (mode == Mode::Studio) addChildComponent (toMaster);

        // Bridge: livello del ritorno al mixer
        setupKnob (ret, -12.0, 12.0, 0.1, 0.0);
        ret.setTextValueSuffix (" dB");
        ret.setTooltip ("Livello del ritorno al mixer. Shift o due dita: regolazione fine. Doppio clic: 0 dB.");
        ret.onValueChange = [this] { track().returnDb = (float) ret.getValue(); changed (false); };
        lock.setClickingTogglesState (true);
        lock.setColour (TextButton::buttonOnColourId, col::orange.darker (0.3f));
        lock.setTooltip ("Blocca il livello del ritorno");
        lock.onClick = [this] { track().returnLock = lock.getToggleState(); ret.setEnabled (! track().returnLock); changed (false); };
        retLabel.setText ("Livello ritorno", dontSendNotification);
        retLabel.setFont (FontOptions (11.0f));
        retLabel.setJustificationType (Justification::centred);
        retLabel.setColour (Label::textColourId, col::dim);
        if (mode == Mode::Bridge) { addAndMakeVisible (ret); addAndMakeVisible (lock); addAndMakeVisible (retLabel); }

        // Studio: pan; Studio e Bridge: volume (nel Bridge e il volume del riascolto)
        pan.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.onValueChange = [this] { track().pan = (float) pan.getValue(); panLabel.setText (panText(), dontSendNotification); changed (false); };
        panLabel.setFont (FontOptions (12.0f));
        panLabel.setJustificationType (Justification::centred);
        if (mode == Mode::Studio) { addAndMakeVisible (pan); addAndMakeVisible (panLabel); }

        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 70, 20);
        fader.setRange (-60.0, 12.0, 0.1);
        fader.setSkewFactorFromMidPoint (-12.0);
        fader.setTextValueSuffix (" dB");
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.onValueChange = [this] { track().volumeDb = (float) fader.getValue(); changed (false); };
        if (mode == Mode::Bridge) fader.setTooltip ("Volume della traccia nel riascolto (non tocca il ritorno al mixer)");
        if (mode == Mode::Rehearsal) fader.setTooltip ("Volume della traccia: abbassa insieme tutto quello che manda alle uscite");
        addAndMakeVisible (fader);

        // Rehearsal: una manopola per ogni coppia d'uscita (due se la coppia e sbloccata)
        if (mode == Mode::Rehearsal) buildSends();

        auto setupBtn = [this] (TextButton& b, Colour c, std::function<void (bool)> f) {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonOnColourId, c);
            b.onClick = [&b, f] { f (b.getToggleState()); };
            addAndMakeVisible (b);
        };
        setupBtn (mute, col::orange.darker (0.2f), [this] (bool v) { track().mute = v; changed(); });
        solo.setClickingTogglesState (false);
        solo.setColour (TextButton::buttonOnColourId, Colour (0xffe8d44d).darker (0.2f));
        solo.setTooltip ("Solo (si somma agli altri). Ctrl/Cmd-clic o pressione lunga: solo esclusivo.");
        solo.onSolo = [this] (bool ex) { mixer.host.soloClick (index, ex); };
        addAndMakeVisible (solo);
        setupBtn (arm, col::red, [this] (bool v) { track().arm = v; changed(); });
        setupBtn (mon, col::green.darker (0.2f), [this] (bool v) { track().monitor = v; changed(); });
        mon.setTooltip ("Ascolto dell'ingresso dal vivo attraverso la Daw (passa dai plugin)");
        mon.setVisible (mode != Mode::Bridge && ! track().fx);
        arm.setVisible (! track().fx);
        if (track().fx) { input.setVisible (false); fxLabel.setText ("EFFETTO CONDIVISO", dontSendNotification); }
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
        sends.clear(); sendLabels.clear(); sendMap.clear(); preBtns.clear(); preFx.clear();
        auto& p = mixer.project;
        // una manopola per ogni uscita controllata
        for (int oi = 0; oi < (int) p.outputs.size(); ++oi)
        {
            auto* s = sends.add (new FineSlider());
            setupKnob (*s, -60.0, 6.0, 0.1, 0.0);
            s->textFromValueFunction = [] (double v) { return sendText (v); };
            s->setTooltip ("Livello verso questa uscita. Shift o due dita: fine. Doppio clic: 0 dB.");
            s->onValueChange = [this, s, oi] { mixer.setSend (index, oi, (float) s->getValue()); };
            s->setColour (Slider::rotarySliderFillColourId, col::orange);
            addAndMakeVisible (s);
            auto* l = sendLabels.add (new Label());
            l->setText (p.outputName (p.outputs[(size_t) oi]), dontSendNotification);
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setJustificationType (Justification::centred);
            l->setColour (Label::textColourId, col::orange);
            addAndMakeVisible (l);
            sendMap.push_back ({ 0, oi });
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
            s->setTooltip ("Mandata all'effetto condiviso");
            s->setColour (Slider::rotarySliderFillColourId, col::violet);
            s->onValueChange = [this, s, id] { mixer.setFxSend (index, id, (float) s->getValue(), -1); };
            addAndMakeVisible (s);
            auto* l = sendLabels.add (new Label());
            l->setText (ft.name, dontSendNotification);
            l->setFont (FontOptions (11.0f, Font::bold));
            l->setJustificationType (Justification::centred);
            l->setColour (Label::textColourId, col::violet);
            addAndMakeVisible (l);
            sendMap.push_back ({ 1, id });
            auto* b = preBtns.add (new TextButton ("PRE"));
            b->setTooltip ("PRE: la mandata non cambia col volume della traccia. POST: segue il volume.");
            b->setColour (TextButton::buttonColourId, col::violet.withAlpha (0.5f));
            b->onClick = [this, id] {
                auto* m = track().findSend (id);
                const bool pre = m == nullptr ? true : m->pre;
                mixer.setFxSend (index, id, m == nullptr ? -100.0f : m->db, pre ? 0 : 1);
                sync();
            };
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (b);
            preFx.push_back (id);
        }
    }

    int preferredHeight() const
    {
        // altezza che serve nella Rehearsal Room (si scorre in verticale se non basta)
        const int knobRows = ((int) sendMap.size() + 1) / 2;
        const auto& t = mixer.project.tracks[(size_t) index];
        return 6 + 24 + (t.fx ? 18 : (t.midi ? 52 : 28)) + 2 + 158 + 4 + knobRows * 86 + 4 + 170 + 60 + 8;
    }

    void refreshLists()
    {
        input.clear (dontSendNotification);
        input.addItem ("In: nessuno", 1);
        auto ins = mixer.engine.getInputNames();
        for (int i = 0; i < ins.size(); ++i)
            input.addItem (track().stereo && i + 1 < ins.size() ? "In " + String (i + 1) + "-" + String (i + 2) + " (stereo)"
                                                                : "In " + String (i + 1) + ": " + ins[i], i + 2);
        midiDev.clear (dontSendNotification);
        midiDev.addItem ("MIDI: tutti i dispositivi", 1);
        auto devs = mixer.engine.getMidiInputs();
        for (int i = 0; i < devs.size(); ++i) midiDev.addItem ("MIDI: " + devs[i].name, i + 2);
        midiOut.clear (dontSendNotification);
        midiOut.addItem ("Uscita MIDI: nessuna", 1);
        auto outsM = mixer.engine.getMidiOutputs();
        for (int i = 0; i < outsM.size(); ++i) midiOut.addItem ("Uscita MIDI: " + outsM[i].name, i + 2);
        output.clear (dontSendNotification);
        if (mixer.project.mode == Mode::Studio) output.addItem ("Uscita: Master", 1);
        else output.addItem ("Uscita: nessuna", 1);
        auto outs = mixer.engine.getOutputNames();
        for (int i = 0; i < outs.size(); ++i) output.addItem ("Out " + String (i + 1) + ": " + outs[i], i + 2);
    }

    String panText() const
    {
        const float p = mixer.project.tracks[(size_t) index].pan;
        if (std::abs (p) < 0.01f) return "C";
        return (p < 0 ? "L " : "R ") + String ((int) std::round (std::abs (p) * 100.0f));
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
        if (t.midiDevice.isNotEmpty() && md == 1) midiDev.setText ("MIDI: non collegato", dontSendNotification);
        midiCh.setSelectedId (t.midiChannel + 1, dontSendNotification);
        int mo = 1;
        auto outsM = mixer.engine.getMidiOutputs();
        for (int i = 0; i < outsM.size(); ++i) if (outsM[i].identifier == t.midiOutDevice) mo = i + 2;
        midiOut.setSelectedId (mo, dontSendNotification);
        output.setSelectedId (t.output >= 0 && t.output < outs ? t.output + 2 : 1, dontSendNotification);
        toMaster.setToggleState (t.toMaster, dontSendNotification);
        toMaster.setVisible (mixer.project.mode == Mode::Studio && t.output >= 0);
        pan.setValue (t.pan, dontSendNotification);
        panLabel.setText (panText(), dontSendNotification);
        fader.setValue (t.volumeDb, dontSendNotification);
        ret.setValue (t.returnDb, dontSendNotification);
        ret.setEnabled (! t.returnLock);
        lock.setToggleState (t.returnLock, dontSendNotification);
        lock.setButtonText (t.returnLock ? "Bloccato" : "Blocca");
        for (int i = 0; i < sends.size(); ++i)
        {
            const auto [kind, v] = sendMap[(size_t) i];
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
            preBtns[i]->setColour (TextButton::buttonColourId, pre ? col::violet.withAlpha (0.5f) : col::panel.brighter (0.1f));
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
        // colore del tipo: blu audio, verde MIDI, viola effetto condiviso
        g.setColour (track().fx ? col::violet : track().midi ? col::green : col::accent);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2).removeFromTop (5.0f), 2.0f);
        drawMeter (g, meterArea, level);
        if (track().midi)
        {
            g.setColour (midiBlink > 0 ? col::green : col::bg);
            g.fillEllipse (ledArea.toFloat());
        }
    }

    void setLevel (float l, int midiAct)
    {
        if (midiAct != lastMidi) { lastMidi = midiAct; midiBlink = 4; repaint (ledArea); }
        else if (midiBlink > 0 && --midiBlink == 0) repaint (ledArea);
        if (std::abs (l - level) > 0.005f) { level = l; repaint (meterArea); }
    }

    void resized() override
    {
        const Mode mode = mixer.project.mode;
        auto r = getLocalBounds().reduced (8, 6);
        auto nr = r.removeFromTop (24);
        ledArea = track().midi ? nr.removeFromRight (12).withSizeKeepingCentre (10, 10) : Rectangle<int>();
        nameBtn.setBounds (nr);
        name.setBounds (nr);
        if (track().fx) fxLabel.setBounds (r.removeFromTop (18));
        else if (track().midi)
        {
            midiDev.setBounds (r.removeFromTop (26).reduced (0, 2));
            midiCh.setBounds (r.removeFromTop (26).reduced (0, 2));
        }
        else input.setBounds (r.removeFromTop (28).reduced (0, 2));
        r.removeFromTop (2);
        chain->setBounds (r.removeFromTop (14 + 5 * 26 + 14));
        if (track().midi) midiOut.setBounds (r.removeFromTop (26).reduced (0, 2));
        if (output.isVisible()) output.setBounds (r.removeFromTop (28).reduced (0, 2));
        if (mode == Mode::Studio && toMaster.isVisible()) toMaster.setBounds (r.removeFromTop (22));
        r.removeFromTop (4);

        auto bottomBtns = r.removeFromBottom (mode == Mode::Bridge ? 30 : 60);
        if (mode == Mode::Bridge)
        {
            mute.setBounds (bottomBtns.removeFromLeft (bottomBtns.getWidth() / 3).reduced (2));
            solo.setBounds (bottomBtns.removeFromLeft (bottomBtns.getWidth() / 2).reduced (2));
            arm.setBounds (bottomBtns.reduced (2));
            retLabel.setBounds (r.removeFromTop (14));
            auto kr = r.removeFromTop (jmin (130, jmax (90, r.getHeight() / 2)));
            lock.setBounds (kr.removeFromBottom (22).reduced (14, 0));
            ret.setBounds (kr);
            r.removeFromTop (4);
        }
        else
        {
            auto b1 = bottomBtns.removeFromTop (30);
            mute.setBounds (b1.removeFromLeft (b1.getWidth() / 2).reduced (2));
            solo.setBounds (b1.reduced (2));
            if (! track().fx)
            {
                arm.setBounds (bottomBtns.removeFromLeft (bottomBtns.getWidth() / 2).reduced (2));
                mon.setBounds (bottomBtns.reduced (2));
            }
        }
        if (mode == Mode::Studio)
        {
            auto panArea = r.removeFromTop (50);
            panLabel.setBounds (panArea.removeFromBottom (14));
            pan.setBounds (panArea);
        }
        if (mode == Mode::Rehearsal)
        {
            // griglia di manopole: due per riga (uscite in arancione, effetti in viola)
            const int cols = 2, kh = 86;
            const int kw = r.getWidth() / cols;
            const int rowsN = (sends.size() + 1) / 2;
            auto kr = r.removeFromTop (rowsN * kh);
            int pb = 0;
            for (int i = 0; i < sends.size(); ++i)
            {
                const int cx = kr.getX() + (i % cols) * kw, cy = kr.getY() + (i / cols) * kh;
                sendLabels[i]->setBounds (cx, cy, kw, 13);
                if (sendMap[(size_t) i].first == 1 && pb < preBtns.size())
                {
                    sends[i]->setBounds (cx, cy + 12, kw, kh - 32);
                    preBtns[pb++]->setBounds (cx + 12, cy + kh - 20, kw - 24, 18);
                }
                else sends[i]->setBounds (cx, cy + 12, kw, kh - 12);
            }
            r.removeFromTop (4);
        }
        meterArea = r.removeFromRight (12).withTrimmedBottom (22);
        r.removeFromRight (2);
        fader.setBounds (r);
    }

    static int preferredWidth (const MixerPanel&) { return 170; }

private:
    MixerPanel& mixer;
    int index;
    Label name, retLabel, panLabel;
    TextButton nameBtn;
    ComboBox input, midiDev, midiCh, midiOut, output;
    ToggleButton toMaster;
    std::unique_ptr<ChainView> chain;
    FineSlider ret;
    TextButton lock { "Blocca" };
    Slider pan, fader;
    OwnedArray<FineSlider> sends;
    OwnedArray<Label> sendLabels;
    std::vector<std::pair<int, int>> sendMap;   // (0 = uscita, indice) oppure (1 = effetto, id)
    OwnedArray<TextButton> preBtns;
    std::vector<int> preFx;
    Label fxLabel;
    Rectangle<int> meterArea, ledArea;
    float level = 0.0f;
    int lastMidi = 0, midiBlink = 0;

public:
    TextButton mute { "M" }, arm { "R" }, mon { "IN" };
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
        startTimerHz (20);
    }

    void rebuild()
    {
        auto& p = mixer.project;
        pairBox.clear (dontSendNotification);
        for (int i = 0; i < (int) p.outputs.size(); ++i) pairBox.addItem (p.outputName (p.outputs[(size_t) i]), i + 1);
        faders.clear(); names.clear();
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
            auto* l = names.add (new Label());
            l->setText (p.tracks[(size_t) t].name, dontSendNotification);
            l->setJustificationType (Justification::centred);
            l->setFont (FontOptions (14.0f, Font::bold));
            l->setColour (Label::textColourId, p.tracks[(size_t) t].fx ? col::violet : p.tracks[(size_t) t].midi ? col::green : col::text);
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
            names[i]->setBounds (i * w, 4, w, 22);
            faders[i]->setBounds (i * w + 10, 30, w - 20, h - 34);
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
    OwnedArray<Label> names;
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
        knobs.clear(); headers.clear(); rowNames.clear();
        auto& p = mixer.project;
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
            n->setColour (Label::textColourId, p.tracks[(size_t) t].fx ? col::violet : p.tracks[(size_t) t].midi ? col::green : col::text);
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
            }
        }
        resized();
    }

    void paint (Graphics& g) override { g.fillAll (col::bg); }

    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        const int nameW = 150, cw = 80, rh = 70, top = 30;
        const int nOut = (int) mixer.project.outputs.size();
        holder.setSize (nameW + nOut * cw + 10, top + (int) rows.size() * rh + 10);
        for (int c = 0; c < headers.size(); ++c) headers[c]->setBounds (nameW + c * cw, 4, cw, 22);
        for (int r = 0; r < rowNames.size(); ++r)
        {
            rowNames[r]->setBounds (4, top + r * rh, nameW - 8, rh);
            for (int c = 0; c < nOut; ++c) knobs[r * nOut + c]->setBounds (nameW + c * cw, top + r * rh, cw, rh - 4);
        }
    }

private:
    MixerPanel& mixer;
    Viewport viewport;
    Component holder;
    OwnedArray<FineSlider> knobs;
    OwnedArray<Label> headers, rowNames;
    std::vector<int> rows;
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
            pm.addItem (1, "Togli questa uscita");
            pm.showMenuAsync (PopupMenu::Options().withTargetComponent (&menu), [this] (int r) {
                if (r == 1) { auto& mx = mixer; const int i = index; MessageManager::callAsync ([&mx, i] { mx.removeOutput (i); }); }
            });
        };
        menu.setTooltip ("Clic per togliere l'uscita");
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
        auto r = getLocalBounds().reduced (6, 8);
        auto nr = r.removeFromTop (24);
        menu.setBounds (nr);
        name.setBounds (nr);
        kind.setBounds (r.removeFromTop (16));
        meterArea = r.removeFromRight (18).withTrimmedBottom (22);
        fader.setBounds (r);
    }

    void updateLevels() { repaint (meterArea); }

private:
    MixerPanel& mixer;
    int index;
    Label name, kind;
    TextButton menu;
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
                      : mixer.project.homeMode == Mode::Bridge ? "Ascolto del provino" : "Uscita master",
                      dontSendNotification);
        lMon.setText ("Ascolto (cuffie / aux)", dontSendNotification);
        lMetro.setText ("Uscita metronomo", dontSendNotification);
        lMetroVol.setText ("Volume metronomo", dontSendNotification);
        lMode.setText ("Il master suona", dontSendNotification);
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
        masterMode.addItemList ({ "Solo in riproduzione", "Sempre", "Spento" }, 1);
        masterMode.setTooltip ("Solo in riproduzione: da fermo il master tace e senti solo le uscite dirette");
        masterMode.onChange = [this] { mixer.project.masterMode = masterMode.getSelectedItemIndex(); save(); };
        silence.setButtonText ("In Play silenzia ingressi dal vivo");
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
        if (items.empty()) menu.addItem (-1, "Nessuna altra scheda trovata", false);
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
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Riascolto", "Impossibile usare quella scheda:\n" + err);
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
        mon.addItem ("Nessuno", 1);
        metro.addItem (mixer.project.mode == Mode::Studio ? "Come il master" : mixer.project.mode == Mode::Bridge ? "Come il riascolto" : "Uscite 1-2", 1);
        for (int i = 0; i < pairs.size(); ++i)
        {
            out.addItem (pairs[i], i + 1);
            mon.addItem (pairs[i], i + 2);
            metro.addItem (pairs[i], i + 2);
        }
        auto& p = mixer.project;
        if (p.mode == Mode::Bridge)
        {
            out.addItem ("Altra scheda (es. interna)...", 1000);
            if (p.listenOnOtherDevice) out.setText ("Altra scheda: " + p.listenDeviceName, dontSendNotification);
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
        g.setColour (isMaster ? col::red.withAlpha (0.10f) : col::panel.brighter (0.06f));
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
        title.setBounds (r.removeFromTop (24));
        lOut.setBounds (r.removeFromTop (16));
        out.setBounds (r.removeFromTop (28).reduced (0, 2));
        if (lMon.isVisible())
        {
            lMon.setBounds (r.removeFromTop (16));
            mon.setBounds (r.removeFromTop (28).reduced (0, 2));
            lMode.setBounds (r.removeFromTop (16));
            masterMode.setBounds (r.removeFromTop (28).reduced (0, 2));
        }
        lMetro.setBounds (r.removeFromTop (16));
        metro.setBounds (r.removeFromTop (28).reduced (0, 2));
        lMetroVol.setBounds (r.removeFromTop (16));
        metroVol.setBounds (r.removeFromTop (26));
        if (mode != Mode::Bridge) silence.setBounds (r.removeFromTop (40));
        r.removeFromTop (8);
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
        bAddFx.setTooltip ("Aggiungi un effetto condiviso (es. un riverbero per piu tracce)");
        bAddFx.onClick = [this] { addEffect(); };
        addAndMakeVisible (bAddOut);
        addAndMakeVisible (bAddFx);
        bPages.setTooltip ("Pagine facoltative per ordinare le tracce");
        bPages.onClick = [this] {
            PopupMenu m;
            m.addItem (1, "Nuova pagina");
            m.addItem (2, "Rinomina questa pagina");
            m.addItem (3, "Elimina questa pagina (le tracce vanno nella prima)", project.pages.size() > 1);
            PopupMenu per;
            per.addItem (100, "Senza limite", true, project.tracksPerPage == 0);
            for (int n : { 5, 8, 10, 12, 16, 20, 24, 32 }) per.addItem (100 + n, String (n) + " tracce", true, project.tracksPerPage == n);
            m.addSubMenu ("Tracce per pagina (" + (project.tracksPerPage == 0 ? String ("senza limite") : String (project.tracksPerPage)) + ")", per);
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bPages), [this] (int r) {
                if (r == 1)
                {
                    while (project.pages.size() <= project.currentPage) project.pages.add (project.pageName (project.pages.size()));
                    project.pages.add ("Pagina " + String (project.pages.size() + 1));
                    project.currentPage = project.pages.size() - 1;
                }
                else if (r == 2)
                {
                    auto* aw = new AlertWindow ("Pagina", "Nome della pagina:", MessageBoxIconType::NoIcon, this);
                    aw->addTextEditor ("n", project.pageName (project.currentPage));
                    aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
                    aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
                    aw->enterModalState (true, ModalCallbackFunction::create ([this, aw] (int res) {
                        auto t = aw->getTextEditorContents ("n").trim();
                        if (res != 1 || t.isEmpty()) return;
                        while (project.pages.size() <= project.currentPage) project.pages.add (project.pageName (project.pages.size()));
                        project.pages.set (project.currentPage, t);
                        host.markDirty();
                        refresh();
                    }), true);
                    return;
                }
                else if (r == 3)
                {
                    const int pg = project.currentPage;
                    for (auto& t : project.tracks) { if (t.page == pg) t.page = 0; else if (t.page > pg) --t.page; }
                    project.pages.remove (pg);
                    project.currentPage = 0;
                }
                else if (r >= 100) project.tracksPerPage = r - 100;
                else return;
                host.markDirty();
                refresh();
            });
        };
        addAndMakeVisible (bPages);
    }
    refresh();
    startTimerHz (20);
}

MixerPanel::~MixerPanel() { stopTimer(); }

std::vector<int> MixerPanel::visibleTracks() const
{
    // prima le tracce, poi gli effetti condivisi
    std::vector<int> v;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < (int) project.tracks.size(); ++i)
        {
            auto& t = project.tracks[(size_t) i];
            if (t.fx != (pass == 1)) continue;
            if (project.mode != Mode::Rehearsal || t.page == project.currentPage) v.push_back (i);
        }
    return v;
}

void MixerPanel::buildPageTabs()
{
    pageTabs.clear();
    if (project.mode != Mode::Rehearsal) return;
    int maxPage = jmax (0, project.pages.size() - 1);
    for (auto& t : project.tracks) maxPage = jmax (maxPage, t.page);
    project.currentPage = jlimit (0, maxPage, project.currentPage);
    if (maxPage == 0) return;   // pagine facoltative: le schede compaiono dalla seconda pagina
    for (int p = 0; p <= maxPage; ++p)
    {
        int count = 0;
        for (auto& t : project.tracks) if (t.page == p) ++count;
        auto* b = pageTabs.add (new TextButton (project.pageName (p) + " (" + String (count) + ")"));
        b->setRadioGroupId (701);
        b->setClickingTogglesState (true);
        b->setColour (TextButton::buttonOnColourId, col::orange.darker (0.3f));
        b->setToggleState (p == project.currentPage, dontSendNotification);
        Component::SafePointer<MixerPanel> safe (this);
        b->onClick = [this, p, safe] {
            project.currentPage = p;
            host.markDirty();
            MessageManager::callAsync ([safe] { if (safe != nullptr) safe->refresh(); });
        };
        addAndMakeVisible (b);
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
        if (view == 1) outputView->rebuild();
        if (view == 2) matrixView->rebuild();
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
    resized();
    repaint();
}

void MixerPanel::syncFromModel()
{
    for (auto& s : strips) s->sync();
    master->refreshLists();
}

void MixerPanel::timerCallback()
{
    if (! isShowing()) return;
    for (auto& s : strips) s->setLevel (engine.getOutputLevel (s->trackIndex()), engine.getMidiActivity (s->trackIndex()));
    master->updateLevels();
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
    int h = jmax (200, viewport.getMaximumVisibleHeight());
    if (project.mode == Mode::Rehearsal) for (auto& st : strips) h = jmax (h, st->heightNeeded());
    const int w = 170;
    holder.setSize ((int) strips.size() * w, h);
    for (int i = 0; i < (int) strips.size(); ++i) strips[(size_t) i]->setBounds (i * w, 0, w, h);
}
