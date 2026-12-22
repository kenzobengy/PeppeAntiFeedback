// Telecomando: cosa vede e cosa puo fare un tablet collegato (funzioni di ProjectView)
#include "ProjectView.h"
#include "Eq.h"
#include "EqEditor.h"
#include "Diag.h"

using namespace juce;

static var rnd (double v, double k = 100.0) { return std::round (v * k) / k; }

static double num (const var& v, const char* id, double lo, double hi, double def)
{
    if (! v.hasProperty (id)) return def;
    const double d = (double) v[id];
    return std::isfinite (d) ? jlimit (lo, hi, d) : def;
}

String ProjectView::remoteState()
{
    auto* o = new DynamicObject();
    var root (o);
    o->setProperty ("t", "s");
    o->setProperty ("n", project.untitled ? String ("Nuovo progetto") : project.name);
    o->setProperty ("mode", project.mode == Mode::Bridge ? "b" : project.mode == Mode::Rehearsal ? "r" : "s");
    o->setProperty ("master", rnd (project.masterDb));
    Array<var> tr;
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        auto& t = project.tracks[(size_t) i];
        auto* x = new DynamicObject();
        x->setProperty ("n", t.name);
        x->setProperty ("k", t.fx ? "f" : t.midi ? "m" : "a");
        x->setProperty ("v", rnd (t.volumeDb));
        x->setProperty ("co", t.fx ? 0 : t.colour);
        x->setProperty ("ic", look::iconFor (t));
        x->setProperty ("pg", t.page);
        x->setProperty ("ret", rnd (t.returnDb));
        x->setProperty ("lock", t.returnLock);
        x->setProperty ("m", t.mute);
        x->setProperty ("s", t.solo);
        x->setProperty ("r", t.arm);
        if (project.mode == Mode::Rehearsal)
        {
            Array<var> snd, fx, bal;
            for (auto& od : project.outputs) bal.add (rnd (od.stereo ? t.sendBal (od.first) : 0.0f));
            x->setProperty ("bal", bal);
            for (auto& od : project.outputs) snd.add (rnd (t.sendDb (od.first)));
            x->setProperty ("snd", snd);
            if (! t.fx)
                for (auto& f : project.tracks)
                    if (f.fx)
                    {
                        auto* m = t.findSend (f.fxId);
                        fx.add (Array<var> { f.fxId, rnd (m != nullptr ? m->db : -100.0f), m == nullptr || m->pre });
                    }
            x->setProperty ("fx", fx);
        }
        if (t.fx) x->setProperty ("fid", t.fxId);
        auto* e = new DynamicObject();
        e->setProperty ("on", t.eq.enabled);
        e->setProperty ("st", t.eq.style);
        e->setProperty ("sim", eqswitch::isSimple (t.eq));      // i tre pomelli bastano?
        e->setProperty ("pos", t.eq.position);
        Array<var> bands;
        for (auto& b : t.eq.bands) bands.add (Array<var> { b.on, b.type, rnd (b.freq, 10.0), rnd (b.gainDb), rnd (b.q, 1000.0), b.slope });
        e->setProperty ("b", bands);
        e->setProperty ("lo", rnd (t.eq.lowDb));
        e->setProperty ("mi", rnd (t.eq.midDb));
        e->setProperty ("hi", rnd (t.eq.highDb));
        e->setProperty ("mf", rnd (t.eq.midFreq, 10.0));
        x->setProperty ("eq", var (e));
        Array<var> pl;
        for (int s = 0; s < 4; ++s)
        {
            auto& p = t.plugins[(size_t) s];
            auto* q = new DynamicObject();
            q->setProperty ("n", p.activeId().isEmpty() ? String() : p.activeName());
            q->setProperty ("on", ! p.bypass);
            q->setProperty ("ok", engine.getPlugin (i, s) != nullptr);
            pl.add (var (q));
        }
        x->setProperty ("pl", pl);
        tr.add (var (x));
    }
    o->setProperty ("tr", tr);
    // pagine del mixer: si sfogliano dal telecomando senza cambiare quelle sul computer
    Array<var> pages;
    if (project.mode != Mode::Studio)
    {
        int n = project.pages.size();
        if (project.mode == Mode::Rehearsal) for (auto& t : project.tracks) n = jmax (n, t.page + 1);
        if (project.mode == Mode::Bridge ? n > 0 : n > 1) for (int i = 0; i < n; ++i) pages.add (project.pageName (i));
    }
    o->setProperty ("pg", pages);
    Array<var> out;
    if (project.mode == Mode::Rehearsal)
        for (auto& od : project.outputs)
            out.add (Array<var> { project.outputName (od), rnd (od.volDb), od.stereo,
                                  od.first + (od.stereo ? 1 : 0) < engine.getOutputNames().size() });
    o->setProperty ("out", out);
    Array<var> mk;
    for (auto& m : project.markers) mk.add (Array<var> { m.name, positionText (m.pos), rnd (m.pos / project.sampleRate) });
    o->setProperty ("mk", mk);
    o->setProperty ("play", engine.isPlaying());
    o->setProperty ("rec", engine.isRecording() || engine.isCounting());
    o->setProperty ("loop", project.loopOn);
    o->setProperty ("sc", engine.isSoundcheck());
    o->setProperty ("sr", project.sampleRate);
    return JSON::toString (root, true, 3);
}

