#pragma once
#include "Edition.h"
#include <juce_core/juce_core.h>
#include <vector>
#include <array>

// Modalita del progetto, scelta alla creazione
enum class Mode { Bridge = 0, Rehearsal = 1, Studio = 2 };

// Una registrazione su una traccia (audio o MIDI)
struct Clip
{
    juce::String file;           // percorso relativo alla cartella del progetto (.wav o .mid)
    juce::String fxFile;         // Bridge: versione registrata con i plugin (facoltativa)
    juce::int64 start = 0;       // posizione sulla timeline in campioni
    juce::int64 length = 0;      // durata in campioni
    juce::int64 offset = 0;      // punto di partenza dentro il file (dopo un taglio)
    juce::int64 fadeIn = 0, fadeOut = 0;
    float gainDb = 0.0f;         // volume di questa sola registrazione, prima dei plugin
    bool midi = false;
    juce::int64 end() const { return start + length; }

    // Pulisci: la stessa registrazione senza i rientri, in un altro file. L'originale non si tocca mai
    juce::String cleanFile;
    juce::int64 cleanShift = 0;                  // posizione nel file pulito = posizione nell'originale + cleanShift
    juce::int64 cleanFrom = 0, cleanTo = 0;      // parte dell'originale che e stata pulita
    bool hasClean() const { return cleanFile.isNotEmpty() && offset >= cleanFrom && offset + length <= cleanTo; }
};

// Variante di un plugin per l'altro sistema (es. VST3 su Windows al posto di un AU del Mac)
struct PluginVariant
{
    juce::String platform;       // "win" o "mac"
    juce::String id, name, state;
};

// Uno slot della catena plugin
constexpr int kSlots = 8;             // effetti per traccia, oltre all'EQ fisso

struct PluginSlot
{
    juce::String id;             // "" = vuoto, altrimenti XML della PluginDescription
    juce::String name;
    juce::String state;          // stato del plugin (base64)
    juce::String params;         // fotografia dei parametri per nome (JSON), per il passaggio Mac <-> Windows
    PluginVariant alt;           // variante per l'altro sistema
    bool bypass = false;
    bool disabled = false;       // slot grigio: plugin non disponibile qui, l'audio passa senza effetto

    static juce::String thisPlatform()
    {
       #if JUCE_MAC
        return "mac";
       #elif JUCE_LINUX
        return "linux";
       #else
        return "win";
       #endif
    }
    bool usesAlt() const          { return alt.id.isNotEmpty() && alt.platform == thisPlatform(); }
    juce::String activeId() const    { return usesAlt() ? alt.id : id; }
    juce::String activeName() const  { return usesAlt() ? alt.name : name; }
    juce::String activeState() const { return usesAlt() ? alt.state : state; }
    void setActiveState (const juce::String& s) { if (usesAlt()) alt.state = s; else state = s; }
};

// EQ interno della traccia (leggerissimo)
struct EqBand
{
    bool on = false;
    int type = 1;                // 0 passa-alto, 1 campana, 2 passa-basso, 3 scaffale bassi, 4 scaffale alti
    bool hasGain() const { return type == 1 || type >= 3; }
    bool isCut() const   { return type == 0 || type == 2; }
    float freq = 1000.0f, gainDb = 0.0f, q = 1.0f;
    int slope = 12;              // passa-alto/passa-basso: 12, 24, 36, 48 dB/ottava
};

struct EqSettings
{
    bool enabled = false;
    int style = 1;               // 0 avanzato (grafico a punti), 1 semplice (tre pomelli): i nuovi partono da qui
    int position = 0;            // posto nella catena: 0 = prima del plugin 1 ... 4 = dopo il plugin 4
    std::array<EqBand, 5> bands;
    float lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f, midFreq = 1000.0f;

    EqSettings()
    {
        bands[0] = { false, 0, 80.0f, 0.0f, 0.707f, 12 };
        bands[1] = { false, 1, 250.0f, 0.0f, 1.0f, 12 };
        bands[2] = { false, 1, 1000.0f, 0.0f, 1.0f, 12 };
        bands[3] = { false, 1, 4000.0f, 0.0f, 1.0f, 12 };
        bands[4] = { false, 2, 12000.0f, 0.0f, 0.707f, 12 };
    }
};

// Rehearsal Room: uscita controllata (singola o coppia stereo) con il suo volume
struct OutputDef
{
    int first = 0;               // primo canale (indice tra le uscite attive)
    bool stereo = true;          // true = coppia first, first+1
    float volDb = 0.0f;
    juce::String name;           // nome dato dall'utente (es. "Cuffia batteria"), vuoto = "Out 1-2"
    bool locked = false;         // fader bloccato: non si sposta per sbaglio mentre si suona
};

