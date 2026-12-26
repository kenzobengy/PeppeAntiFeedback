#include "OurPlugins.h"
#include "Style.h"
#include "Lang.h"
#include "Templates.h"
#include "Project.h"
#include "OurAmp.h"
#include "OurMidi.h"

using namespace juce;

static const char* kindIds[] = { "palco.dinamica", "palco.riverbero", "palco.delay", "palco.ronzio", "palco.stereo" };

PluginDescription OurPlugin::describe (Kind k)
{
    static const char* names[] = { "Dinamica", "Riverbero", "Echo / Delay", "Togli ronzio", "Stereo/Mono" };
    static const char* cats[] = { "Dynamics", "Reverb", "Delay", "Restoration", "Spatial" };
    PluginDescription d;
    d.name = d.descriptiveName = names[k]; d.pluginFormatName = formatName; d.category = cats[k];
    d.manufacturerName = "PalcoDaw"; d.version = "1"; d.fileOrIdentifier = kindIds[k];
    d.uniqueId = d.deprecatedUid = 0x50414c00 + (int) k; d.numInputChannels = d.numOutputChannels = 2;
    return d;
}

int OurFormat::kindOf (const PluginDescription& d)
{
    if (d.pluginFormatName != OurPlugin::formatName) return -1;
   #if ! PALCO_STUDIO_FREE
    if (d.fileOrIdentifier == OurAmp::id) return OurPlugin::numKinds;
    if (d.fileOrIdentifier == OurSf2::id) return OurPlugin::numKinds + 1;
    for (int i = 0; i < OurMidi::numKinds; ++i) if (d.fileOrIdentifier == OurMidi::ids[i]) return OurPlugin::numKinds + 2 + i;
   #endif
    for (int i = 0; i < OurPlugin::numKinds; ++i) if (d.fileOrIdentifier == kindIds[i]) return i;
    return -1;
}

void OurFormat::createPluginInstance (const PluginDescription& d, double sr, int block, PluginCreationCallback cb)
{
    const int k = kindOf (d);
    if (k < 0) { cb (nullptr, TR ("Questo effetto \xc3\xa8 di una versione pi\xc3\xb9 nuova di PalcoDaw")); return; }
   #if ! PALCO_STUDIO_FREE
    if (k == OurPlugin::numKinds) { auto a = std::make_unique<OurAmp>(); a->setRateAndBufferSizeDetails (sr, block); cb (std::move (a), {}); return; }
    if (k == OurPlugin::numKinds + 1) { auto a = std::make_unique<OurSf2>(); a->setRateAndBufferSizeDetails (sr, block); cb (std::move (a), {}); return; }
    if (k > OurPlugin::numKinds + 1) { auto a = std::make_unique<OurMidi> ((OurMidi::Kind) (k - OurPlugin::numKinds - 2)); a->setRateAndBufferSizeDetails (sr, block); cb (std::move (a), {}); return; }
   #endif
    auto p = std::make_unique<OurPlugin> ((OurPlugin::Kind) k);
    p->setRateAndBufferSizeDetails (sr, block);
    cb (std::move (p), {});
}

const std::vector<OurPlugin::Spec>& OurPlugin::specs (Kind k)
{
    // le soglie della Dinamica sono rispetto al livello suonato: lo trova "Adatta al segnale"
    static const std::vector<Spec> all[] = {
        { { "q", "Quanto", 0, 100, 50, 0, "" }, { "mix", "Mix", 0, 100, 100, 0, "%" }, { "out", "Uscita", -18, 18, 0, 0, "dB" },
          { "gate", "Gate", 0, 1, 1, 0, "on" }, { "gofs", "Soglia gate", -15, 15, 0, 0, "dB" }, { "grange", "Abbassa di", -40, 0, -12, 0, "dB" }, { "ghold", "Tenuta", 10, 600, 180, 150, "ms" }, { "grel", "Chiusura", 30, 1500, 250, 250, "ms" },
          { "lev", "Livellatore", 0, 1, 0, 0, "on" }, { "ldown", "Abbassa fino a", 0, 15, 5, 0, "dB" }, { "lup", "Alza fino a", 0, 6, 0, 0, "dB" },
          { "comp", "Compressore", 0, 1, 1, 0, "on" }, { "thr", "Soglia comp.", -12, 15, 2, 0, "dB" }, { "ratio", "Rapporto", 1, 10, 3, 3, ":1" }, { "atk", "Attacco", 1, 80, 8, 12, "ms" }, { "rel", "Rilascio", 30, 600, 120, 150, "ms" },
          { "lim", "Limiter", 0, 1, 1, 0, "on" }, { "ceil", "Tetto", -20, 0, -1, 0, "dB" },
          { "level", "Livello suonato", -60, 0, -22, 0, "dB" }, { "floor", "Fondo", -120, 0, -70, 0, "dB" } },
        { { "mix", "Mix", 0, 100, 20, 0, "%" }, { "time", "Durata", 0.2f, 8, 1.6f, 1.6f, "s" },
          { "size", "Stanza", 0, 100, 55, 0, "%" }, { "pre", "Ritardo iniziale", 0, 150, 25, 40, "ms" }, { "low", "Taglia bassi", 20, 1000, 220, 200, "Hz" }, { "high", "Taglia alti", 1500, 18000, 8000, 7000, "Hz" }, { "damp", "Coda scura", 0, 100, 40, 0, "%" }, { "width", "Larghezza", 0, 100, 100, 0, "%" } },
        { { "mix", "Mix", 0, 100, 25, 0, "%" }, { "fb", "Ripetizioni", 0, 90, 30, 0, "%" }, { "ms", "Tempo", 20, 1500, 375, 350, "ms" }, { "sync", "Segue il BPM", 0, 7, 3, 0, "sync" },
          { "ping", "Rimbalza S/D", 0, 1, 0, 0, "on" }, { "duck", "Si abbassa", 0, 100, 60, 0, "%" }, { "low", "Taglia bassi", 20, 1000, 250, 200, "Hz" }, { "high", "Taglia alti", 1000, 16000, 4500, 5000, "Hz" }, { "throw", "Solo con LANCIA", 0, 1, 0, 0, "on" } },
        { { "q", "Quanto", 0, 100, 100, 0, "%" } },
        { { "width", "Larghezza", 0, 200, 100, 0, "%" }, { "mono", "Uscita", 0, 3, 0, 0, "mono" }, { "bass", "Bassi in mono", 0, 1, 0, 0, "on" }, { "freq", "Sotto i", 40, 400, 120, 130, "Hz" } } };
    return all[k];
}

