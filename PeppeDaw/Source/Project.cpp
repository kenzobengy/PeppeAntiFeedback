#include "Project.h"

using namespace juce;

bool Project::save() const
{
    auto* o = new DynamicObject();
    o->setProperty ("formato", "PeppeDaw");
    o->setProperty ("versione", 1);
    o->setProperty ("nome", name);
    o->setProperty ("frequenza", sampleRate);
    o->setProperty ("bit", bits);
    o->setProperty ("take", takeCounter);
    Array<var> tr;
    for (auto& t : tracks)
    {
        auto* to = new DynamicObject();
        to->setProperty ("nome", t.name);
        to->setProperty ("ingresso", t.input);
        to->setProperty ("rec", t.arm);
        to->setProperty ("mute", t.mute);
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
    if (auto* tr = v.getProperty ("tracce", {}).getArray())
        for (auto& t : *tr)
        {
            Track tk;
            tk.name = t.getProperty ("nome", "Traccia").toString();
            tk.input = (int) t.getProperty ("ingresso", -1);
            tk.arm = (bool) t.getProperty ("rec", false);
            tk.mute = (bool) t.getProperty ("mute", false);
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
