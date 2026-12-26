#include "Lang.h"
#include <thread>
#include "CleanPanel.h"
#include "ProjectView.h"
#include "ProjectPack.h"

using namespace juce;

CleanPanel::CleanPanel (ProjectView& v, AudioEngine& e, Project& p, int t)
    : project (p), view (&v), engine (e), track (t), trackName (p.tracks[(size_t) t].name), cleaner (std::make_shared<TrackCleaner> (p.sampleRate, p.folder))
{
    auto& tk = p.tracks[(size_t) t];
    cleaner->target.name = tk.name;
    cleaner->target.clips = tk.clips;
    cleaner->target.track = t;
    if (! tk.clips.empty())
        if (std::unique_ptr<AudioFormatReader> r { engine.formats.createReaderFor (p.clipFile (tk.clips.front())) })
            cleaner->channels = r->numChannels > 1 ? 2 : 1;
    const auto b = cleaner->begin(), en = cleaner->end();
    for (int i = 0; i < (int) p.tracks.size(); ++i)
    {
        auto& o = p.tracks[(size_t) i];
        if (i == t || o.midi || o.fx) continue;
        TrackCleaner::Source s;
        s.name = o.name;
        s.track = i;
        bool same = false;
        for (auto& c : o.clips)
            if (! c.midi && c.end() > b && c.start < en)
            {
                s.clips.push_back (c);
                for (auto& k : tk.clips) same = same || k.file == c.file;
            }
        if (s.clips.empty()) continue;
        s.use = ! same && ! o.name.endsWith (TR (" pulita"));          // una copia di questa traccia non va tolta
        cleaner->refs.push_back (s);
    }

    intro.setText (TR ("Toglie da questa traccia quello che \xc3\xa8 rientrato dalle altre. La registrazione originale non si tocca: torni indietro quando vuoi col pulsante dell'aspirapolvere."), dontSendNotification);
    intro.setFont (FontOptions (16.0f));
    intro.setMinimumHorizontalScale (1.0f);
    lHow.setText (TR ("Quanto pulire"), dontSendNotification);
    lHow.setFont (FontOptions (18.0f, Font::bold));
    lHow.setJustificationType (Justification::centred);
    lLess.setText (TR ("poco"), dontSendNotification);
    lMore.setText (TR ("tanto"), dontSendNotification);
    lLess.setJustificationType (Justification::centredRight);
    status.setFont (FontOptions (15.0f));
    status.setColour (Label::textColourId, col::accent);
    knob.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    knob.setTextBoxStyle (Slider::TextBoxBelow, false, 70, 22);
    knob.setRange (0.0, 100.0, 1.0);
    knob.setValue (50.0, dontSendNotification);
    knob.setDoubleClickReturnValue (true, 50.0);
    knob.onValueChange = [this] { startTimer (120); };
    knob.setTooltip (TR ("Pi\xc3\xb9 alto = le altre tracce spariscono di pi\xc3\xb9, ma il suono pu\xc3\xb2 perdere un po' di naturalezza. Doppio clic: 50."));
    for (auto& s : cleaner->refs)
    {
        auto* r = rows.add (new Row());
        r->use.setButtonText (s.name);
        r->use.setToggleState (s.use, dontSendNotification);
        r->use.setTooltip (TR ("Acceso: questa traccia viene tolta dal risultato"));
        r->dirty.setButtonText (TR ("ci si sente anche ") + "\"" + trackName + "\"" + TR (": la pulisco prima"));
        r->dirty.setTooltip (TR ("Acceso: il programma pulisce prima una copia nascosta di questa traccia, cos\xc3\xac non porta via il suono buono"));
        r->use.onClick = r->dirty.onClick = [this] { ticksChanged(); };
        r->addAndMakeVisible (r->use);
        r->addChildComponent (r->dirty);
        holder.addAndMakeVisible (r);
    }
    port.setViewedComponent (&holder, false);
    port.setScrollBarsShown (true, false);
    bListen.setButtonText (TR ("Ascolta 15 secondi"));
    bListen.setTooltip (TR ("Prova un pezzo da dove sta la linea del tempo, a ripetizione"));
    bListen.onClick = [this] { if (listening) stopListening(); else listen(); };
    for (auto* b2 : { &bBefore, &bAfter }) { b2->setClickingTogglesState (true); b2->setRadioGroupId (77); b2->onClick = [this] { engine.auditionAfter = bAfter.getToggleState(); }; }
    bAfter.setToggleState (true, dontSendNotification);
    bBefore.setConnectedEdges (Button::ConnectedOnRight);
    bAfter.setConnectedEdges (Button::ConnectedOnLeft);
    bCreate.onClick = [this] { create (true); };
    bCreate.setTooltip (TR ("Mette il risultato in una traccia a parte, sotto l'originale, che diventa muta"));
    bApply.setButtonText (tk.hasClean() ? TR ("Aggiorna") : TR ("Pulisci la traccia"));
    bApply.setTooltip (TR ("La pulizia entra in questa traccia: volume, EQ e plugin restano gli stessi"));
    bApply.onClick = [this] { create (false); };
    bAgain.setTooltip (TR ("Riascolta le tracce da zero e rimette le spunte proposte dal programma"));
    bAgain.onClick = [this] { scan(); };
    // solo un pezzo: l'intervallo scelto sulla timeline, o le clip selezionate se non sono tutte
    if (v.selStart >= 0 && v.selEnd > v.selStart) { selA = v.selStart; selB = v.selEnd; }
    else
    {
        int64 lo = std::numeric_limits<int64>::max(), hi = 0; int count = 0;
        for (auto& k : v.selClips) if (k.first == t && k.second < (int) tk.clips.size()) { lo = jmin (lo, tk.clips[(size_t) k.second].start); hi = jmax (hi, tk.clips[(size_t) k.second].end()); ++count; }
        if (count > 0 && count < (int) tk.clips.size()) { selA = lo; selB = hi; }
    }
    selA = jmax (selA, b); selB = jmin (selB, en);
    only.setButtonText (TR ("Solo la parte selezionata"));
    only.setTooltip (TR ("Pulisce solo l'intervallo scelto sulla timeline: molto pi\xc3\xb9 veloce su una registrazione lunga"));
    only.setEnabled (selB > selA + (int64) p.sampleRate);
    if (! only.isEnabled()) only.setTooltip (TR ("Prima seleziona un pezzo sulla timeline: trascina sul righello, oppure dividi la clip e scegline una"));
    only.setToggleState (only.isEnabled(), dontSendNotification);
    bClose.onClick = [this] { if (auto* d = findParentComponentOfClass<DialogWindow>()) d->exitModalState (0); };
    for (auto* c : { (Component*) &intro, (Component*) &port, (Component*) &lHow, (Component*) &lLess, (Component*) &lMore, (Component*) &knob, (Component*) &status,
                     (Component*) &bListen, (Component*) &bBefore, (Component*) &bAfter, (Component*) &bCreate, (Component*) &bClose, (Component*) &bApply, (Component*) &bAgain, (Component*) &only })
        addAndMakeVisible (c);
    setSize (640, 440 + 34 * jlimit (1, 6, rows.size()));

    if (rows.isEmpty()) { status.setText (TR ("Non ci sono altre tracce registrate insieme a questa: non c'\xc3\xa8 niente da togliere."), dontSendNotification); bListen.setEnabled (false); bCreate.setEnabled (false); bApply.setEnabled (false); bAgain.setEnabled (false); return; }
    if (restore()) status.setText (TR ("Come l'avevi lasciato. Cambia quello che vuoi, o rifai l'ascolto."), dontSendNotification);
    else scan();
}

