#include "Project.h"

using namespace juce;

//==============================================================================
static var slotToVar (const PluginSlot& p)
{
    auto* po = new DynamicObject();
    po->setProperty ("id", p.id);
    po->setProperty ("nome", p.name);
    po->setProperty ("stato", p.state);
    po->setProperty ("parametri", p.params);
    po->setProperty ("bypass", p.bypass);
    po->setProperty ("disattivato", p.disabled);
    if (p.alt.id.isNotEmpty())
    {
        auto* ao = new DynamicObject();
        ao->setProperty ("sistema", p.alt.platform);
        ao->setProperty ("id", p.alt.id);
        ao->setProperty ("nome", p.alt.name);
        ao->setProperty ("stato", p.alt.state);
        po->setProperty ("variante", var (ao));
    }
    return var (po);
}

static PluginSlot slotFromVar (const var& po)
{
    PluginSlot s;
    s.id = po.getProperty ("id", "").toString();
    s.name = po.getProperty ("nome", "").toString();
    s.state = po.getProperty ("stato", "").toString();
    s.params = po.getProperty ("parametri", "").toString();
    s.bypass = (bool) po.getProperty ("bypass", false);
    s.disabled = (bool) po.getProperty ("disattivato", false);
    auto a = po.getProperty ("variante", {});
    if (a.isObject())
    {
        s.alt.platform = a.getProperty ("sistema", "").toString();
        s.alt.id = a.getProperty ("id", "").toString();
        s.alt.name = a.getProperty ("nome", "").toString();
        s.alt.state = a.getProperty ("stato", "").toString();
    }
    return s;
}

static var eqToVar (const EqSettings& e)
{
    auto* o = new DynamicObject();
    o->setProperty ("attivo", e.enabled);
    o->setProperty ("stile", e.style);
    o->setProperty ("posizione", e.position);
    o->setProperty ("bassi", e.lowDb);
    o->setProperty ("medi", e.midDb);
    o->setProperty ("alti", e.highDb);
    o->setProperty ("freq_medi", e.midFreq);
    Array<var> bands;
    for (auto& b : e.bands)
    {
        auto* bo = new DynamicObject();
        bo->setProperty ("on", b.on);
        bo->setProperty ("tipo", b.type);
        bo->setProperty ("freq", b.freq);
        bo->setProperty ("db", b.gainDb);
        bo->setProperty ("q", b.q);
        bo->setProperty ("pendenza", b.slope);
        bands.add (var (bo));
    }
    o->setProperty ("punti", bands);
    return var (o);
}

static void eqFromVar (const var& v, EqSettings& e)
{
    if (! v.isObject()) return;
    e.enabled = (bool) v.getProperty ("attivo", false);
    e.style = jlimit (0, 1, (int) v.getProperty ("stile", 0));
    e.position = jlimit (0, kSlots, (int) v.getProperty ("posizione", 0));
    e.lowDb = jlimit (-18.0f, 18.0f, (float) v.getProperty ("bassi", 0.0));
    e.midDb = jlimit (-18.0f, 18.0f, (float) v.getProperty ("medi", 0.0));
    e.highDb = jlimit (-18.0f, 18.0f, (float) v.getProperty ("alti", 0.0));
    e.midFreq = jlimit (200.0f, 5000.0f, (float) v.getProperty ("freq_medi", 1000.0));
    if (auto* bands = v.getProperty ("punti", {}).getArray())
        for (int i = 0; i < jmin (5, bands->size()); ++i)
        {
            auto& bo = bands->getReference (i);
            auto& b = e.bands[(size_t) i];
            b.on = (bool) bo.getProperty ("on", false);
            b.type = jlimit (0, 4, (int) bo.getProperty ("tipo", 1));
            b.freq = jlimit (20.0f, 20000.0f, (float) bo.getProperty ("freq", 1000.0));
            b.gainDb = jlimit (-24.0f, 24.0f, (float) bo.getProperty ("db", 0.0));
            b.q = jlimit (0.1f, 18.0f, (float) bo.getProperty ("q", 1.0));
            b.slope = jlimit (12, 48, (int) bo.getProperty ("pendenza", 12) / 12 * 12);
        }
}

