#include "AndroidExport.h"
#include "TrackLook.h"
#include "OurPlugins.h"
#include "OurMidi.h"

using namespace juce;

bool AndroidWorker::hasSound (const Project& p, const Track& t, int64 a, int64 b)
{
    if (t.fx || p.isOff (t)) return false;
    for (auto& c : t.clips) if (c.start < b && c.end() > a) return true;
    return false;
}

bool AndroidWorker::isAntiFeedback (const PluginSlot& s) { return s.activeName().removeCharacters (" ").containsIgnoreCase ("AntiFeedback"); }

// Cosa resta regolabile nell'app: tutto quello che viene dopo l'ultimo plugin esterno (o l'EQ avanzato)
struct Live { int from = 0; bool eq = false, wide = false, all = false; };
// l'Ampli NAM no: nell'app non c'e, il suo suono si stampa
static bool isOurs (const PluginSlot& s) { PluginDescription d; return PluginHost::describe (s.activeId(), d) && OurPlugin::isOurs (d) && OurFormat::kindOf (d) >= 0 && OurFormat::kindOf (d) < OurPlugin::numKinds; }
static bool isPlugin (const PluginSlot& s, const char* id) { PluginDescription d; return PluginHost::describe (s.activeId(), d) && OurPlugin::isOurs (d) && d.fileOrIdentifier == id; }
#if PALCO_STUDIO_FREE
static bool isMidiFx (const PluginSlot&) { return false; }       // i plugin MIDI e il Lettore SF2 stanno solo in PalcoDaw
#else
static bool isMidiFx (const PluginSlot& s) { return isPlugin (s, OurMidi::ids[0]) || isPlugin (s, OurMidi::ids[1]); }
#endif
static Live liveOf (const Track& t, bool noAnti)
{
    Live v;
    for (int s = 0; s < kSlots; ++s)
    {
        auto& ps = t.plugins[(size_t) s];
        if (ps.activeId().isNotEmpty() && ! ps.bypass && ! ps.disabled && ! isOurs (ps) && ! isMidiFx (ps) && ! (noAnti && AndroidWorker::isAntiFeedback (ps))) v.from = jmax (v.from, s + 1);
    }
    v.eq = t.eq.enabled && t.eq.position >= v.from;          // semplice o avanzato, nell'app sono uguali
    for (int s = v.from; s < kSlots; ++s) v.wide = v.wide || (isOurs (t.plugins[(size_t) s]) && ! t.plugins[(size_t) s].disabled);
    v.all = t.fx && v.from == 0;
    v.wide = t.wide.active() && (v.wide || v.all);          // la larghezza viene dopo gli effetti: se loro restano vivi, anche lei
    return v;
}
int AndroidWorker::liveFrom (const Track& t, bool noAnti) { return liveOf (t, noAnti).from; }
static bool liveFx (const Project& p, int id, bool noAnti) { for (auto& t : p.tracks) if (t.fx && t.fxId == id) return liveOf (t, noAnti).all; return false; }
// traccia suonata dal nostro Lettore SF2: nell'app viaggiano anche le note e il file, e il suono si puo cambiare. -1 = no
#if PALCO_STUDIO_FREE
static int sf2Slot (AudioEngine&, const Track&, int, const Live&) { return -1; }
#else
static int sf2Slot (AudioEngine& e, const Track& t, int index, const Live& v)
{
    if (! t.midi || v.from < 1) return -1;
    auto& ps = t.plugins[(size_t) (v.from - 1)];
    if (! isPlugin (ps, OurSf2::id) || ps.bypass || ps.disabled || (t.eq.enabled && ! v.eq)) return -1;
    for (int s = 0; s < v.from - 1; ++s) { auto& q = t.plugins[(size_t) s]; if (q.activeId().isNotEmpty() && ! q.bypass && ! q.disabled && ! isMidiFx (q)) return -1; }
    auto* p = dynamic_cast<OurSf2*> (e.getPlugin (index, v.from - 1));
    return p != nullptr && p->waitReady (60000) && p->state().font != nullptr ? v.from - 1 : -1;
}
#endif
// le note come sono state registrate, dall'inizio del brano: posizione e tre byte
static String notesOf (const Project& p, const Track& t, int64 a, int64 b)
{
    std::vector<std::pair<int64, std::array<int, 3>>> ev;
    for (auto& c : t.clips)
    {
        MidiMessageSequence seq;
        if (! c.midi || c.end() <= a || c.start >= b || ! AudioEngine::loadMidiFile (p.clipFile (c), p.sampleRate, seq)) continue;
        for (auto* h : seq)
        {
            const auto& m = h->message; const int64 at = (int64) m.getTimeStamp();
            if (at < c.offset || at >= c.offset + c.length || m.getRawDataSize() < 2 || m.getRawDataSize() > 3 || m.getRawData()[0] >= 0xf0) continue;
            const int64 pos = c.start - c.offset + at;
            if (pos >= a && pos < b) ev.push_back ({ pos - a, { m.getRawData()[0], m.getRawData()[1], m.getRawDataSize() > 2 ? m.getRawData()[2] : 0 } });
        }
        if (c.end() <= b) for (int ch = 0; ch < 16; ++ch) ev.push_back ({ c.end() - 1 - a, { 0xb0 | ch, 123, 0 } });
    }
    std::stable_sort (ev.begin(), ev.end(), [] (auto& x, auto& y) { return x.first < y.first; });
    MemoryOutputStream s;
    for (auto& [at, m] : ev) s << at << ' ' << m[0] << ' ' << m[1] << ' ' << m[2] << '\n';
    return s.toString();
}
// mandate verso effetti da stampare
static bool sends (const Project& p, const Track& t, bool noAnti) { for (auto& s : t.sends) if (s.db > -60.0f && ! liveFx (p, s.fxId, noAnti)) return true; return false; }