void CleanPanel::scan()
{
    if (busy) return;
    stopListening();
    piece.reset();
    setBusy (TR ("Ascolto le tracce per capire chi contiene cosa..."));
    auto work = std::make_shared<TrackCleaner> (*cleaner);
    run ([this, work] { work->guess ([this] { return stopWork.load(); }); },
         [this, work] {
             for (size_t i = 0; i < cleaner->refs.size(); ++i) { cleaner->refs[i].dirty = work->refs[i].dirty; cleaner->refs[i].loud = work->refs[i].loud; }
             for (int i = 0; i < rows.size(); ++i) { rows[i]->dirty.setVisible (true); rows[i]->dirty.setToggleState (cleaner->refs[(size_t) i].dirty, dontSendNotification); }
             takeTicks();
             setBusy ({});
             known = true;
             remember();
             status.setText (TR ("Pronto. Se una spunta non ti torna, cambiala."), dontSendNotification);
         });
}

CleanPanel::~CleanPanel()
{
    stopTimer();
    stopWork = true;
    if (worker.joinable()) worker.join();
    engine.setAudition (nullptr);
    remember();
}

void CleanPanel::run (std::function<void()> work, std::function<void()> done)
{
    if (worker.joinable()) worker.join();
    stopWork = false;
    worker = std::thread ([work, done, sp = SafePointer<CleanPanel> (this)] {
        work();
        MessageManager::callAsync ([sp, done] { if (sp != nullptr && ! sp->stopWork) done(); });
    });
}