static var wideToVar (const StereoWidth& w)
{
    auto* o = new DynamicObject();
    o->setProperty ("largo", w.width);
    o->setProperty ("bassi_mono", w.bassMono);
    o->setProperty ("bassi_freq", w.bassFreq);
    o->setProperty ("apri", w.spread);
    return var (o);
}

static StereoWidth wideFromVar (const var& v)
{
    StereoWidth w;
    if (! v.isObject()) return w;
    w.width = jlimit (0.0f, 2.0f, (float) v.getProperty ("largo", 1.0));
    w.bassMono = (bool) v.getProperty ("bassi_mono", false);
    w.bassFreq = jlimit (40.0f, 400.0f, (float) v.getProperty ("bassi_freq", 120.0));
    w.spread = jlimit (0.0f, 1.0f, (float) v.getProperty ("apri", 0.0));
    return w;
}

var Project::trackSettingsToVar (const Track& t)
{
    auto* to = new DynamicObject();
    to->setProperty ("nome", t.name);
    to->setProperty ("midi", t.midi);
    to->setProperty ("stereo", t.stereo);
    to->setProperty ("ingresso", t.input);
    to->setProperty ("midi_dispositivo", t.midiDevice);
    to->setProperty ("midi_canale", t.midiChannel);
    to->setProperty ("midi_uscita", t.midiOutDevice);
    to->setProperty ("uscita", t.output);
    to->setProperty ("anche_master", t.toMaster);
    to->setProperty ("rec", t.arm);
    to->setProperty ("mute", t.mute);
    to->setProperty ("solo", t.solo);
    to->setProperty ("ascolto", t.monitor);
    to->setProperty ("volume_db", t.volumeDb);
    to->setProperty ("pan", t.pan);
    to->setProperty ("ritorno_db", t.returnDb);
    to->setProperty ("ritorno_bloccato", t.returnLock);
    to->setProperty ("pagina", t.page);
    to->setProperty ("colore", t.colour);
    to->setProperty ("icona", t.icon);
    to->setProperty ("effetto", t.fx);
    to->setProperty ("effetto_id", t.fxId);
    Array<var> sd;
    for (auto& m : t.sends)
    {
        auto* so = new DynamicObject();
        so->setProperty ("effetto", m.fxId);
        so->setProperty ("db", m.db);
        so->setProperty ("pre", m.pre);
        sd.add (var (so));
    }
    to->setProperty ("mandate", sd);
    Array<var> mx;
    for (auto m : t.matrix) mx.add (m);
    to->setProperty ("matrice", mx);
    Array<var> bl;
    for (auto b : t.balance) bl.add (b);
    to->setProperty ("bilanciamento", bl);
    Array<var> pl;
    for (auto& p : t.plugins) pl.add (slotToVar (p));
    to->setProperty ("plugin", pl);
    to->setProperty ("eq", eqToVar (t.eq));
    to->setProperty ("larghezza", wideToVar (t.wide));
    to->setProperty ("disattivata", t.off);
    to->setProperty ("ridotta_timeline", t.smallRow);
    if (t.fx) to->setProperty ("return_v31", true);          // da qui in poi la riga sta come l'hai lasciata
    to->setProperty ("ridotta_mixer", t.smallStrip);
    to->setProperty ("era_muta", t.mutedBefore);
    return var (to);
}