// mandata da una traccia a un effetto condiviso
struct FxSend
{
    int fxId = 0;
    float db = -100.0f;          // -100 = spenta
    bool pre = false;            // PRE = prima del volume della traccia (le mandate nuove nascono POST)
};

// larghezza stereo (traccia o master)
struct StereoWidth
{
    float width = 1.0f;          // 0 = mono, 1 = com'e, 2 = molto largo
    bool bassMono = false;
    float bassFreq = 120.0f;
    float spread = 0.0f;         // da mono a stereo, 0..1: tornando in mono il suono resta quello di partenza
    bool active() const { return width != 1.0f || bassMono || spread > 0.0f; }
};

struct Track
{
    juce::String name;
    bool midi = false;           // traccia MIDI (strumento) invece che audio
    bool stereo = false;         // traccia audio stereo: ingressi input e input+1
    int input = -1;              // ingresso audio (indice tra gli ingressi attivi), -1 = nessuno
    juce::String midiDevice;     // identificatore del dispositivo MIDI, "" = tutti i dispositivi
    int midiChannel = 0;         // 0 = All, 1..16
    juce::String midiOutDevice;  // uscita MIDI esterna, "" = nessuna
    int output = -1;             // -1 = master, altrimenti uscita diretta (indice tra le uscite attive)
    bool toMaster = false;       // Studio: con uscita diretta manda anche al master
    bool arm = false, mute = false, solo = false, monitor = false;
    float volumeDb = 0.0f;
    float pan = 0.0f;            // -1 sinistra ... +1 destra
    float returnDb = 0.0f;       // Bridge: livello del ritorno al mixer (-12..+12)
    bool returnLock = false;
    std::array<PluginSlot, kSlots> plugins;
    EqSettings eq;
    std::vector<float> matrix;   // Rehearsal: livello verso ogni canale d'uscita (dB, -100 = spento)
    bool fx = false;             // effetto condiviso (riceve le mandate delle altre tracce)
    int fxId = 0;
    std::vector<FxSend> sends;
    FxSend* findSend (int id) { for (auto& s : sends) if (s.fxId == id) return &s; return nullptr; }
    int page = 0;                // pagina del mixer (Rehearsal Room e Bridge)
    int colour = 0;              // 0 = colore del tipo, altrimenti indice in TrackLook
    juce::String icon;           // "" = proposta dal nome, "no" = nessuna, altrimenti il codice dell'icona
    std::vector<Clip> clips;

    StereoWidth wide;
    bool off = false;            // disattivata: non suona e i suoi plugin non sono caricati
    bool smallRow = false, smallStrip = false;   // vista ridotta, una per la timeline e una per il mixer
    bool cleanOn = false;        // si sente la versione pulita
    juce::String cleanSetup;     // impostazioni di Pulisci (JSON), per ritrovarle riaprendo
    // volumi separati tra prove (o live) e Studio: a ogni passaggio quelli in uso si scambiano con questi
    struct Levels { float volumeDb = 0.0f, pan = 0.0f; bool mute = false, solo = false, mutedBefore = false, set = false; } other;
    Levels levels() const { return { volumeDb, pan, mute, solo, mutedBefore, true }; }
    void applyLevels (const Levels& l) { volumeDb = l.volumeDb; pan = l.pan; mute = l.mute; solo = l.solo; mutedBefore = l.mutedBefore; }
    bool mutedBefore = false;    // era muta quando e stato premuto Solo: torna muta togliendolo

    // Mute e Solo sulla stessa traccia: vince l'ultimo premuto
    void setSolo (bool on)
    {
        if (on == solo) return;
        solo = on;
        if (on) { mutedBefore = mute; mute = false; }
        else if (mutedBefore) { mute = true; mutedBefore = false; }
    }
    void setMute (bool on) { mute = on; mutedBefore = false; if (on) solo = false; }
    bool hasClean() const { for (auto& c : clips) if (c.cleanFile.isNotEmpty()) return true; return false; }
    // il file che si sente davvero, e da che punto
    const juce::String& soundFile (const Clip& c) const { return cleanOn && c.hasClean() ? c.cleanFile : c.file; }
    juce::int64 soundOffset (const Clip& c) const { return cleanOn && c.hasClean() ? c.offset + c.cleanShift : c.offset; }

    std::vector<float> balance;  // Rehearsal: bilanciamento della mandata verso un'uscita stereo (indice = primo canale), -1 sinistra ... +1 destra
    float sendBal (int first) const { return first >= 0 && first < (int) balance.size() ? balance[(size_t) first] : 0.0f; }
    void setSendBal (int first, float b)
    {
        if (first < 0) return;
        if ((int) balance.size() <= first) balance.resize ((size_t) first + 1, 0.0f);
        balance[(size_t) first] = juce::jlimit (-1.0f, 1.0f, b);
    }
    // si abbassa solo il lato opposto: al centro i due lati suonano pieni
    static float balGain (float b, bool right)
    {
        // (scritto con un if: GCC 13 ottimizza male cos(max(0, -b)))
        if (right ? b >= 0.0f : b <= 0.0f) return 1.0f;
        const float away = std::abs (b);
        return away >= 0.999f ? 0.0f : std::cos (away * juce::MathConstants<float>::halfPi);
    }
    float sendDb (int ch) const { return ch >= 0 && ch < (int) matrix.size() ? matrix[(size_t) ch] : -100.0f; }
};

