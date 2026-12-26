#include "MixReturn.h"
#if ! PALCO_STUDIO_FREE
#include "AndroidExport.h"
#include "OurPlugins.h"
#include "OurAmp.h"
#include "OurMidi.h"
#include "TrackLook.h"
#include "Lang.h"

using namespace juce;

static constexpr double kFar = 4.0e9;                       // da qui in poi un pezzo legge l'audio importato numero n
static double num (const var& v, const char* k, double def = 0) { return v.hasProperty (k) && ! v[k].isVoid() ? (double) v[k] : def; }
static bool yes (const var& v, const char* k) { return num (v, k) > 0.5; }
static float level (double db) { return db <= -59.9 ? -60.0f : (float) jlimit (-60.0, 12.0, db); }

bool MixReturn::open (const File& f, String& error)
{
    file = f; data = var();
    ZipFile z (f);
    const int i = z.getIndexOfFileName ("mix.json");
    if (i >= 0) { std::unique_ptr<InputStream> in (z.createStreamForEntry (i)); if (in != nullptr) data = JSON::parse (in->readEntireStreamAsString()); }
    else if (f.getSize() < (int64) 50 << 20) data = JSON::parse (f);           // app V8 o prima: solo testo
    if (num (data, "palcomix") < 1 || ! data["mix"]["tr"].isArray() || ! data["brano"]["tracce"].isArray()) { error = TR ("Questo file non arriva da \"Invia il mix al computer\" dell'app PalcoDaw Mix."); return false; }
    if (num (data["mix"], "v") < 3) { error = TR ("Questo mix arriva da un'app vecchia: aggiorna PalcoDaw Mix, apri il brano e invialo di nuovo."); return false; }
    if (num (data, "palcomix") > 2) { error = TR ("Questo mix arriva da un'app pi\xc3\xb9 nuova: aggiorna PalcoDaw."); return false; }
    return true;
}

bool MixReturn::fits (const Project& p, StringArray& different) const
{
    const auto song = data["brano"];
    for (auto& t : *song["tracce"].getArray())
    {
        if (yes (t, "app")) continue;
        const int id = (int) t["id"];
        if (id < 0 || id >= (int) p.tracks.size() || p.tracks[(size_t) id].fx || (t.hasProperty ("midi") && ! p.tracks[(size_t) id].midi)) return false;
        if (p.tracks[(size_t) id].name != t["nome"].toString()) different.add (t["nome"].toString());
    }
    return p.sampleRate == num (song, "frequenza");
}

static String pack (AudioProcessor& a) { MemoryBlock mb; a.getStateInformation (mb); return mb.toBase64Encoding(); }
static PluginSlot slotOf (const PluginDescription& d, AudioProcessor& a, bool on) { PluginSlot s; s.id = PluginHost::idFor (d); s.name = d.name; s.state = pack (a); s.bypass = ! on; return s; }
static bool descOf (const PluginSlot& s, const char* id) { PluginDescription d; return PluginHost::describe (s.activeId(), d) && OurPlugin::isOurs (d) && d.fileOrIdentifier == id; }

static bool eqWorks (const var& n)
{
    if (! yes (n, "adv")) return std::abs (num (n, "lo")) > 0.04 || std::abs (num (n, "mi")) > 0.04 || std::abs (num (n, "hi")) > 0.04;
    if (auto* b = n["b"].getArray()) for (auto& k : *b) if (yes (k, "on") && ((int) k["t"] == 0 || (int) k["t"] == 2 || std::abs (num (k, "g")) > 0.05)) return true;
    return false;
}
static void readEq (const var& n, EqSettings& e)
{
    e.enabled = yes (n, "on");
    if (yes (n, "adv") && n["b"].isArray())
    {
        e.style = 0;
        for (int i = 0; i < jmin (5, n["b"].size()); ++i) { const auto k = n["b"][i]; e.bands[(size_t) i] = { yes (k, "on"), jlimit (0, 4, (int) k["t"]), (float) num (k, "f", 1000), (float) num (k, "g"), (float) num (k, "q", 1), jlimit (12, 48, (int) num (k, "s", 12)) }; }
        return;
    }
    e.style = 1; e.lowDb = (float) num (n, "lo"); e.midDb = (float) num (n, "mi"); e.highDb = (float) num (n, "hi"); e.midFreq = (float) num (n, "mf", 1000);
}