void Project::trackSettingsFromVar (const var& t, Track& tk, bool volumes, bool plugins, bool routing)
{
    if (routing)
    {
        tk.name = t.getProperty ("nome", tk.name).toString();
        tk.midi = (bool) t.getProperty ("midi", false);
        tk.stereo = (bool) t.getProperty ("stereo", false);
        tk.input = (int) t.getProperty ("ingresso", -1);
        tk.midiDevice = t.getProperty ("midi_dispositivo", "").toString();
        tk.midiChannel = jlimit (0, 16, (int) t.getProperty ("midi_canale", 0));
        tk.midiOutDevice = t.getProperty ("midi_uscita", "").toString();
        tk.output = (int) t.getProperty ("uscita", -1);
        tk.toMaster = (bool) t.getProperty ("anche_master", false);
        tk.arm = (bool) t.getProperty ("rec", false);
        tk.monitor = (bool) t.getProperty ("ascolto", false);
        tk.page = jmax (0, (int) t.getProperty ("pagina", 0));
        tk.colour = jlimit (0, 99, (int) t.getProperty ("colore", 0));
        tk.icon = t.getProperty ("icona", "").toString();
        tk.fx = (bool) t.getProperty ("effetto", false);
        tk.fxId = (int) t.getProperty ("effetto_id", 0);
        tk.off = (bool) t.getProperty ("disattivata", false);
        tk.smallRow = (bool) t.getProperty ("ridotta_timeline", false) || (tk.fx && ! t.hasProperty ("return_v31"));   // nei progetti di prima gli effetti condivisi partono chiusi
        tk.smallStrip = (bool) t.getProperty ("ridotta_mixer", false);
    }
    if (volumes)
    {
        tk.mute = (bool) t.getProperty ("mute", false);
        tk.solo = (bool) t.getProperty ("solo", false);
        tk.mutedBefore = (bool) t.getProperty ("era_muta", false);
        tk.wide = wideFromVar (t.getProperty ("larghezza", {}));
        tk.volumeDb = jlimit (-60.0f, 12.0f, (float) t.getProperty ("volume_db", 0.0));
        tk.pan = jlimit (-1.0f, 1.0f, (float) t.getProperty ("pan", 0.0));
        tk.returnDb = jlimit (-12.0f, 12.0f, (float) t.getProperty ("ritorno_db", 0.0));
        tk.returnLock = (bool) t.getProperty ("ritorno_bloccato", false);
        if (auto* sd = t.getProperty ("mandate", {}).getArray())
        {
            tk.sends.clear();
            for (auto& m : *sd)
                tk.sends.push_back ({ (int) m.getProperty ("effetto", 0), jlimit (-100.0f, 6.0f, (float) m.getProperty ("db", -100.0)),
                                      (bool) m.getProperty ("pre", true) });
        }
        tk.balance.clear();
        if (auto* bl = t.getProperty ("bilanciamento", {}).getArray())
            for (auto& b : *bl) tk.balance.push_back (jlimit (-1.0f, 1.0f, (float) b));
        if (auto* mx = t.getProperty ("matrice", {}).getArray())
        {
            tk.matrix.clear();
            for (auto& m : *mx) tk.matrix.push_back (jlimit (-100.0f, 12.0f, (float) m));
        }
    }
    if (plugins)
    {
        if (auto* pl = t.getProperty ("plugin", {}).getArray())
            for (int i = 0; i < kSlots; ++i)
                tk.plugins[(size_t) i] = i < pl->size() ? slotFromVar (pl->getReference (i)) : PluginSlot();
        eqFromVar (t.getProperty ("eq", {}), tk.eq);
    }
}

void Project::setupTrackForMode (Track& t, int index) const
{
    t.input = index;
    if (mode == Mode::Bridge)
    {
        t.output = index;          // In N -> catena -> Out N
        t.monitor = true;
        t.arm = true;
    }
    else if (mode == Mode::Rehearsal)
    {
        t.output = -1;
        t.monitor = true;
        // di partenza la traccia va a tutte le uscite controllate
        for (auto& o : outputs)
        {
            const int last = o.first + (o.stereo ? 1 : 0);
            if ((int) t.matrix.size() <= last) t.matrix.resize ((size_t) last + 1, -100.0f);
            t.matrix[(size_t) o.first] = 0.0f;
            if (o.stereo) t.matrix[(size_t) o.first + 1] = 0.0f;
        }
        t.page = currentPage;
    }
    else
    {
        t.output = -1;
        t.monitor = false;
    }
}

