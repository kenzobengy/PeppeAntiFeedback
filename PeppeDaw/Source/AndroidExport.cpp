#include "AndroidExport.h"
#include "TrackLook.h"

using namespace juce;

bool AndroidWorker::hasSound (const Project& p, const Track& t, int64 a, int64 b)
{
    if (t.fx || p.isOff (t)) return false;
    for (auto& c : t.clips) if (c.start < b && c.end() > a) return true;
    return false;
}

bool AndroidWorker::isAntiFeedback (const PluginSlot& s) { return s.activeName().removeCharacters (" ").containsIgnoreCase ("AntiFeedback"); }

static bool sends (const Track& t) { for (auto& s : t.sends) if (s.db > -60.0f) return true; return false; }

int64 AndroidWorker::estimate (const Project& p, const AndroidOptions& o)
{
    double files = 0;
    bool shared = false;
    for (size_t i = 0; i < p.tracks.size() && i < o.tracks.size(); ++i)
    {
        if (! o.tracks[i]) continue;
        auto& t = p.tracks[i];
        bool plug = t.midi || t.stereo;
        for (auto& s : t.plugins) if (s.activeId().isNotEmpty() && ! s.bypass && ! (o.noAntiFeedback && isAntiFeedback (s))) plug = true;
        files += plug ? 2.0 : 1.0;
        for (auto& s : t.sends) if (s.db > -60.0f) { if (o.wet[i]) files += 2.0; else if (! shared) { files += 2.0; shared = true; } }
    }
    return (int64) (files * (double) (o.end - o.start) * 3.0 * 0.5);
}

