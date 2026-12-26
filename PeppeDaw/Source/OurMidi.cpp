#include "OurMidi.h"
#if ! PALCO_STUDIO_FREE
#include "Style.h"
#include "Lang.h"
#include "Project.h"
#include <juce_audio_utils/juce_audio_utils.h>

using namespace juce;

PluginDescription OurNoteBase::make (const char* name, const char* id, int uid, const char* cat, bool instrument)
{
    PluginDescription d;
    d.name = d.descriptiveName = name; d.pluginFormatName = OurPlugin::formatName; d.category = cat;
    d.manufacturerName = "PalcoDaw"; d.version = "1"; d.fileOrIdentifier = id; d.isInstrument = instrument;
    d.uniqueId = d.deprecatedUid = uid; d.numInputChannels = d.numOutputChannels = 2;
    return d;
}

AudioParameterFloat* OurNoteBase::add (const char* id, const char* name, float lo, float hi, float def, float step, float mid)
{
    NormalisableRange<float> r (lo, hi, step);
    if (mid > 0) r.setSkewForCentre (mid);
    auto* p = new AudioParameterFloat (ParameterID (id, 1), name, r, def);
    addHostedParameter (std::unique_ptr<HostedAudioProcessorParameter> (p));
    return p;
}

static void put (AudioParameterFloat* p, float v) { p->setValueNotifyingHost (p->convertTo0to1 (jlimit (p->range.start, p->range.end, v))); }
static void toBlock (MemoryBlock& mb, DynamicObject* o) { const auto t = JSON::toString (var (o), true); mb.replaceAll (t.toRawUTF8(), t.getNumBytesAsUTF8()); }
static var fromBlock (const void* d, int n) { return JSON::parse (String::fromUTF8 ((const char*) d, n)); }

//==============================================================================
PluginDescription OurMidi::describe (Kind k) { return k == transpose ? make ("Trasponi", ids[0], 0x50414c30, "MIDI", false) : make ("Gate MIDI", ids[1], 0x50414c31, "MIDI", false); }

OurMidi::OurMidi (Kind k) : kind (k)
{
    if (k == transpose) semis = add ("semitoni", "Semitoni", -36, 36, 0, 1);
    else { thr = add ("soglia", "Soglia", 1, 127, 20, 1); dbl = add ("doppi", "Doppi colpi", 0, 150, 0, 1); }
    out.ensureSize (8192);
}

void OurMidi::notes (MidiBuffer& midi, int n, bool bypassed)
{
    filter.semis = bypassed || semis == nullptr ? 0 : roundToInt (semis->get());
    filter.threshold = bypassed || thr == nullptr ? 1 : roundToInt (thr->get());
    filter.doubleMs = bypassed || dbl == nullptr ? 0.0f : dbl->get();
    if (! midi.isEmpty())
    {
        out.clear();
        for (const auto meta : midi)
        {
            if (meta.numBytes < 1 || meta.numBytes > 3 || meta.data[0] >= 0xf0) { out.addEvent (meta.data, meta.numBytes, meta.samplePosition); continue; }
            notes::Ev e { at + meta.samplePosition, meta.data[0], meta.numBytes > 1 ? meta.data[1] : (uint8) 0, meta.numBytes > 2 ? meta.data[2] : (uint8) 0 };
            const bool on = (e.s & 0xf0) == 0x90 && e.b > 0; const int force = e.b;
            const bool ok = filter.run (e, rate);
            if (on && kind == gate) { const int k = seenAt.load(); seen[(size_t) (k % kSeen)] = force | ((bypassed ? 0 : (int) filter.fate) << 8); seenAt = k + 1; }
            if (ok) { const uint8 b[3] = { e.s, e.a, e.b }; out.addEvent (b, meta.numBytes, meta.samplePosition); }
        }
        midi.swapWith (out);
    }
    at += n;
}

void OurMidi::getStateInformation (MemoryBlock& mb)
{
    auto* o = new DynamicObject();
    if (semis != nullptr) o->setProperty ("semitoni", semis->get());
    if (thr != nullptr) { o->setProperty ("soglia", thr->get()); o->setProperty ("doppi", dbl->get()); }
    toBlock (mb, o);
}
void OurMidi::setStateInformation (const void* d, int n)
{
    const auto v = fromBlock (d, n);
    if (! v.isObject()) return;
    if (semis != nullptr) put (semis, (float) v.getProperty ("semitoni", 0));
    if (thr != nullptr) { put (thr, (float) v.getProperty ("soglia", 20)); put (dbl, (float) v.getProperty ("doppi", 0)); }
}