//==============================================================================
bool Project::saveTo (const File& target, bool backup) const
{
    auto* o = new DynamicObject();
    o->setProperty ("senza_nome", untitled);
    if (backup)
    {
        // il backup sta altrove: ricorda dove sono il progetto e le registrazioni
        o->setProperty ("cartella_progetto", folder.getFullPathName());
        o->setProperty ("nome_progetto", name);
    }
    o->setProperty ("formato", "PeppeDaw");
    o->setProperty ("programma", APP_NAME);
    o->setProperty ("versione", 3);
    o->setProperty ("modalita", (int) mode);
    o->setProperty ("modalita_base", (int) homeMode);
    o->setProperty ("frequenza", sampleRate);
    o->setProperty ("bit", bits);
    o->setProperty ("take", takeCounter);
    o->setProperty ("master_db", masterDb);
    o->setProperty ("master_larghezza", wideToVar (masterWide));
    if (otherMasterSet) o->setProperty ("altro_master_db", otherMasterDb);
    o->setProperty ("master_out", masterOut);
    o->setProperty ("ascolto_out", monitorOut);
    o->setProperty ("master_modo", masterMode);
    o->setProperty ("play_silenzia_live", silenceLiveOnPlay);
    o->setProperty ("rec_modo", recMode);
    o->setProperty ("riascolto_out", listenOut);
    o->setProperty ("riascolto_db", listenDb);
    o->setProperty ("riascolto_altra_scheda", listenOnOtherDevice);
    o->setProperty ("riascolto_tipo", listenDeviceType);
    o->setProperty ("riascolto_scheda", listenDeviceName);
    o->setProperty ("soundcheck_altre", soundcheckOthers);
    Array<var> unl;
    for (bool b : pairUnlinked) unl.add (b);
    o->setProperty ("coppie_sbloccate", unl);
    Array<var> outs;
    for (auto& od : outputs)
    {
        auto* oo = new DynamicObject();
        oo->setProperty ("primo", od.first);
        oo->setProperty ("stereo", od.stereo);
        oo->setProperty ("volume_db", od.volDb);
        oo->setProperty ("nome", od.name);
        oo->setProperty ("bloccata", od.locked);
        outs.add (var (oo));
    }
    o->setProperty ("uscite", outs);
    o->setProperty ("prossimo_effetto", nextFxId);
    o->setProperty ("plugin_live", liveSnapshot);
    Array<var> pg;
    for (auto& s : pages) pg.add (s);
    o->setProperty ("pagine", pg);
    o->setProperty ("tracce_pagina", tracksPerPage);
    o->setProperty ("pagina_attiva", currentPage);
    o->setProperty ("pagina_tutte", pageAll);
    o->setProperty ("vista_sala", rehearsalView);
    o->setProperty ("vista_uscita", viewOutPair);
    o->setProperty ("studio_ascolto", studioListenOut);
    o->setProperty ("bpm", bpm);
    o->setProperty ("tempo_num", sigNum);
    o->setProperty ("tempo_den", sigDen);
    o->setProperty ("metro_play", metroPlay);
    o->setProperty ("metro_rec", metroRec);
    o->setProperty ("metro_db", metroDb);
    o->setProperty ("metro_out", metroOut);
    o->setProperty ("conteggio", countIn);
    o->setProperty ("battute", showBars);
    o->setProperty ("griglia_blocca", gridSnap);
    o->setProperty ("griglia_passo", gridDiv);
    o->setProperty ("loop", loopOn);
    o->setProperty ("loop_inizio", (int64) loopStart);
    o->setProperty ("loop_fine", (int64) loopEnd);
    o->setProperty ("vista", viewMode);
    o->setProperty ("divisione", splitRatio);

    Array<var> mk;
    for (auto& m : markers)
    {
        auto* mo = new DynamicObject();
        mo->setProperty ("nome", m.name);
        mo->setProperty ("pos", (int64) m.pos);
        mk.add (var (mo));
    }
    o->setProperty ("marker", mk);

    Array<var> tr;
    for (auto& t : tracks)
    {
        auto tv = trackSettingsToVar (t);
        Array<var> cl;
        for (auto& c : t.clips)
        {
            auto* co = new DynamicObject();
            co->setProperty ("file", c.file);
            if (c.fxFile.isNotEmpty()) co->setProperty ("file_fx", c.fxFile);
            co->setProperty ("inizio", (int64) c.start);
            co->setProperty ("durata", (int64) c.length);
            co->setProperty ("offset", (int64) c.offset);
            co->setProperty ("fade_in", (int64) c.fadeIn);
            co->setProperty ("fade_out", (int64) c.fadeOut);
            if (c.gainDb != 0.0f) co->setProperty ("gain", c.gainDb);
            co->setProperty ("midi", c.midi);
            if (c.cleanFile.isNotEmpty())
            {
                co->setProperty ("pulita", c.cleanFile);
                co->setProperty ("pulita_sposta", (int64) c.cleanShift);
                co->setProperty ("pulita_da", (int64) c.cleanFrom);
                co->setProperty ("pulita_a", (int64) c.cleanTo);
            }
            cl.add (var (co));
        }
        tv.getDynamicObject()->setProperty ("registrazioni", cl);
        tv.getDynamicObject()->setProperty ("pulisci_acceso", t.cleanOn);
        if (t.other.set)
        {
            auto* oo = new DynamicObject();
            oo->setProperty ("volume_db", t.other.volumeDb);
            oo->setProperty ("pan", t.other.pan);
            oo->setProperty ("mute", t.other.mute);
            oo->setProperty ("solo", t.other.solo);
            oo->setProperty ("era_muta", t.other.mutedBefore);
            tv.getDynamicObject()->setProperty ("altro_mix", var (oo));
        }
        if (t.cleanSetup.isNotEmpty()) tv.getDynamicObject()->setProperty ("pulisci", t.cleanSetup);
        tr.add (tv);
    }
    o->setProperty ("tracce", tr);
    folder.createDirectory();
    audioFolder().createDirectory();
    target.getParentDirectory().createDirectory();
    // salvataggio sicuro: prima un file temporaneo, poi la sostituzione
    TemporaryFile tmp (target);
    if (! tmp.getFile().replaceWithText (JSON::toString (var (o)))) return false;
    return tmp.overwriteTargetFileWithTemporary();
}