bool AndroidWorker::run (std::function<void (double, String)> progress, std::function<bool()> stop)
{
    struct Out { File file; std::unique_ptr<AudioFormatWriter> w; float diff = 0, peak = 0; };
    const auto tmp = File::createTempFile ("android");
    tmp.createDirectory();
    struct Clean { File f; ~Clean() { f.deleteRecursively(); } } clean { tmp };
    FlacAudioFormat flac;
    auto open = [&] (Out& o, const String& name) {
        o.file = tmp.getChildFile (name);
        auto os = o.file.createOutputStream();
        if (os == nullptr) return false;
        auto* raw = os.release();
        o.w.reset (flac.createWriterFor (raw, project.sampleRate, 2, 24, {}, 5));
        if (o.w == nullptr) { delete raw; return false; }
        return true;
    };
    const size_t N = project.tracks.size();
    AudioEngine::Tap tap;
    tap.want.assign (N, false); tap.noEq.assign (N, false); tap.noSlot.assign (N, {});
    tap.out.resize (N);
    for (auto& b : tap.out) b.setSize (2, 4096);
    Array<var> jt, jf;
    std::vector<Out> outs (N);
    std::vector<DynamicObject*> info (N, nullptr);
    bool good = true;
    String err;

    for (size_t i = 0; i < N; ++i)
    {
        auto& t = project.tracks[i];
        int last = -1;
        StringArray printed;
        for (int s = 0; s < (int) t.plugins.size(); ++s)
        {
            auto& ps = t.plugins[(size_t) s];
            const bool skip = opt.noAntiFeedback && isAntiFeedback (ps);
            tap.noSlot[i][(size_t) s] = skip;
            if (ps.activeId().isNotEmpty() && ! ps.bypass && ! ps.disabled && ! skip && engine.getPlugin ((int) i, s) != nullptr) { last = s; printed.add (ps.activeName()); }
        }
        if (t.fx || ! opt.tracks[i]) continue;
        tap.want[i] = true;
        // l'EQ semplice che sta dopo l'ultimo plugin non si stampa: nell'app resta regolabile, identico
        const bool liveEq = t.eq.enabled && t.eq.style == 1 && t.eq.position > last;
        tap.noEq[i] = liveEq;
        if (t.eq.enabled && ! liveEq) printed.add ("EQ");
        const auto name = "t" + String ((int) i) + ".flac";
        if (! open (outs[i], name)) { good = false; err = TR ("Impossibile scrivere ") + name; break; }
        auto* o = new DynamicObject();
        info[i] = o;
        o->setProperty ("id", (int) i);
        o->setProperty ("nome", t.name);
        if (i < opt.colours.size()) o->setProperty ("colore", opt.colours[i]);
        o->setProperty ("tipo", look::iconFor (t));
        o->setProperty ("file", name);
        o->setProperty ("volume", t.volumeDb);
        o->setProperty ("pan", t.pan);
        o->setProperty ("mute", t.mute);
        o->setProperty ("solo", t.solo);
        o->setProperty ("stampati", printed.joinIntoString (", "));
        if (liveEq)
        {
            auto* e = new DynamicObject();
            e->setProperty ("bassi", t.eq.lowDb); e->setProperty ("medi", t.eq.midDb); e->setProperty ("alti", t.eq.highDb); e->setProperty ("freq", t.eq.midFreq);
            o->setProperty ("eq", var (e));
        }
        o->setProperty ("mandate", Array<var>());
        jt.add (var (o));
    }

    // passaggi: prima le tracce, poi un giro per ogni traccia che manda agli effetti
    std::vector<int> wetFrom;
    bool shared = false;
    for (size_t i = 0; i < N; ++i)
        if (opt.tracks[i] && ! project.tracks[i].fx && sends (project.tracks[i])) { if (opt.wet[i]) wetFrom.push_back ((int) i); else shared = true; }
    const double passes = 1.0 + (double) wetFrom.size() + (shared ? 1.0 : 0.0), len = (double) jmax ((int64) 1, opt.end - opt.start);
    double at = 0;
    auto put = [&] (Out& o, const AudioBuffer<float>& b, int n) {
        AudioBuffer<float> v (2, n);
        for (int c = 0; c < 2; ++c) v.copyFrom (c, 0, b.getReadPointer (c), n, 1.0f / headroom);
        const float *l = b.getReadPointer (0), *r = b.getReadPointer (1);
        for (int k = 0; k < n; ++k) { o.diff = jmax (o.diff, std::abs (l[k] - r[k])); o.peak = jmax (o.peak, std::abs (l[k]), std::abs (r[k])); }
        return o.w->writeFromAudioSampleBuffer (v, 0, n);
    };
    auto pass = [&] (std::function<bool (int)> each) {
        for (int64 pos = opt.start; pos < opt.end && good; pos += 4096)
        {
            if (stop()) { good = false; err = TR ("Esportazione annullata."); return; }
            const int n = (int) jmin ((int64) 4096, opt.end - pos);
            engine.renderTap (pos, n, tap);
            if (! each (n)) { good = false; err = TR ("Il disco \xc3\xa8 pieno o non si riesce a scrivere: esportazione non completata."); }
            progress ((at + (double) (pos - opt.start) / len) / passes * 0.93, {});
        }
        at += 1.0;
    };

    engine.beginExport();
    if (good)
    {
        progress (-1, TR ("Tracce con i loro plugin..."));
        engine.resetPlugins();
        pass ([&] (int n) { for (size_t i = 0; i < N; ++i) if (outs[i].w != nullptr && ! put (outs[i], tap.out[i], n)) return false; return true; });
    }
    tap.noEq.assign (N, false);                                // all'effetto il suono arriva con il suo EQ, come qui
    for (int src : wetFrom)
    {
        if (! good) break;
        auto& t = project.tracks[(size_t) src];
        progress (-1, TR ("Effetto condiviso: ") + t.name);
        std::map<int, Out> w;                                  // per traccia effetto
        for (size_t f = 0; f < N; ++f)
        {
            auto& fx = project.tracks[f];
            if (! fx.fx || project.isOff (fx)) continue;
            auto* sd = t.findSend (fx.fxId);
            if (sd == nullptr || sd->db <= -60.0f) continue;
            const auto name = "e" + String (src) + "_" + String (fx.fxId) + ".flac";
            if (! open (w[(int) f], name)) { good = false; err = TR ("Impossibile scrivere ") + name; break; }
            auto* o = new DynamicObject();
            o->setProperty ("fx", fx.fxId); o->setProperty ("db", sd->db); o->setProperty ("pre", sd->pre); o->setProperty ("file", name);
            info[(size_t) src]->getProperty ("mandate").getArray()->add (var (o));
        }
        tap.from = src;
        engine.resetPlugins();
        pass ([&] (int n) { for (auto& [f, o] : w) if (! put (o, tap.out[(size_t) f], n)) return false; return true; });
    }
    if (shared && good)
    {
        // le altre in un file solo: gia mescolate con le mandate e i volumi di adesso
        progress (-1, TR ("Effetto condiviso: ") + TR ("le altre tracce"));
        std::map<int, Out> w;
        for (size_t f = 0; f < N; ++f)
        {
            auto& fx = project.tracks[f];
            if (! fx.fx || project.isOff (fx)) continue;
            bool any = false;
            for (size_t i = 0; i < N; ++i) if (opt.tracks[i] && ! opt.wet[i] && ! project.tracks[i].fx) if (auto* sd = project.tracks[i].findSend (fx.fxId)) any = any || sd->db > -60.0f;
            if (any && ! open (w[(int) f], "c_" + String (fx.fxId) + ".flac")) good = false;
        }
        tap.from = -2;
        tap.want.assign (N, false);
        for (size_t i = 0; i < N; ++i) tap.want[i] = opt.tracks[i] && ! opt.wet[i];
        engine.resetPlugins();
        pass ([&] (int n) { for (auto& [f, o] : w) if (! put (o, tap.out[(size_t) f], n)) return false; return true; });
        for (auto& [f, o] : w) outs.push_back (std::move (o));
    }
    engine.endExport();
    engine.resetPlugins();
    for (size_t i = 0; i < N; ++i) if (info[i] != nullptr) info[i]->setProperty ("mono", outs[i].diff < 2.0e-5f * jmax (0.05f, outs[i].peak));
    for (auto& o : outs) o.w.reset();                          // chiude i FLAC
    if (! good) { result = err; return false; }

    for (size_t f = 0; f < N; ++f)
    {
        auto& fx = project.tracks[f];
        if (! fx.fx || project.isOff (fx)) continue;
        StringArray names;
        for (auto& ps : fx.plugins) if (ps.activeId().isNotEmpty() && ! ps.bypass) names.add (ps.activeName());
        auto* o = new DynamicObject();
        o->setProperty ("id", fx.fxId); o->setProperty ("nome", fx.name); o->setProperty ("plugin", names.joinIntoString (", "));
        o->setProperty ("volume", fx.volumeDb); o->setProperty ("pan", fx.pan); o->setProperty ("mute", fx.mute);
        if (tmp.getChildFile ("c_" + String (fx.fxId) + ".flac").existsAsFile()) o->setProperty ("comune", "c_" + String (fx.fxId) + ".flac");
        jf.add (var (o));
    }
    auto* j = new DynamicObject();
    j->setProperty ("palco", 1);
    j->setProperty ("id", Uuid().toString());
    j->setProperty ("titolo", opt.title);
    j->setProperty ("progetto", project.name);
    j->setProperty ("creato", Time::getCurrentTime().toISO8601 (true));
    j->setProperty ("frequenza", project.sampleRate);
    j->setProperty ("inizio", (int64) opt.start);
    j->setProperty ("durata", (int64) (opt.end - opt.start));
    j->setProperty ("guadagno", headroom);
    j->setProperty ("bpm", project.bpm);
    j->setProperty ("battuta", String (project.sigNum) + "/" + String (project.sigDen));
    j->setProperty ("master", project.masterDb);
    Array<var> mk;
    for (auto& m : project.markers)
        if (m.pos >= opt.start && m.pos < opt.end) { auto* o = new DynamicObject(); o->setProperty ("nome", m.name); o->setProperty ("pos", (int64) (m.pos - opt.start)); mk.add (var (o)); }
    j->setProperty ("marker", mk);
    j->setProperty ("tracce", jt);
    j->setProperty ("effetti", jf);

    // uno o piu ZIP, ognuno sotto 1,9 GB; il suono e gia compresso
    auto files = tmp.findChildFiles (File::findFiles, false, "*.flac");
    files.sort();
    std::vector<Array<File>> parts (1);
    int64 sum = 0;
    for (auto& f : files) { if (sum > 0 && sum + f.getSize() > maxPart) { parts.push_back ({}); sum = 0; } parts.back().add (f); sum += f.getSize(); }
    j->setProperty ("parti", (int) parts.size());
    const auto text = JSON::toString (var (j));
    progress (0.94, TR ("Preparo il file..."));
    for (size_t k = 0; k < parts.size(); ++k)
    {
        ZipFile::Builder z;
        z.addEntry (new MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 6, "brano.json", Time::getCurrentTime());
        for (auto& f : parts[k]) z.addFile (f, 0, f.getFileName());
        const auto to = parts.size() == 1 ? opt.file : opt.file.getSiblingFile (opt.file.getFileNameWithoutExtension() + " (" + String (k + 1) + TR (" di ") + String (parts.size()) + ").zip");
        TemporaryFile safe (to);
        {
            FileOutputStream os (safe.getFile());
            if (! os.openedOk() || ! z.writeToStream (os, nullptr) || os.getStatus().failed()) { result = TR ("Il disco \xc3\xa8 pieno o non si riesce a scrivere: esportazione non completata."); return false; }
        }
        if (! safe.overwriteTargetFileWithTemporary()) { result = TR ("Impossibile scrivere ") + to.getFileName(); return false; }
        made.add (to);
    }
    progress (1.0, {});
    int64 total = 0;
    for (auto& f : made) total += f.getSize();
    result = TR ("Fatto: ") + made[0].getFileName() + " (" + File::descriptionOfSizeInBytes (total) + ")"
           + (made.size() > 1 ? TR ("\n\nIl brano \xc3\xa8 diviso in pi\xc3\xb9 file: nell'app aprili tutti.") : String())
           + TR ("\n\nMandalo al telefono o al tablet (per esempio con Telegram, nei Messaggi salvati), scaricalo l\xc3\xac e aprilo con PalcoDaw Mix.");
    return true;
}