// gli stessi preset dell'app Android
static const std::map<String, std::map<String, float>>& presetsOf (OurPlugin::Kind k)
{
    auto D = [] (float range, float rel, float hold, float lev, float ldown, float comp, float thr, float ratio, float atk, float crel, float ceil) {
        return std::map<String, float> { { "gate", 1 }, { "gofs", 0 }, { "grange", range }, { "grel", rel }, { "ghold", hold }, { "lev", lev }, { "ldown", ldown }, { "lup", 0 }, { "comp", comp }, { "thr", thr }, { "ratio", ratio }, { "atk", atk }, { "rel", crel }, { "lim", 1 }, { "ceil", ceil }, { "q", 50 }, { "mix", 100 } }; };
    auto P = [] (float thr, float ratio, float atk, float rel, float q) { return std::map<String, float> { { "gate", 0 }, { "lev", 0 }, { "comp", 1 }, { "thr", thr }, { "ratio", ratio }, { "atk", atk }, { "rel", rel }, { "lim", 1 }, { "ceil", -3 }, { "q", q }, { "mix", 100 } }; };
    auto R = [] (float t, float s, float p, float l, float h, float d) { return std::map<String, float> { { "time", t }, { "size", s }, { "pre", p }, { "low", l }, { "high", h }, { "damp", d } }; };
    auto E = [] (float sync, float ms, float fb, float ping, float low, float high, float duck) { return std::map<String, float> { { "sync", sync }, { "ms", ms }, { "fb", fb }, { "ping", ping }, { "low", low }, { "high", high }, { "duck", duck } }; };
    static const std::map<String, std::map<String, float>> all[] = {
        { { "Voce", D (-12, 250, 180, 1, 5, 1, 2, 3, 8, 120, -1) }, { "Voce in sala piccola", D (-12, 300, 200, 1, 8, 1, 4, 2, 10, 140, -2) }, { "Voce che urla", D (-12, 250, 180, 1, 12, 1, 2, 3.5f, 5, 110, -3) },
          { "Acustico", D (-6, 500, 250, 0, 4, 1, 3, 2, 20, 180, -1) }, { "Chitarra", D (-10, 500, 250, 0, 4, 1, 4, 2, 20, 160, -1) }, { "Basso", D (-10, 500, 250, 0, 4, 1, 0, 4, 18, 140, -2) }, { "Panoramico batteria", D (-4, 700, 300, 0, 4, 1, 6, 2, 30, 220, -1) },
          { "Cassa", D (-20, 90, 50, 0, 4, 1, 4, 4, 25, 90, -1) }, { "Rullante", D (-20, 110, 60, 0, 4, 1, 4, 3.5f, 15, 100, -1) }, { "Tom", D (-20, 250, 120, 0, 4, 1, 4, 3, 20, 130, -1) }, { "Timpano", D (-15, 400, 180, 0, 4, 1, 4, 3, 20, 150, -1) }, { "Piatti", D (-4, 900, 300, 0, 4, 0, 8, 1.5f, 30, 250, -1) },
          { "Mandata: Batteria piena", P (-8, 6, 25, 120, 60) }, { "Mandata: Batteria esplosiva", P (-12, 10, 2, 80, 70) }, { "Mandata: Voce davanti", P (-10, 5, 5, 150, 55) }, { "Mandata: Basso solido", P (-8, 6, 15, 200, 55) }, { "Mandata: Colla", P (-2, 2, 30, 200, 50) } },
        { { "Voce", R (1.6f, 55, 25, 220, 8000, 40) }, { "Stanza piccola", R (0.6f, 20, 5, 150, 8500, 50) }, { "Sala", R (2.2f, 80, 20, 160, 7500, 50) }, { "Piastra", R (1.4f, 35, 0, 250, 12000, 15) }, { "Molla", R (1.8f, 15, 0, 300, 4500, 60) },
          { "Batteria", R (0.8f, 30, 8, 300, 9000, 40) }, { "Rullante", R (1.2f, 35, 12, 350, 10000, 30) }, { "Grande e lungo", R (4.5f, 100, 40, 200, 6500, 45) } },
        { { "Slapback", E (0, 110, 5, 0, 150, 5000, 0) }, { "Voce", E (3, 375, 30, 0, 250, 4500, 60) }, { "Assolo chitarra", E (2, 420, 38, 0, 200, 4800, 30) }, { "Ping-pong", E (3, 375, 45, 1, 200, 6000, 0) }, { "Nastro", E (0, 330, 50, 0, 180, 2800, 0) } },
        {},
        { { "Bassi al centro", { { "width", 100 }, { "mono", 0 }, { "bass", 1 }, { "freq", 120 } } }, { "Chitarra larga", { { "width", 145 }, { "mono", 0 }, { "bass", 0 }, { "freq", 120 } } } } };
    return all[k];
}
StringArray OurPlugin::presets (Kind k) { StringArray a; for (auto& [n, v] : presetsOf (k)) a.add (n); return a; }

