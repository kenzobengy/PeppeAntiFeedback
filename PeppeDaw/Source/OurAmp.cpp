#include "OurAmp.h"
#if ! PALCO_STUDIO_FREE
#include "Style.h"
#include "Lang.h"
#include "Templates.h"

using namespace juce;

PluginDescription OurAmp::describe()
{
    PluginDescription d;
    d.name = d.descriptiveName = "Ampli NAM"; d.pluginFormatName = OurPlugin::formatName; d.category = "Distortion";
    d.manufacturerName = "PalcoDaw"; d.version = "1"; d.fileOrIdentifier = id;
    d.uniqueId = d.deprecatedUid = 0x50414c20; d.numInputChannels = d.numOutputChannels = 2;
    return d;
}

OurAmp::OurAmp() : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo()).withOutput ("Out", AudioChannelSet::stereo())) {}

void OurAmp::prepareToPlay (double sr, int n)
{
    amp.setPlayConfigDetails (2, 2, sr, n);
    amp.prepareToPlay (sr, n);
    setLatencySamples (amp.getLatencySamples());
}

void OurAmp::take (bool cab, const File& f)
{
    File use = f;
    if (f != File() && ! f.isAChildOf (library (false)))
    {
        const auto dir = library (cab);
        dir.createDirectory();
        auto to = dir.getChildFile (f.getFileName());
        // stesso nome ma contenuto diverso: si tengono tutti e due
        for (int k = 2; to.existsAsFile() && ! to.hasIdenticalContentTo (f); ++k) to = dir.getChildFile (f.getFileNameWithoutExtension() + " " + String (k) + f.getFileExtension());
        if (to.existsAsFile() || f.copyFileTo (to)) use = to;
    }
    if (cab) amp.setCab (use); else amp.setSound (use);
}

bool OurAmp::waitReady (int ms) const
{
    for (int t = 0; t < ms && (amp.sound().loading || amp.cab().loading); t += 20) Thread::sleep (20);
    return ! amp.sound().loading && ! amp.cab().loading;
}

void OurAmp::getStateInformation (MemoryBlock& mb)
{
    MemoryBlock in;
    amp.getStateInformation (in);
    auto* o = new DynamicObject();
    o->setProperty ("ampli", in.toBase64Encoding());
    o->setProperty ("preset", preset);
    const auto t = JSON::toString (var (o), true);
    mb.replaceAll (t.toRawUTF8(), t.getNumBytesAsUTF8());
}

void OurAmp::setStateInformation (const void* d, int n)
{
    const auto v = JSON::parse (String::fromUTF8 ((const char*) d, n));
    MemoryBlock in;
    if (! v.isObject() || ! in.fromBase64Encoding (v["ampli"].toString())) return;
    amp.setStateInformation (in.getData(), (int) in.getSize());
    preset = v["preset"].toString();
}