//==============================================================================
File OurSf2::dawFolder() { return dawDocumentsFolder(); }
PluginDescription OurSf2::describe() { return make ("Lettore SF2", id, 0x50414c38, "Instrument", true); }

OurSf2::OurSf2() : Thread ("SF2")
{
    vol = add ("volume", "Volume", -40, 12, 0, 0.1f); atk = add ("attacco", "Attacco", 0, 2000, 0, 1, 200); rel = add ("rilascio", "Rilascio", 10, 500, 100, 1, 100);
}
OurSf2::~OurSf2() { signalThreadShouldExit(); notify(); stopThread (60000); }

void OurSf2::open (const File& f)
{
    const ScopedLock g (info);
    now.file = f; now.problem.clear(); now.loading = true; ask = true;
    if (! isThreadRunning()) startThread(); else notify();
}

bool OurSf2::waitReady (int ms) const { for (int t = 0; t < ms && state().loading; t += 20) Thread::sleep (20); return ! state().loading; }

void OurSf2::run()
{
    while (! threadShouldExit())
    {
        File f; bool go;
        { const ScopedLock g (info); go = ask; ask = false; f = now.file; }
        if (! go) { wait (-1); continue; }
        std::shared_ptr<notes::Font> font; String bad;
        if (f != File())
        {
            const auto name = f.getFullPathName().replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
            auto use = f;
            const auto dir = library();
            if (! f.existsAsFile()) use = dir.getChildFile (name);                     // progetto arrivato da un altro computer
            else if (! f.isAChildOf (dir))
            {
                dir.createDirectory();
                auto to = dir.getChildFile (name);
                // stesso nome ma file diverso: si tengono tutti e due
                for (int k = 2; to.existsAsFile() && (to.getSize() != f.getSize() || ! to.hasIdenticalContentTo (f)); ++k) to = dir.getChildFile (f.getFileNameWithoutExtension() + " " + String (k) + f.getFileExtension());
                if (to.existsAsFile() || f.copyFileTo (to)) use = to;
            }
            if (! use.existsAsFile()) bad = TR ("Manca il file ") + name + TR (": caricalo di nuovo");
            else
            {
                std::string err;
               #if JUCE_WINDOWS
                FILE* in = _wfopen (use.getFullPathName().toWideCharPointer(), L"rb");
               #else
                FILE* in = std::fopen (use.getFullPathName().toRawUTF8(), "rb");
               #endif
                if (in != nullptr) font = notes::Font::open (use.getFullPathName().toStdString(), err, in); else err = "manca";
                if (font == nullptr) bad = err == "sf3" ? TR ("Questo \xc3\xa8 un file SF3 (compresso): serve un .sf2") : TR ("Questo file SF2 non si apre");
                else f = use;
            }
        }
        {
            const ScopedLock g (info);
            if (ask) continue;                                                       // nel frattempo ne e stato scelto un altro
            now.file = f; now.font = font; now.problem = bad;
            if (font != nullptr && font->find (now.bank, now.program) == font->sounds[0].index) { now.bank = font->sounds[0].bank; now.program = font->sounds[0].program; }
        }
        remake();
        { const ScopedLock g (info); if (! ask) now.loading = false; }
    }
}

void OurSf2::remake()
{
    const ScopedLock m (making);                                                     // il suono nuovo si prepara fuori dal filo audio
    const auto s = state();
    std::unique_ptr<notes::Synth> fresh;
    if (s.font != nullptr) fresh = std::make_unique<notes::Synth> (s.font, s.bank, s.program, rate);
    { const SpinLock::ScopedLockType l (swap); synth.swap (fresh); }
}

void OurSf2::choose (int bank, int program) { { const ScopedLock g (info); now.bank = bank; now.program = program; } remake(); }
void OurSf2::prepareToPlay (double sr, int) { if (sr != rate) { rate = sr; remake(); } silence = true; gain = Decibels::decibelsToGain (vol->get()); }