//==============================================================================
AndroidPanel::AndroidPanel (AudioEngine& e, Project& p, int64 s, int64 en) : engine (e), project (p), selS (s), selE (en)
{
    auto label = [this] (Label& l, const String& t, float size) { l.setText (t, dontSendNotification); l.setFont (FontOptions (size)); addAndMakeVisible (l); };
    label (lRange, TR ("Intervallo"), 16); label (lFrom, TR ("Dal marker"), 16); label (lTo, TR ("al marker"), 16);
    label (lTracks, TR ("Tracce da portare"), 16); label (lWet, TR ("Effetto regolabile a parte"), 14); label (size, {}, 16); label (note, {}, 13);
    size.setFont (FontOptions (16.0f, Font::bold));
    lWet.setJustificationType (Justification::centredRight);
    lWet.setColour (Label::textColourId, col::dim); note.setColour (Label::textColourId, col::dim);
    note.setText (TR ("I plugin restano sul computer: ogni traccia parte con il suo suono gi\xc3\xa0 dentro. Nell'app regoli volumi, pan, EQ, dinamica, riverbero, eco e mandate. Il progetto qui non cambia."), dontSendNotification);
    note.setJustificationType (Justification::topLeft);
    rangeBox.addItem (TR ("Tutto il progetto"), 1);
    if (selE > selS) rangeBox.addItem (TR ("Selezione sulla timeline"), 2);
    if (project.markers.size() >= 1) rangeBox.addItem (TR ("Tra due marker"), 3);
    fromBox.addItem (TR ("Inizio"), 1);
    for (int i = 0; i < (int) project.markers.size(); ++i) { fromBox.addItem (project.markers[(size_t) i].name, i + 2); toBox.addItem (project.markers[(size_t) i].name, i + 2); }
    toBox.addItem (TR ("Fine"), 1000);
    fromBox.setSelectedId (project.markers.size() > 1 ? 2 : 1, dontSendNotification);
    toBox.setSelectedId (project.markers.size() > 1 ? 3 : 1000, dontSendNotification);
    rangeBox.setSelectedId (selE > selS ? 2 : project.markers.empty() ? 1 : 3, dontSendNotification);
    for (auto* c : { &rangeBox, &fromBox, &toBox }) { c->onChange = [this] { sync(); }; addAndMakeVisible (*c); }
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        auto& t = project.tracks[(size_t) i];
        if (! AndroidWorker::hasSound (project, t, 0, std::numeric_limits<int64>::max())) continue;
        index.push_back (i);
        auto* a = tr.add (new ToggleButton (t.name + (t.mute ? TR (" (in Mute)") : String())));
        a->setToggleState (! t.mute, dontSendNotification);
        a->onClick = [this] { sync(); };
        holder.addAndMakeVisible (a);
        auto* w = wet.add (new ToggleButton());
        const bool has = sends (t);
        w->setToggleState (has, dontSendNotification);
        w->setVisible (has);
        w->setTooltip (TR ("Acceso: nell'app regoli quanto effetto ha questa traccia. Spento: il file pesa meno e l'effetto resta com'\xc3\xa8, insieme a quello delle altre."));
        w->onClick = [this] { sync(); };
        holder.addChildComponent (w);
        w->setVisible (has);
    }
    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    addAndMakeVisible (view);
    bool anti = false;
    for (auto& t : project.tracks) for (auto& s : t.plugins) anti = anti || AndroidWorker::isAntiFeedback (s);
    tAnti.setToggleState (true, dontSendNotification);
    if (anti) addAndMakeVisible (tAnti);
    bExport.onClick = [this] { doExport(); };
    bClose.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };
    addAndMakeVisible (bExport); addAndMakeVisible (bClose);
    setSize (640, 600);
    sync();
}

