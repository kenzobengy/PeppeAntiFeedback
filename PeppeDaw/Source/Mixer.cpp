#include "Mixer.h"

using namespace juce;

static constexpr int stripW = 160;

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

//==============================================================================
class MixerPanel::Strip : public Component
{
public:
    Strip (MixerPanel& m, int idx) : mixer (m), index (idx)
    {
        name.setFont (FontOptions (15.0f, Font::bold));
        name.setJustificationType (Justification::centred);
        addAndMakeVisible (name);

        input.onChange = [this] { track().input = input.getSelectedId() - 2; changed(); };
        output.onChange = [this] { track().output = output.getSelectedId() - 2; changed(); };
        addAndMakeVisible (input);
        addAndMakeVisible (output);

        chainIn.setText (String::fromUTF8 ("INGRESSO \xe2\x86\x93"), dontSendNotification);
        chainOut.setText (String::fromUTF8 ("\xe2\x86\x93 USCITA"), dontSendNotification);
        for (auto* l : { &chainIn, &chainOut })
        {
            l->setFont (FontOptions (12.0f, Font::bold));
            l->setColour (Label::textColourId, col::accent);
            l->setJustificationType (Justification::centred);
            addAndMakeVisible (*l);
        }
        for (int s = 0; s < 4; ++s)
        {
            slotBtn[s].onClick = [this, s] { slotMenu (s); };
            up[s] = std::make_unique<ArrowButton> ("su", 0.75, col::accent);
            down[s] = std::make_unique<ArrowButton> ("giu", 0.25, col::accent);
            up[s]->setTooltip ("Sposta prima nella catena");
            down[s]->setTooltip ("Sposta dopo nella catena");
            up[s]->onClick = [this, s] { move (s, s - 1); };
            down[s]->onClick = [this, s] { move (s, s + 1); };
            addAndMakeVisible (slotBtn[s]);
            addAndMakeVisible (*up[s]);
            addAndMakeVisible (*down[s]);
        }

        pan.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        pan.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.onValueChange = [this] { track().pan = (float) pan.getValue(); panLabel.setText (panText(), dontSendNotification); changed (false); };
        addAndMakeVisible (pan);
        panLabel.setFont (FontOptions (12.0f));
        panLabel.setJustificationType (Justification::centred);
        addAndMakeVisible (panLabel);

        fader.setSliderStyle (Slider::LinearVertical);
        fader.setTextBoxStyle (Slider::TextBoxBelow, false, 70, 22);
        fader.setRange (-60.0, 12.0, 0.1);
        fader.setSkewFactorFromMidPoint (-12.0);
        fader.setTextValueSuffix (" dB");
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.onValueChange = [this] { track().volumeDb = (float) fader.getValue(); changed (false); };
        addAndMakeVisible (fader);

        auto setupBtn = [this] (TextButton& b, Colour c, std::function<void (bool)> f) {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonOnColourId, c);
            b.onClick = [&b, f] { f (b.getToggleState()); };
            addAndMakeVisible (b);
        };
        setupBtn (mute, col::orange.darker (0.2f), [this] (bool v) { track().mute = v; changed(); });
        setupBtn (solo, Colour (0xffe8d44d).darker (0.2f), [this] (bool v) { track().solo = v; changed(); });
        setupBtn (arm, col::red, [this] (bool v) { track().arm = v; changed(); });
        setupBtn (mon, col::green.darker (0.2f), [this] (bool v) { track().monitor = v; changed(); });
        mon.setTooltip ("Ascolto dell'ingresso attraverso la Daw (passa dai plugin)");