// un effetto dell'app -> lo stesso plugin nostro
static bool makeSlot (const var& n, PluginSlot& out, const String& who, StringArray& notes)
{
    const auto k = n["k"].toString(); const bool on = yes (n, "on");
    const int kind = StringArray { "dyn", "rev", "echo", "hum", "wide" }.indexOf (k);
    if (kind >= 0)
    {
        OurPlugin q ((OurPlugin::Kind) kind);
        for (auto& s : OurPlugin::specs (q.kind))
        {
            const String id (s.id);
            if (! n.hasProperty (id) || n[s.id].isVoid() || (kind == OurPlugin::echo && id == "sync")) continue;
            const bool pct = (kind == OurPlugin::rev && (id == "size" || id == "damp" || id == "width")) || (kind == OurPlugin::echo && (id == "fb" || id == "duck"));
            q.put (s.id, (float) num (n, s.id) * (pct ? 100.0f : 1.0f));
        }
        if (kind == OurPlugin::echo)
        {
            static const double beats[] = { 0, 1, 0.75, 0.5, 2.0 / 3.0, 1.0 / 3.0, 0.25, 2 }; int best = 0;
            for (int i = 1; i < 8; ++i) if (std::abs (beats[i] - num (n, "sync")) < std::abs (beats[best] - num (n, "sync"))) best = i;
            q.put ("sync", (float) best);
        }
        const auto name = n["preset"].toString(); q.preset = OurPlugin::presets (q.kind).contains (name) ? name : String();
        if (kind == OurPlugin::hum && num (n, "base") > 0)
        {
            auto v = q.toVar(); auto* o = v.getDynamicObject(); o->setProperty ("base", n["base"]); o->setProperty ("fondo", n["fondo"]); o->setProperty ("forza", n["forza"]);
            const auto t = JSON::toString (v, true); q.setStateInformation (t.toRawUTF8(), (int) t.getNumBytesAsUTF8());
        }
        out = slotOf (OurPlugin::describe (q.kind), q, on);
        return true;
    }
    if (k == "amp")
    {
        OurAmp a;
        for (auto* id : { "gain", "bass", "middle", "treble", "volume", "full", "cab" }) if (auto* p = a.amp.apvts.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 ((float) num (n, id, id[0] == 'c' ? 1 : id[0] == 'f' ? 0 : 5)));
        for (const bool cab : { false, true })
        {
            const auto f = n[cab ? "ir" : "nam"].toString(); if (f.isEmpty()) continue;
            const auto here = OurAmp::library (cab).getChildFile (File::createLegalFileName (f));
            if (here.existsAsFile()) a.take (cab, here); else notes.add (who + TR (": sul computer manca il file ") + f + TR (", caricalo nell'Ampli NAM"));
        }
        a.waitReady (15000);
        const auto name = n["preset"].toString(); a.preset = name.startsWithChar ('*') ? String() : name;
        out = slotOf (OurAmp::describe(), a, on);
        return true;
    }
    return false;
}