//==============================================================================
class OurAmpEditor : public AudioProcessorEditor, public FileDragAndDropTarget, private Timer
{
public:
    explicit OurAmpEditor (OurAmp& o) : AudioProcessorEditor (o), p (o)
    {
        box.onChange = [this] { pick(); };
        bSave.onClick = [this] { save(); };
        bNam.onClick = [this] { menu (false); };
        bIr.onClick = [this] { menu (true); };
        bNam.setTooltip (TR ("Puoi anche trascinare qui un file .nam")); bIr.setTooltip (TR ("La cassa (IR) \xc3\xa8 un file .wav: puoi anche trascinarlo qui. Se il suono la comprende gi\xc3\xa0, non serve"));
        tFull.setTooltip (TR ("Full: suono completo. Spento = Lite, pesa molto meno sul computer"));
        for (auto* c : std::initializer_list<Component*> { &box, &bSave, &bNam, &bIr, &tFull, &tCab }) addAndMakeVisible (c);
        const char* ids[] = { "gain", "bass", "middle", "treble", "volume" };
        for (size_t i = 0; i < 5; ++i)
        {
            auto& s = knobs[i];
            s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
            addAndMakeVisible (s);
            att[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.amp.apvts, ids[i], s);
            s.setDoubleClickReturnValue (true, 5.0);
            s.onValueChange = [this] { repaint(); };
            prm[i] = p.amp.apvts.getParameter (ids[i]);
        }
        fullAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.amp.apvts, "full", tFull);
        cabAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.amp.apvts, "cab", tCab);
        fill();
        setSize (620, 330);
        timerCallback();
        startTimerHz (8);
    }

    void resized() override
    {
        const int w = getWidth();
        box.setBounds (14, 12, w - 138, 36); bSave.setBounds (w - 114, 12, 100, 36);
        bNam.setBounds (14, 60, w - 138, 42); tFull.setBounds (w - 114, 62, 104, 38);
        bIr.setBounds (14, 110, w - 138, 42); tCab.setBounds (w - 114, 112, 104, 38);
        for (int i = 0; i < 5; ++i) knobs[(size_t) i].setBounds (14 + i * (w - 28) / 5 + ((w - 28) / 5 - 88) / 2, 166, 88, 88);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        const char* names[] = { "Gain", "Bassi", "Medi", "Alti", "Output" };
        for (size_t i = 0; i < 5; ++i)
        {
            const auto b = knobs[i].getBounds();
            g.setColour (col::text); g.setFont (FontOptions (13.5f, Font::bold)); g.drawText (prm[i]->getCurrentValueAsText(), b.getX() - 14, b.getBottom() - 2, b.getWidth() + 28, 18, Justification::centred);
            g.setColour (col::dim); g.setFont (FontOptions (12.5f)); g.drawText (TR (names[i]), b.getX() - 14, b.getBottom() + 15, b.getWidth() + 28, 17, Justification::centred);
        }
        g.setColour (warn ? col::red : col::dim); g.setFont (FontOptions (13.0f)); g.drawText (say, 14, getHeight() - 28, getWidth() - 28, 20, Justification::centred);
    }

    bool isInterestedInFileDrag (const StringArray& f) override { for (auto& x : f) if (isNam (x) || isIr (x)) return true; return false; }
    void filesDropped (const StringArray& f, int, int) override
    {
        for (auto& x : f) if (isNam (x)) { p.take (false, File (x)); break; }
        for (auto& x : f) if (isIr (x)) { p.take (true, File (x)); break; }
    }