static Array<var> chainOf (AudioEngine& e, const Track& t, int index, const Live& v)
{
    static const char* kinds[] = { "dyn", "rev", "echo", "hum", "wide" };
    Array<var> a;
    for (int s = v.from; s <= kSlots; ++s)
    {
        if (v.eq && t.eq.position == s)
        {
            auto* o = new DynamicObject();
            o->setProperty ("k", "eq"); o->setProperty ("on", 1); o->setProperty ("lo", t.eq.lowDb); o->setProperty ("mi", t.eq.midDb); o->setProperty ("hi", t.eq.highDb); o->setProperty ("mf", t.eq.midFreq);
            if (t.eq.style != 1)
            {
                Array<var> b;
                for (auto& k : t.eq.bands) { auto* q = new DynamicObject(); q->setProperty ("on", k.on ? 1 : 0); q->setProperty ("t", k.type); q->setProperty ("f", k.freq); q->setProperty ("g", k.gainDb); q->setProperty ("q", k.q); q->setProperty ("s", k.slope); b.add (var (q)); }
                o->setProperty ("adv", 1); o->setProperty ("b", b);
            }
            a.add (var (o));
        }
        if (s == kSlots) break;
        auto& ps = t.plugins[(size_t) s];
        auto* p = ps.disabled ? nullptr : dynamic_cast<OurPlugin*> (e.getPlugin (index, s));
        if (p == nullptr) continue;
        auto o = p->toVar();
        o.getDynamicObject()->setProperty ("k", kinds[p->kind]); o.getDynamicObject()->setProperty ("on", ps.bypass ? 0 : 1);
        a.add (o);
    }
    if (v.wide)
    {
        auto* o = new DynamicObject();
        o->setProperty ("k", "wide"); o->setProperty ("on", 1); o->setProperty ("width", t.wide.width * 100.0f); o->setProperty ("apri", t.wide.spread); o->setProperty ("mono", 0); o->setProperty ("bass", t.wide.bassMono ? 1 : 0); o->setProperty ("freq", t.wide.bassFreq);
        a.add (var (o));
    }
    return a;
}