static const float syncBeats[] = { 0, 1, 0.75f, 0.5f, 2.0f / 3.0f, 1.0f / 3.0f, 0.25f, 2 };
static const char* syncNames[] = { "Millisecondi / TAP", "1/4", "1/8 puntato", "1/8", "1/4 terzina", "1/8 terzina", "1/16", "1/2" };
static const char* monoNames[] = { "Stereo", "Mono", "Mono dal sinistro", "Mono dal destro" };

static String textOf (const OurPlugin::Spec& s, float v)
{
    const String u (s.unit);
    if (u == "on") return v > 0.5f ? TR ("Acceso") : TR ("Spento");
    if (u == "sync") return TR (syncNames[jlimit (0, 7, roundToInt (v))]);
    if (u == "mono") return TR (monoNames[jlimit (0, 3, roundToInt (v))]);
    if (u == "Hz") return v < 1000 ? String (roundToInt (v)) + " Hz" : String (v / 1000.0f, 1) + " kHz";
    if (u == "ms") return (v < 10 ? String (v, 1) : String (roundToInt (v))) + " ms";
    if (u == "%") return String (roundToInt (v)) + "%";
    if (u == "s") return String (v, 1) + " s";
    if (u == ":1") return String (v, 1) + ":1";
    if (u == "dB") return (v > 0.04f ? "+" : "") + String (std::abs (v) < 0.05f ? 0.0f : v, 1) + " dB";
    return String (roundToInt (v));
}

OurPlugin::OurPlugin (Kind k) : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo())), kind (k)
{
    for (auto& s : specs (k))
    {
        const String u (s.unit);
        NormalisableRange<float> r (s.min, s.max, u == "on" || u == "sync" || u == "mono" ? 1.0f : 0.0f);
        if (s.mid > 0) r.setSkewForCentre (s.mid);
        auto* p = new AudioParameterFloat (ParameterID (s.id, 1), s.name, r, s.def, AudioParameterFloatAttributes().withStringFromValueFunction ([&s] (float v, int) { return textOf (s, v); }));
        ps.push_back (p);
        addHostedParameter (std::unique_ptr<HostedAudioProcessorParameter> (p));
    }
    preset = k == hum || k == wide ? String() : String ("Voce");
}

AudioParameterFloat* OurPlugin::param (const char* id) const
{
    const auto& s = specs (kind);
    for (size_t i = 0; i < s.size(); ++i) if (std::strcmp (s[i].id, id) == 0) return ps[i];
    jassertfalse; return ps[0];
}
float OurPlugin::get (const char* id) const { return param (id)->get(); }
void OurPlugin::put (const char* id, float v) { auto* p = param (id); p->setValueNotifyingHost (p->convertTo0to1 (jlimit (p->range.start, p->range.end, v))); }

void OurPlugin::usePreset (const String& name)
{
    auto& all = presetsOf (kind);
    auto it = all.find (name);
    if (it == all.end()) return;
    for (auto& [id, v] : it->second) put (id.toRawUTF8(), v);
    preset = name;
}
bool OurPlugin::presetTouched() const
{
    auto& all = presetsOf (kind);
    auto it = all.find (preset);
    if (it == all.end()) return false;
    for (auto& [id, v] : it->second) if (std::abs (get (id.toRawUTF8()) - v) > 0.02f * jmax (1.0f, std::abs (v))) return true;
    return false;
}