void AndroidPanel::read (AndroidOptions& o)
{
    const int r = rangeBox.getSelectedId();
    o.start = 0; o.end = project.endSample();
    if (r == 2) { o.start = selS; o.end = selE; }
    if (r == 3)
    {
        const int a = fromBox.getSelectedId(), b = toBox.getSelectedId();
        const int64 from = a <= 1 ? 0 : project.markers[(size_t) (a - 2)].pos, to = b == 1000 || b < 2 ? project.endSample() : project.markers[(size_t) (b - 2)].pos;
        o.start = jmin (from, to); o.end = jmax (from, to);
        if (a > 1) o.title = project.markers[(size_t) (a - 2)].name;
    }
    if (o.title.isEmpty() || o.title.startsWithIgnoreCase ("Marker")) o.title = project.name + (o.title.isEmpty() ? String() : " - " + o.title);
    o.tracks.assign (project.tracks.size(), false); o.wet.assign (project.tracks.size(), false);
    for (int k = 0; k < tr.size(); ++k)
    {
        const auto i = (size_t) index[(size_t) k];
        o.tracks[i] = tr[k]->getToggleState() && AndroidWorker::hasSound (project, project.tracks[i], o.start, o.end);
        o.wet[i] = wet[k]->getToggleState();
    }
    o.noAntiFeedback = tAnti.isVisible() && tAnti.getToggleState();
}

