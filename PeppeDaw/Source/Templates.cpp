#include "Templates.h"
#include "Lang.h"

using namespace juce;

Array<File> Templates::list (Mode mode)
{
    Array<File> out;
    for (auto& f : folder().findChildFiles (File::findFiles, false, "*.pmod"))
    {
        auto v = JSON::parse (f.loadFileAsString());
        if ((int) v.getProperty ("modalita", -1) == (int) mode) out.add (f);
    }
    out.sort();
    return out;
}

bool Templates::save (AudioEngine& engine, Project& p, const String& name, String& error)
{
    auto n = File::createLegalFileName (name.trim());
    if (n.isEmpty()) { error = TR ("Nome non valido"); return false; }
    engine.capturePluginStates();
    auto* o = new DynamicObject();
    o->setProperty ("formato", "PalcoDawModello");
    o->setProperty ("modalita", (int) p.mode);
    o->setProperty ("nome", name.trim());
    Array<var> tr;
    for (auto& t : p.tracks) tr.add (Project::trackSettingsToVar (t));
    o->setProperty ("tracce", tr);
    Array<var> unl;
    for (bool b : p.pairUnlinked) unl.add (b);
    o->setProperty ("coppie_sbloccate", unl);
    Array<var> outs;
    for (auto& od : p.outputs)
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
    o->setProperty ("master_db", p.masterDb);
    Array<var> pg;
    for (auto& s : p.pages) pg.add (s);
    o->setProperty ("pagine", pg);
    o->setProperty ("tracce_pagina", p.tracksPerPage);
    folder().createDirectory();
    if (! folder().getChildFile (n + ".pmod").replaceWithText (JSON::toString (var (o))))
    {
        error = "Impossibile scrivere il modello";
        return false;
    }
    return true;
}

static bool sameSlot (const PluginSlot& a, const PluginSlot& b)
{
    return a.activeId() == b.activeId() && a.disabled == b.disabled;
}

bool Templates::apply (AudioEngine& engine, Project& p, const File& f, What what, String& report)
{
    auto v = JSON::parse (f.loadFileAsString());
    auto* tr = v.getProperty ("tracce", {}).getArray();
    if (! v.isObject() || tr == nullptr) { report = "Modello non valido"; return false; }

    const bool vols = what != What::PluginsEq;
    const bool plugs = what != What::Volumes;
    const bool routing = what == What::All;

    // servono plugin diversi? allora breve dissolvenza per evitare i clic
    bool pluginChange = false;
    if (plugs)
        for (int i = 0; i < tr->size() && i < (int) p.tracks.size(); ++i)
        {
            Track tmp;
            Project::trackSettingsFromVar (tr->getReference (i), tmp, false, true, false);
            for (int s = 0; s < kSlots; ++s)
                if (! sameSlot (tmp.plugins[(size_t) s], p.tracks[(size_t) i].plugins[(size_t) s])) pluginChange = true;
        }
    if (routing && tr->size() > (int) p.tracks.size()) pluginChange = true;
    if (pluginChange) engine.fadeOutputs (true);

    // tracce in piu nel modello: vengono aggiunte
    if (routing)
        while ((int) p.tracks.size() < tr->size())
        {
            Track t;
            p.setupTrackForMode (t, (int) p.tracks.size());
            p.tracks.push_back (t);
            engine.addTrackChain();
        }

    int missing = 0;
    for (int i = 0; i < tr->size() && i < (int) p.tracks.size(); ++i)
    {
        auto& t = p.tracks[(size_t) i];
        const auto before = t.plugins;
        Project::trackSettingsFromVar (tr->getReference (i), t, vols, plugs, routing);
        if (! plugs) continue;
        for (int s = 0; s < kSlots; ++s)
        {
            auto& ps = t.plugins[(size_t) s];
            const bool same = sameSlot (ps, before[(size_t) s]);
            if (same && engine.getPlugin (i, s) != nullptr)
            {
                // stesso plugin: cambia solo lo stato, senza ricaricarlo
                if (ps.activeState().isNotEmpty())
                {
                    MemoryBlock mb;
                    if (mb.fromBase64Encoding (ps.activeState()))
                        engine.getPlugin (i, s)->setStateInformation (mb.getData(), (int) mb.getSize());
                }
                continue;
            }
            engine.unloadSlot (i, s);
            if (ps.activeId().isEmpty() || ps.disabled) continue;
            String err;
            if (! engine.loadSlot (i, s, err)) ++missing;
        }
    }
    if (vols && ! routing)
    {
        // volumi delle uscite e del master
        if (auto* outs = v.getProperty ("uscite", {}).getArray())
            for (int i = 0; i < outs->size() && i < (int) p.outputs.size(); ++i)
                if ((int) outs->getReference (i).getProperty ("primo", -1) == p.outputs[(size_t) i].first)
                    p.outputs[(size_t) i].volDb = jlimit (-60.0f, 12.0f, (float) outs->getReference (i).getProperty ("volume_db", 0.0));
    }
    if (vols) p.masterDb = jlimit (-60.0f, 12.0f, (float) v.getProperty ("master_db", p.masterDb));
    if (routing)
    {
        p.pairUnlinked.clear();
        if (auto* unl = v.getProperty ("coppie_sbloccate", {}).getArray())
            for (auto& b : *unl) p.pairUnlinked.push_back ((bool) b);
        p.pages.clear();
        if (auto* pg = v.getProperty ("pagine", {}).getArray())
            for (auto& s : *pg) p.pages.add (s.toString());
        p.tracksPerPage = jlimit (0, 999, (int) v.getProperty ("tracce_pagina", p.tracksPerPage));
        if (auto* outs = v.getProperty ("uscite", {}).getArray())
        {
            p.outputs.clear();
            for (auto& od : *outs)
                p.outputs.push_back ({ jmax (0, (int) od.getProperty ("primo", 0)), (bool) od.getProperty ("stereo", true),
                                       jlimit (-60.0f, 12.0f, (float) od.getProperty ("volume_db", 0.0)), od.getProperty ("nome", "").toString(), (bool) od.getProperty ("bloccata", false) });
        }
        for (auto& t : p.tracks) if (t.fx) p.nextFxId = jmax (p.nextFxId, t.fxId + 1);
    }
    engine.rebuild();
    if (pluginChange) engine.fadeOutputs (false);
    report = "Modello \"" + f.getFileNameWithoutExtension() + "\" richiamato.";
    if (missing > 0) report << "  Plugin non trovati su questo computer: " << missing;
    return true;
}