bool Project::load (const File& f, Project& out)
{
    auto v = JSON::parse (f.loadFileAsString());
    if (! v.isObject() || v.getProperty ("formato", "").toString() != "PeppeDaw") return false;
    const int ver = (int) v.getProperty ("versione", 1);
    Project p;
    p.folder = f.getParentDirectory();
    p.name = f.getFileNameWithoutExtension();
    if (v.hasProperty ("cartella_progetto"))
    {
        p.folder = File (v.getProperty ("cartella_progetto", "").toString());
        p.name = v.getProperty ("nome_progetto", p.name).toString();
    }
    p.untitled = (bool) v.getProperty ("senza_nome", false);
    // i progetti di Peppe Daw (versioni 1 e 2) si aprono in Studio
    p.mode = (Mode) jlimit (0, 2, (int) v.getProperty ("modalita", 2));
    p.homeMode = (Mode) jlimit (0, 2, (int) v.getProperty ("modalita_base", (int) p.mode));
    p.sampleRate = (double) v.getProperty ("frequenza", 48000.0);
    p.bits = (int) v.getProperty ("bit", 24);
    p.takeCounter = (int) v.getProperty ("take", 0);
    p.masterDb = (float) v.getProperty ("master_db", 0.0);
    p.masterWide = wideFromVar (v.getProperty ("master_larghezza", {}));
    p.otherMasterSet = v.hasProperty ("altro_master_db");
    p.otherMasterDb = (float) v.getProperty ("altro_master_db", 0.0);
    p.masterOut = (int) v.getProperty ("master_out", 0);
    p.monitorOut = (int) v.getProperty ("ascolto_out", -1);
    p.masterMode = jlimit (0, 2, (int) v.getProperty ("master_modo", 1));
    p.silenceLiveOnPlay = (bool) v.getProperty ("play_silenzia_live", false);
    p.recMode = jlimit (0, 2, (int) v.getProperty ("rec_modo", 0));
    p.listenOut = jmax (0, (int) v.getProperty ("riascolto_out", 0));
    p.listenDb = (float) v.getProperty ("riascolto_db", 0.0);
    p.listenOnOtherDevice = (bool) v.getProperty ("riascolto_altra_scheda", false);
    p.listenDeviceType = v.getProperty ("riascolto_tipo", "").toString();
    p.listenDeviceName = v.getProperty ("riascolto_scheda", "").toString();
    p.soundcheckOthers = jlimit (0, 1, (int) v.getProperty ("soundcheck_altre", 0));
    if (auto* unl = v.getProperty ("coppie_sbloccate", {}).getArray())
        for (auto& b : *unl) p.pairUnlinked.push_back ((bool) b);
    if (auto* pg = v.getProperty ("pagine", {}).getArray())
        for (auto& s : *pg) p.pages.add (s.toString());
    p.tracksPerPage = jlimit (0, 999, (int) v.getProperty ("tracce_pagina", 0));
    if (auto* outs = v.getProperty ("uscite", {}).getArray())
        for (auto& od : *outs)
            p.outputs.push_back ({ jmax (0, (int) od.getProperty ("primo", 0)), (bool) od.getProperty ("stereo", true),
                                   jlimit (-60.0f, 12.0f, (float) od.getProperty ("volume_db", 0.0)), od.getProperty ("nome", "").toString(), (bool) od.getProperty ("bloccata", false) });
    p.nextFxId = jmax (1, (int) v.getProperty ("prossimo_effetto", 1));
    p.liveSnapshot = v.getProperty ("plugin_live", "").toString();
    p.currentPage = jmax (0, (int) v.getProperty ("pagina_attiva", 0));
    p.pageAll = (bool) v.getProperty ("pagina_tutte", true);
    p.rehearsalView = jlimit (0, 2, (int) v.getProperty ("vista_sala", 0));
    p.viewOutPair = jmax (0, (int) v.getProperty ("vista_uscita", 0));
    p.studioListenOut = jmax (0, (int) v.getProperty ("studio_ascolto", 0));
    p.bpm = jlimit (20.0, 400.0, (double) v.getProperty ("bpm", 120.0));
    p.sigNum = jlimit (1, 32, (int) v.getProperty ("tempo_num", 4));
    p.sigDen = jlimit (1, 32, (int) v.getProperty ("tempo_den", 4));
    p.metroPlay = (bool) v.getProperty ("metro_play", false);
    p.metroRec = (bool) v.getProperty ("metro_rec", true);
    p.metroDb = (float) v.getProperty ("metro_db", -6.0);
    p.metroOut = (int) v.getProperty ("metro_out", -1);
    p.countIn = (int) v.getProperty ("conteggio", 0);
    p.showBars = (bool) v.getProperty ("battute", true);
    p.gridSnap = (bool) v.getProperty ("griglia_blocca", false);
    p.gridDiv = jlimit (0, 4, (int) v.getProperty ("griglia_passo", 2));
    p.loopOn = (bool) v.getProperty ("loop", false);
    p.loopStart = (int64) v.getProperty ("loop_inizio", 0);
    p.loopEnd = (int64) v.getProperty ("loop_fine", 0);
    p.viewMode = jlimit (0, 3, (int) v.getProperty ("vista", 0));
    p.splitRatio = jlimit (0.15f, 0.85f, (float) v.getProperty ("divisione", 0.55));

    if (auto* mk = v.getProperty ("marker", {}).getArray())
        for (auto& m : *mk)
            p.markers.push_back ({ m.getProperty ("nome", "Marker").toString(), (int64) m.getProperty ("pos", 0) });

    if (auto* tr = v.getProperty ("tracce", {}).getArray())
        for (auto& t : *tr)
        {
            Track tk;
            trackSettingsFromVar (t, tk, true, true, true);
            tk.cleanOn = (bool) t.getProperty ("pulisci_acceso", false);
            if (const auto ov = t.getProperty ("altro_mix", {}); ov.isObject())
                tk.other = { jlimit (-60.0f, 12.0f, (float) ov.getProperty ("volume_db", 0.0)), jlimit (-1.0f, 1.0f, (float) ov.getProperty ("pan", 0.0)),
                             (bool) ov.getProperty ("mute", false), (bool) ov.getProperty ("solo", false), (bool) ov.getProperty ("era_muta", false), true };
            tk.cleanSetup = t.getProperty ("pulisci", "").toString();
            if (ver < 3) tk.monitor = (bool) t.getProperty ("ascolto", false);
            if (auto* cl = t.getProperty ("registrazioni", {}).getArray())
                for (auto& c : *cl)
                {
                    Clip ck;
                    ck.file = c.getProperty ("file", "").toString();
                    ck.fxFile = c.getProperty ("file_fx", "").toString();
                    ck.start = (int64) c.getProperty ("inizio", 0);
                    ck.length = (int64) c.getProperty ("durata", 0);
                    ck.offset = (int64) c.getProperty ("offset", 0);
                    ck.fadeIn = (int64) c.getProperty ("fade_in", 0);
                    ck.fadeOut = (int64) c.getProperty ("fade_out", 0);
                    ck.gainDb = (float) c.getProperty ("gain", 0.0);
                    ck.midi = (bool) c.getProperty ("midi", false);
                    ck.cleanFile = c.getProperty ("pulita", "").toString();
                    ck.cleanShift = (int64) c.getProperty ("pulita_sposta", 0);
                    ck.cleanFrom = (int64) c.getProperty ("pulita_da", 0);
                    ck.cleanTo = (int64) c.getProperty ("pulita_a", 0);
                    if (ck.cleanFile.isNotEmpty() && ! p.folder.getChildFile (ck.cleanFile).existsAsFile()) ck.cleanFile = {};
                    if (p.folder.getChildFile (ck.file).existsAsFile() && ck.length > 0) tk.clips.push_back (ck);
                }
            p.tracks.push_back (tk);
        }

    // progetti Rehearsal della V5: le uscite controllate si ricavano dai livelli usati
    if (p.homeMode == Mode::Rehearsal && p.outputs.empty())
    {
        int maxCh = 1;
        for (auto& t : p.tracks)
            for (int c = 0; c < (int) t.matrix.size(); ++c)
                if (t.matrix[(size_t) c] > -99.0f) maxCh = jmax (maxCh, c);
        for (int pr = 0; pr * 2 <= maxCh; ++pr)
        {
            if (p.isLinked (pr)) p.outputs.push_back ({ pr * 2, true, 0.0f });
            else { p.outputs.push_back ({ pr * 2, false, 0.0f }); p.outputs.push_back ({ pr * 2 + 1, false, 0.0f }); }
        }
    }
    out = p;
    return true;
}