void AndroidPanel::sync()
{
    AndroidOptions o;
    read (o);
    const bool mk = rangeBox.getSelectedId() == 3;
    fromBox.setEnabled (mk); toBox.setEnabled (mk);
    bool any = false;
    for (int k = 0; k < tr.size(); ++k) { wet[k]->setEnabled (tr[k]->getToggleState()); any = any || o.tracks[(size_t) index[(size_t) k]]; }
    const int sec = (int) ((double) (o.end - o.start) / project.sampleRate);
    size.setText (any ? TR ("Durata ") + String (sec / 60) + ":" + String (sec % 60).paddedLeft ('0', 2) + TR (",  circa ") + File::descriptionOfSizeInBytes (AndroidWorker::estimate (project, o))
                      : String (TR ("Scegli almeno una traccia con del suono in questo intervallo")), dontSendNotification);
    bExport.setEnabled (any && o.end > o.start);
}

void AndroidPanel::doExport()
{
    AndroidOptions o;
    read (o);
    File where (engine.settings().getValue ("android_cartella"));
    if (! where.isDirectory()) { where = dawDocumentsFolder().getChildFile (TR ("Esportazioni")); where.createDirectory(); }
    auto first = where.getChildFile (File::createLegalFileName (o.title) + " - Android.zip");
    chooser = std::make_unique<FileChooser> (TR ("Dove salvare il file"), first, "*.zip");
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting, [this, o] (const FileChooser& fc) mutable {
        auto f = fc.getResult();
        if (f == File()) return;
        o.file = f.hasFileExtension ("zip") ? f : f.getSiblingFile (f.getFileName() + ".zip");
        engine.settings().setValue ("android_cartella", o.file.getParentDirectory().getFullPathName());
        engine.stop();
        {   // i colori per l'app: quelli sul fondo scuro
            const int was = col::theme;
            col::setTheme (0);
            for (auto& t : project.tracks) o.colours.push_back ("#" + look::trackColour (t).toDisplayString (false).toLowerCase());
            col::setTheme (was);
        }
        struct Job : public ThreadWithProgressWindow
        {
            Job (AudioEngine& e, Project& p, const AndroidOptions& op) : ThreadWithProgressWindow (TR ("Esporta per Android..."), true, true, 10000, TR ("Annulla")), w (e, p, op) {}
            void run() override { ok = w.run ([this] (double p, String s) { if (p >= 0) setProgress (p); if (s.isNotEmpty()) setStatusMessage (s); }, [this] { return threadShouldExit(); }); }
            void threadComplete (bool cancelled) override
            {
                const auto made = w.made.isEmpty() ? File() : w.made[0];
                const bool good = ok && ! cancelled;
                auto* aw = new AlertWindow (TR ("Esporta per Android"), good ? w.result : cancelled ? String (TR ("Esportazione annullata.")) : w.result, good ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon);
                if (good) aw->addButton (TR ("Mostra il file"), 1, KeyPress (KeyPress::returnKey));
                aw->addButton (good ? TR ("Chiudi") : "OK", 0, KeyPress (KeyPress::escapeKey));
                aw->enterModalState (true, ModalCallbackFunction::create ([made] (int r) { if (r == 1) made.revealToUser(); }), true);
                MessageManager::callAsync ([this] { delete this; });
            }
            AndroidWorker w; bool ok = false;
        };
        (new Job (engine, project, o))->launchThread();
    });
}

void AndroidPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto a = r.removeFromTop (36); lRange.setBounds (a.removeFromLeft (120)); rangeBox.setBounds (a.reduced (0, 3));
    r.removeFromTop (4);
    a = r.removeFromTop (36); lFrom.setBounds (a.removeFromLeft (120));
    fromBox.setBounds (a.removeFromLeft ((a.getWidth() - 90) / 2).reduced (0, 3)); lTo.setBounds (a.removeFromLeft (90)); toBox.setBounds (a.reduced (0, 3));
    r.removeFromTop (8);
    a = r.removeFromTop (26); lTracks.setBounds (a.removeFromLeft (220)); lWet.setBounds (a.withTrimmedRight (12));
    auto b = r.removeFromBottom (48);
    bExport.setBounds (b.removeFromRight (170).reduced (4)); bClose.setBounds (b.removeFromRight (130).reduced (4)); size.setBounds (b);
    note.setBounds (r.removeFromBottom (52));
    if (tAnti.isVisible()) tAnti.setBounds (r.removeFromBottom (34));
    view.setBounds (r.reduced (0, 4));
    holder.setSize (jmax (100, view.getWidth() - 12), tr.size() * 34);
    for (int k = 0; k < tr.size(); ++k) { auto row = Rectangle<int> (0, k * 34, holder.getWidth(), 34); wet[k]->setBounds (row.removeFromRight (40)); tr[k]->setBounds (row); }
}