void OurPlugin::prepareToPlay (double sr, int)
{
    rate = sr;
    if (kind == dyn) dynamics.prepare (sr);
    if (kind == rev) reverb.prepare (sr);
    if (kind == echo) delay.prepare (sr);
    if (kind == hum) remover.prepare (sr);
    if (kind == wide) widener.prepare (sr);
}
void OurPlugin::reset()
{
    if (kind == dyn) dynamics.reset();
    if (kind == rev) reverb.reset();
    if (kind == echo) delay.reset();
    if (kind == hum) remover.reset();
    if (kind == wide) widener.reset();
}

float OurPlugin::echoMs() const { const int s = jlimit (0, 7, roundToInt (get ("sync"))); return s == 0 ? get ("ms") : jlimit (1.0f, 2500.0f, (float) (60000.0 / jmax (20.0, bpm.load())) * syncBeats[s]); }

void OurPlugin::processBlock (AudioBuffer<float>& b, MidiBuffer&)
{
    const int n = b.getNumSamples();
    if (n == 0 || b.getNumChannels() < 2) return;
    float *l = b.getWritePointer (0), *r = b.getWritePointer (1);
    if (const int want = heardWant.load(); want > 0)
    {
        const int at = heardAt.load(), k = jmin (n, want - at);
        for (int i = 0; i < k; ++i) heard[(size_t) (at + i)] = kind == dyn ? (std::abs (l[i]) > std::abs (r[i]) ? l[i] : r[i]) : 0.5f * (l[i] + r[i]);
        if (k > 0) heardAt = at + k;
    }
    if (kind == dyn)
    {
        const float q = get ("q") / 50.0f, p = get ("level"), fl = get ("floor");
        ourfx::DynSet s;
        s.ahead = false;                                    // zero ritardo: va bene anche dal vivo
        s.gate = get ("gate") > 0.5f; s.gateThr = jmin (p - 14.0f, jmax (fl + 8.0f, p - 30.0f)) + get ("gofs"); s.gateRange = get ("grange"); s.gateHold = get ("ghold"); s.gateRel = get ("grel");
        s.lev = get ("lev") > 0.5f; s.levTarget = p + 3.0f; s.levDown = get ("ldown") * q; s.levUp = get ("lup") * jmin (1.0f, q);
        s.comp = get ("comp") > 0.5f; s.thr = p + get ("thr") - (q - 1.0f) * 4.0f; s.ratio = 1.0f + (get ("ratio") - 1.0f) * jmin (q, 2.0f); s.atk = get ("atk"); s.rel = get ("rel");
        s.lim = get ("lim") > 0.5f; s.ceil = get ("ceil"); s.out = get ("out"); s.mix = get ("mix") * 0.01f;
        dynamics.process (l, r, n, s);
        reduction = jmax (dynamics.reduction, reduction.load() * 0.9f); gateOpen = dynamics.gateOpen;
    }
    else if (kind == rev)
    {
        ourfx::RevSet s; s.mix = get ("mix") * 0.01f; s.time = get ("time"); s.size = get ("size") * 0.01f; s.pre = get ("pre"); s.lowCut = get ("low"); s.highCut = get ("high"); s.damp = get ("damp") * 0.01f; s.width = get ("width") * 0.01f;
        reverb.process (l, r, n, s);
    }
    else if (kind == echo)
    {
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto t = pos->getBpm()) bpm = *t;
        ourfx::EchoSet s; s.mix = get ("mix") * 0.01f; s.ms = echoMs(); s.feedback = get ("fb") * 0.01f; s.ping = get ("ping") > 0.5f; s.duck = get ("duck") * 0.01f; s.lowCut = get ("low"); s.highCut = get ("high"); s.throwOnly = get ("throw") > 0.5f; s.throwNow = throwNow.load();
        delay.process (l, r, n, s);
    }
    else if (kind == hum)
    {
        const std::unique_lock<std::mutex> g (humLock, std::try_to_lock);
        if (g.owns_lock()) remover.process (l, r, n, profile, get ("q") * 0.01f, onlyHum.load());
    }
    else
    {
        ourfx::WideSet w; w.width = get ("width") * 0.01f; w.mono = roundToInt (get ("mono")); w.bass = get ("bass") > 0.5f; w.freq = get ("freq");
        widener.process (l, r, n, w);
    }
}

void OurPlugin::listen (double sec)
{
    heardWant = 0;
    Thread::sleep (30);                                     // il thread audio ha finito di scrivere
    heard.assign ((size_t) (sec * rate), 0.0f);
    heardAt = 0; heardWant = (int) heard.size();
}
float OurPlugin::listening() const { const int w = heardWant.load(); return w <= 0 ? 1.0f : (float) heardAt.load() / (float) w; }

