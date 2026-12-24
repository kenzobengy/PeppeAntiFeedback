#include "Lang.h"
#include <thread>
#include "CleanPanel.h"
#include "ProjectView.h"
#include "ProjectPack.h"

using namespace juce;

CleanPanel::CleanPanel (ProjectView& v, AudioEngine& e, Project& p, int t)
    : view (&v), engine (e), track (t), trackName (p.tracks[(size_t) t].name), cleaner (std::make_shared<TrackCleaner> (p.sampleRate, p.folder))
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

    intro.setText (TR ("Toglie da questa traccia quello che \xc3\xa8 rientrato dalle altre. La registrazione originale non si tocca: nasce una traccia nuova."), dontSendNotification);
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
    bCreate.onClick = [this] { create(); };
    bClose.onClick = [this] { if (auto* d = findParentComponentOfClass<DialogWindow>()) d->exitModalState (0); };
    for (auto* c : { (Component*) &intro, (Component*) &port, (Component*) &lHow, (Component*) &lLess, (Component*) &lMore, (Component*) &knob, (Component*) &status,
                     (Component*) &bListen, (Component*) &bBefore, (Component*) &bAfter, (Component*) &bCreate, (Component*) &bClose })
        addAndMakeVisible (c);
    setSize (640, 400 + 34 * jlimit (1, 6, rows.size()));

    if (rows.isEmpty()) { status.setText (TR ("Non ci sono altre tracce registrate insieme a questa: non c'\xc3\xa8 niente da togliere."), dontSendNotification); bListen.setEnabled (false); bCreate.setEnabled (false); return; }
    setBusy (TR ("Ascolto le tracce per capire chi contiene cosa..."));
    auto work = std::make_shared<TrackCleaner> (*cleaner);
    run ([this, work] { work->guess ([this] { return stopWork.load(); }); },
         [this, work] {
             for (size_t i = 0; i < cleaner->refs.size(); ++i) { cleaner->refs[i].dirty = work->refs[i].dirty; cleaner->refs[i].loud = work->refs[i].loud; }
             for (int i = 0; i < rows.size(); ++i) { rows[i]->dirty.setVisible (true); rows[i]->dirty.setToggleState (cleaner->refs[(size_t) i].dirty, dontSendNotification); }
             takeTicks();
             setBusy ({});
             status.setText (TR ("Pronto. Se una spunta non ti torna, cambiala."), dontSendNotification);
         });
}

CleanPanel::~CleanPanel()
{
    stopTimer();
    stopWork = true;
    if (worker.joinable()) worker.join();
    engine.setAudition (nullptr);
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

void CleanPanel::create()
{
    if (busy || view == nullptr) return;
    stopListening();
    takeTicks();
    const float amount = (float) knob.getValue() / 100.0f;
    auto c = std::make_shared<TrackCleaner> (*cleaner);
    auto sp = view;
    const int tr = track;
    const auto name = trackName;
    struct Result { File file; String error; bool ok = false; };
    auto res = std::make_shared<Result>();
    const int bits = view->projectBits();
    res->file = view->audioFolder().getChildFile (File::createLegalFileName (name.replaceCharacter (' ', '_') + "_pulita.wav")).getNonexistentSibling();
    auto* job = new PackJob (TR ("Pulisco la traccia: per una registrazione lunga ci vuole qualche minuto..."),
        [c, res, amount, bits] (ProjectPack::Progress p) { res->ok = c->cleanAll (res->file, amount, bits, p, res->error); },
        [sp, c, res, tr, name] (bool cancelled) {
            if (sp == nullptr) return;
            if (res->ok) sp->addCleanedTrack (tr, name, res->file, c->begin(), c->end() - c->begin());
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
    bCreate.setBounds (bottom.removeFromRight (220));
    r.removeFromBottom (12);
    auto tr = r.removeFromBottom (40);
    bListen.setBounds (tr.removeFromLeft (220));
    tr.removeFromLeft (14);
    bBefore.setBounds (tr.removeFromLeft (110));
    bAfter.setBounds (tr.removeFromLeft (110));
    r.removeFromBottom (8);
    status.setBounds (r.removeFromBottom (26));
    lHow.setBounds (r.removeFromTop (24));
    auto k = r.withSizeKeepingCentre (150, r.getHeight());
    knob.setBounds (k);
    lLess.setBounds (k.getX() - 90, k.getCentreY() + 10, 80, 24);
    lMore.setBounds (k.getRight() + 10, k.getCentreY() + 10, 80, 24);
}