void OurSf2::processBlock (AudioBuffer<float>& b, MidiBuffer& midi)
{
    const int n = b.getNumSamples();
    if (b.getNumChannels() < 2) return;
    keys.processNextMidiBuffer (midi, 0, n, true);
    b.clear();
    const SpinLock::ScopedTryLockType l (swap);
    if (! l.isLocked() || synth == nullptr) return;
    if (silence.exchange (false)) synth->quiet();
    synth->shape (atk->get(), rel->get());
    float* x = b.getWritePointer (0); float* y = b.getWritePointer (1);
    int at = 0;
    for (const auto meta : midi)
    {
        const int p = jlimit (at, n, meta.samplePosition);
        if (p > at) { synth->render (x + at, y + at, p - at, 1.0f); at = p; }
        if (meta.numBytes >= 2 && meta.data[0] < 0xf0) synth->event (meta.data[0], meta.data[1], meta.numBytes > 2 ? meta.data[2] : 0);
    }
    if (at < n) synth->render (x + at, y + at, n - at, 1.0f);
    const float to = vol->get() <= -39.9f ? 0.0f : Decibels::decibelsToGain (vol->get());
    b.applyGainRamp (0, n, gain, to); gain = to;
    voices = synth->voices();
}

notes::Setup OurSf2::setup() const { const auto s = state(); notes::Setup r; r.bank = s.bank; r.program = s.program; r.volume = vol->get(); r.attack = atk->get(); r.release = rel->get(); return r; }

void OurSf2::getStateInformation (MemoryBlock& mb)
{
    const auto s = state(); auto* o = new DynamicObject();
    o->setProperty ("file", s.file.getFullPathName()); o->setProperty ("banco", s.bank); o->setProperty ("suono", s.program);
    o->setProperty ("volume", vol->get()); o->setProperty ("attacco", atk->get()); o->setProperty ("rilascio", rel->get());
    toBlock (mb, o);
}
void OurSf2::setStateInformation (const void* d, int n)
{
    const auto v = fromBlock (d, n);
    if (! v.isObject()) return;
    put (vol, (float) v.getProperty ("volume", 0)); put (atk, (float) v.getProperty ("attacco", 0)); put (rel, (float) v.getProperty ("rilascio", 100));
    { const ScopedLock g (info); now.bank = v["banco"]; now.program = v["suono"]; }
    auto p = v["file"].toString();
    // percorso dell'altro sistema (Mac / Windows): conta il nome, che si cerca in Suoni SF2
    if (p.isNotEmpty() && ! File::isAbsolutePath (p)) p = library().getChildFile (p.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false)).getFullPathName();
    open (p.isEmpty() ? File() : File (p));
}

//==============================================================================
// manopola con nome e valore sotto
struct NoteKnob
{
    Slider s { Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox }; AudioParameterFloat* p; const char* name; float def;
    NoteKnob (Component& c, AudioParameterFloat* q, const char* nm, std::function<void()> moved) : p (q), name (nm), def (q->convertFrom0to1 (((AudioProcessorParameter*) q)->getDefaultValue()))
    {
        const auto r = q->range;
        s.setNormalisableRange ({ r.start, r.end, [r] (double, double, double v) { return (double) r.convertFrom0to1 ((float) v); }, [r] (double, double, double v) { return (double) r.convertTo0to1 ((float) v); }, [r] (double, double, double v) { return (double) r.snapToLegalValue ((float) v); } });
        s.setDoubleClickReturnValue (true, def); s.setValue (q->get(), dontSendNotification);
        s.onValueChange = [this, moved] { p->setValueNotifyingHost (p->convertTo0to1 ((float) s.getValue())); moved(); };
        c.addAndMakeVisible (s);
    }
    void sync() { if (std::abs (s.getValue() - p->get()) > 1.0e-4) s.setValue (p->get(), dontSendNotification); }
    void paint (Graphics& g, const String& value) const
    {
        const auto b = s.getBounds();
        g.setColour (col::text); g.setFont (FontOptions (14.5f, Font::bold)); g.drawText (value, b.getX() - 24, b.getBottom() - 2, b.getWidth() + 48, 18, Justification::centred);
        g.setColour (col::dim); g.setFont (FontOptions (12.5f)); g.drawText (TR (name), b.getX() - 24, b.getBottom() + 16, b.getWidth() + 48, 17, Justification::centred);
    }
};