// la parte finale della catena (quella che nell'app si regola) si rifa da capo; i plugin del computer prima restano dove sono
static void putChain (Track& t, const var& chain, int from, StringArray& notes)
{
    bool hadDyn = false;
    const bool ownEq = ! t.eq.enabled || t.eq.position >= from, hadEq = t.eq.enabled && ownEq;
    std::vector<PluginSlot> keep;                           // spenti o MIDI: non si perdono
    for (int s = from; s < kSlots; ++s)
    {
        auto& ps = t.plugins[(size_t) s]; if (ps.activeId().isEmpty()) continue;
        hadDyn = hadDyn || descOf (ps, "palco.dinamica");
        PluginDescription d; const bool ours = PluginHost::describe (ps.activeId(), d) && OurPlugin::isOurs (d) && OurFormat::kindOf (d) >= 0 && OurFormat::kindOf (d) < OurPlugin::numKinds;
        if (! ours || ps.disabled) keep.push_back (ps);
        ps = {};
    }
    if (hadEq) t.eq.enabled = false;
    int s = from; bool eqDone = false, wideDone = false;
    for (auto& k : keep) if (s < kSlots) t.plugins[(size_t) s++] = k;
    if (auto* a = chain.getArray()) for (auto& n : *a)
    {
        const auto k = n["k"].toString();
        if (k == "eq")
        {
            if (! eqWorks (n) && ! (hadEq && ! eqDone)) continue;
            if (eqDone || ! ownEq) { notes.add (t.name + TR (": in PalcoDaw c'\xc3\xa8 un solo EQ per traccia, quello in pi\xc3\xb9 messo nell'app non \xc3\xa8 stato riportato")); continue; }
            readEq (n, t.eq); t.eq.position = jmin (s, kSlots); eqDone = true;
            continue;
        }
        if (k == "wide" && n.hasProperty ("apri") && ! n["apri"].isVoid() && ! wideDone)
        {
            t.wide = { (float) num (n, "width", 100) * 0.01f, yes (n, "bass"), (float) num (n, "freq", 120), (float) num (n, "apri") }; if (! yes (n, "on")) t.wide = {}; if (num (n, "mono") > 0.5) t.wide.width = 0; wideDone = true;
            continue;
        }
        if (k == "dyn" && ! yes (n, "on") && ! hadDyn) continue;                // quella pronta e mai accesa dell'app
        if (s >= kSlots) { notes.add (t.name + TR (": non c'\xc3\xa8 posto per tutti gli effetti messi nell'app")); break; }
        if (PluginSlot x; makeSlot (n, x, t.name, notes)) t.plugins[(size_t) s++] = x;
    }
}

static void putNotes (Track& t, const var& m, StringArray& notes)
{
    auto stateOf = [] (PluginSlot& s) { MemoryBlock mb; mb.fromBase64Encoding (s.activeState()); return JSON::parse (String::fromUTF8 ((const char*) mb.getData(), (int) mb.getSize())); };
    auto put = [] (PluginSlot& s, const var& v) { const auto x = JSON::toString (v, true); s.setActiveState (MemoryBlock (x.toRawUTF8(), x.getNumBytesAsUTF8()).toBase64Encoding()); };
    auto find = [&t] (const char* id) -> PluginSlot* { for (auto& s : t.plugins) if (descOf (s, id) && ! s.bypass && ! s.disabled) return &s; return nullptr; };
    if (auto* s = find (OurSf2::id))
    {
        auto v = stateOf (*s); if (! v.isObject()) v = var (new DynamicObject());
        auto* o = v.getDynamicObject(); const auto f = m["sf2"].toString();
        if (f.isNotEmpty() && v["file"].toString().replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false) != f)
        {
            const auto here = OurSf2::library().getChildFile (f); o->setProperty ("file", here.getFullPathName());
            if (! here.existsAsFile()) notes.add (t.name + TR (": sul computer manca il file ") + f + TR (", caricalo nel Lettore SF2"));
        }
        for (auto* k : { "banco", "suono", "volume", "attacco", "rilascio" }) if (m.hasProperty (k)) o->setProperty (k, m[k]);
        put (*s, v);
    }
    auto filter = [&] (OurMidi::Kind kind, bool needed, std::function<void (DynamicObject&)> set) {
        auto* s = find (OurMidi::ids[kind]);
        if (s == nullptr) { if (! needed) return; for (auto& x : t.plugins) if (x.activeId().isEmpty()) { OurMidi q (kind); x = slotOf (OurMidi::describe (kind), q, true); s = &x; break; } }
        if (s == nullptr) { notes.add (t.name + TR (": non c'\xc3\xa8 posto per tutti gli effetti messi nell'app")); return; }
        auto v = stateOf (*s); if (! v.isObject()) v = var (new DynamicObject());
        set (*v.getDynamicObject()); put (*s, v);
    };
    // se nel progetto ce n'erano due, il primo prende il totale e gli altri si fermano
    for (int k = 0, seen = 0; k < kSlots; ++k) if (descOf (t.plugins[(size_t) k], OurMidi::ids[0]) && ! t.plugins[(size_t) k].bypass && seen++ > 0) t.plugins[(size_t) k].bypass = true;
    for (int k = 0, seen = 0; k < kSlots; ++k) if (descOf (t.plugins[(size_t) k], OurMidi::ids[1]) && ! t.plugins[(size_t) k].bypass && seen++ > 0) t.plugins[(size_t) k].bypass = true;
    const double semis = num (m, "trasponi"), thr = num (m, "soglia", 1), dbl = num (m, "doppi");
    filter (OurMidi::transpose, semis != 0, [&] (DynamicObject& o) { o.setProperty ("semitoni", semis); });
    filter (OurMidi::gate, thr > 1 || dbl > 0, [&] (DynamicObject& o) { o.setProperty ("soglia", thr); o.setProperty ("doppi", dbl); });
}