        refreshLists();
        sync();
    }

    Track& track() { return mixer.project.tracks[(size_t) index]; }

    void refreshLists()
    {
        input.clear (dontSendNotification);
        input.addItem ("In: nessuno", 1);
        auto ins = mixer.engine.getInputNames();
        for (int i = 0; i < ins.size(); ++i) input.addItem ("In " + String (i + 1) + ": " + ins[i], i + 2);
        output.clear (dontSendNotification);
        output.addItem ("Uscita: Master", 1);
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
        name.setText (t.name, dontSendNotification);
        const int ins = mixer.engine.getInputNames().size(), outs = mixer.engine.getOutputNames().size();
        input.setSelectedId (t.input >= 0 && t.input < ins ? t.input + 2 : 1, dontSendNotification);
        output.setSelectedId (t.output >= 0 && t.output < outs ? t.output + 2 : 1, dontSendNotification);
        pan.setValue (t.pan, dontSendNotification);
        panLabel.setText (panText(), dontSendNotification);
        fader.setValue (t.volumeDb, dontSendNotification);
        mute.setToggleState (t.mute, dontSendNotification);
        solo.setToggleState (t.solo, dontSendNotification);
        arm.setToggleState (t.arm, dontSendNotification);
        mon.setToggleState (t.monitor, dontSendNotification);
        for (int s = 0; s < 4; ++s)
        {
            auto& ps = t.plugins[(size_t) s];
            const bool loaded = mixer.engine.getPlugin (index, s) != nullptr;
            String txt = String (s + 1) + "  ";
            if (ps.id.isEmpty()) txt << "vuoto";
            else txt << ps.name << (loaded ? "" : " (mancante)");
            slotBtn[s].setButtonText (txt);
            slotBtn[s].setColour (TextButton::buttonColourId,
                                  ps.id.isEmpty() ? col::bg : ps.bypass ? col::panel.brighter (0.05f) : col::accent.withAlpha (0.45f));
            slotBtn[s].setColour (TextButton::textColourOffId, ps.bypass ? col::dim : col::text);
            up[s]->setEnabled (s > 0 && ps.id.isNotEmpty());
            down[s]->setEnabled (s < 3 && ps.id.isNotEmpty());
            up[s]->setAlpha (up[s]->isEnabled() ? 1.0f : 0.25f);
            down[s]->setAlpha (down[s]->isEnabled() ? 1.0f : 0.25f);
        }
        const bool rec = mixer.engine.isRecording();
        input.setEnabled (! rec);
        arm.setEnabled (! rec);
    }

    void changed (bool syncOthers = true)
    {
        mixer.engine.updateTrackFlags();
        mixer.host.markDirty();
        if (syncOthers) mixer.host.modelChanged();
    }

    void move (int from, int to)
    {
        if (to < 0 || to > 3) return;
        mixer.engine.movePlugin (index, from, to);
        mixer.host.markDirty();
        sync();
    }

    void slotMenu (int s)
    {
        auto& ps = track().plugins[(size_t) s];
        PopupMenu m, choose;
        choose.addItem (1, "Peppe AntiFeedback (integrato)");
        choose.addSeparator();
        auto types = mixer.engine.plugins.known.getTypes();
        std::sort (types.begin(), types.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
        for (int i = 0; i < types.size(); ++i)
            choose.addItem (100 + i, types[i].name + "  (" + types[i].manufacturerName + ", " + types[i].pluginFormatName + ")");
        if (types.isEmpty()) choose.addItem (-1, "Nessun plugin trovato: usa \"Cerca plugin installati\"", false);
        choose.addSeparator();
        choose.addItem (2, "Cerca plugin installati...");

        if (ps.id.isEmpty())
        {
            m.addSectionHeader ("Slot " + String (s + 1) + ": scegli un plugin");
            m.addSubMenu ("Inserisci plugin", choose);
        }
        else
        {
            m.addSectionHeader ("Slot " + String (s + 1) + ": " + ps.name);
            m.addItem (3, "Apri finestra del plugin", mixer.engine.getPlugin (index, s) != nullptr);
            m.addItem (4, ps.bypass ? "Riattiva (togli bypass)" : "Bypass (escludi)");
            m.addSubMenu ("Sostituisci con", choose);
            m.addItem (5, "Rimuovi plugin");
        }

        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&slotBtn[s]), [this, s, types] (int r) {
            if (r == 0) return;
            if (r == 2) { mixer.host.scanPlugins(); return; }
            if (r == 3) { mixer.host.openPluginEditor (index, s); return; }
            if (r == 4) { mixer.engine.setBypass (index, s, ! track().plugins[(size_t) s].bypass); mixer.host.markDirty(); sync(); return; }
            if (r == 5) { mixer.host.closePluginEditors (index); mixer.engine.removePlugin (index, s); mixer.host.markDirty(); sync(); return; }
            PluginSlot slot;
            if (r == 1) { slot.id = PluginHost::builtinId; slot.name = "Peppe AntiFeedback"; }
            else if (r >= 100 && r - 100 < types.size())
            {
                slot.id = PluginHost::idFor (types[r - 100]);
                slot.name = types[r - 100].name;
            }
            else return;
            mixer.host.closePluginEditors (index);
            String err;
            if (! mixer.engine.setPlugin (index, s, slot, err))
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Plugin", "Impossibile caricare il plugin:\n" + err);
            mixer.host.markDirty();
            sync();
        });
    }

    void paint (Graphics& g) override
    {
        g.setColour (mixer.engine.isRecording() && track().arm ? col::red.withAlpha (0.12f) : col::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 6.0f);
        drawMeter (g, meterArea, level);
        // freccia della catena
        g.setColour (col::accent.withAlpha (0.5f));
        g.fillRect (chainLine);
    }

    void setLevel (float l) { if (std::abs (l - level) > 0.005f) { level = l; repaint (meterArea); } }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        name.setBounds (r.removeFromTop (24));
        input.setBounds (r.removeFromTop (28).reduced (0, 2));
        r.removeFromTop (4);
        chainIn.setBounds (r.removeFromTop (16));
        auto chainTop = r.getY();
        for (int s = 0; s < 4; ++s)
        {
            auto rr = r.removeFromTop (30).reduced (0, 2);
            auto arrows = rr.removeFromRight (22);
            up[s]->setBounds (arrows.removeFromTop (arrows.getHeight() / 2).reduced (3, 1));
            down[s]->setBounds (arrows.reduced (3, 1));
            slotBtn[s].setBounds (rr);
        }
        chainLine = Rectangle<int> (r.getX() - 5, chainTop, 2, r.getY() - chainTop);
        chainOut.setBounds (r.removeFromTop (16));
        output.setBounds (r.removeFromTop (28).reduced (0, 2));
        r.removeFromTop (4);
        auto bottomBtns = r.removeFromBottom (60);
        auto b1 = bottomBtns.removeFromTop (30);
        mute.setBounds (b1.removeFromLeft (b1.getWidth() / 2).reduced (2));
        solo.setBounds (b1.reduced (2));
        arm.setBounds (bottomBtns.removeFromLeft (bottomBtns.getWidth() / 2).reduced (2));
        mon.setBounds (bottomBtns.reduced (2));
        auto panArea = r.removeFromTop (54);
        panLabel.setBounds (panArea.removeFromBottom (14));
        pan.setBounds (panArea);
        meterArea = r.removeFromRight (12).withTrimmedBottom (24);
        fader.setBounds (r);
    }

    TextButton mute { "M" }, solo { "S" }, arm { "R" }, mon { "IN" };