void CleanPanel::setBusy (const String& t)
{
    busy = t.isNotEmpty();
    status.setText (t, dontSendNotification);
    bCreate.setEnabled (! busy);
    bApply.setEnabled (! busy);
    bAgain.setEnabled (! busy);
    bListen.setEnabled (! busy);
    for (auto* r : rows) r->setEnabled (! busy);
}

void CleanPanel::takeTicks()
{
    for (int i = 0; i < rows.size(); ++i)
    {
        auto& s = cleaner->refs[(size_t) i];
        s.use = rows[i]->use.getToggleState();
        s.dirty = rows[i]->dirty.getToggleState();
        rows[i]->dirty.setEnabled (s.use);
    }
}

void CleanPanel::ticksChanged()
{
    takeTicks();
    piece.reset();
    if (listening) { stopListening(); listen(); }
}

void CleanPanel::listen()
{
    if (busy) return;
    engine.stop();
    const int len = (int) ((view != nullptr ? view->projectRate() : 48000.0) * 15.0);
    const auto pos = engine.getPosition();
    const auto at = pos >= cleaner->begin() && pos < cleaner->end() - len / 4 ? pos : cleaner->begin();
    if (piece != nullptr && trialAt == at) { listening = true; bListen.setButtonText (TR ("Ferma")); hearNew(); return; }
    trialAt = at;
    setBusy (TR ("Preparo i 15 secondi..."));
    auto work = std::make_shared<TrackCleaner> (*cleaner);
    auto got = std::make_shared<std::shared_ptr<TrackCleaner::Piece>>();
    run ([this, work, got, at, len] { *got = work->analyse (at, len, [this] { return stopWork.load(); }); },
         [this, got] {
             setBusy ({});
             piece = *got;
             if (piece == nullptr) return;
             listening = true;
             bListen.setButtonText (TR ("Ferma"));
             hearNew();
             status.setText (TR ("Gira a ripetizione: passa da Prima a Dopo e muovi la manopola."), dontSendNotification);
         });
}

void CleanPanel::hearNew()
{
    if (piece == nullptr || ! listening) return;
    auto a = std::make_shared<AudioEngine::Audition>();
    TrackCleaner::original (*piece, a->before);
    TrackCleaner::render (*piece, (float) knob.getValue() / 100.0f, a->after);
    engine.auditionAfter = bAfter.getToggleState();
    engine.setAudition (a);
}

void CleanPanel::timerCallback() { stopTimer(); hearNew(); }

void CleanPanel::stopListening()
{
    listening = false;
    engine.setAudition (nullptr);
    bListen.setButtonText (TR ("Ascolta 15 secondi"));
    status.setText ({}, dontSendNotification);
}

// spunte, manopola e risultato dell'ascolto restano nel progetto
void CleanPanel::remember()
{
    if (! known || view == nullptr || track >= (int) project.tracks.size() || project.tracks[(size_t) track].name != trackName) return;
    takeTicks();
    auto* o = new DynamicObject();
    o->setProperty ("quanto", knob.getValue());
    Array<var> list;
    for (auto& s : cleaner->refs)
    {
        auto* r = new DynamicObject();
        r->setProperty ("nome", s.name);
        r->setProperty ("togli", s.use);
        r->setProperty ("sporca", s.dirty);
        r->setProperty ("forte", s.loud);
        list.add (var (r));
    }
    o->setProperty ("tracce", list);
    const auto text = JSON::toString (var (o), true);
    auto& t = project.tracks[(size_t) track];
    if (t.cleanSetup == text) return;
    t.cleanSetup = text;
    view->markDirty();
}