String ProjectView::remoteLevels()
{
    auto* o = new DynamicObject();
    var root (o);
    o->setProperty ("t", "l");
    Array<var> l, c, out;
    for (int i = 0; i < (int) project.tracks.size(); ++i)
    {
        l.add (rnd (engine.getOutputLevel (i), 1000.0));
        c.add (engine.getClip (i) ? 1 : 0);
    }
    o->setProperty ("l", l);
    o->setProperty ("c", c);
    if (project.mode == Mode::Rehearsal)
        for (auto& od : project.outputs)
            out.add (rnd (jmax (engine.getChannelLevel (od.first), od.stereo ? engine.getChannelLevel (od.first + 1) : 0.0f), 1000.0));
    o->setProperty ("o", out);
    o->setProperty ("m", rnd (jmax (engine.getMasterLevel (0), engine.getMasterLevel (1)), 1000.0));
    const auto pos = engine.getPosition();
    const int sec = (int) (pos / project.sampleRate);
    o->setProperty ("p", (project.showBars ? positionText (pos) + "   " : String()) + String (sec / 60).paddedLeft ('0', 2) + ":" + String (sec % 60).paddedLeft ('0', 2));
    o->setProperty ("cpu", roundToInt (engine.getCpuLoad() * 100.0));
    o->setProperty ("x", engine.getXRuns());
    o->setProperty ("cnt", engine.isCounting() ? engine.countBeatsLeft() : 0);
    return JSON::toString (root, true, 3);
}