String OurPlugin::finishListening()
{
    if (heardWant.exchange (0) <= 0) return {};
    Thread::sleep (30);
    if (kind == hum)
    {
        // la pausa piu silenziosa di 2 secondi dentro quello che ha sentito
        const int len = (int) (rate * 2.0), step = len / 4;
        double best = 1.0e9; int at = 0;
        for (int p = 0; p + len <= (int) heard.size(); p += step) { double e = 0; for (int i = 0; i < len; i += 3) e += (double) heard[(size_t) (p + i)] * heard[(size_t) (p + i)]; if (e < best) { best = e; at = p; } }
        auto h = ourfx::learnHum (heard.data() + at, len, rate);
        if (! h.ok()) return TR ("Nessun ronzio di corrente in quello che ho sentito. Riprova facendo ascoltare una pausa.");
        { const std::lock_guard<std::mutex> g (humLock); profile = h; }
        int k = 0; for (float a : h.amp) k += a > 0;
        updateHostDisplay();
        return TR ("Trovato: ") + String (h.base, 2) + " Hz, " + String (k) + TR (" frequenze");
    }
    std::vector<float> lev;
    const int w = (int) (rate * 0.1);
    for (int p = 0; p + w <= (int) heard.size(); p += w) { double e = 0; for (int i = 0; i < w; ++i) e += (double) heard[(size_t) (p + i)] * heard[(size_t) (p + i)]; lev.push_back ((float) (10.0 * std::log10 (e / w + 1.0e-12))); }
    if (lev.empty()) return {};
    std::sort (lev.begin(), lev.end());
    const float loud = lev[(size_t) (0.95 * (double) (lev.size() - 1))], fl = lev[(size_t) (0.10 * (double) (lev.size() - 1))];
    if (loud < -65.0f) return TR ("Non ho sentito niente: fai suonare la traccia e riprova.");
    std::vector<float> on; for (float v : lev) if (v > loud - 24.0f) on.push_back (v);      // solo dove si suona davvero
    put ("level", on[on.size() / 2]); put ("floor", jmin (fl, on[on.size() / 2] - 6.0f));
    return TR ("Regolata: livello suonato ") + String (roundToInt (on[on.size() / 2])) + " dB";
}

var OurPlugin::toVar() const
{
    auto* o = new DynamicObject();
    const auto& s = specs (kind);
    for (size_t i = 0; i < s.size(); ++i) o->setProperty (s[i].id, ps[i]->get());
    o->setProperty ("preset", preset);
    if (kind == echo) o->setProperty ("beats", syncBeats[jlimit (0, 7, roundToInt (get ("sync")))]);
    if (kind == hum) { const auto h = humProfile(); if (h.ok()) { o->setProperty ("base", h.base); o->setProperty ("fondo", h.floorDb); Array<var> a; for (float v : h.amp) a.add (v); o->setProperty ("forza", a); } }
    return var (o);
}
void OurPlugin::getStateInformation (MemoryBlock& mb) { const auto t = JSON::toString (toVar(), true); mb.replaceAll (t.toRawUTF8(), t.getNumBytesAsUTF8()); }
void OurPlugin::setStateInformation (const void* d, int n)
{
    const auto v = JSON::parse (String::fromUTF8 ((const char*) d, n));
    if (! v.isObject()) return;
    for (auto& s : specs (kind)) if (v.hasProperty (s.id)) put (s.id, (float) v[s.id]);
    preset = v.getProperty ("preset", {}).toString();
    if (kind == hum && v.hasProperty ("base"))
    {
        ourfx::HumProfile h; h.base = v["base"]; h.floorDb = v["fondo"];
        if (auto* a = v["forza"].getArray()) for (int i = 0; i < jmin (a->size(), ourfx::HumProfile::N); ++i) h.amp[(size_t) i] = a->getReference (i);
        const std::lock_guard<std::mutex> g (humLock); profile = h;
    }
}

