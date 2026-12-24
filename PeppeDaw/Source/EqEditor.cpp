#include "EqEditor.h"
#include "Lang.h"

using namespace juce;

static const char* typeNames[] = { "Passa-alto", "Campana", "Passa-basso", "Scaffale bassi", "Scaffale alti" };

static String num (float v, int dec) { return String (v, dec).replaceCharacter ('.', lang::decimal()); }
static float parse (const String& s) { return s.replaceCharacter (',', '.').retainCharacters ("0123456789.-").getFloatValue(); }

EqEditor::EqEditor (EqSettings& s, double rate, std::function<void()> onChange) : eq (s), sr (rate), notify (std::move (onChange))
{
    enabled.onClick = [this] { eq.enabled = enabled.getToggleState(); changed (false); };
    addAndMakeVisible (enabled);
    bSwitch.onClick = [this] { switchStyle(); };
    addAndMakeVisible (bSwitch);
    bPreset.setTooltip (TR ("Curve gi\xc3\xa0 pronte da cui partire, e le tue"));
    bPreset.onClick = [this] { presetMenu(); };
    addAndMakeVisible (bPreset);

    lPos.setText (TR ("Posizione"), dontSendNotification);
    addAndMakeVisible (lPos);
    position.addItem (TR ("Prima del plugin 1"), 1);
    position.addItem (TR ("Dopo il plugin 1"), 2);
    position.addItem (TR ("Dopo il plugin 2"), 3);
    position.addItem (TR ("Dopo il plugin 3"), 4);
    position.addItem (TR ("Dopo il plugin 4"), 5);
    position.onChange = [this] { eq.position = position.getSelectedId() - 1; changed (false); };
    addAndMakeVisible (position);

    help.setColour (Label::textColourId, col::dim);
    help.setFont (FontOptions (12.0f));
    help.setText (TR ("Trascina i punti. Tocca una campana: le maniglie bianche ai lati cambiano la larghezza (Q). Doppio clic: nuovo punto. "
                                    "I valori si possono anche scrivere."), dontSendNotification);
    addAndMakeVisible (help);

    for (auto* l : { &hOn, &hType, &hFreq, &hGain, &hQ, &hSlope })
    {
        l->setFont (FontOptions (12.0f, Font::bold));
        l->setColour (Label::textColourId, col::accent);
        addAndMakeVisible (*l);
    }
    hOn.setText (TR ("Punto"), dontSendNotification);
    hType.setText (TR ("Tipo"), dontSendNotification);
    hFreq.setText (TR ("Frequenza Hz"), dontSendNotification);
    hGain.setText (TR ("Guadagno dB"), dontSendNotification);
    hQ.setText ("Q", dontSendNotification);
    hSlope.setText (TR ("Pendenza"), dontSendNotification);

    for (int i = 0; i < 5; ++i)
    {
        auto& r = rows[(size_t) i];
        r.on.setButtonText (String (i + 1));
        r.on.onClick = [this, i] { eq.bands[(size_t) i].on = rows[(size_t) i].on.getToggleState(); changed(); };
        r.type.addItemList ({ TR (typeNames[0]), TR (typeNames[1]), TR (typeNames[2]), TR (typeNames[3]), TR (typeNames[4]) }, 1);
        r.type.onChange = [this, i] { eq.bands[(size_t) i].type = rows[(size_t) i].type.getSelectedId() - 1; changed(); };
        r.slope.addItemList ({ TR ("12 dB/ott"), TR ("24 dB/ott"), TR ("36 dB/ott"), TR ("48 dB/ott") }, 1);
        r.slope.onChange = [this, i] { eq.bands[(size_t) i].slope = rows[(size_t) i].slope.getSelectedId() * 12; changed(); };
        auto edit = [this, i] (TextEditor& ed, std::function<void (float)> set) {
            ed.setInputRestrictions (8, "0123456789.,-");
            ed.setJustification (Justification::centred);
            ed.onReturnKey = ed.onFocusLost = [this, &ed, set] { set (parse (ed.getText())); changed(); };
        };
        edit (r.freq, [this, i] (float v) { eq.bands[(size_t) i].freq = jlimit (20.0f, 20000.0f, v); });
        edit (r.gain, [this, i] (float v) { eq.bands[(size_t) i].gainDb = jlimit (-24.0f, 24.0f, v); });
        edit (r.q, [this, i] (float v) { eq.bands[(size_t) i].q = jlimit (0.1f, 18.0f, v); });
        for (auto* c : { (Component*) &r.on, (Component*) &r.type, (Component*) &r.slope, (Component*) &r.freq, (Component*) &r.gain, (Component*) &r.q })
            addAndMakeVisible (c);
    }

    // versione a manopole
    auto knob = [this] (Slider& k, Label& l, TextEditor& ed, const String& name, float* value) {
        k.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        k.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        k.setRange (-18.0, 18.0, 0.1);
        k.setDoubleClickReturnValue (true, 0.0);
        k.setColour (Slider::rotarySliderFillColourId, col::accent);
        k.onValueChange = [this, &k, &ed, value] { *value = (float) k.getValue(); ed.setText (num (*value, 1), false); changed (false); };
        l.setText (name, dontSendNotification);
        l.setJustificationType (Justification::centred);
        l.setFont (FontOptions (15.0f, Font::bold));
        ed.setInputRestrictions (6, "0123456789.,-");
        ed.setJustification (Justification::centred);
        ed.onReturnKey = ed.onFocusLost = [this, &k, &ed, value] { *value = jlimit (-18.0f, 18.0f, parse (ed.getText())); k.setValue (*value, dontSendNotification); ed.setText (num (*value, 1), false); changed (false); };
        addAndMakeVisible (k); addAndMakeVisible (l); addAndMakeVisible (ed);
    };
    knob (low, lLow, lowEd, TR ("Bassi"), &eq.lowDb);
    knob (mid, lMid, midEd, TR ("Medi"), &eq.midDb);
    knob (high, lHigh, highEd, TR ("Alti"), &eq.highDb);
    lMidFreq.setText (TR ("Frequenza medi (Hz)"), dontSendNotification);
    lMidFreq.setJustificationType (Justification::centred);
    midFreqEd.setInputRestrictions (6, "0123456789");
    midFreqEd.setJustification (Justification::centred);
    midFreqEd.onReturnKey = midFreqEd.onFocusLost = [this] { eq.midFreq = jlimit (200.0f, 5000.0f, parse (midFreqEd.getText())); changed(); };
    midFreqSl.setSliderStyle (Slider::LinearHorizontal);
    midFreqSl.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    midFreqSl.setNormalisableRange ({ 200.0, 5000.0,
                                      [] (double lo, double hi, double p) { return lo * std::pow (hi / lo, p); },
                                      [] (double lo, double hi, double v) { return std::log (v / lo) / std::log (hi / lo); },
                                      [] (double lo, double hi, double v) { return jlimit (lo, hi, std::round (v / 10.0) * 10.0); } });
    midFreqSl.setDoubleClickReturnValue (true, 1000.0);
    midFreqSl.onValueChange = [this] { eq.midFreq = (float) midFreqSl.getValue(); midFreqEd.setText (String ((int) eq.midFreq), false); changed (false); };
    addAndMakeVisible (midFreqSl);
    addAndMakeVisible (lMidFreq);
    addAndMakeVisible (midFreqEd);

    syncFields();
    setSize (760, 560);
}