class OurMidiEditor : public AudioProcessorEditor, private Timer
{
public:
    explicit OurMidiEditor (OurMidi& o) : AudioProcessorEditor (o), p (o)
    {
        if (p.kind == OurMidi::transpose)
        {
            const char* names[] = { "-1 ottava", "-1", "0", "+1", "+1 ottava" }; const int by[] = { -12, -1, 0, 1, 12 };
            for (int i = 0; i < 5; ++i)
            {
                auto* b = steps.add (new TextButton (TR (names[i]))); const int d = by[i];
                b->onClick = [this, d] { put (p.semis, d == 0 ? 0.0f : p.semis->get() + (float) d); repaint(); };
                addAndMakeVisible (b);
            }
            setSize (460, 210);
        }
        else
        {
            a = std::make_unique<NoteKnob> (*this, p.thr, "Soglia", [this] { repaint(); });
            b = std::make_unique<NoteKnob> (*this, p.dbl, "Doppi colpi", [this] { repaint(); });
            a->s.setTooltip (TR ("Le note suonate pi\xc3\xb9 piano di cos\xc3\xac non passano"));
            b->s.setTooltip (TR ("Se la stessa nota riparte prima di questo tempo, viene ignorata. 0 = spento. Per la batteria elettronica prova 30 ms"));
            setSize (560, 330);
        }
        startTimerHz (20);
    }
    void resized() override
    {
        for (int i = 0; i < steps.size(); ++i) { const int w = (getWidth() - 28) / 5; steps[i]->setBounds (14 + i * w, 122, w - 6, 42); }
        if (a != nullptr) { a->s.setBounds (90, 186, 92, 92); b->s.setBounds (getWidth() - 182, 186, 92, 92); }
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        if (p.kind == OurMidi::transpose)
        {
            const int v = roundToInt (p.semis->get()), oct = std::abs (v) / 12, rest = std::abs (v) % 12;
            g.setColour (v == 0 ? col::dim : col::text); g.setFont (FontOptions (46.0f, Font::bold)); g.drawText ((v > 0 ? "+" : "") + String (v), 0, 22, getWidth(), 52, Justification::centred);
            String t = v == 0 ? String (TR ("Le note suonano come le tocchi")) : String();
            if (oct > 0) t << oct << " " << (oct == 1 ? TR ("ottava") : TR ("ottave"));
            if (rest > 0) t << (oct > 0 ? TR (" e ") : String()) << rest << " " << (rest == 1 ? TR ("semitono") : TR ("semitoni"));
            if (v != 0) t << " " << (v > 0 ? TR ("sopra") : TR ("sotto"));
            g.setColour (col::dim); g.setFont (FontOptions (14.0f)); g.drawText (t, 0, 82, getWidth(), 20, Justification::centred);
            g.setFont (FontOptions (13.0f)); g.drawText (TR ("Quello che registri resta com'\xc3\xa8: cambia solo quello che senti"), 0, 176, getWidth(), 20, Justification::centred);
            return;
        }
        // ultime note: altezza = forza. Sotto la linea non passano
        const auto r = Rectangle<int> (16, 34, getWidth() - 32, 130).toFloat();
        g.setColour (col::dim); g.setFont (FontOptions (13.0f)); g.drawText (TR ("Forza delle ultime note"), 16, 10, 240, 18, Justification::centredLeft);
        g.setColour (col::lane); g.fillRoundedRectangle (r, 6);
        const int at = p.seenAt.load(), n = jmin (at, OurMidi::kSeen); const float w = r.getWidth() / (float) OurMidi::kSeen;
        for (int i = 0; i < n; ++i)
        {
            const int v = p.seen[(size_t) ((at - n + i) % OurMidi::kSeen)].load(), force = v & 255, fate = v >> 8;
            const float h = r.getHeight() * (float) force / 127.0f, x = r.getX() + (float) (OurMidi::kSeen - n + i) * w;
            g.setColour (fate == 0 ? col::green : fate == 1 ? col::red : col::orange); g.fillRect (x + 2, r.getBottom() - h, w - 4, h);
            if (i == n - 1) { g.setColour (col::text); g.setFont (FontOptions (13.0f, Font::bold)); g.drawText (TR ("Ultima: ") + String (force) + (fate == 0 ? String() : fate == 1 ? TR ("  troppo debole, non passa") : TR ("  doppio colpo, non passa")), getWidth() - 316, 10, 300, 18, Justification::centredRight); }
        }
        const float y = r.getBottom() - r.getHeight() * p.thr->get() / 127.0f;
        g.setColour (col::text); g.fillRect (r.getX(), y - 1, r.getWidth(), 2.0f);
        if (n == 0) { g.setColour (col::dim); g.setFont (FontOptions (14.0f)); g.drawText (TR ("Suona: qui vedi la forza di ogni nota"), r, Justification::centred); }
        a->paint (g, String (roundToInt (p.thr->get())));
        b->paint (g, p.dbl->get() < 0.5f ? String (TR ("Spento")) : String (roundToInt (p.dbl->get())) + " ms");
    }
private:
    void timerCallback() override
    {
        if (a != nullptr) { a->sync(); b->sync(); }
        const int k = p.seenAt.load(); const float v = p.semis != nullptr ? p.semis->get() : 0;
        if (k != shown || ! approximatelyEqual (v, was)) { shown = k; was = v; repaint(); }
    }
    OurMidi& p; OwnedArray<TextButton> steps; std::unique_ptr<NoteKnob> a, b; int shown = -1; float was = 0;
};
AudioProcessorEditor* OurMidi::createEditor() { return new OurMidiEditor (*this); }