struct Marker
{
    juce::String name;
    juce::int64 pos = 0;
};

// Progetto: frequenza, bit e modalita sono scelti alla creazione
struct Project
{
    juce::String name;
    juce::File folder;
    Mode mode = Mode::Studio;
    Mode homeMode = Mode::Studio;    // modalita di partenza (Sala prove puo passare a Studio e tornare)
    double sampleRate = 48000.0;
    int bits = 24;               // 16, 24 o 32 (float)
    std::vector<Track> tracks;
    int takeCounter = 0;

    // master e ascolto
    float masterDb = 0.0f;
    float otherMasterDb = 0.0f;  // l'altro mix (vedi Track::Levels)
    bool otherMasterSet = false;
    StereoWidth masterWide;
    bool listenMono = false;     // ascolto in mono, solo per controllo: non si salva e non entra nell'esportazione
    int masterOut = 0;           // prima uscita della coppia (indice tra le uscite attive)
    int monitorOut = -1;         // coppia d'ascolto aggiuntiva (cuffie/aux), -1 = nessuna
    int masterMode = 1;          // Studio: 0 solo in riproduzione, 1 sempre, 2 spento
    bool silenceLiveOnPlay = false;

    // Bridge Mixer
    int recMode = 0;             // 0 pulita (senza plugin), 1 con plugin, 2 entrambe
    int listenOut = 0;           // coppia d'ascolto del riascolto
    float listenDb = 0.0f;
    bool listenOnOtherDevice = false;
    juce::String listenDeviceType, listenDeviceName;
    int soundcheckOthers = 0;    // soundcheck: tracce non in Solo 0 = zitte, 1 = restano dal vivo

    // Rehearsal Room
    std::vector<bool> pairUnlinked;   // (V5) coppie d'uscita sbloccate: convertite in "outputs"
    std::vector<OutputDef> outputs;   // uscite controllate dalla Rehearsal Room
    int nextFxId = 1;
    juce::String liveSnapshot;        // Bridge: plugin ed EQ del live, salvati prima del provino in Studio
    juce::StringArray pages;
    int tracksPerPage = 0;       // 0 = senza limite
    int currentPage = 0;
    bool pageAll = true;         // Bridge: si vedono tutte le tracce, senza dividerle in pagine
    int rehearsalView = 0;       // 0 tracce, 1 per uscita, 2 matrice
    int viewOutPair = 0;
    int studioListenOut = 0;     // coppia d'ascolto quando la Sala prove passa in Studio

    // tempo, metronomo, conteggio, loop
    double bpm = 120.0;
    int sigNum = 4, sigDen = 4;
    bool metroPlay = false;
    bool metroRec = false;       // sempre spento finche non lo accendi (i progetti salvati tengono la loro scelta)
    float metroDb = -6.0f;
    int metroOut = -1;           // -1 = sul master, altrimenti coppia d'uscita
    int countIn = 0;             // 0 nessuno, 2/4/6/8 battiti, 101/102 = 1/2 battute
    bool showBars = true;
    bool gridSnap = false;       // Studio: blocca griglia
    int gridDiv = 2;             // fittezza: 0 battuta, 1 = 1/2, 2 = 1/4, 3 = 1/8, 4 = 1/16
    bool loopOn = false;
    juce::int64 loopStart = 0, loopEnd = 0;
    std::vector<Marker> markers;

    // vista
    int viewMode = 0;            // 0 timeline, 1 mixer, 2 affiancate, 3 mixer separato
    float splitRatio = 0.55f;

    juce::File projectFile() const { return folder.getChildFile (name + ".pdaw"); }
    juce::File audioFolder() const { return folder.getChildFile ("Audio"); }
    juce::File midiFolder() const  { return folder.getChildFile ("MIDI"); }
    juce::File clipFile (const Clip& c) const { return folder.getChildFile (c.file); }