private:
    static bool isNam (const String& f) { return f.endsWithIgnoreCase (".nam"); }
    static bool isIr (const String& f) { return f.endsWithIgnoreCase (".wav") || f.endsWithIgnoreCase (".aif") || f.endsWithIgnoreCase (".aiff") || f.endsWithIgnoreCase (".flac"); }

    void timerCallback() override
    {
        const auto s = p.amp.sound(), c = p.amp.cab();
        auto name = [] (const PampProcessor::Slot& x) { return x.file.getFullPathName().replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).upToLastOccurrenceOf (".", false, false); };
        bNam.setButtonText (s.file == File() ? String (TR ("Carica NAM...")) : "NAM:  " + name (s));
        bIr.setButtonText (c.file == File() ? String (TR ("Carica IR (cassa)...")) : "IR:  " + name (c));
        tFull.setEnabled (s.file == File() || p.amp.soundHasSizes());
        tCab.setEnabled (c.file != File());
        String t; bool w = false;
        if (s.problem.isNotEmpty()) { t = "NAM: " + s.problem + TR (". Premi il pulsante NAM e sceglilo di nuovo."); w = true; }
        else if (c.problem.isNotEmpty()) { t = "IR: " + c.problem; w = true; }
        else if (s.loading || c.loading) t = TR ("Carico...");
        else if (s.file == File()) t = TR ("Nessun suono caricato: la chitarra passa com'\xc3\xa8");
        else if (p.amp.getLatencySamples() > 0) t = TR ("Questo suono \xc3\xa8 fatto per un'altra frequenza: aggiunge un piccolo ritardo");
        if (t != say || w != warn) { say = t; warn = w; repaint(); }
        if (shown != p.preset) showPreset();
    }

    void menu (bool cab)
    {
        const auto now = (cab ? p.amp.cab() : p.amp.sound()).file;
        PopupMenu m;
        m.addItem (1, cab ? TR ("Apri un file IR...") : TR ("Apri un file NAM..."));
        m.addItem (2, cab ? TR ("Togli la cassa") : TR ("Togli il suono"), now != File());
        auto list = OurAmp::library (cab).findChildFiles (File::findFiles, false, cab ? "*.wav;*.aif;*.aiff;*.flac" : "*.nam");
        list.sort();
        if (! list.isEmpty())
        {
            m.addSectionHeader (cab ? TR ("Le mie casse") : TR ("I miei suoni"));
            for (int i = 0; i < jmin (400, list.size()); ++i) m.addItem (10 + i, list[i].getFileNameWithoutExtension(), true, list[i] == now);
        }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (cab ? bIr : bNam).withMinimumWidth (300).withStandardItemHeight (32), [sp = SafePointer<OurAmpEditor> (this), cab, list] (int r) {
            if (sp == nullptr || r == 0) return;
            if (r == 1) sp->choose (cab); else sp->p.take (cab, r == 2 ? File() : list[r - 10]);
        });
    }
    void choose (bool cab)
    {
        chooser = std::make_unique<FileChooser> (cab ? TR ("Scegli la cassa (.wav)") : TR ("Scegli i file .nam (anche pi\xc3\xb9 di uno)"), File::getSpecialLocation (File::userDocumentsDirectory), cab ? "*.wav;*.aif;*.aiff;*.flac" : "*.nam");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems, [this, cab] (const FileChooser& fc) {
            // se ne scegli tanti entrano tutti nella raccolta, e suona il primo
            auto r = fc.getResults();
            for (int i = r.size(); --i >= 0;) p.take (cab, r[i]);
        });
    }

    void fill()
    {
        box.clear (dontSendNotification);
        mine = PluginPresets::list (p.getName());
        for (int i = 0; i < mine.size(); ++i) box.addItem (mine[i].getFileNameWithoutExtension(), i + 1);
        showPreset();
    }
    void showPreset()
    {
        shown = p.preset;
        box.setSelectedId (0, dontSendNotification);
        box.setText (shown.isNotEmpty() ? shown : mine.isEmpty() ? String (TR ("I miei preset (premi Salva per farne uno)")) : String (TR ("I miei preset")), dontSendNotification);
    }
    void pick()
    {
        const int i = box.getSelectedId() - 1;
        String err;
        if (i >= 0 && i < mine.size() && PluginPresets::load (p, mine[i], err)) p.preset = mine[i].getFileNameWithoutExtension();
        showPreset(); repaint();
    }
    void save()
    {
        auto* aw = new AlertWindow (TR ("Salva preset"), TR ("Ricorda il suono NAM, la cassa e tutte le manopole. Lo ritrovi in ogni progetto."), MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", p.preset);
        aw->addButton (TR ("Salva"), 1, KeyPress (KeyPress::returnKey)); aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([sp = SafePointer<OurAmpEditor> (this), aw] (int r) {
            const auto n = aw->getTextEditorContents ("n").trim();
            if (sp == nullptr || r != 1 || n.isEmpty()) return;
            String err; const auto was = sp->p.preset;
            sp->p.preset = n;
            if (! PluginPresets::save (sp->p, n, err)) { sp->p.preset = was; AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Preset", err); }
            sp->fill();
        }), true);
    }

    OurAmp& p;
    ComboBox box; TextButton bSave { TR ("Salva") }, bNam, bIr; ToggleButton tFull { "Full" }, tCab { TR ("Cassa") };
    std::array<Slider, 5> knobs; std::array<RangedAudioParameter*, 5> prm {};
    std::array<std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>, 5> att;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> fullAtt, cabAtt;
    std::unique_ptr<FileChooser> chooser; Array<File> mine; String shown, say; bool warn = false;
};

AudioProcessorEditor* OurAmp::createEditor() { return new OurAmpEditor (*this); }
#endif