bool CleanPanel::restore()
{
    const auto v = JSON::parse (project.tracks[(size_t) track].cleanSetup);
    auto* list = v.getProperty ("tracce", {}).getArray();
    if (list == nullptr) return false;
    for (auto& s : cleaner->refs)
    {
        bool found = false;
        for (auto& r : *list)
            if (r["nome"].toString() == s.name) { s.use = (bool) r["togli"]; s.dirty = (bool) r["sporca"]; s.loud = (float) r["forte"]; found = true; break; }
        if (! found && s.use) return false;          // una traccia nuova: va ascoltata
    }
    for (int i = 0; i < rows.size(); ++i)
    {
        rows[i]->use.setToggleState (cleaner->refs[(size_t) i].use, dontSendNotification);
        rows[i]->dirty.setVisible (true);
        rows[i]->dirty.setToggleState (cleaner->refs[(size_t) i].dirty, dontSendNotification);
    }
    knob.setValue ((double) v.getProperty ("quanto", 50.0), dontSendNotification);
    takeTicks();
    known = true;
    return true;
}

void CleanPanel::create (bool newTrack)
{
    if (busy || view == nullptr) return;
    stopListening();
    remember();
    const float amount = (float) knob.getValue() / 100.0f;
    auto c = std::make_shared<TrackCleaner> (*cleaner);
    if (only.getToggleState()) { c->onlyFrom = selA; c->onlyTo = selB; }
    // nella stessa traccia le dissolvenze le fa gia il programma
    if (! newTrack) for (auto& k : c->target.clips) { k.fadeIn = k.fadeOut = 0; k.gainDb = 0.0f; }
    auto sp = view;
    const int tr = track;
    const auto name = trackName;
    struct Result { File file; String error; bool ok = false; };
    auto res = std::make_shared<Result>();
    const int bits = view->projectBits();
    res->file = view->audioFolder().getChildFile (File::createLegalFileName (name.replaceCharacter (' ', '_') + "_pulita.wav")).getNonexistentSibling();
    auto* job = new PackJob (TR ("Pulisco la traccia: per una registrazione lunga ci vuole qualche minuto..."),
        [c, res, amount, bits] (ProjectPack::Progress p) { res->ok = c->cleanAll (res->file, amount, bits, p, res->error); },
        [sp, c, res, tr, name, newTrack] (bool cancelled) {
            if (sp == nullptr) return;
            if (res->ok && ! newTrack) sp->applyClean (tr, name, res->file, c->begin(), c->end() - c->begin());
            else if (res->ok) sp->addCleanedTrack (tr, name, res->file, c->begin(), c->end() - c->begin());
            else if (! cancelled && res->error.isNotEmpty()) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Pulisci"), res->error);
        });
    job->launchThread();
    if (auto* d = findParentComponentOfClass<DialogWindow>()) d->exitModalState (0);
}

void CleanPanel::paint (Graphics& g)
{
    g.fillAll (col::panel);
    g.setColour (col::lane);
    g.fillRoundedRectangle (port.getBounds().toFloat().expanded (6.0f), 6.0f);
}

void CleanPanel::resized()
{
    auto r = getLocalBounds().reduced (18);
    intro.setBounds (r.removeFromTop (44));
    r.removeFromTop (12);
    port.setBounds (r.removeFromTop (34 * jlimit (1, 6, rows.size())).reduced (6, 0));
    holder.setSize (port.getMaximumVisibleWidth(), 34 * rows.size());
    for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * 34, holder.getWidth(), 34);
    r.removeFromTop (14);
    auto bottom = r.removeFromBottom (40);
    bClose.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (10);
    bApply.setBounds (bottom.removeFromRight (210));
    bCreate.setBounds (bottom.removeFromLeft (210));
    r.removeFromBottom (12);
    auto tr = r.removeFromBottom (40);
    bListen.setBounds (tr.removeFromLeft (220));
    tr.removeFromLeft (14);
    bBefore.setBounds (tr.removeFromLeft (110));
    bAfter.setBounds (tr.removeFromLeft (110));
    tr.removeFromLeft (14);
    bAgain.setBounds (tr);
    r.removeFromBottom (6);
    only.setBounds (r.removeFromBottom (28));
    r.removeFromBottom (6);
    status.setBounds (r.removeFromBottom (26));
    lHow.setBounds (r.removeFromTop (24));
    auto k = r.withSizeKeepingCentre (150, r.getHeight());
    knob.setBounds (k);
    lLess.setBounds (k.getX() - 90, k.getCentreY() + 10, 80, 24);
    lMore.setBounds (k.getRight() + 10, k.getCentreY() + 10, 80, 24);
}