void EqEditor::usePreset (const eqpresets::Bands& b)
{
    // "Torna a prima" rimette la curva che c'era prima di cominciare a provare i preset
    if (! hasPreset || ! eqpresets::same (eq.bands, lastPreset)) beforePreset = eq.bands;
    eq.bands = lastPreset = b;
    hasPreset = true;
    eq.enabled = true;
    selBand = -1;
    changed();
}

void EqEditor::presetMenu()
{
    PopupMenu m;
    auto& all = eqpresets::factory();
    PopupMenu sub;
    for (size_t i = 0; i < all.size(); ++i)
    {
        sub.addItem (100 + (int) i, TR (all[i].name));
        if (i + 1 == all.size() || String (all[i + 1].group) != all[i].group) { m.addSubMenu (TR (all[i].group), sub); sub.clear(); }
    }
    const auto mine = eqpresets::mine();
    PopupMenu use, ren, del;
    for (int i = 0; i < mine.size(); ++i)
    {
        const auto n = mine[i].getFileNameWithoutExtension();
        use.addItem (1000 + i, n); ren.addItem (3000 + i, n); del.addItem (5000 + i, n);
    }
    m.addSubMenu (TR ("I miei"), use, ! mine.isEmpty());
    m.addSeparator();
    m.addItem (1, TR ("Salva questa curva come preset..."));
    m.addSubMenu (TR ("Rinomina un mio preset"), ren, ! mine.isEmpty());
    m.addSubMenu (TR ("Elimina un mio preset"), del, ! mine.isEmpty());
    m.addSeparator();
    m.addItem (2, TR ("Torna a prima"), hasPreset);
    Component::SafePointer<EqEditor> sp (this);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bPreset), [sp, mine] (int r) {
        if (sp == nullptr || r == 0) return;
        auto& all = eqpresets::factory();
        if (r == 1) sp->nameMine ({});
        else if (r == 2) { sp->eq.bands = sp->beforePreset; sp->hasPreset = false; sp->selBand = -1; sp->changed(); }
        else if (r >= 5000) mine[r - 5000].moveToTrash();
        else if (r >= 3000) sp->nameMine (mine[r - 3000]);
        else if (r >= 1000)
        {
            eqpresets::Bands b;
            if (eqpresets::load (mine[r - 1000], b)) sp->usePreset (b);
        }
        else if (r >= 100 && r - 100 < (int) all.size()) sp->usePreset (eqpresets::bandsOf (all[(size_t) (r - 100)].points));
    });
}

