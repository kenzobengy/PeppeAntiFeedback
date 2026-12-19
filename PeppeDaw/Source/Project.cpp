#include "Project.h"

using namespace juce;

bool Project::save() const
{
    auto* o = new DynamicObject();
    o->setProperty ("formato", "PeppeDaw");
    o->setProperty ("versione", 2);
    o->setProperty ("nome", name);
    o->setProperty ("frequenza", sampleRate);
    o->setProperty ("bit", bits);
    o->setProperty ("take", takeCounter);
    o->setProperty ("master_db", masterDb);
    o->setProperty ("master_out", masterOut);
    o->setProperty ("ascolto_out", monitorOut);
    o->setProperty ("bpm", bpm);
    o->setProperty ("tempo_num", sigNum);
    o->setProperty ("tempo_den", sigDen);
    o->setProperty ("metro_play", metroPlay);
    o->setProperty ("metro_rec", metroRec);
    o->setProperty ("metro_db", metroDb);
    o->setProperty ("metro_out", metroOut);
    o->setProperty ("conteggio", countIn);
    o->setProperty ("battute", showBars);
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
        auto* to = new DynamicObject();
        to->setProperty ("nome", t.name);
        to->setProperty ("ingresso", t.input);
        to->setProperty ("uscita", t.output);
        to->setProperty ("rec", t.arm);
        to->setProperty ("mute", t.mute);
        to->setProperty ("solo", t.solo);
        to->setProperty ("ascolto", t.monitor);
        to->setProperty ("volume_db", t.volumeDb);
        to->setProperty ("pan", t.pan);
        Array<var> pl;
        for (auto& p : t.plugins)
        {
            auto* po = new DynamicObject();
            po->setProperty ("id", p.id);
            po->setProperty ("nome", p.name);
            po->setProperty ("stato", p.state);
            po->setProperty ("bypass", p.bypass);
            pl.add (var (po));
        }
        to->setProperty ("plugin", pl);
        Array<var> cl;
        for (auto& c : t.clips)
        {
            auto* co = new DynamicObject();
            co->setProperty ("file", c.file);
            co->setProperty ("inizio", (int64) c.start);
            co->setProperty ("durata", (int64) c.length);
            cl.add (var (co));
        }
        to->setProperty ("registrazioni", cl);
        tr.add (var (to));
    }
    o->setProperty ("tracce", tr);
    folder.createDirectory();
    audioFolder().createDirectory();
    return projectFile().replaceWithText (JSON::toString (var (o)));
}

bool Project::load (const File& f, Project& out)
{
    auto v = JSON::parse (f.loadFileAsString());
    if (! v.isObject() || v.getProperty ("formato", "").toString() != "PeppeDaw") return false;
    Project p;
    p.folder = f.getParentDirectory();
    p.name = f.getFileNameWithoutExtension();
    p.sampleRate = (double) v.getProperty ("frequenza", 48000.0);
    p.bits = (int) v.getProperty ("bit", 24);
    p.takeCounter = (int) v.getProperty ("take", 0);
    p.masterDb = (float) v.getProperty ("master_db", 0.0);
    p.masterOut = (int) v.getProperty ("master_out", 0);
    p.monitorOut = (int) v.getProperty ("ascolto_out", -1);
    p.bpm = jlimit (20.0, 400.0, (double) v.getProperty ("bpm", 120.0));
    p.sigNum = jlimit (1, 32, (int) v.getProperty ("tempo_num", 4));
    p.sigDen = jlimit (1, 32, (int) v.getProperty ("tempo_den", 4));
    p.metroPlay = (bool) v.getProperty ("metro_play", false);
    p.metroRec = (bool) v.getProperty ("metro_rec", true);
    p.metroDb = (float) v.getProperty ("metro_db", -6.0);
    p.metroOut = (int) v.getProperty ("metro_out", -1);
    p.countIn = (int) v.getProperty ("conteggio", 0);
    p.showBars = (bool) v.getProperty ("battute", true);
    p.viewMode = jlimit (0, 3, (int) v.getProperty ("vista", 0));
    p.splitRatio = jlimit (0.15f, 0.85f, (float) v.getProperty ("divisione", 0.55));

    if (auto* mk = v.getProperty ("marker", {}).getArray())
        for (auto& m : *mk)
            p.markers.push_back ({ m.getProperty ("nome", "Marker").toString(), (int64) m.getProperty ("pos", 0) });

    if (auto* tr = v.getProperty ("tracce", {}).getArray())
        for (auto& t : *tr)
        {
            Track tk;
            tk.name = t.getProperty ("nome", "Traccia").toString();
            tk.input = (int) t.getProperty ("ingresso", -1);
            tk.output = (int) t.getProperty ("uscita", -1);
            tk.arm = (bool) t.getProperty ("rec", false);
            tk.mute = (bool) t.getProperty ("mute", false);
            tk.solo = (bool) t.getProperty ("solo", false);
            tk.monitor = (bool) t.getProperty ("ascolto", false);
            tk.volumeDb = (float) t.getProperty ("volume_db", 0.0);
            tk.pan = jlimit (-1.0f, 1.0f, (float) t.getProperty ("pan", 0.0));
            if (auto* pl = t.getProperty ("plugin", {}).getArray())
                for (int i = 0; i < jmin (4, pl->size()); ++i)
                {
                    auto& po = pl->getReference (i);
                    tk.plugins[(size_t) i].id = po.getProperty ("id", "").toString();
                    tk.plugins[(size_t) i].name = po.getProperty ("nome", "").toString();
                    tk.plugins[(size_t) i].state = po.getProperty ("stato", "").toString();
                    tk.plugins[(size_t) i].bypass = (bool) po.getProperty ("bypass", false);
                }
            if (auto* cl = t.getProperty ("registrazioni", {}).getArray())
                for (auto& c : *cl)
                {
                    Clip ck;
                    ck.file = c.getProperty ("file", "").toString();
                    ck.start = (int64) c.getProperty ("inizio", 0);
                    ck.length = (int64) c.getProperty ("durata", 0);
                    if (p.folder.getChildFile (ck.file).existsAsFile()) tk.clips.push_back (ck);
                }
            p.tracks.push_back (tk);
        }
    out = p;
    return true;
}