// esegue un comando; il testo restituito (se c'e) si mostra sul tablet
String ProjectView::remoteCommand (const var& v)
{
    const auto c = v["c"].toString();
    const bool rec = engine.isRecording() || engine.isCounting();

    // trasporto
    if (c == "play")
    {
        if (rec || engine.isPlaying()) return {};
        bPlay.onClick();
        return engine.isPlaying() ? String() : String::fromUTF8 ("Play non parte: controlla la scheda audio sul computer.");
    }
    if (c == "stop") { bStop.onClick(); return {}; }
    if (c == "start") { bStart.onClick(); return {}; }
    if (c == "rec")
    {
        if (rec) return {};
        const bool ok = engine.record();
        updateTransportButtons();
        return ok ? String() : String::fromUTF8 ("Nessuna traccia pronta: sul computer arma almeno una traccia (R rossa) con un ingresso scelto.");
    }
    if (c == "loop")
    {
        const bool on = (bool) v["v"];
        if (on && project.loopEnd <= project.loopStart && project.markers.size() < 2 && selEnd <= selStart)
            return "Per il loop servono due marker, oppure un tratto scelto sul computer.";
        bLoop.setToggleState (on, dontSendNotification);
        if (on && project.loopEnd > project.loopStart) { project.loopOn = true; markDirty(); repaint(); }   // stesso tratto di prima
        else toggleLoop();
        return {};
    }
    if (c == "marker")
    {
        const int i = (int) v["i"];
        if (! rec && isPositiveAndBelow (i, (int) project.markers.size())) { engine.setPosition (project.markers[(size_t) i].pos); repaint(); }
        return {};
    }
    if (c == "sc")
    {
        if (project.mode != Mode::Bridge) return {};
        if (rec) return "Prima ferma la registrazione.";
        applySoundcheck ((bool) v["v"]);
        return {};
    }
    if (c == "master") { project.masterDb = (float) num (v, "v", -60.0, 12.0, project.masterDb); return remoteTouched(); }
    if (c == "out")
    {
        const int i = (int) v["i"];
        if (! isPositiveAndBelow (i, (int) project.outputs.size()) || project.outputName (project.outputs[(size_t) i]) != v["n"].toString()) return {};
        project.outputs[(size_t) i].volDb = (float) num (v, "v", -60.0, 12.0, project.outputs[(size_t) i].volDb);
        return remoteTouched();
    }

    // comandi su una traccia: il nome deve combaciare (se nel frattempo le tracce sono cambiate si ignora)
    const int i = v.hasProperty ("i") ? (int) v["i"] : -1;
    if (! isPositiveAndBelow (i, (int) project.tracks.size())) return {};
    auto& t = project.tracks[(size_t) i];
    if (t.name != v["n"].toString()) return {};

    if (c == "vol") { t.volumeDb = (float) num (v, "v", -60.0, 12.0, t.volumeDb); return remoteTouched(); }
    if (c == "ret") { if (! t.returnLock) t.returnDb = (float) num (v, "v", -12.0, 12.0, t.returnDb); return remoteTouched(); }
    if (c == "mute") { t.mute = (bool) v["v"]; return remoteTouched(); }
    if (c == "solo") { if (t.solo != (bool) v["v"]) soloClick (i, false); return {}; }
    if (c == "clip") { engine.resetClip (i); return {}; }
    if (c == "snd") { mixer->setSend (i, (int) v["o"], (float) num (v, "v", -100.0, 6.0, -100.0)); return remoteTouched(); }
    if (c == "bal") { mixer->setBalance (i, (int) v["o"], (float) num (v, "v", -1.0, 1.0, 0.0)); return remoteTouched(); }
    if (c == "fx")
    {
        const int id = (int) v["f"];
        bool exists = false;
        for (auto& x : project.tracks) exists = exists || (x.fx && x.fxId == id);
        if (! exists || t.fx) return {};
        auto* m = t.findSend (id);
        mixer->setFxSend (i, id, (float) num (v, "v", -100.0, 6.0, m != nullptr ? m->db : -100.0f), v.hasProperty ("pre") ? ((bool) v["pre"] ? 1 : 0) : -1);
        return remoteTouched();
    }
    if (c == "eq")
    {
        auto& e = t.eq;
        if (v.hasProperty ("on")) e.enabled = (bool) v["on"];
        if (const int st = (int) num (v, "st", 0, 1, e.style); st != e.style)
        {
            if (st == 0) eqswitch::toPoints (e);
            else if (eqswitch::isSimple (e) || (bool) v["si"]) eqswitch::toKnobs (e, project.sampleRate);   // "si" = ha confermato la semplificazione
            else return {};
        }
        e.position = (int) num (v, "pos", 0, 4, e.position);
        e.lowDb = (float) num (v, "lo", -18, 18, e.lowDb);
        e.midDb = (float) num (v, "mi", -18, 18, e.midDb);
        e.highDb = (float) num (v, "hi", -18, 18, e.highDb);
        e.midFreq = (float) num (v, "mf", 200, 5000, e.midFreq);
        if (v.hasProperty ("b") && isPositiveAndBelow ((int) v["b"], 5))
        {
            auto& b = e.bands[(size_t) (int) v["b"]];
            if (v.hasProperty ("bon")) b.on = (bool) v["bon"];
            b.type = (int) num (v, "ty", 0, 4, b.type);
            b.freq = (float) num (v, "f", 20, 20000, b.freq);
            b.gainDb = (float) num (v, "g", -24, 24, b.gainDb);
            b.q = (float) num (v, "q", 0.1, 18, b.q);
            b.slope = jlimit (12, 48, (int) num (v, "sl", 12, 48, b.slope) / 12 * 12);
        }
        return remoteTouched();
    }

    // plugin
    const int s = v.hasProperty ("s") ? (int) v["s"] : -1;
    if (! isPositiveAndBelow (s, 4) || t.plugins[(size_t) s].activeName() != v["pn"].toString()) return {};
    if (c == "plon") { engine.setBypass (i, s, ! (bool) v["v"]); return remoteTouched(); }
    if (c == "par")
        if (auto* p = engine.getPlugin (i, s))
        {
            auto& ps = p->getParameters();
            const int k = (int) v["p"];
            if (! isPositiveAndBelow (k, ps.size())) return {};
            ps[k]->setValueNotifyingHost ((float) num (v, "v", 0, 1, ps[k]->getValue()));
            markDirty();
        }
    return {};
}