void EqEditor::nameMine (const File& old)
{
    const bool rename = old != File();
    auto* aw = new AlertWindow (rename ? TR ("Rinomina un mio preset") : TR ("Salva come preset"), TR ("Nome del preset (es. Voce Peppe):"), MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("n", rename ? old.getFileNameWithoutExtension() : String());
    aw->addButton (rename ? "OK" : TR ("Salva"), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<EqEditor> sp (this);
    const auto bands = eq.bands;
    aw->enterModalState (true, ModalCallbackFunction::create ([sp, aw, old, rename, bands] (int res) {
        const auto n = File::createLegalFileName (aw->getTextEditorContents ("n").trim());
        if (res != 1 || n.isEmpty()) return;
        const auto f = eqpresets::folder().getChildFile (n + ".eqpreset");
        auto go = [f, old, rename, bands] {
            const bool ok = rename ? old == f || old.moveFileTo (f) : eqpresets::save (f, bands);
            if (! ok) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Preset", TR ("Impossibile scrivere il file: ") + f.getFullPathName());
        };
        if (! f.existsAsFile() || old == f) { go(); return; }
        AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "Preset", TR ("Esiste gi\xc3\xa0 un preset con questo nome. Lo sostituisco?"), TR ("S\xc3\xac"), "No", sp.getComponent(),
                                      ModalCallbackFunction::create ([go] (int ok) { if (ok) go(); }));
    }), true);
}

void EqEditor::switchStyle()
{
    const std::array<float, 4> knobs { eq.lowDb, eq.midDb, eq.highDb, eq.midFreq };
    if (eq.style == 1)
    {
        if (hasSaved && knobs == savedKnobs) { eq.bands = savedBands; eq.style = 0; }
        else eqswitch::toPoints (eq);
        hasSaved = false;
        selBand = -1;
        changed(); resized(); repaint();
        return;
    }
    auto go = [] (EqEditor& ed) {
        ed.savedBands = ed.eq.bands;
        eqswitch::toKnobs (ed.eq, ed.sr);
        ed.savedKnobs = { ed.eq.lowDb, ed.eq.midDb, ed.eq.highDb, ed.eq.midFreq };
        ed.hasSaved = true;
        ed.changed(); ed.resized(); ed.repaint();
    };
    if (eqswitch::isSimple (eq)) { go (*this); return; }
    auto* aw = new AlertWindow (TR ("Torna al semplice"), TR ("Questa curva ha regolazioni che i tre pomelli non possono fare.\n"
                                "Verr\xc3\xa0 semplificata e il suono cambier\xc3\xa0 un po'.\n\n"
                                "Se poi non ti piace, premi \"Avanzato...\" prima di toccare i pomelli e chiudere questa finestra: ritrovi la curva di adesso."),
                                MessageBoxIconType::QuestionIcon, this);
    aw->addButton (TR ("Semplifica"), 1);
    aw->addButton (TR ("Resta nell'avanzato"), 0, KeyPress (KeyPress::escapeKey));
    Component::SafePointer<EqEditor> sp (this);
    aw->enterModalState (true, ModalCallbackFunction::create ([sp, go] (int res) { if (res == 1 && sp != nullptr) go (*sp); }), true);
}

void EqEditor::changed (bool refreshFields)
{
    if (refreshFields) syncFields();
    if (notify) notify();
    repaint (graph);
}

void EqEditor::syncFields()
{
    enabled.setToggleState (eq.enabled, dontSendNotification);
    bSwitch.setButtonText (eq.style == 1 ? TR ("Avanzato...") : TR ("Torna al semplice"));
    bSwitch.setTooltip (eq.style == 1 ? TR ("Grafico con 5 punti: parte dai valori dei tre pomelli, il suono non cambia") : TR ("Tre pomelli: Bassi, Medi, Alti"));
    position.setSelectedId (eq.position + 1, dontSendNotification);
    for (int i = 0; i < 5; ++i)
    {
        auto& r = rows[(size_t) i];
        auto& b = eq.bands[(size_t) i];
        r.on.setToggleState (b.on, dontSendNotification);
        r.type.setSelectedId (b.type + 1, dontSendNotification);
        r.slope.setSelectedId (jlimit (1, 4, b.slope / 12), dontSendNotification);
        r.freq.setText (String ((int) std::round (b.freq)), false);
        r.gain.setText (num (b.gainDb, 1), false);
        r.q.setText (num (b.q, 2), false);
        r.gain.setEnabled (b.hasGain());
        r.q.setEnabled (b.type == 1);
        r.slope.setEnabled (b.isCut());
    }
    low.setValue (eq.lowDb, dontSendNotification);
    mid.setValue (eq.midDb, dontSendNotification);
    high.setValue (eq.highDb, dontSendNotification);
    lowEd.setText (num (eq.lowDb, 1), false);
    midEd.setText (num (eq.midDb, 1), false);
    highEd.setText (num (eq.highDb, 1), false);
    midFreqEd.setText (String ((int) eq.midFreq), false);
    midFreqSl.setValue (eq.midFreq, dontSendNotification);

    const bool graphic = eq.style == 0;
    for (auto& r : rows)
        for (auto* c : { (Component*) &r.on, (Component*) &r.type, (Component*) &r.slope, (Component*) &r.freq, (Component*) &r.gain, (Component*) &r.q })
            c->setVisible (graphic);
    for (auto* l : { &hOn, &hType, &hFreq, &hGain, &hQ, &hSlope }) l->setVisible (graphic);
    help.setVisible (graphic);
    bPreset.setVisible (graphic);
    for (auto* c : { (Component*) &low, (Component*) &mid, (Component*) &high, (Component*) &lowEd, (Component*) &midEd, (Component*) &highEd,
                     (Component*) &lLow, (Component*) &lMid, (Component*) &lHigh, (Component*) &lMidFreq, (Component*) &midFreqEd, (Component*) &midFreqSl })
        c->setVisible (! graphic);
}

float EqEditor::xForFreq (float f) const
{
    return (float) graph.getX() + (float) graph.getWidth() * std::log (f / 20.0f) / std::log (1000.0f);
}
float EqEditor::freqForX (float x) const
{
    return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, (x - (float) graph.getX()) / (float) graph.getWidth()));
}
float EqEditor::yForDb (float db) const { return (float) graph.getCentreY() - db / 24.0f * (float) graph.getHeight() * 0.5f; }
float EqEditor::dbForY (float y) const { return ((float) graph.getCentreY() - y) / ((float) graph.getHeight() * 0.5f) * 24.0f; }