bool MixReturn::apply (Project& p, StringArray& notes, String& error) const
{
    const auto song = data["brano"], mix = data["mix"]; const auto &jt = *song["tracce"].getArray(), &mt = *mix["tr"].getArray();
    if (jt.size() != mt.size()) { error = TR ("Il file non \xc3\xa8 completo: invialo di nuovo dal tablet."); return false; }
    const int64 start = (int64) num (data, "inizio"), length = (int64) num (song, "durata"), stop = start + length;

    // audio importato sul tablet: entra nella cartella del progetto come una registrazione qualsiasi
    struct Extra { String file; int channels = 1; int64 frames = 0; };
    std::map<std::pair<int, int>, Extra> extra;
    if (auto* a = data["audio"].getArray())
    {
        ZipFile z (file); AudioFormatManager fm; fm.registerBasicFormats(); p.audioFolder().createDirectory();
        for (auto& x : *a)
        {
            const int t = (int) x["traccia"], k = (int) x["numero"], e = z.getIndexOfFileName (x["file"].toString()); if (e < 0 || t < 0 || t >= jt.size()) { error = TR ("Il file non \xc3\xa8 completo: invialo di nuovo dal tablet."); return false; }
            const auto to = p.audioFolder().getNonexistentChildFile (File::createLegalFileName (jt[t]["nome"].toString()) + "_tablet", ".wav");
            std::unique_ptr<InputStream> in (z.createStreamForEntry (e)); { FileOutputStream os (to); if (in == nullptr || ! os.openedOk() || os.writeFromInputStream (*in, -1) != z.getEntry (e)->uncompressedSize) { error = TR ("Impossibile scrivere ") + to.getFileName(); return false; } }
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (to)); if (r == nullptr) { error = TR ("Impossibile scrivere ") + to.getFileName(); return false; }
            extra[{ t, k }] = { "Audio/" + to.getFileName(), (int) r->numChannels, r->lengthInSamples };
        }
    }

    // effetti condivisi: prima quelli del progetto, poi quelli nati sul tablet
    const auto fxs = song["effetti"], mf = mix["fx"]; std::vector<int> fxId; std::vector<Track> born; std::set<int> gone;
    for (int i = 0; i < mf.size(); ++i)
    {
        const auto m = mf[i]; const bool del = yes (m, "del"); Track* t = nullptr;
        if (i < fxs.size())
        {
            const int id = (int) fxs[i]["id"]; fxId.push_back (id);
            for (auto& x : p.tracks) if (x.fx && x.fxId == id) t = &x;
            if (del) { gone.insert (id); continue; }
        }
        else
        {
            if (del) { fxId.push_back (-1); continue; }
            Track n; n.fx = n.smallRow = true; n.fxId = p.nextFxId++; n.input = -1; n.page = p.currentPage; p.setupTrackForMode (n, -1); n.monitor = false; n.arm = false; fxId.push_back (n.fxId); born.push_back (n); t = &born.back();
        }
        if (t == nullptr) continue;
        if (m.hasProperty ("nome") && m["nome"].toString().isNotEmpty()) t->name = m["nome"].toString();
        t->volumeDb = level (num (m, "vol")); t->pan = (float) jlimit (-1.0, 1.0, num (m, "pan")); t->mute = yes (m, "mute"); t->solo = yes (m, "solo"); t->mutedBefore = false;
        putChain (*t, m["ch"], i < fxs.size() ? AndroidWorker::liveFrom (*t, true) : 0, notes);
    }
    auto putSends = [&] (Track& t, const var& m) {
        t.sends.erase (std::remove_if (t.sends.begin(), t.sends.end(), [&] (const FxSend& s) { return gone.count (s.fxId) > 0; }), t.sends.end());
        if (auto* w = m["w"].getDynamicObject()) for (auto& x : w->getProperties())
        {
            const int i = x.name.toString().getIntValue(); if (i < 0 || i >= (int) fxId.size() || fxId[(size_t) i] < 0 || gone.count (fxId[(size_t) i]) > 0) continue;
            const double db = (double) x.value; auto* s = t.findSend (fxId[(size_t) i]);
            if (s == nullptr) { if (db <= -59.9) continue; t.sends.push_back ({ fxId[(size_t) i], -100.0f, false }); s = &t.sends.back(); }
            s->db = db <= -59.9 ? -100.0f : (float) jmin (12.0, db); s->pre = num (m["pre"], x.name.toString().toRawUTF8()) > 0.5;
        }
    };

    std::vector<int> place;                                 // posto nel progetto di ogni traccia del brano (-1 = nuova)
    std::vector<Track> added; std::vector<int> removed;
    bool cleaned = false, printedGain = false;
    for (int i = 0; i < jt.size(); ++i)
    {
        const auto j = jt[i], m = mt[i]; const bool app = yes (j, "app"), del = yes (m, "del"); const int id = (int) j["id"];
        place.push_back (app ? -1 : id);
        if (del) { if (! app) removed.push_back (id); continue; }
        Track fresh; if (app) { p.setupTrackForMode (fresh, -1); fresh.input = -1; fresh.monitor = fresh.arm = false; fresh.name = j["nome"].toString(); }
        auto& t = app ? fresh : p.tracks[(size_t) id];
        if (m["nome"].toString().isNotEmpty()) t.name = m["nome"].toString();
        if (m.hasProperty ("tipo")) t.icon = m["tipo"].toString().isEmpty() ? String ("no") : m["tipo"].toString();
        if (m.hasProperty ("colore")) for (int c = 1; c <= look::numColours(); ++c) if (("#" + look::colour (c).toDisplayString (false)).equalsIgnoreCase (m["colore"].toString())) t.colour = c;
        t.volumeDb = level (num (m, "vol")); t.pan = (float) jlimit (-1.0, 1.0, num (m, "pan")); t.mute = yes (m, "mute"); t.solo = yes (m, "solo"); t.mutedBefore = false; t.off = yes (m, "off");
        putChain (t, m["ch"], app ? 0 : AndroidWorker::liveFrom (t, true), notes);
        if (yes (m, "mono")) t.wide.width = 0.0f;
        if (t.midi && m["midi"].isObject()) putNotes (t, m["midi"], notes);
        putSends (t, m);
        if (yes (m, "clean")) cleaned = true;

        if (auto* cl = m["cl"].getArray())
        {
            const auto old = t.clips; std::vector<Clip> now;
            auto piece = [] (const Clip& c, int64 a, int64 b) { Clip x = c; x.start = a; x.offset += a - c.start; x.length = b - a; x.fadeIn = jlimit ((int64) 0, x.length, c.fadeIn - (a - c.start)); x.fadeOut = jlimit ((int64) 0, x.length - x.fadeIn, c.fadeOut - (c.end() - b)); return x; };
            // fuori dal tratto esportato non cambia niente
            for (auto& c : old) { if (c.start < start) now.push_back (piece (c, c.start, jmin (c.end(), start))); if (c.end() > stop) now.push_back (piece (c, jmax (c.start, stop), c.end())); }
            for (auto& s : *cl)
            {
                const double a = num (s, "a"); const int64 at = start + (int64) num (s, "s"), len = (int64) (num (s, "b") - a), fi = (int64) num (s, "fi"), fo = (int64) num (s, "fo"); const float g = (float) num (s, "g"); const int k = a >= kFar / 2 ? (int) std::floor (a / kFar) : 0;
                if (len <= 0) continue;
                auto shade = [&] (Clip& x) {
                    x.gainDb += g;
                    const int64 in = fi - (x.start - at), out = fo - (at + len - x.end());
                    if (fi > 0) x.fadeIn = jlimit ((int64) 0, x.length, jmax (x.fadeIn, in)); if (fo > 0) x.fadeOut = jlimit ((int64) 0, x.length - x.fadeIn, jmax (x.fadeOut, out));
                };
                if (app || k > 0)
                {
                    const int n = a >= kFar / 2 ? (int) std::floor (a / kFar) : 0; const auto e = extra.find ({ i, n }); if (e == extra.end()) continue;
                    Clip x; x.file = e->second.file; x.start = at; x.offset = (int64) (a - n * kFar); x.length = jmin (len, e->second.frames - x.offset); if (x.length <= 0) continue;
                    if (e->second.channels > 1 && (app || old.empty())) t.stereo = true;
                    shade (x); now.push_back (x); continue;
                }
                const int64 from = start + (int64) a, to = from + len;
                for (auto& c : old)
                {
                    const int64 lo = jmax (c.start, from), hi = jmin (c.end(), to); if (hi <= lo) continue;
                    auto x = piece (c, lo, hi); x.start = lo - from + at; shade (x);
                    if (x.midi) x.gainDb = 0; else if (g != 0 && j["stampati"].toString().isNotEmpty()) printedGain = true;
                    now.push_back (x);
                }
            }
            std::sort (now.begin(), now.end(), [] (const Clip& x, const Clip& y) { return x.start < y.start; });
            t.clips = now;
        }
        if (app) added.push_back (fresh);
    }

    // ordine delle tracce scelto sul tablet: si scambiano solo i posti di quelle del brano
    std::vector<int> spots; for (int id : place) if (id >= 0) spots.push_back (id);
    std::sort (spots.begin(), spots.end());
    std::vector<int> order; if (auto* o = mix["ord"].getArray()) for (auto& v : *o) { const int i = (int) v; if (i >= 0 && i < (int) place.size() && place[(size_t) i] >= 0 && std::find (order.begin(), order.end(), place[(size_t) i]) == order.end()) order.push_back (place[(size_t) i]); }
    for (int id : place) if (id >= 0 && std::find (order.begin(), order.end(), id) == order.end()) order.push_back (id);
    std::vector<Track> all; size_t next = 0; const auto src = p.tracks;
    for (int i = 0; i < (int) src.size(); ++i)
    {
        const bool mine = std::find (spots.begin(), spots.end(), i) != spots.end(); const int from = mine ? order[next++] : i;
        if (std::find (removed.begin(), removed.end(), from) != removed.end() || (src[(size_t) from].fx && gone.count (src[(size_t) from].fxId) > 0)) continue;
        all.push_back (src[(size_t) from]);
    }
    // le nuove dopo l'ultima traccia normale, gli effetti in fondo agli effetti
    auto spot = all.end(); while (spot != all.begin() && (spot - 1)->fx) --spot;
    all.insert (spot, added.begin(), added.end()); for (auto& t : born) all.push_back (t);
    for (auto& t : all) t.sends.erase (std::remove_if (t.sends.begin(), t.sends.end(), [&] (const FxSend& s) { return gone.count (s.fxId) > 0; }), t.sends.end());
    p.tracks = all;

    const auto ms = mix["master"];
    p.masterDb = level (num (ms, "vol")); p.masterWide = { (float) num (ms, "width", 100) * 0.01f, yes (ms, "bass"), (float) num (ms, "freq", 120), (float) num (ms, "apri") };
    p.bpm = jlimit (20.0, 400.0, num (mix, "bpm", p.bpm)); p.sigNum = jlimit (1, 32, (int) num (mix, "num", p.sigNum)); p.sigDen = jlimit (1, 32, (int) num (mix, "den", p.sigDen)); p.gridDiv = jlimit (0, 4, (int) num (mix, "div", p.gridDiv));
    p.markers.erase (std::remove_if (p.markers.begin(), p.markers.end(), [&] (const Marker& k) { return k.pos >= start && k.pos < stop; }), p.markers.end());
    if (auto* mk = mix["mk"].getArray()) for (auto& k : *mk) p.markers.push_back ({ k["n"].toString(), start + (int64) std::llround (num (k, "s") * p.sampleRate) });
    std::sort (p.markers.begin(), p.markers.end(), [] (const Marker& a, const Marker& b) { return a.pos < b.pos; });

    if (cleaned) notes.add (TR ("Pulisci fatto sul tablet non si riporta: qui le tracce sono quelle originali, prima dei plugin. Rifallo da PalcoDaw."));
    if (printedGain) notes.add (TR ("Il gain cambiato a singoli pezzi qui agisce prima dei plugin del computer: se c'\xc3\xa8 un compressore o un ampli il suono pu\xc3\xb2 cambiare un po'."));
    if (! ms.hasProperty ("lim") || yes (ms, "lim")) notes.add (TR ("Il limiter del Master esiste solo nell'app: qui controlla che il Master non vada in rosso."));
    return true;
}
#endif