//==============================================================================
class OurSf2Editor : public AudioProcessorEditor, public FileDragAndDropTarget, private ListBoxModel, private Timer
{
public:
    explicit OurSf2Editor (OurSf2& o) : AudioProcessorEditor (o), p (o), board (o.keys, MidiKeyboardComponent::horizontalKeyboard),
        v (*this, o.vol, "Volume", [this] { repaint(); }), a (*this, o.atk, "Attacco", [this] { repaint(); }), r (*this, o.rel, "Rilascio", [this] { repaint(); })
    {
        bFile.onClick = [this] { menu(); }; bFile.setTooltip (TR ("Puoi anche trascinare qui un file .sf2")); addAndMakeVisible (bFile);
        search.setTextToShowWhenEmpty (TR ("Cerca un suono (es. bass, piano)..."), col::dim); search.setFont (FontOptions (16.0f)); search.setJustification (Justification::centredLeft); search.onTextChange = [this] { fill(); }; addAndMakeVisible (search);
        list.setModel (this); list.setRowHeight (30); addAndMakeVisible (list);
        a.s.setTooltip (TR ("Rende pi\xc3\xb9 graduale l'inizio delle note")); r.s.setTooltip (TR ("Quanto dura la coda quando lasci il tasto. 100% = come nel file"));
        board.setAvailableRange (24, 108); board.setKeyWidth (18); board.setLowestVisibleKey (36); addAndMakeVisible (board);
        setSize (620, 560);
        timerCallback();
        startTimerHz (8);
    }
    void resized() override
    {
        auto b = getLocalBounds().reduced (14);
        bFile.setBounds (b.removeFromTop (42)); b.removeFromTop (8);
        board.setBounds (b.removeFromBottom (70)); b.removeFromBottom (30);
        auto k = b.removeFromRight (120);
        for (auto* s : { &v.s, &a.s, &r.s }) { s->setBounds (k.removeFromTop (78).withSizeKeepingCentre (78, 78)); k.removeFromTop (42); }
        b.removeFromRight (10);
        search.setBounds (b.removeFromTop (34)); b.removeFromTop (6); list.setBounds (b);
    }
    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        v.paint (g, p.vol->get() <= -39.9f ? String (TR ("Spento")) : (p.vol->get() > 0.04f ? "+" : "") + String (p.vol->get(), 1) + " dB");
        a.paint (g, String (roundToInt (p.atk->get())) + " ms"); r.paint (g, String (roundToInt (p.rel->get())) + "%");
        g.setColour (warn ? col::red : col::dim); g.setFont (FontOptions (13.0f)); g.drawText (say, 14, getHeight() - 108, getWidth() - 28, 20, Justification::centred);
    }
    bool isInterestedInFileDrag (const StringArray& f) override { for (auto& x : f) if (x.endsWithIgnoreCase (".sf2")) return true; return false; }
    void filesDropped (const StringArray& f, int, int) override { for (auto& x : f) if (x.endsWithIgnoreCase (".sf2")) { p.open (File (x)); break; } }