Point<float> EqEditor::pointFor (int i) const
{
    auto& b = eq.bands[(size_t) i];
    return { xForFreq (b.freq), yForDb (b.hasGain() ? b.gainDb : 0.0f) };
}

// larghezza della campana in ottave <-> Q
static float octavesFromQ (float q) { return 2.0f / std::log (2.0f) * std::asinh (1.0f / (2.0f * q)); }
static float qFromOctaves (float oct) { return 1.0f / (2.0f * std::sinh (std::log (2.0f) * 0.5f * oct)); }

Point<float> EqEditor::handleFor (int i, int side) const
{
    auto& b = eq.bands[(size_t) i];
    const float half = octavesFromQ (b.q) * 0.5f;
    return { xForFreq (b.freq * std::pow (2.0f, side * half)), yForDb (b.gainDb * 0.5f) };
}

int EqEditor::bandAt (Point<float> p) const
{
    if (eq.style != 0) return -1;
    for (int i = 0; i < 5; ++i)
        if (eq.bands[(size_t) i].on && pointFor (i).getDistanceFrom (p) < 12.0f) return i;
    return -1;
}

void EqEditor::paint (Graphics& g)
{
    g.fillAll (col::panel);
    g.setColour (col::bg);
    g.fillRect (graph);
    g.setFont (FontOptions (11.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForFreq (f);
        g.setColour (col::line (0.08f));
        g.drawVerticalLine ((int) x, (float) graph.getY(), (float) graph.getBottom());
        g.setColour (col::dim);
        g.drawText (f >= 1000.0f ? String ((int) (f / 1000)) + "k" : String ((int) f), (int) x - 20, graph.getBottom() - 14, 40, 14, Justification::centred);
    }
    for (float db : { -18.0f, -12.0f, -6.0f, 0.0f, 6.0f, 12.0f, 18.0f })
    {
        const float y = yForDb (db);
        g.setColour (col::line (db == 0.0f ? 0.2f : 0.07f));
        g.drawHorizontalLine ((int) y, (float) graph.getX(), (float) graph.getRight());
        g.setColour (col::dim);
        g.drawText (String ((int) db), graph.getX() + 2, (int) y - 7, 30, 14, Justification::centredLeft);
    }
    // curva risultante
    auto shown = eq;
    shown.enabled = true;
    auto d = EqDesign::make (shown, sr);
    Path p;
    for (int x = graph.getX(); x <= graph.getRight(); x += 2)
    {
        const float y = yForDb ((float) jlimit (-30.0, 30.0, d.magnitudeDb (freqForX ((float) x), sr)));
        if (x == graph.getX()) p.startNewSubPath ((float) x, y); else p.lineTo ((float) x, y);
    }
    g.setColour (eq.enabled ? col::accent : col::dim);
    g.strokePath (p, PathStrokeType (2.0f));
    // maniglie della larghezza sulla campana selezionata
    if (eq.style == 0 && selBand >= 0 && eq.bands[(size_t) selBand].on && eq.bands[(size_t) selBand].type == 1)
    {
        auto& b = eq.bands[(size_t) selBand];
        for (int side : { -1, 1 })
        {
            auto h = handleFor (selBand, side);
            g.setColour (col::orange.withAlpha (0.4f));
            g.drawLine (pointFor (selBand).x, h.y, h.x, h.y, 1.5f);
            g.setColour (Colours::white);
            g.fillRoundedRectangle (h.x - 6, h.y - 9, 12, 18, 3.0f);
            g.setColour (col::orange);
            g.drawRoundedRectangle (h.x - 6, h.y - 9, 12, 18, 3.0f, 1.5f);
        }
        g.setColour (col::text);
        g.setFont (FontOptions (14.0f, Font::bold));
        g.drawText (TR ("Punto ") + String (selBand + 1) + ":  " + String ((int) std::round (b.freq)) + " Hz   " + num (b.gainDb, 1) + " dB   Q " + num (b.q, 2),
                    graph.reduced (40, 6).removeFromTop (20), Justification::topRight);
    }
    if (eq.style == 0)
        for (int i = 0; i < 5; ++i)
        {
            if (! eq.bands[(size_t) i].on) continue;
            auto pt = pointFor (i);
            g.setColour (col::orange);
            g.fillEllipse (pt.x - 7, pt.y - 7, 14, 14);
            g.setColour (Colours::black);
            g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (String (i + 1), (int) pt.x - 7, (int) pt.y - 7, 14, 14, Justification::centred);
        }
    if (! eq.enabled)
    {
        g.setColour (col::dim);
        g.setFont (FontOptions (16.0f, Font::bold));
        g.drawText (TR ("EQ spento: la traccia passa senza modifiche (nessun consumo di CPU)"), graph.reduced (10).removeFromTop (30), Justification::centred);
    }
}

void EqEditor::mouseDown (const MouseEvent& e)
{
    // toccando il grafico i campi di testo si rilasciano, cosi i numeri sotto seguono sempre
    Component::unfocusAllComponents();
    dragHandle = 0;
    dragBand = -1;
    if (! graph.contains (e.getPosition())) return;
    if (selBand >= 0 && eq.bands[(size_t) selBand].on && eq.bands[(size_t) selBand].type == 1)
        for (int side : { -1, 1 })
            if (handleFor (selBand, side).getDistanceFrom (e.position) < 14.0f) { dragHandle = side; dragBand = selBand; return; }
    dragBand = bandAt (e.position);
    selBand = dragBand;
    syncFields();
    repaint (graph);
}

void EqEditor::mouseDrag (const MouseEvent& e)
{
    if (dragBand < 0) return;
    auto& b = eq.bands[(size_t) dragBand];
    if (dragHandle != 0)
    {
        // maniglia: la distanza dal centro decide la larghezza (la campana resta centrata)
        const float f = jlimit (20.0f, 20000.0f, freqForX (e.position.x));
        const float halfOct = jmax (0.02f, std::abs (std::log2 (f / b.freq)));
        b.q = jlimit (0.1f, 18.0f, qFromOctaves (halfOct * 2.0f));
        changed();
        return;
    }
    b.freq = jlimit (20.0f, 20000.0f, freqForX (e.position.x));
    if (b.hasGain()) b.gainDb = jlimit (-24.0f, 24.0f, std::round (dbForY (e.position.y) * 10.0f) / 10.0f);
    changed();
}

void EqEditor::mouseDoubleClick (const MouseEvent& e)
{
    if (eq.style != 0 || ! graph.contains (e.getPosition()) || bandAt (e.position) >= 0) return;
    for (auto& b : eq.bands)
        if (! b.on)
        {
            b.on = true;
            b.type = 1;
            b.freq = freqForX (e.position.x);
            b.gainDb = jlimit (-24.0f, 24.0f, dbForY (e.position.y));
            b.q = 1.0f;
            eq.enabled = true;
            selBand = (int) (&b - &eq.bands[0]);
            changed();
            return;
        }
}

void EqEditor::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    const int i = bandAt (e.position) >= 0 ? bandAt (e.position) : selBand;
    if (i < 0) return;
    auto& b = eq.bands[(size_t) i];
    if (b.type != 1) return;
    Component::unfocusAllComponents();
    selBand = i;
    b.q = jlimit (0.1f, 18.0f, b.q * (w.deltaY > 0 ? 1.12f : 1.0f / 1.12f));
    changed();
}

void EqEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto top = r.removeFromTop (34);
    enabled.setBounds (top.removeFromLeft (120));
    bSwitch.setBounds (top.removeFromLeft (170).reduced (2));
    if (eq.style == 0) bPreset.setBounds (top.removeFromLeft (110).reduced (2));
    top.removeFromLeft (16);
    lPos.setBounds (top.removeFromLeft (70));
    position.setBounds (top.removeFromLeft (190).reduced (0, 3));
    r.removeFromTop (8);
    graph = r.removeFromTop (eq.style == 0 ? 230 : 200);
    r.removeFromTop (6);
    if (eq.style == 0)
    {
        help.setBounds (r.removeFromTop (20));
        auto h = r.removeFromTop (20);
        const int w[] = { 70, 150, 120, 120, 90, 140 };
        Label* hs[] = { &hOn, &hType, &hFreq, &hGain, &hQ, &hSlope };
        for (int k = 0; k < 6; ++k) hs[k]->setBounds (h.removeFromLeft (w[k]));
        for (auto& row : rows)
        {
            auto rr = r.removeFromTop (34).reduced (0, 2);
            row.on.setBounds (rr.removeFromLeft (w[0]));
            row.type.setBounds (rr.removeFromLeft (w[1]).reduced (2, 0));
            row.freq.setBounds (rr.removeFromLeft (w[2]).reduced (4, 0));
            row.gain.setBounds (rr.removeFromLeft (w[3]).reduced (4, 0));
            row.q.setBounds (rr.removeFromLeft (w[4]).reduced (4, 0));
            row.slope.setBounds (rr.removeFromLeft (w[5]).reduced (2, 0));
        }
    }
    else
    {
        auto kr = r.removeFromTop (190);
        const int kw = kr.getWidth() / 3;
        Slider* ks[] = { &low, &mid, &high };
        Label* ls[] = { &lLow, &lMid, &lHigh };
        TextEditor* es[] = { &lowEd, &midEd, &highEd };
        for (int k = 0; k < 3; ++k)
        {
            auto c = kr.removeFromLeft (kw).reduced (20, 0);
            ls[k]->setBounds (c.removeFromTop (24));
            es[k]->setBounds (c.removeFromBottom (28).withSizeKeepingCentre (90, 28));
            ks[k]->setBounds (c);
        }
        auto fr = r.removeFromTop (34);
        lMidFreq.setBounds (fr.removeFromLeft (180));
        midFreqEd.setBounds (fr.removeFromRight (90).reduced (0, 2));
        midFreqSl.setBounds (fr.reduced (8, 0));
    }
}