//==============================================================================
class OurEditor : public AudioProcessorEditor, private Timer
{
public:
    explicit OurEditor (OurPlugin& o) : AudioProcessorEditor (o), p (o)
    {
        const auto k = p.kind;
        if (! OurPlugin::presets (k).isEmpty())
        {
            fillPresets();
            box.onChange = [this] { pick(); };
            addAndMakeVisible (box);
            bSave.onClick = [this] { save(); };
            addAndMakeVisible (bSave);
        }
        auto knobs = [this] (std::initializer_list<const char*> ids, bool ex, const String& title = {}) { rows.push_back ({ title, ex, {} }); for (auto* id : ids) rows.back().cells.push_back (cell (id)); };
        if (k == OurPlugin::dyn)
        {
            knobs ({ "q", "mix", "out" }, false);
            knobs ({ "gate", "gofs", "grange", "ghold", "grel" }, true, "1. Gate");
            knobs ({ "lev", "ldown", "lup" }, true, TR ("2. Livellatore"));
            knobs ({ "comp", "thr", "ratio", "atk", "rel" }, true, TR ("3. Compressore"));
            knobs ({ "lim", "ceil" }, true, "4. Limiter");
            bListen.setButtonText (TR ("Adatta al segnale"));
            bListen.setTooltip (TR ("Fai suonare la traccia: ascolta 6 secondi e regola le soglie"));
        }
        if (k == OurPlugin::rev) { knobs ({ "mix", "time" }, false); knobs ({ "size", "pre", "low", "high", "damp", "width" }, true); }
        if (k == OurPlugin::echo)
        {
            knobs ({ "mix", "fb", "ms" }, false); knobs ({ "sync" }, false); knobs ({ "ping", "duck", "low", "high", "throw" }, true);
            bTap.setTriggeredOnMouseDown (true); bTap.onClick = [this] { tap(); }; addAndMakeVisible (bTap);
            bThrow.setTooltip (TR ("Tienilo premuto: l'eco prende solo quello che suona adesso. Accende da solo \"Solo con LANCIA\"."));
            bThrow.onStateChange = [this] { const bool d = bThrow.isDown(); if (d && p.get ("throw") < 0.5f) p.put ("throw", 1); p.throwNow = d; };
            addAndMakeVisible (bThrow);
        }
        if (k == OurPlugin::hum)
        {
            knobs ({ "q" }, false);
            bListen.setButtonText (TR ("Ascolta il ronzio"));
            bListen.setTooltip (TR ("Fai partire la riproduzione in una pausa, dove non suona nessuno: ascolta 4 secondi"));
            bOnly.setClickingTogglesState (true); bOnly.onClick = [this] { p.onlyHum = bOnly.getToggleState(); }; addAndMakeVisible (bOnly);
        }
        if (k == OurPlugin::wide) { knobs ({ "mono" }, false); knobs ({ "width", "bass", "freq" }, false); }
        if (k == OurPlugin::dyn || k == OurPlugin::hum) { bListen.onClick = [this] { p.listen (p.kind == OurPlugin::dyn ? 6.0 : 4.0); say.clear(); wait = true; }; addAndMakeVisible (bListen); }
        bool any = false; for (auto& r : rows) any = any || r.expert;
        if (any) { bExpert.setClickingTogglesState (true); bExpert.onClick = [this] { layout(); }; addAndMakeVisible (bExpert); }
        layout();
        startTimerHz (20);
    }
    ~OurEditor() override { p.onlyHum = false; p.throwNow = false; }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        for (auto& r : rows)
        {
            if (r.expert && ! bExpert.getToggleState()) continue;
            if (r.expert) { g.setColour (col::line (0.12f)); g.fillRect (r.x + 12, r.y, r.w - 24, 1); }
            if (r.title.isNotEmpty()) { g.setColour (col::dim); g.setFont (FontOptions (13.0f)); g.drawText (r.title, r.x + 14, r.y + 6, 200, 18, Justification::centredLeft); }
            for (auto& c : r.cells) if (c->knob)
            {
                const auto b = c->comp->getBounds();
                g.setColour (c->comp->isEnabled() ? col::text : col::dim); g.setFont (FontOptions (13.5f, Font::bold)); g.drawText (c->comp->isEnabled() ? textOf (*c->spec, c->prm->get()) : String (roundToInt (p.echoMs())) + " ms", b.getX() - 14, b.getBottom() - 2, b.getWidth() + 28, 18, Justification::centred);
                g.setColour (col::dim); g.setFont (FontOptions (12.5f)); g.drawText (TR (c->spec->name), b.getX() - 14, b.getBottom() + 15, b.getWidth() + 28, 17, Justification::centred);
            }
        }
        if (p.kind == OurPlugin::dyn)
        {
            g.setColour (col::dim); g.setFont (FontOptions (13.0f)); g.drawText (TR ("Sta abbassando"), 16, meterY, 110, 16, Justification::centredLeft);
            const auto m = Rectangle<int> (130, meterY + 4, getWidth() - 220, 8).toFloat();
            g.setColour (col::line (0.14f)); g.fillRoundedRectangle (m, 4);
            g.setColour (col::accent); g.fillRoundedRectangle (m.withWidth (m.getWidth() * jlimit (0.0f, 1.0f, red / 18.0f)), 4);
            g.setColour (col::dim); g.drawText ("Gate", getWidth() - 78, meterY, 40, 16, Justification::centredLeft);
            g.setColour (p.gateOpen.load() ? col::green : col::line (0.2f)); g.fillEllipse ((float) getWidth() - 34, (float) meterY + 3, 11, 11);
        }
        String t = say;
        if (wait) t = TR ("Ascolto... ") + String (roundToInt (p.listening() * 100)) + "%   " + (p.kind == OurPlugin::hum ? TR ("fai sentire una pausa") : TR ("fai suonare la traccia"));
        else if (p.kind == OurPlugin::hum && t.isEmpty()) t = p.humProfile().ok() ? TR ("Ronzio trovato: ") + String (p.humProfile().base, 2) + " Hz" : TR ("Premi Ascolta il ronzio mentre c'\xc3\xa8 una pausa");
        else if (p.kind == OurPlugin::echo) t = String (roundToInt (p.echoMs())) + " ms" + (p.get ("sync") > 0.5f ? "  a " + String (p.bpm.load(), 1) + " BPM" : String());
        g.setColour (col::dim); g.setFont (FontOptions (13.0f)); g.drawText (t, 14, getHeight() - 26, getWidth() - 28, 20, Justification::centred);
    }