int64 AndroidWorker::estimate (const Project& p, const AndroidOptions& o)
{
    double files = 0;
    bool shared = false;
    for (size_t i = 0; i < p.tracks.size() && i < o.tracks.size(); ++i)
    {
        if (! o.tracks[i]) continue;
        auto& t = p.tracks[i];
        bool plug = t.midi || t.stereo;
        for (int s = 0; s < liveOf (t, o.noAntiFeedback).from; ++s) if (t.plugins[(size_t) s].activeId().isNotEmpty() && ! t.plugins[(size_t) s].bypass) plug = true;
        files += plug ? 2.0 : 1.0;
        for (auto& s : t.sends) if (s.db > -60.0f && ! liveFx (p, s.fxId, o.noAntiFeedback)) { if (o.wet[i]) files += 2.0; else if (! shared) { files += 2.0; shared = true; } }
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
    tap.want.assign (N, false); tap.noEq.assign (N, false); tap.noWide.assign (N, false); tap.noSlot.assign (N, {});
    std::vector<Live> live (N);
    bool chains = false;
    tap.out.resize (N);
    for (auto& b : tap.out) b.setSize (2, 4096);
    Array<var> jt, jf;
    std::vector<Out> outs (N);
    std::vector<DynamicObject*> info (N, nullptr);
    std::vector<File> fonts;                                   // SF2 usati, una volta sola
    std::vector<bool> playable (N, false);
    bool good = true;
    String err;

    for (size_t i = 0; i < N; ++i)
    {
        auto& t = project.tracks[i];
        const auto lv = live[i] = liveOf (t, opt.noAntiFeedback);
        StringArray printed;
        for (int s = 0; s < (int) t.plugins.size(); ++s)
        {
            auto& ps = t.plugins[(size_t) s];
            const bool skip = opt.noAntiFeedback && isAntiFeedback (ps);
            tap.noSlot[i][(size_t) s] = skip || (s >= lv.from && isOurs (ps));
            if (ps.activeId().isNotEmpty() && ! ps.bypass && ! ps.disabled && ! skip && s < lv.from && engine.getPlugin ((int) i, s) != nullptr && ! isMidiFx (ps)) { printed.add (ps.activeName()); }
        }
        if (t.fx || ! opt.tracks[i]) continue;
        tap.want[i] = true;
        // quello che viene dopo l'ultimo plugin esterno non si stampa: nell'app resta regolabile, identico
        tap.noEq[i] = lv.eq; tap.noWide[i] = lv.wide;
        if (t.eq.enabled && ! lv.eq) printed.add ("EQ");
        const int sf = sf2Slot (engine, t, (int) i, lv);
        if (sf >= 0) printed.clear();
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
        if (auto ch = chainOf (engine, t, (int) i, lv); ! ch.isEmpty()) { o->setProperty ("catena", ch); chains = true; }
        o->setProperty ("mandate", Array<var>());
       #if ! PALCO_STUDIO_FREE
        if (sf >= 0)
        {
            auto* p = dynamic_cast<OurSf2*> (engine.getPlugin ((int) i, sf)); const auto st = p->state(); const auto k = p->setup();
            int f = 0; while (f < (int) fonts.size() && fonts[(size_t) f] != st.file) ++f;
            if (f == (int) fonts.size()) fonts.push_back (st.file);
            auto* m = new DynamicObject();
            m->setProperty ("note", "t" + String ((int) i) + ".note"); m->setProperty ("sf2", st.file.getFileName()); m->setProperty ("zip", "s" + String (f) + ".sf2");
            m->setProperty ("banco", k.bank); m->setProperty ("suono", k.program); m->setProperty ("volume", k.volume); m->setProperty ("attacco", k.attack); m->setProperty ("rilascio", k.release);
            float semis = 0, thr = 1, dbl = 0;
            for (int s = 0; s < kSlots; ++s) if (auto* q = dynamic_cast<OurMidi*> (engine.getPlugin ((int) i, s)); q != nullptr && ! t.plugins[(size_t) s].bypass && ! t.plugins[(size_t) s].disabled) { if (q->semis != nullptr) semis += q->semis->get(); else { thr = jmax (thr, q->thr->get()); dbl = jmax (dbl, q->dbl->get()); } }
            m->setProperty ("trasponi", semis); m->setProperty ("soglia", thr); m->setProperty ("doppi", dbl);
            o->setProperty ("midi", var (m)); playable[i] = true;
            tmp.getChildFile ("t" + String ((int) i) + ".note").replaceWithText (notesOf (project, t, opt.start, opt.end), false, false, "\n");
        }
       #endif
        jt.add (var (o));
    }

    // passaggi: prima le tracce, poi un giro per ogni traccia che manda agli effetti
    std::vector<int> wetFrom;
    bool shared = false;
    for (size_t i = 0; i < N; ++i)
        if (opt.tracks[i] && ! project.tracks[i].fx && sends (project, project.tracks[i], opt.noAntiFeedback)) { if (opt.wet[i]) wetFrom.push_back ((int) i); else shared = true; }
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
    // all'effetto il suono arriva completo, come qui; restano fuori solo gli effetti nostri in fondo alle tracce effetto
    for (size_t i = 0; i < N; ++i)
    {
        const bool f = project.tracks[i].fx;
        tap.noEq[i] = f && live[i].eq; tap.noWide[i] = f && live[i].wide;
        for (int s = 0; s < kSlots; ++s) { auto& ps = project.tracks[i].plugins[(size_t) s]; tap.noSlot[i][(size_t) s] = (opt.noAntiFeedback && isAntiFeedback (ps)) || (f && s >= live[i].from && isOurs (ps)); }
    }
    // effetti condivisi tutti nostri: nessun file, l'app li fa suonare lei
    for (size_t i = 0; i < N; ++i)
        if (info[i] != nullptr) for (auto& sd : project.tracks[i].sends)
            if (sd.db > -60.0f) for (auto& fx : project.tracks) if (fx.fx && fx.fxId == sd.fxId && ! project.isOff (fx) && live[(size_t) (&fx - project.tracks.data())].all)
            {
                auto* o = new DynamicObject();
                o->setProperty ("fx", sd.fxId); o->setProperty ("db", sd.db); o->setProperty ("pre", sd.pre);
                info[i]->getProperty ("mandate").getArray()->add (var (o));
                chains = true;
            }
    for (int src : wetFrom)
    {
        if (! good) break;
        auto& t = project.tracks[(size_t) src];
        progress (-1, TR ("Effetto condiviso: ") + t.name);
        std::map<int, Out> w;                                  // per traccia effetto
        for (size_t f = 0; f < N; ++f)
        {
            auto& fx = project.tracks[f];
            if (! fx.fx || live[f].all || project.isOff (fx)) continue;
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
            if (! fx.fx || live[f].all || project.isOff (fx)) continue;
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
    for (size_t i = 0; i < N; ++i) if (info[i] != nullptr) info[i]->setProperty ("mono", ! playable[i] && outs[i].diff < 2.0e-5f * jmax (0.05f, outs[i].peak));
    for (auto& o : outs) o.w.reset();                          // chiude i FLAC
    if (! good) { result = err; return false; }

    for (size_t f = 0; f < N; ++f)
    {
        auto& fx = project.tracks[f];
        if (! fx.fx || project.isOff (fx)) continue;
        StringArray names;
        for (int s = 0; s < live[f].from; ++s) if (auto& ps = fx.plugins[(size_t) s]; ps.activeId().isNotEmpty() && ! ps.bypass) names.add (ps.activeName());
        auto* o = new DynamicObject();
        o->setProperty ("id", fx.fxId); o->setProperty ("nome", fx.name); o->setProperty ("plugin", names.joinIntoString (", "));
        o->setProperty ("volume", fx.volumeDb); o->setProperty ("pan", fx.pan); o->setProperty ("mute", fx.mute);
        if (tmp.getChildFile ("c_" + String (fx.fxId) + ".flac").existsAsFile()) o->setProperty ("comune", "c_" + String (fx.fxId) + ".flac");
        if (live[f].all) { o->setProperty ("vivo", true); chains = true; }
        if (auto ch = chainOf (engine, fx, (int) f, live[f]); ! ch.isEmpty()) { o->setProperty ("catena", ch); chains = true; }
        jf.add (var (o));
    }
    auto* j = new DynamicObject();
    bool points = false; for (size_t i = 0; i < N; ++i) points = points || (live[i].eq && project.tracks[i].eq.style != 1 && (project.tracks[i].fx || info[i] != nullptr));
    j->setProperty ("palco", points ? 3 : chains ? 2 : 1);     // 2: serve l'app V2. 3: EQ avanzato, serve la V9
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
    if (project.masterWide.active()) { auto* w = new DynamicObject(); w->setProperty ("width", project.masterWide.width * 100.0f); w->setProperty ("apri", project.masterWide.spread); w->setProperty ("bass", project.masterWide.bassMono ? 1 : 0); w->setProperty ("freq", project.masterWide.bassFreq); j->setProperty ("larghezza", var (w)); }
    j->setProperty ("griglia", project.gridDiv);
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
    // le note e gli SF2 vanno per primi: servono appena si apre il brano
    for (auto& f : tmp.findChildFiles (File::findFiles, false, "*.note")) parts[0].add (f);
    for (size_t k = 0; k < fonts.size(); ++k) files.insert ((int) k, fonts[k]);
    for (auto& f : files) { if (sum > 0 && sum + f.getSize() > maxPart) { parts.push_back ({}); sum = 0; } parts.back().add (f); sum += f.getSize(); }
    j->setProperty ("parti", (int) parts.size());
    const auto text = JSON::toString (var (j));
    progress (0.94, TR ("Preparo il file..."));
    for (size_t k = 0; k < parts.size(); ++k)
    {
        ZipFile::Builder z;
        z.addEntry (new MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), 6, "brano.json", Time::getCurrentTime());
        for (auto& f : parts[k])
        {
            int font = -1; for (size_t q = 0; q < fonts.size(); ++q) if (fonts[q] == f) font = (int) q;
            z.addFile (f, f.hasFileExtension ("flac") ? 0 : 6, font >= 0 ? "s" + String (font) + ".sf2" : f.getFileName());
        }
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
    note.setText (TR ("I plugin esterni restano sul computer: il loro suono \xc3\xa8 gi\xc3\xa0 dentro le tracce. Gli effetti di PalcoDaw messi dopo di loro restano regolabili nell'app. Il progetto qui non cambia."), dontSendNotification);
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
        const bool has = sends (project, t, true);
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