private:
    MixerPanel& mixer;
    int index;
    Label name, chainIn, chainOut, panLabel;
    ComboBox input, output;
    TextButton slotBtn[4];
    std::unique_ptr<ArrowButton> up[4], down[4];
    Slider pan, fader;
    Rectangle<int> meterArea, chainLine;
    float level = 0.0f;
};

//==============================================================================
class MixerPanel::MasterStrip : public Component
{
public:
    explicit MasterStrip (MixerPanel& m) : mixer (m)
    {
        title.setText ("MASTER", dontSendNotification);
        title.setFont (FontOptions (16.0f, Font::bold));
        title.setJustificationType (Justification::centred);
        addAndMakeVisible (title);
        for (auto* l : { &lOut, &lMon, &lMetro, &lMetroVol })
        {
            l->setFont (FontOptions (12.0f));
            l->setColour (Label::textColourId, col::dim);
            addAndMakeVisible (*l);
        }
        lOut.setText ("Uscita master", dontSendNotification);
        lMon.setText ("Ascolto (cuffie / aux)", dontSendNotification);
        lMetro.setText ("Uscita metronomo", dontSendNotification);
        lMetroVol.setText ("Volume metronomo", dontSendNotification);

        out.onChange = [this] { mixer.project.masterOut = (out.getSelectedId() - 1) * 2; save(); };
        mon.onChange = [this] { mixer.project.monitorOut = mon.getSelectedId() <= 1 ? -1 : (mon.getSelectedId() - 2) * 2; save(); };
        metro.onChange = [this] { mixer.project.metroOut = metro.getSelectedId() <= 1 ? -1 : (metro.getSelectedId() - 2) * 2; save(); };
        for (auto* c : { &out, &mon, &metro }) addAndMakeVisible (*c);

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
        fader.onValueChange = [this] { mixer.project.masterDb = (float) fader.getValue(); save(); };
        addAndMakeVisible (fader);
        refreshLists();
    }