//==============================================================================
PluginDescription PluginPresets::describe (AudioProcessor& p)
{
    if (auto* i = dynamic_cast<AudioPluginInstance*> (&p)) return i->getPluginDescription();
    PluginDescription d;
    d.name = p.getName();
    return d;
}

File PluginPresets::folder (const String& plugin)
{
    return dawDocumentsFolder().getChildFile ("Preset plugin").getChildFile (File::createLegalFileName (plugin.trim()));
}

Array<File> PluginPresets::list (const String& plugin)
{
    auto out = folder (plugin).findChildFiles (File::findFiles, false, "*.ppreset");
    out.sort();
    return out;
}

bool PluginPresets::save (AudioProcessor& p, const String& name, String& error)
{
    const auto n = File::createLegalFileName (name.trim());
    if (n.isEmpty()) { error = TR ("Nome non valido"); return false; }
    const auto d = describe (p);
    MemoryBlock mb;
    p.getStateInformation (mb);
    auto* o = new DynamicObject();
    o->setProperty ("formato", "PalcoDawPresetPlugin");
    o->setProperty ("plugin", d.name);
    o->setProperty ("tipo", d.pluginFormatName);
    o->setProperty ("stato", mb.toBase64Encoding());
    o->setProperty ("parametri", PluginHost::snapshotParams (p));
    auto dir = folder (d.name);
    dir.createDirectory();
    if (! dir.getChildFile (n + ".ppreset").replaceWithText (JSON::toString (var (o)))) { error = TR ("Impossibile scrivere il preset"); return false; }
    return true;
}

bool PluginPresets::load (AudioProcessor& p, const File& f, String& error)
{
    const auto v = JSON::parse (f.loadFileAsString());
    const auto d = describe (p);
    MemoryBlock mb;
    if (v.getProperty ("plugin", {}).toString() != d.name) { error = TR ("Preset non valido"); return false; }
    if (v.getProperty ("tipo", {}).toString() == d.pluginFormatName && mb.fromBase64Encoding (v.getProperty ("stato", {}).toString()) && mb.getSize() > 0)
    {
        p.setStateInformation (mb.getData(), (int) mb.getSize());
        return true;
    }
    // stesso plugin in un altro formato (AU e VST3): si copiano i parametri per nome
    if (PluginHost::applyParams (p, v.getProperty ("parametri", {}).toString()) > 0) return true;
    error = TR ("Preset non valido");
    return false;
}