private:
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, Graphics& g, int w, int h, bool) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto& s = shown[(size_t) row]; const bool on = s.bank == cur.bank && s.program == cur.program;
        if (on) g.fillAll (col::accent.withAlpha (0.45f));
        g.setColour (col::text); g.setFont (FontOptions (15.0f)); g.drawText (s.name, 12, 0, w - 130, h, Justification::centredLeft, true);
        g.setColour (col::dim); g.setFont (FontOptions (12.5f)); g.drawText (s.bank == 128 ? String (TR ("Batteria ")) + String (s.program) : s.bank == 0 ? String (s.program + 1) : String (s.program + 1) + TR ("   banco ") + String (s.bank), w - 130, 0, 118, h, Justification::centredRight, true);
    }
    void listBoxItemClicked (int row, const MouseEvent&) override { if (row >= 0 && row < (int) shown.size()) { p.choose (shown[(size_t) row].bank, shown[(size_t) row].program); timerCallback(); } }
    void returnKeyPressed (int row) override { if (row >= 0 && row < (int) shown.size()) { p.choose (shown[(size_t) row].bank, shown[(size_t) row].program); timerCallback(); } }

    void fill()
    {
        shown.clear(); const auto q = search.getText().trim();
        if (cur.font != nullptr) for (auto& s : cur.font->sounds) if (q.isEmpty() || String (s.name).containsIgnoreCase (q) || (s.bank == 128 && TR ("Batteria ").containsIgnoreCase (q))) shown.push_back (s);
        list.updateContent(); list.repaint();
    }
    void timerCallback() override
    {
        const auto s = p.state(); const bool other = s.font != cur.font, moved = s.bank != cur.bank || s.program != cur.program;
        cur = s; v.sync(); a.sync(); r.sync();
        if (other) { fill(); for (int i = 0; i < (int) shown.size(); ++i) if (shown[(size_t) i].bank == cur.bank && shown[(size_t) i].program == cur.program) list.scrollToEnsureRowIsOnscreen (i); }
        if (moved) list.repaint();
        bFile.setButtonText (s.file == File() ? String (TR ("Carica un file SF2...")) : "SF2:  " + s.file.getFullPathName().replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false));
        String t; bool w = false;
        if (s.loading) t = TR ("Carico..."); else if (s.problem.isNotEmpty()) { t = s.problem; w = true; } else if (s.font == nullptr) t = TR ("Nessun suono caricato"); else if (p.voices.load() > 0) t = TR ("Voci che suonano: ") + String (p.voices.load());
        if (t != say || w != warn) { say = t; warn = w; repaint(); }
    }
    void menu()
    {
        const auto file = p.state().file; PopupMenu m;
        m.addItem (1, TR ("Apri un file SF2...")); m.addItem (2, TR ("Togli il suono"), file != File());
        auto l = OurSf2::library().findChildFiles (File::findFiles, true, "*.sf2"); l.sort();
        if (! l.isEmpty()) { m.addSectionHeader (TR ("I miei SF2")); for (int i = 0; i < jmin (400, l.size()); ++i) m.addItem (10 + i, l[i].getFileNameWithoutExtension(), true, l[i] == file); }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (bFile).withMinimumWidth (300).withStandardItemHeight (32), [sp = SafePointer<OurSf2Editor> (this), l] (int k) {
            if (sp == nullptr || k == 0) return;
            if (k != 1) { sp->p.open (k == 2 ? File() : l[k - 10]); return; }
            sp->chooser = std::make_unique<FileChooser> (TR ("Scegli un file .sf2"), File::getSpecialLocation (File::userDocumentsDirectory), "*.sf2");
            sp->chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [sp] (const FileChooser& fc) { if (sp != nullptr && fc.getResult() != File()) sp->p.open (fc.getResult()); });
        });
    }
    OurSf2& p; TextButton bFile; TextEditor search; ListBox list; MidiKeyboardComponent board; NoteKnob v, a, r;
    OurSf2::State cur; std::vector<notes::Font::Sound> shown; String say; bool warn = false; std::unique_ptr<FileChooser> chooser;
};
AudioProcessorEditor* OurSf2::createEditor() { return new OurSf2Editor (*this); }
#endif