    void save() { mixer.host.markDirty(); }

    void refreshLists()
    {
        auto pairs = MixerPanel::pairNames (mixer.engine.getOutputNames());
        out.clear (dontSendNotification);
        mon.clear (dontSendNotification);
        metro.clear (dontSendNotification);
        mon.addItem ("Nessuno", 1);
        metro.addItem ("Come il master", 1);
        for (int i = 0; i < pairs.size(); ++i)
        {
            out.addItem (pairs[i], i + 1);
            mon.addItem (pairs[i], i + 2);
            metro.addItem (pairs[i], i + 2);
        }
        auto& p = mixer.project;
        out.setSelectedId (jlimit (1, jmax (1, pairs.size()), p.masterOut / 2 + 1), dontSendNotification);
        mon.setSelectedId (p.monitorOut < 0 ? 1 : p.monitorOut / 2 + 2, dontSendNotification);
        metro.setSelectedId (p.metroOut < 0 ? 1 : p.metroOut / 2 + 2, dontSendNotification);
        fader.setValue (p.masterDb, dontSendNotification);
        metroVol.setValue (p.metroDb, dontSendNotification);
    }

    void setLevels (float l, float r)
    {
        if (std::abs (l - lvL) > 0.005f || std::abs (r - lvR) > 0.005f) { lvL = l; lvR = r; repaint (meterArea); }
    }

    void paint (Graphics& g) override
    {
        g.setColour (col::panel.brighter (0.06f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2), 6.0f);
        auto m = meterArea;
        drawMeter (g, m.removeFromLeft (m.getWidth() / 2).reduced (1, 0), lvL);
        drawMeter (g, m.reduced (1, 0), lvR);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 6);
        title.setBounds (r.removeFromTop (24));
        lOut.setBounds (r.removeFromTop (16));
        out.setBounds (r.removeFromTop (28).reduced (0, 2));
        lMon.setBounds (r.removeFromTop (16));
        mon.setBounds (r.removeFromTop (28).reduced (0, 2));
        lMetro.setBounds (r.removeFromTop (16));
        metro.setBounds (r.removeFromTop (28).reduced (0, 2));
        lMetroVol.setBounds (r.removeFromTop (16));
        metroVol.setBounds (r.removeFromTop (26));
        r.removeFromTop (8);
        meterArea = r.removeFromRight (22).withTrimmedBottom (24);
        fader.setBounds (r);
    }

private:
    MixerPanel& mixer;
    Label title, lOut, lMon, lMetro, lMetroVol;
    ComboBox out, mon, metro;
    Slider metroVol, fader;
    Rectangle<int> meterArea;
    float lvL = 0.0f, lvR = 0.0f;
};

//==============================================================================
MixerPanel::MixerPanel (AudioEngine& e, Project& p, MixerHost& h) : engine (e), project (p), host (h)
{
    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);
    master = std::make_unique<MasterStrip> (*this);
    addAndMakeVisible (*master);
    refresh();
    startTimerHz (20);
}

MixerPanel::~MixerPanel() { stopTimer(); }

void MixerPanel::refresh()
{
    strips.clear();
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        strips.push_back (std::make_unique<Strip> (*this, i));
        holder.addAndMakeVisible (*strips.back());
    }
    master->refreshLists();
    resized();
}

void MixerPanel::syncFromModel()
{
    for (auto& s : strips) s->sync();
    master->refreshLists();
}

void MixerPanel::timerCallback()
{
    if (! isShowing()) return;
    for (int i = 0; i < (int) strips.size(); ++i) strips[(size_t) i]->setLevel (engine.getOutputLevel (i));
    master->setLevels (engine.getMasterLevel (0), engine.getMasterLevel (1));
}

void MixerPanel::paint (Graphics& g) { g.fillAll (col::bg); }

void MixerPanel::resized()
{
    auto r = getLocalBounds();
    master->setBounds (r.removeFromRight (190).reduced (2));
    viewport.setBounds (r);
    const int h = jmax (200, viewport.getMaximumVisibleHeight());
    holder.setSize ((int) strips.size() * stripW, h);
    for (int i = 0; i < (int) strips.size(); ++i) strips[(size_t) i]->setBounds (i * stripW, 0, stripW, h);
}