    bool isLinked (int pair) const { return pair < 0 || pair >= (int) pairUnlinked.size() || ! pairUnlinked[(size_t) pair]; }
    juce::String outputName (const OutputDef& o) const
    {
        if (o.name.isNotEmpty()) return o.name;
        return o.stereo ? "Out " + juce::String (o.first + 1) + "-" + juce::String (o.first + 2) : "Out " + juce::String (o.first + 1);
    }
    bool channelUsed (int ch) const
    {
        for (auto& o : outputs) if (ch == o.first || (o.stereo && ch == o.first + 1)) return true;
        return false;
    }
    // coppia d'ascolto quando una modalita dal vivo passa in Studio
    int studioPair() const { return homeMode == Mode::Bridge ? listenOut : homeMode == Mode::Rehearsal ? studioListenOut : masterOut; }
    juce::String pageName (int p) const { return p >= 0 && p < pages.size() ? pages[p] : "Pagina " + juce::String (p + 1); }

    double samplesPerBeat() const
    {
        // nei tempi in ottavi il battito e l'ottavo
        return sampleRate * 60.0 / bpm * (4.0 / (double) sigDen);
    }
    // 6/8, 9/8, 12/8: il battito della griglia vale tre ottavi
    bool compound() const { return sigDen == 8 && sigNum > 3 && sigNum % 3 == 0; }
    double barSamples() const { return samplesPerBeat() * sigNum; }
    // passo della griglia in campioni (0 battuta, 1 = 1/2, 2 = 1/4 o battito, 3 = 1/8, 4 = 1/16)
    double gridStep (int div) const
    {
        const double whole = samplesPerBeat() * sigDen;
        const double beat = compound() ? whole * 3.0 / 8.0 : whole / 4.0;
        const double s = div <= 0 ? barSamples() : div == 1 ? beat * 2.0 : div == 2 ? beat : div == 3 ? whole / 8.0 : whole / 16.0;
        return juce::jmin (s, barSamples());
    }
    // linea di griglia piu vicina (la griglia riparte a ogni battuta)
    juce::int64 nearestGrid (juce::int64 sample) const
    {
        const double bar = barSamples(), step = gridStep (gridDiv);
        const double s = (double) juce::jmax ((juce::int64) 0, sample);
        const double b = std::floor (s / bar) * bar;
        const double lo = std::floor ((s - b) / step) * step, hi = juce::jmin (lo + step, bar);
        return (juce::int64) std::llround (b + ((s - b) - lo < hi - (s - b) ? lo : hi));
    }
    int countInBeats() const
    {
        if (countIn == 101) return sigNum;
        if (countIn == 102) return sigNum * 2;
        return countIn;
    }
    // la disattivazione vale solo in Studio: alle prove e dal vivo ogni traccia deve suonare
    bool isOff (const Track& t) const { return t.off && mode == Mode::Studio; }
    juce::int64 endSample() const
    {
        juce::int64 e = 0;
        for (auto& t : tracks) for (auto& c : t.clips) e = juce::jmax (e, c.end());
        return e;
    }

    // passaggio tra prove (o live) e Studio
    bool mixDiffers() const
    {
        if (otherMasterSet && std::abs (otherMasterDb - masterDb) > 0.05f) return true;
        for (auto& t : tracks)
            if (t.other.set && (std::abs (t.other.volumeDb - t.volumeDb) > 0.05f || std::abs (t.other.pan - t.pan) > 0.005f || t.other.mute != t.mute || t.other.solo != t.solo)) return true;
        return false;
    }
    void swapMix (bool keepCurrent)
    {
        for (auto& t : tracks)
        {
            const auto cur = t.levels();
            if (t.other.set && ! keepCurrent) t.applyLevels (t.other);
            t.other = cur;
        }
        const float m = masterDb;
        if (otherMasterSet && ! keepCurrent) masterDb = otherMasterDb;
        otherMasterDb = m;
        otherMasterSet = true;
    }

    bool untitled = false;           // progetto nuovo non ancora salvato (sta nella cartella di lavoro)
    bool dirty = false;              // modifiche non salvate (non va nel file)

    bool saveTo (const juce::File& f, bool backup = false) const;
    bool save() const { return saveTo (projectFile()); }
    static bool load (const juce::File& f, Project& out);
    static juce::String modeName (Mode m)
    {
        return m == Mode::Bridge ? "Bridge Mixer" : m == Mode::Rehearsal ? "Rehearsal Room" : "Studio";
    }
    static juce::String bitsText (int b) { return b == 32 ? "32 bit float" : juce::String (b) + " bit"; }
    juce::String formatText() const
    {
        return juce::String (sampleRate / 1000.0, sampleRate == 44100.0 || sampleRate == 88200.0 ? 1 : 0) + " kHz / " + bitsText (bits);
    }

    // impostazioni iniziali di una traccia secondo la modalita
    void setupTrackForMode (Track& t, int index) const;

    // JSON delle impostazioni di una traccia (anche per i modelli)
    static juce::var trackSettingsToVar (const Track& t);
    static void trackSettingsFromVar (const juce::var& v, Track& t, bool volumes, bool plugins, bool routing);
};

// Cartella dei documenti della Daw
inline juce::File dawDocumentsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (APP_DATA);
}
