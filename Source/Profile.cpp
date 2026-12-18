#include "Profile.h"

juce::var Profile::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("formato", "PeppeAntiFeedback");
    o->setProperty ("versione", 1);
    o->setProperty ("nome", name);
    juce::Array<juce::var> arr;
    for (auto& n : notches)
    {
        auto* no = new juce::DynamicObject();
        no->setProperty ("freq", n.freq);
        no->setProperty ("db", n.depthDb);
        no->setProperty ("q", n.q);
        no->setProperty ("origine", (int) n.source);
        no->setProperty ("conteggio", n.count);
        no->setProperty ("bisogno_db", n.needDb);
        no->setProperty ("picco_db", n.peakDb);
        arr.add (juce::var (no));
    }
    o->setProperty ("notch", arr);

    auto* lo = new juce::DynamicObject();
    lo->setProperty ("preset", preset);
    lo->setProperty ("sensibilita", live.sensitivity);
    lo->setProperty ("conferma_ms", live.confirmMs);
    lo->setProperty ("profondita_max", live.maxDepthDb);
    lo->setProperty ("filtri_live", live.numLive);
    lo->setProperty ("rilascio_s", live.releaseSec);
    lo->setProperty ("live_attivo", live.liveDetect);
    o->setProperty ("live", juce::var (lo));
    return juce::var (o);
}

Profile Profile::fromVar (const juce::var& v)
{
    Profile p;
    p.name = v.getProperty ("nome", "Senza nome").toString();
    if (auto* arr = v.getProperty ("notch", {}).getArray())
        for (auto& n : *arr)
        {
            NotchInfo ni;
            ni.freq = (float) n.getProperty ("freq", 1000.0);
            ni.depthDb = (float) n.getProperty ("db", -6.0);
            ni.q = (float) n.getProperty ("q", 14.4);
            ni.source = (NotchSource) juce::jlimit (0, 2, (int) n.getProperty ("origine", 2));
            ni.count = (int) n.getProperty ("conteggio", 1);
            ni.needDb = (float) n.getProperty ("bisogno_db", (double) ni.depthDb);
            ni.peakDb = (float) n.getProperty ("picco_db", 0.0);
            if (ni.freq > 20.0f && ni.freq < 24000.0f) p.notches.push_back (ni);
        }
    auto l = v.getProperty ("live", {});
    if (l.isObject())
    {
        p.preset = (int) l.getProperty ("preset", 1);
        p.live.sensitivity = (float) l.getProperty ("sensibilita", 50.0);
        p.live.confirmMs = (float) l.getProperty ("conferma_ms", 120.0);
        p.live.maxDepthDb = (float) l.getProperty ("profondita_max", -12.0);
        p.live.numLive = (int) l.getProperty ("filtri_live", 6);
        p.live.releaseSec = (float) l.getProperty ("rilascio_s", 15.0);
        p.live.liveDetect = (bool) l.getProperty ("live_attivo", true);
    }
    return p;
}

juce::String Profile::toJson() const { return juce::JSON::toString (toVar()); }

bool Profile::fromJson (const juce::String& json, Profile& out)
{
    auto v = juce::JSON::parse (json);
    if (! v.isObject() || v.getProperty ("formato", "").toString() != "PeppeAntiFeedback") return false;
    out = fromVar (v);
    return true;
}

juce::File ProfileManager::folder()
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("PeppeAntiFeedback").getChildFile ("Profili");
    f.createDirectory();
    return f;
}

juce::String ProfileManager::sanitize (const juce::String& name)
{
    auto s = juce::File::createLegalFileName (name.trim());
    return s.isEmpty() ? juce::String ("Profilo") : s;
}

juce::File ProfileManager::fileFor (const juce::String& name)
{
    return folder().getChildFile (sanitize (name) + ".paf");
}

juce::StringArray ProfileManager::list()
{
    juce::StringArray out;
    for (auto& f : folder().findChildFiles (juce::File::findFiles, false, "*.paf"))
        out.add (f.getFileNameWithoutExtension());
    out.sortNatural();
    return out;
}

bool ProfileManager::save (const Profile& p)
{
    return fileFor (p.name).replaceWithText (p.toJson());
}

bool ProfileManager::load (const juce::String& name, Profile& out)
{
    auto f = fileFor (name);
    if (! f.existsAsFile()) return false;
    if (! Profile::fromJson (f.loadFileAsString(), out)) return false;
    out.name = name;
    return true;
}

bool ProfileManager::rename (const juce::String& oldName, const juce::String& newName)
{
    Profile p;
    if (! load (oldName, p)) return false;
    auto dest = fileFor (newName);
    if (dest.exists() && dest != fileFor (oldName)) return false;
    p.name = sanitize (newName);
    if (! dest.replaceWithText (p.toJson())) return false;
    if (dest != fileFor (oldName)) fileFor (oldName).deleteFile();
    return true;
}

bool ProfileManager::remove (const juce::String& name) { return fileFor (name).deleteFile(); }

bool ProfileManager::exportTo (const juce::String& name, const juce::File& dest)
{
    auto src = fileFor (name);
    auto d = dest.hasFileExtension ("paf") ? dest : dest.withFileExtension ("paf");
    return src.existsAsFile() && src.copyFileTo (d);
}

juce::String ProfileManager::uniqueName (const juce::String& base)
{
    auto b = sanitize (base);
    if (! fileFor (b).exists()) return b;
    for (int i = 2; i < 1000; ++i)
    {
        auto n = b + " (" + juce::String (i) + ")";
        if (! fileFor (n).exists()) return n;
    }
    return b + " " + juce::String (juce::Random::getSystemRandom().nextInt (100000));
}

bool ProfileManager::importFrom (const juce::File& src, juce::String& importedName)
{
    Profile p;
    if (! Profile::fromJson (src.loadFileAsString(), p)) return false;
    auto base = p.name.isNotEmpty() ? p.name : src.getFileNameWithoutExtension();
    p.name = uniqueName (base);
    importedName = p.name;
    return save (p);
}