// motore e finestra del computer si aggiornano una volta sola per gruppo di comandi
String ProjectView::remoteTouched()
{
    remoteEngineStale = remoteUiStale = true;
    markDirty();
    return {};
}

void ProjectView::remoteFlushEngine()
{
    if (! remoteEngineStale) return;
    remoteEngineStale = false;
    engine.updateTrackFlags();
}

void ProjectView::remoteFlushUi()
{
    // se qualcuno sta usando il mouse sul computer si aspetta che lasci
    if (! remoteUiStale || ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return;
    remoteUiStale = false;
    modelChanged();
    mixer->syncOutputs();
    remoteSyncEqWindows();
}

void ProjectView::applySoundcheck (bool on)
{
    engine.setSoundcheck (on);
    bSoundcheck.setToggleState (on, dontSendNotification);
    banner.setVisible (on);
    if (on) banner.toFront (false);
    resized();
}

// valore scritto dal plugin, con l'unita di misura solo se manca
static String paramText (AudioProcessorParameter& p, float val)
{
    const auto t = p.getText (val, 32).trim(), l = p.getLabel().trim();
    return l.isEmpty() || t.endsWithIgnoreCase (l) ? t : t + " " + l;
}

String ProjectView::remoteParamList (int track, int slot, const StringArray& favourites)
{
    auto* p = engine.getPlugin (track, slot);
    if (p == nullptr || ! isPositiveAndBelow (track, (int) project.tracks.size())) return {};
    auto* o = new DynamicObject();
    var root (o);
    o->setProperty ("t", "pl");
    o->setProperty ("i", track);
    o->setProperty ("s", slot);
    o->setProperty ("pn", project.tracks[(size_t) track].plugins[(size_t) slot].activeName());
    Array<var> list;
    auto& ps = p->getParameters();
    for (int k = 0; k < jmin (4000, ps.size()); ++k)
    {
        auto* q = ps[k];
        const auto name = q->getName (48).trim();
        if (name.isEmpty()) continue;
        const float val = q->getValue();
        const int steps = q->isBoolean() ? 2 : q->isDiscrete() ? q->getNumSteps() : 0;
        list.add (Array<var> { k, name, rnd (val, 10000.0), paramText (*q, val),
                               steps > 1 && steps < 200 ? steps : 0, favourites.contains (String (k) + ":" + name) });
    }
    o->setProperty ("ps", list);
    return JSON::toString (root, true, 4);
}

String ProjectView::remoteParamChanges (int track, int slot, std::vector<float>& last)
{
    auto* p = engine.getPlugin (track, slot);
    if (p == nullptr) return {};
    auto& ps = p->getParameters();
    const bool first = last.size() != (size_t) ps.size();
    if (first) last.assign ((size_t) ps.size(), -1.0f);
    Array<var> ch;
    for (int k = 0; k < ps.size(); ++k)
    {
        const float val = ps[k]->getValue();
        if (std::abs (val - last[(size_t) k]) < 0.00005f) continue;
        last[(size_t) k] = val;
        if (! first && ch.size() < 400) ch.add (Array<var> { k, rnd (val, 10000.0), paramText (*ps[k], val) });
    }
    if (ch.isEmpty()) return {};
    auto* o = new DynamicObject();
    var root (o);
    o->setProperty ("t", "pc");
    o->setProperty ("i", track);
    o->setProperty ("s", slot);
    o->setProperty ("ch", ch);
    return JSON::toString (root, true, 4);
}