private:
    struct Cell { const OurPlugin::Spec* spec; AudioParameterFloat* prm; std::unique_ptr<Component> comp; bool knob = false; float shown = -999; };
    struct Row { String title; bool expert; std::vector<std::unique_ptr<Cell>> cells; int y = 0, x = 0, w = 0; };

    std::unique_ptr<Cell> cell (const char* id)
    {
        auto c = std::make_unique<Cell>();
        for (auto& s : OurPlugin::specs (p.kind)) if (std::strcmp (s.id, id) == 0) c->spec = &s;
        c->prm = p.param (id);
        const String u (c->spec->unit);
        auto* prm = c->prm;
        if (u == "on")
        {
            auto b = std::make_unique<ToggleButton> (TR (c->spec->name));
            b->onClick = [this, prm, q = b.get()] { set (prm, q->getToggleState() ? 1.0f : 0.0f); };
            c->comp = std::move (b);
        }
        else if (u == "sync" || u == "mono")
        {
            auto b = std::make_unique<ComboBox>();
            for (int i = 0; i <= (int) c->spec->max; ++i) b->addItem (TR (u == "sync" ? syncNames[i] : monoNames[i]), i + 1);
            b->onChange = [this, prm, q = b.get()] { set (prm, (float) (q->getSelectedId() - 1)); };
            c->comp = std::move (b);
        }
        else
        {
            auto s = std::make_unique<Slider> (Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox);
            const auto r = prm->range;
            s->setNormalisableRange ({ r.start, r.end, [r] (double, double, double v) { return (double) r.convertFrom0to1 ((float) v); }, [r] (double, double, double v) { return (double) r.convertTo0to1 ((float) v); } });
            s->setDoubleClickReturnValue (true, c->spec->def);
            s->setPopupDisplayEnabled (false, false, nullptr);
            s->onDragStart = [prm] { prm->beginChangeGesture(); };
            s->onDragEnd = [prm] { prm->endChangeGesture(); };
            s->onValueChange = [this, prm, q = s.get()] { set (prm, (float) q->getValue()); };
            c->knob = true;
            c->comp = std::move (s);
        }
        addAndMakeVisible (*c->comp);
        return c;
    }
    void set (AudioParameterFloat* prm, float v) { if (std::abs (prm->get() - v) > 1.0e-6f) prm->setValueNotifyingHost (prm->convertTo0to1 (v)); repaint(); }

    void timerCallback() override
    {
        for (auto& r : rows) for (auto& c : r.cells)
        {
            const float v = c->prm->get();
            if (v == c->shown) continue;
            c->shown = v;
            if (auto* s = dynamic_cast<Slider*> (c->comp.get())) s->setValue (v, dontSendNotification);
            if (auto* b = dynamic_cast<ToggleButton*> (c->comp.get())) b->setToggleState (v > 0.5f, dontSendNotification);
            if (auto* b = dynamic_cast<ComboBox*> (c->comp.get())) b->setSelectedId (roundToInt (v) + 1, dontSendNotification);
            repaint();
        }
        if (p.kind == OurPlugin::dyn) { const float r = p.reduction.exchange (0.0f); red = jmax (r, red * 0.8f); repaint (0, meterY, getWidth(), 18); }
        if (wait) { if (p.listening() >= 1.0f) { wait = false; say = p.finishListening(); } repaint(); }
        if (p.kind == OurPlugin::echo) repaint (0, getHeight() - 28, getWidth(), 28);
        if (p.kind == OurPlugin::echo) for (auto& r : rows) for (auto& c : r.cells) if (std::strcmp (c->spec->id, "ms") == 0) c->comp->setEnabled (p.get ("sync") < 0.5f);
        const bool t = p.presetTouched();
        if (t != touched || p.preset != shownPreset) { touched = t; showPreset(); }
    }

    void fillPresets()
    {
        box.clear (dontSendNotification);
        const auto f = OurPlugin::presets (p.kind);
        for (int i = 0; i < f.size(); ++i) box.addItem (TR (f[i].toRawUTF8()), i + 1);
        mine = PluginPresets::list (p.getName());
        if (! mine.isEmpty()) { box.addSeparator(); box.addSectionHeading (TR ("I miei preset")); for (int i = 0; i < mine.size(); ++i) box.addItem (mine[i].getFileNameWithoutExtension(), 1000 + i); }
        showPreset();
    }
    void showPreset()
    {
        shownPreset = p.preset;
        box.setSelectedId (0, dontSendNotification);
        box.setText (p.preset.isEmpty() ? String (TR ("Preset")) : (OurPlugin::presets (p.kind).contains (p.preset) ? String (TR (p.preset.toRawUTF8())) : p.preset) + (touched ? " *" : ""), dontSendNotification);
    }
    void pick()
    {
        const int id = box.getSelectedId();
        if (id >= 1000 && id - 1000 < mine.size())
        {
            const auto f = mine[id - 1000]; String err;
            // il livello del segnale e di questa traccia, non del preset
            const float lv = p.kind == OurPlugin::dyn ? p.get ("level") : 0, fl = p.kind == OurPlugin::dyn ? p.get ("floor") : 0;
            if (PluginPresets::load (p, f, err)) p.preset = f.getFileNameWithoutExtension();
            if (p.kind == OurPlugin::dyn) { p.put ("level", lv); p.put ("floor", fl); }
        }
        else if (id > 0) p.usePreset (OurPlugin::presets (p.kind)[id - 1]);
        touched = false; showPreset();
    }
    void save()
    {
        auto* aw = new AlertWindow (TR ("Salva preset"), TR ("Lo ritrovi in ogni traccia e in ogni progetto, sotto \"I miei preset\"."), MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", OurPlugin::presets (p.kind).contains (p.preset) ? String() : p.preset);
        aw->addButton (TR ("Salva"), 1, KeyPress (KeyPress::returnKey)); aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([sp = SafePointer<OurEditor> (this), aw] (int r) {
            const auto n = aw->getTextEditorContents ("n").trim();
            if (sp == nullptr || r != 1 || n.isEmpty()) return;
            String err;
            const auto was = sp->p.preset;
            sp->p.preset = n;
            if (! PluginPresets::save (sp->p, n, err)) { sp->p.preset = was; AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Preset", err); }
            sp->fillPresets();
        }), true);
    }
    void tap()
    {
        const double now = Time::getMillisecondCounterHiRes();
        if (! taps.empty() && now - taps.back() > 2200) taps.clear();
        taps.push_back (now);
        if (taps.size() > 8) taps.erase (taps.begin());
        if (taps.size() < 3) return;
        p.put ("sync", 0); p.put ("ms", (float) ((taps.back() - taps.front()) / (double) (taps.size() - 1)));
    }

    void layout()
    {
        const bool ex = bExpert.getToggleState();
        const bool wide = p.kind == OurPlugin::dyn && ex;             // i quattro stadi su due colonne: sta anche in un tablet
        const int w = wide ? 960 : p.kind == OurPlugin::dyn || p.kind == OurPlugin::echo ? 560 : p.kind == OurPlugin::rev ? 640 : 460;
        int y = 12;
        if (box.isVisible()) { box.setBounds (14, y, w - 28 - 110, 36); bSave.setBounds (w - 114, y, 100, 36); y += 48; }
        int num = 0, colY = 0, colEnd = 0;
        for (auto& r : rows)
        {
            const bool show = ! r.expert || ex, half = wide && r.expert;
            r.x = 0; r.w = w;
            if (half) { if (num == 0) colY = y; if (num == 2) { colEnd = y; y = colY; } r.w = w / 2; r.x = num >= 2 ? w / 2 : 0; ++num; }
            for (auto& c : r.cells) c->comp->setVisible (show);
            if (! show) continue;
            r.y = y;
            bool anyKnob = false; for (auto& c : r.cells) anyKnob = anyKnob || c->knob;
            if (r.title.isNotEmpty()) y += 22; else if (r.expert) y += 8;
            const int size = r.expert ? 62 : 92, n = (int) r.cells.size(), h = anyKnob ? size + 40 : 44;
            for (int i = 0; i < n; ++i)
            {
                auto cellArea = Rectangle<int> (r.x + 14 + i * (r.w - 28) / n, y, (r.w - 28) / n, h);
                auto& c = r.cells[(size_t) i];
                c->comp->setBounds (c->knob ? cellArea.withSizeKeepingCentre (size, size).withY (y + 2) : cellArea.withSizeKeepingCentre (cellArea.getWidth() - 6, 38));
            }
            y += h + 4;
        }
        y = jmax (y, colEnd);
        if (p.kind == OurPlugin::dyn) { meterY = y + 2; y += 26; }
        if (p.kind == OurPlugin::echo) { bTap.setBounds (14, y, (w - 36) / 2, 64); bThrow.setBounds (22 + (w - 36) / 2, y, (w - 36) / 2, 64); y += 72; }
        std::vector<Component*> b;
        for (auto* c : std::initializer_list<Component*> { &bListen, &bOnly, &bExpert }) if (c->getParentComponent() == this) b.push_back (c);
        for (size_t i = 0; i < b.size(); ++i) b[i]->setBounds (14 + (int) i * (w - 28) / (int) b.size(), y, (w - 28) / (int) b.size() - 6, 38);
        if (! b.empty()) y += 44;
        setSize (w, y + 30);
        repaint();
    }

    OurPlugin& p;
    std::vector<Row> rows;
    ComboBox box; TextButton bSave { TR ("Salva") }, bListen, bOnly { TR ("Senti solo il ronzio") }, bExpert { TR ("Esperto") }, bTap { "TAP" }, bThrow { "LANCIA" };
    Array<File> mine; String shownPreset, say; bool touched = false, wait = false; float red = 0; int meterY = 0; std::vector<double> taps;
};

AudioProcessorEditor* OurPlugin::createEditor() { return new OurEditor (*this); }
