#include "PluginEditor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "Touch.h"
#include "Diag.h"

using namespace juce;

namespace col
{
    static const Colour bg       (0xff15181d);
    static const Colour panel    (0xff1f242b);
    static const Colour text     (0xffe8eaed);
    static const Colour dim      (0xff9aa3ad);
    static const Colour accent   (0xff2fa8e0);
    static const Colour orange   (0xffff9f1c);
    static const Colour red      (0xffff4d4d);
    static const Colour green    (0xff3ccf6e);
}

static String fmtFreq (float f)
{
    return f >= 1000.0f ? String (f / 1000.0f, 2) + " kHz" : String ((int) std::round (f)) + " Hz";
}

static String srcName (NotchSource s)
{
    switch (s) { case NotchSource::Auto: return "Automatica"; case NotchSource::Manuale: return "Manuale"; default: return "Live"; }
}

//==============================================================================
PafLookAndFeel::PafLookAndFeel()
{
    setColour (ResizableWindow::backgroundColourId, col::bg);
    setColour (TextButton::buttonColourId, col::panel.brighter (0.08f));
    setColour (TextButton::buttonOnColourId, col::accent);
    setColour (TextButton::textColourOffId, col::text);
    setColour (TextButton::textColourOnId, Colours::white);
    setColour (Label::textColourId, col::text);
    setColour (Slider::thumbColourId, col::accent);
    setColour (Slider::trackColourId, col::accent.withAlpha (0.6f));
    setColour (Slider::backgroundColourId, col::panel.brighter (0.15f));
    setColour (Slider::textBoxTextColourId, col::text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (ToggleButton::textColourId, col::text);
    setColour (ToggleButton::tickColourId, col::accent);
    setColour (ListBox::backgroundColourId, col::panel);
    setColour (AlertWindow::backgroundColourId, col::panel);
    setColour (AlertWindow::textColourId, col::text);
    setColour (TextEditor::backgroundColourId, col::bg);
    setColour (TextEditor::textColourId, col::text);
}

//==============================================================================
float SpectrumView::xFor (float f) const
{
    return (float) getWidth() * std::log (f / 30.0f) / std::log (20000.0f / 30.0f);
}

float SpectrumView::yFor (float db) const
{
    return jlimit (0.0f, (float) getHeight(), (float) getHeight() * (-db / 110.0f));
}

void SpectrumView::setData (const std::array<float, Engine::specPoints>& s,
                            std::vector<NotchInfo> f, std::vector<std::pair<float,float>> d)
{
    spec = s; fixed = std::move (f); dyn = std::move (d);
    repaint();
}

void SpectrumView::resized()
{
    if (getWidth() <= 0 || getHeight() <= 0) return;
    grid = Image (Image::RGB, getWidth(), getHeight(), true);
    Graphics g (grid);
    g.fillAll (Colour (0xff0e1013));
    g.setFont (FontOptions (11.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        float x = xFor (f);
        g.setColour (Colours::white.withAlpha (0.08f));
        g.drawVerticalLine ((int) x, 0.0f, (float) getHeight());
        g.setColour (col::dim);
        g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), (int) x + 2, getHeight() - 14, 40, 12, Justification::left);
    }
    for (int db = -20; db >= -100; db -= 20)
    {
        float y = yFor ((float) db);
        g.setColour (Colours::white.withAlpha (0.06f));
        g.drawHorizontalLine ((int) y, 0.0f, (float) getWidth());
        g.setColour (col::dim);
        g.drawText (String (db), 2, (int) y - 12, 40, 12, Justification::left);
    }
}

void SpectrumView::paint (Graphics& g)
{
    if (grid.isValid()) g.drawImageAt (grid, 0, 0);

    Path p;
    for (int i = 0; i < Engine::specPoints; ++i)
    {
        float x = xFor (Engine::specPointFreq (i)), y = yFor (spec[(size_t) i]);
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (col::accent);
    g.strokePath (p, PathStrokeType (1.5f));

    g.setFont (FontOptions (11.0f));
    for (auto& n : fixed)
    {
        float x = xFor (n.freq);
        g.setColour (col::orange.withAlpha (0.8f));
        g.fillRect (x - 1.0f, 0.0f, 2.0f, (float) getHeight() * jlimit (0.1f, 1.0f, -n.depthDb / 18.0f));
    }
    for (auto& d : dyn)
    {
        float x = xFor (d.first);
        g.setColour (col::red);
        g.fillRect (x - 1.5f, 0.0f, 3.0f, (float) getHeight() * jlimit (0.05f, 1.0f, -d.second / 18.0f));
    }
    g.setColour (col::dim);
    g.drawText ("arancio = profilo   rosso = live", getWidth() - 200, 2, 196, 14, Justification::right);
}

void LevelMeter::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (col::panel.brighter (0.1f));
    g.fillRoundedRectangle (r, 3.0f);
    float frac = jlimit (0.0f, 1.0f, (level + 60.0f) / 60.0f);
    g.setColour (level > -6.0f ? col::red : level > -18.0f ? col::orange : col::green);
    g.fillRoundedRectangle (r.withWidth (r.getWidth() * frac), 3.0f);
}

//==============================================================================
void PafEditor::ProfileListModel::paintListBoxItem (int row, Graphics& g, int w, int h, bool sel)
{
    if (row < 0 || row >= items.size()) return;
    if (sel) g.fillAll (col::accent.withAlpha (0.5f));
    g.setColour (col::text);
    g.setFont (FontOptions (17.0f));
    auto t = items[row] + (items[row] == current ? "   (caricato)" : "");
    g.drawText (t, 10, 0, w - 20, h, Justification::centredLeft);
}

void PafEditor::NotchListModel::paintListBoxItem (int row, Graphics& g, int w, int h, bool sel)
{
    if (row < 0 || row >= (int) items.size()) return;
    if (sel) g.fillAll (col::accent.withAlpha (0.5f));
    auto& n = items[(size_t) row];
    g.setColour (col::text);
    g.setFont (FontOptions (17.0f));
    g.drawText (fmtFreq (n.freq), 10, 0, w / 3, h, Justification::centredLeft);
    g.drawText (String (n.depthDb, 1) + " dB", w / 3, 0, w / 4, h, Justification::centredLeft);
    const int lvl = riskLevel (notchRisk (n.count, n.needDb, n.peakDb));
    g.setColour (lvl == 2 ? col::red : lvl == 1 ? col::orange : col::green);
    g.drawText (lvl == 2 ? "Alto" : lvl == 1 ? "Medio" : "Basso", w / 3 + w / 4, 0, w / 6, h, Justification::centredLeft);
    g.setColour (col::dim);
    g.drawText (srcName (n.source), w / 3 + w / 4 + w / 6, 0, w / 4, h, Justification::centredLeft);
}

//==============================================================================
void PafEditor::setupKnob (Knob& k, Component& parent, const String& id, const String& text)
{
    k.label.setText (text, dontSendNotification);
    k.label.setFont (FontOptions (16.0f));
    k.slider.setTextBoxStyle (Slider::TextBoxRight, false, 90, 28);
    k.slider.setSliderSnapsToMousePosition (false);
    k.slider.setVelocityBasedMode (false);
    parent.addAndMakeVisible (k.label);
    parent.addAndMakeVisible (k.slider);
    k.att = std::make_unique<SA> (proc.apvts, id, k.slider);
}

PafEditor::PafEditor (PafProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    title.setText (String ("Peppe AntiFeedback ") + PAF_VERSION_TEXT, dontSendNotification);
    title.setFont (FontOptions (20.0f, Font::bold));
    addAndMakeVisible (title);
    credit.setText (String::fromUTF8 ("\xc2\xa9 2026 Giuseppe Madonia"), dontSendNotification);
    credit.setFont (FontOptions (11.0f));
    credit.setColour (Label::textColourId, Colour (0xff8a93a3).withAlpha (0.7f));
    addAndMakeVisible (credit);

    onBtn.setClickingTogglesState (true);
    onBtn.setColour (TextButton::buttonOnColourId, col::green.darker (0.2f));
    onAtt = std::make_unique<BA> (proc.apvts, "on", onBtn);
    addAndMakeVisible (onBtn);
    micBtn.setClickingTogglesState (true);
    micBtn.setColour (TextButton::buttonOnColourId, col::red.darker (0.2f));
    micAtt = std::make_unique<BA> (proc.apvts, "micmute", micBtn);
    addAndMakeVisible (micBtn);

    const char* tabNames[3] = { "LIVE", "CALIBRAZIONE", "PROFILI" };
    for (int i = 0; i < 3; ++i)
    {
        tabBtns[i].setButtonText (tabNames[i]);
        tabBtns[i].setRadioGroupId (100);
        tabBtns[i].setClickingTogglesState (true);
        tabBtns[i].onClick = [this, i] { showPage (i); };
        addAndMakeVisible (tabBtns[i]);
        addChildComponent (pages[i]);
    }

    profileLabel.setFont (FontOptions (16.0f));
    profileLabel.setJustificationType (Justification::centredRight);
    addAndMakeVisible (profileLabel);

    specAtt = std::make_unique<BA> (proc.apvts, "spectrum", specToggle);
    specToggle.onClick = [this] { resized(); };
    addAndMakeVisible (specToggle);
    addAndMakeVisible (meter);
    addChildComponent (spectrum);

    // ---- LIVE
    auto& lp = pages[0];
    liveBtn.setClickingTogglesState (true);
    liveBtn.setColour (TextButton::buttonOnColourId, col::green.darker (0.2f));
    liveAtt = std::make_unique<BA> (proc.apvts, "livemode", liveBtn);
    lp.addAndMakeVisible (liveBtn);
    liveModeInfo.setFont (FontOptions (16.0f));
    lp.addAndMakeVisible (liveModeInfo);
    const char* pn[4] = { "Morbido", "Normale", "Aggressivo", "Personalizzato" };
    for (int i = 0; i < 4; ++i)
    {
        presetBtns[i].setButtonText (pn[i]);
        presetBtns[i].onClick = [this, i] {
            if (i < 3) proc.applyPreset (i);
            else if (auto* prm = proc.apvts.getParameter ("preset")) prm->setValueNotifyingHost (prm->convertTo0to1 (3.0f));
        };
        lp.addAndMakeVisible (presetBtns[i]);
    }
    setupKnob (kSens, lp, "sens", String::fromUTF8 ("Sensibilit\xc3\xa0"));
    setupKnob (kConfirm, lp, "confirm", "Tempo di conferma");
    setupKnob (kDepth, lp, "maxdepth", String::fromUTF8 ("Profondit\xc3\xa0 max notch"));
    setupKnob (kNum, lp, "numlive", "Numero filtri live");
    setupKnob (kRelease, lp, "release", "Rilascio");
    learnAtt = std::make_unique<BA> (proc.apvts, "learn", learnToggle);
    lp.addAndMakeVisible (learnToggle);
    for (auto* l : { &liveInfo, &learnedInfo }) { l->setFont (FontOptions (16.0f)); lp.addAndMakeVisible (*l); }
    reviewBtn.onClick = [this] { reviewLearned(); };
    lp.addAndMakeVisible (reviewBtn);

    // ---- CALIBRAZIONE
    auto& cp = pages[1];
    manTitle.setText ("2. CALIBRAZIONE MANUALE - alza tu il gain piano piano (da sola o dopo la completa)", dontSendNotification);
    autoTitle.setText ("1. CALIBRAZIONE COMPLETA - misura (sweep / rumore rosa) + aumento automatico del gain", dontSendNotification);
    commonTitle.setText ("LIMITI E SICUREZZA (valgono per entrambe)", dontSendNotification);
    for (auto* l : { &manTitle, &autoTitle, &commonTitle })
    { l->setFont (FontOptions (16.0f, Font::bold)); l->setColour (Label::textColourId, col::accent); cp.addAndMakeVisible (*l); }
    for (auto* l : { &manStatus, &autoStatus })
    { l->setFont (FontOptions (16.0f)); l->setJustificationType (Justification::topLeft); cp.addAndMakeVisible (*l); }
    setupKnob (kLimit, cp, "callimit", "Limite notch");
    setupKnob (kTest, cp, "testlevel", "Livello segnale di test");
    setupKnob (kRamp, cp, "maxramp", "Aumento gain max");
    testSigLabel.setText ("Segnale di test", dontSendNotification);
    testSigLabel.setFont (FontOptions (16.0f));
    testSigBox.addItemList ({ "Sweep", "Rumore rosa", "Entrambi (sweep + rumore rosa)" }, 1);
    cp.addAndMakeVisible (testSigLabel);
    cp.addAndMakeVisible (testSigBox);
    testSigAtt = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "testsignal", testSigBox);
    setupKnob (kCeiling, cp, "ceiling", "Limiter di sicurezza");
    manBtn.onClick = [this] {
        if (proc.engine.getStatus().mode == EngineMode::CalManual) { proc.engine.stopCalibration(); if (proc.diagStarted) Diag::log ("Calibrazione manuale fermata"); }
        else { proc.engine.startManual(); if (proc.diagStarted) Diag::log ("Calibrazione manuale avviata"); }
    };
    autoBtn.onClick = [this] {
        if (proc.engine.getStatus().mode == EngineMode::CalAuto) { proc.engine.stopCalibration(); if (proc.diagStarted) Diag::log ("Calibrazione completa fermata"); }
        else { proc.engine.startAuto(); if (proc.diagStarted) Diag::log ("Calibrazione completa avviata"); }
    };
    cp.addAndMakeVisible (manBtn);
    cp.addAndMakeVisible (autoBtn);

    // ---- PROFILI
    auto& pp = pages[2];
    profTitle.setText ("Profili salvati", dontSendNotification);
    notchTitle.setText ("Frequenze del profilo (ordinate per rischio)", dontSendNotification);
    for (auto* l : { &profTitle, &notchTitle })
    { l->setFont (FontOptions (16.0f, Font::bold)); l->setColour (Label::textColourId, col::accent); pp.addAndMakeVisible (*l); }
    profList.setRowHeight (38);
    notchList.setRowHeight (34);
    pp.addAndMakeVisible (profList);
    pp.addAndMakeVisible (notchList);
    for (auto* b : { &bNew, &bLoad, &bSave, &bRename, &bDelete, &bImport, &bExport, &bRemoveNotch, &bMixerList })
        pp.addAndMakeVisible (*b);
    notchDepth.setRange (-24.0, -1.0, 0.5);
    notchDepth.setTextValueSuffix (" dB");
    notchDepth.setTextBoxStyle (Slider::TextBoxRight, false, 90, 28);
    notchDepth.setEnabled (false);
    pp.addAndMakeVisible (notchDepth);

    notchModel.onSelect = [this] {
        int r = notchList.getSelectedRow();
        bool ok = r >= 0 && r < (int) notchModel.items.size();
        notchDepth.setEnabled (ok);
        if (ok) notchDepth.setValue (notchModel.items[(size_t) r].depthDb, dontSendNotification);
    };
    notchDepth.onValueChange = [this] {
        int r = notchList.getSelectedRow();
        if (r >= 0) proc.engine.setFixedNotchDepth (r, (float) notchDepth.getValue());
    };
    bMixerList.onClick = [this] { showMixerList(); };
    // solo standalone: rapporto per l'assistenza (registri + profili)
    bReport.onClick = [this] {
        Array<File> extra;
        for (auto& f : File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("PeppeAntiFeedback").getChildFile ("Profili").findChildFiles (File::findFiles, false, "*.paf"))
            extra.add (f);
        auto z = Diag::createReport (extra, String ("PeppeAntiFeedback ") + PAF_VERSION_TEXT + " standalone");
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rapporto per l'assistenza",
            z.existsAsFile() ? "Rapporto creato sul desktop:\n" + z.getFileName() + "\n\nMandalo in chat." : String ("Rapporto non creato."));
        if (z.existsAsFile()) z.revealToUser();
    };
    bReport.setTooltip ("Crea uno ZIP con i registri e i profili da mandare all'assistenza");
    if (proc.diagStarted) pp.addAndMakeVisible (bReport);
    bRemoveNotch.onClick = [this] {
        int r = notchList.getSelectedRow();
        if (r >= 0) { proc.engine.removeFixedNotch (r); notchList.deselectAllRows(); refreshNotches(); }
    };

    bNew.onClick = [this] {
        askName ("Nuovo profilo", "Profilo " + Time::getCurrentTime().formatted ("%d-%m-%Y"), [this] (String n) {
            n = ProfileManager::uniqueName (n);
            proc.newProfile (n); refreshProfiles(); refreshNotches();
        });
    };
    bLoad.onClick = [this] {
        auto n = selectedProfile();
        if (n.isEmpty()) { info ("Seleziona un profilo dalla lista."); return; }
        if (! proc.loadProfile (n)) info ("Impossibile caricare il profilo.");
        refreshProfiles(); refreshNotches();
    };
    bSave.onClick = [this] {
        if (proc.hasProfile()) { proc.saveProfile(); info ("Profilo \"" + proc.getProfileName() + "\" salvato."); refreshProfiles(); }
        else askName ("Salva profilo", "Profilo " + Time::getCurrentTime().formatted ("%d-%m-%Y"), [this] (String n) {
            proc.saveProfileAs (ProfileManager::uniqueName (n)); refreshProfiles();
        });
    };
    bRename.onClick = [this] {
        auto n = selectedProfile();
        if (n.isEmpty()) { info ("Seleziona un profilo dalla lista."); return; }
        askName ("Rinomina profilo", n, [this, n] (String nn) {
            nn = ProfileManager::sanitize (nn);
            if (nn == n) return;
            if (ProfileManager::fileFor (nn).exists()) { info (String::fromUTF8 ("Esiste gi\xc3\xa0 un profilo con questo nome.")); return; }
            if (ProfileManager::rename (n, nn) && proc.getProfileName() == n) proc.setProfileNameOnly (nn);
            refreshProfiles();
        });
    };
    bDelete.onClick = [this] {
        auto n = selectedProfile();
        if (n.isEmpty()) { info ("Seleziona un profilo dalla lista."); return; }
        askConfirm ("Elimina profilo", "Eliminare il profilo \"" + n + "\"?", [this, n] {
            ProfileManager::remove (n);
            if (proc.getProfileName() == n) proc.setProfileNameOnly ({});
            refreshProfiles();
        });
    };
    bExport.onClick = [this] {
        auto n = selectedProfile();
        if (n.isEmpty()) { info ("Seleziona un profilo dalla lista."); return; }
        chooser = std::make_unique<FileChooser> ("Esporta profilo",
                    File::getSpecialLocation (File::userDesktopDirectory).getChildFile (n + ".paf"), "*.paf");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::warnAboutOverwriting, [this, n] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f != File()) info (ProfileManager::exportTo (n, f) ? "Profilo esportato." : "Esportazione non riuscita.");
        });
    };
    bImport.onClick = [this] {
        chooser = std::make_unique<FileChooser> ("Importa profilo", File::getSpecialLocation (File::userDesktopDirectory), "*.paf");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f == File()) return;
            String name;
            if (ProfileManager::importFrom (f, name)) { refreshProfiles(); info ("Importato come \"" + name + "\"."); }
            else info ("File non valido.");
        });
    };

    standalone = PluginHostType::getPluginLoadedAs() == AudioProcessor::wrapperType_Standalone;
    if (standalone)
    {
        lnf.touch = touchScreen();
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (this);
       #else
        menuBar = std::make_unique<MenuBarComponent> (this);
        addAndMakeVisible (*menuBar);
       #endif
        // questi comandi stanno nel menu Profilo, File e Aiuto
        for (auto* b : { &bRename, &bDelete, &bImport, &bExport, &bMixerList, &bReport }) b->setVisible (false);
    }

    tabBtns[0].setToggleState (true, dontSendNotification);
    showPage (0);
    refreshProfiles();
    refreshNotches();

    setResizable (true, true);
    setResizeLimits (760, 560 + barHeight(), 1800, 1200);
    setSize (960, 680 + barHeight());
    startTimerHz (15);
}

PafEditor::~PafEditor()
{
    stopTimer();
   #if JUCE_MAC
    if (standalone) MenuBarModel::setMacMainMenu (nullptr);
   #endif
    menuBar.reset();
    setLookAndFeel (nullptr);
}

void PafLookAndFeel::drawMenuBarBackground (Graphics& g, int w, int h, bool, MenuBarComponent&)
{
    g.fillAll (col::panel);
    g.setColour (Colours::white.withAlpha (0.12f));
    g.fillRect (0, h - 1, w, 1);
}

// il pulsante "Options" della finestra ha dentro la scheda audio: ora e nel menu Audio
void PafEditor::hideOptionsButton()
{
    if (auto* w = getTopLevelComponent())
        for (auto* c : w->getChildren())
            if (auto* b = dynamic_cast<TextButton*> (c))
                if (b->getButtonText() == "Options" && b->isVisible()) b->setVisible (false);
}

StringArray PafEditor::getMenuBarNames() { return { "File", "Profilo", "Audio", "Vista", "Aiuto" }; }

PopupMenu PafEditor::getMenuForIndex (int, const String& name)
{
    PopupMenu m;
    Component::SafePointer<PafEditor> sp (this);
    int next = 1;
    auto add = [&next, sp] (PopupMenu& menu, const String& text, std::function<void (PafEditor&)> f, bool enabled = true, bool ticked = false) {
        PopupMenu::Item i (text);
        i.itemID = next++;
        i.isEnabled = enabled;
        i.isTicked = ticked;
        i.action = [sp, f] { if (sp != nullptr) f (*sp.getComponent()); };
        menu.addItem (std::move (i));
    };
    // i comandi sul profilo chiedono quale, cosi funzionano da qualunque pagina
    const auto names = ProfileManager::list();
    auto forProfile = [&] (const String& title, TextButton PafEditor::* button) {
        PopupMenu s;
        for (auto& n : names)
            add (s, n, [n, button] (PafEditor& e) {
                e.refreshProfiles();
                const int row = e.profModel.items.indexOf (n);
                if (row < 0) return;
                e.profList.selectRow (row);
                (e.*button).onClick();
            }, true, n == proc.getProfileName());
        m.addSubMenu (title, s, names.size() > 0);
    };

    if (name == "File")
    {
        add (m, "Importa profilo...", [] (PafEditor& e) { e.bImport.onClick(); });
        forProfile ("Esporta profilo", &PafEditor::bExport);
        m.addSeparator();
        add (m, "Esci", [] (PafEditor&) { if (auto* a = JUCEApplicationBase::getInstance()) a->systemRequestedQuit(); });
    }
    else if (name == "Profilo")
    {
        add (m, "Nuovo...", [] (PafEditor& e) { e.bNew.onClick(); });
        forProfile ("Carica", &PafEditor::bLoad);
        add (m, "Salva", [] (PafEditor& e) { e.bSave.onClick(); });
        forProfile ("Rinomina", &PafEditor::bRename);
        forProfile ("Elimina", &PafEditor::bDelete);
        m.addSeparator();
        add (m, "Elenco inneschi", [] (PafEditor& e) { e.bMixerList.onClick(); });
        add (m, "Inneschi memorizzati", [] (PafEditor& e) { e.reviewBtn.onClick(); }, reviewBtn.isEnabled());
    }
    else if (name == "Audio")
    {
        add (m, "Scheda audio...", [] (PafEditor&) { if (auto* h = StandalonePluginHolder::getInstance()) h->showAudioSettingsDialog(); });
    }
    else if (name == "Vista")
    {
        add (m, "Spettro", [] (PafEditor& e) { e.specToggle.setToggleState (! e.specToggle.getToggleState(), sendNotification); e.resized(); }, true, specToggle.getToggleState());
    }
    else if (name == "Aiuto")
    {
        add (m, "Informazioni", [] (PafEditor& e) {
            e.info (String ("Peppe AntiFeedback ") + PAF_VERSION_TEXT + String::fromUTF8 ("\n\xc2\xa9 2026 Giuseppe Madonia"));
        });
        add (m, "Crea rapporto per l'assistenza", [] (PafEditor& e) { e.bReport.onClick(); });
    }
    return m;
}

void PafEditor::showPage (int p)
{
    currentPage = p;
    for (int i = 0; i < 3; ++i) pages[i].setVisible (i == p);
    if (p == 2) { refreshProfiles(); refreshNotches(); }
}

String PafEditor::selectedProfile() const
{
    int r = profList.getSelectedRow();
    return r >= 0 && r < profModel.items.size() ? profModel.items[r] : String();
}

void PafEditor::refreshProfiles()
{
    auto sel = selectedProfile();
    profModel.items = ProfileManager::list();
    profModel.current = proc.getProfileName();
    profList.updateContent();
    int idx = profModel.items.indexOf (sel.isNotEmpty() ? sel : profModel.current);
    if (idx >= 0) profList.selectRow (idx); else profList.deselectAllRows();
    profList.repaint();
}

void PafEditor::refreshNotches()
{
    auto list = proc.engine.getFixedNotches();
    bool changed = list.size() != notchModel.items.size();
    for (size_t i = 0; ! changed && i < list.size(); ++i)
        changed = std::abs (list[i].freq - notchModel.items[i].freq) > 0.01f || std::abs (list[i].depthDb - notchModel.items[i].depthDb) > 0.01f;
    if (! changed) return;
    notchModel.items = list;
    notchList.updateContent();
    notchList.repaint();
    notchModel.onSelect();
}

void PafEditor::askName (const String& t, const String& def, std::function<void (String)> cb)
{
    auto* aw = new AlertWindow (t, "Nome:", MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("n", def);
    aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([aw, cb] (int r) {
        auto s = aw->getTextEditorContents ("n").trim();
        if (r == 1 && s.isNotEmpty()) cb (s);
    }), true);
}

void PafEditor::askConfirm (const String& t, const String& msg, std::function<void()> cb)
{
    auto* aw = new AlertWindow (t, msg, MessageBoxIconType::QuestionIcon, this);
    aw->addButton (String::fromUTF8 ("S\xc3\xac"), 1);
    aw->addButton ("No", 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([cb] (int r) { if (r == 1) cb(); }), true);
}

void PafEditor::info (const String& msg)
{
    auto* aw = new AlertWindow ("Peppe AntiFeedback", msg, MessageBoxIconType::NoIcon, this);
    aw->addButton ("OK", 0, KeyPress (KeyPress::returnKey));
    aw->enterModalState (true, nullptr, true);
}

void PafEditor::reviewLearned()
{
    auto learned = proc.engine.getLearnedRecurrent();
    if (learned.empty()) { info ("Nessun innesco ricorrente memorizzato (servono almeno "
                                 + String (Engine::learnRecurrentCount) + " inneschi sulla stessa frequenza)."); return; }
    String msg = "Inneschi ricorrenti memorizzati durante il live:\n\n";
    for (auto& l : learned) msg << fmtFreq (l.freq) << "   (" << l.count << " volte, " << String (l.depthDb, 1) << " dB)\n";
    auto* aw = new AlertWindow ("Inneschi memorizzati", msg, MessageBoxIconType::NoIcon, this);
    if (proc.hasProfile()) aw->addButton ("Unisci a \"" + proc.getProfileName() + "\"", 1);
    aw->addButton ("Salva come nuovo profilo", 2);
    aw->addButton ("Scarta", 3);
    aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([this] (int r) {
        if (r == 1) { proc.mergeLearnedIntoCurrent(); refreshNotches(); info ("Inneschi aggiunti e profilo salvato."); }
        else if (r == 2)
            askName ("Nuovo profilo", "Live " + Time::getCurrentTime().formatted ("%d-%m-%Y"), [this] (String n) {
                proc.saveLearnedAsNew (n); refreshProfiles(); refreshNotches();
                info ("Profilo \"" + proc.getProfileName() + "\" creato e caricato.");
            });
        else if (r == 3) askConfirm ("Scarta", "Scartare gli inneschi memorizzati?", [this] { proc.engine.clearLearned(); });
    }), true);
}

//==============================================================================
// Finestra "Elenco Inneschi": frequenze da impostare su un EQ parametrico
namespace
{
    class MixerListContent : public Component
    {
    public:
        MixerListContent (const String& text, const String& profile) : profileName (profile)
        {
            editor.setMultiLine (true);
            editor.setReadOnly (true);
            editor.setScrollbarsShown (true);
            editor.setFont (FontOptions (Font::getDefaultMonospacedFontName(), 16.0f, Font::plain));
            editor.setColour (TextEditor::backgroundColourId, col::bg);
            editor.setColour (TextEditor::textColourId, col::text);
            editor.setText (text, false);
            addAndMakeVisible (editor);
            saveBtn.onClick = [this] {
                auto def = File::getSpecialLocation (File::userDesktopDirectory)
                               .getChildFile (File::createLegalFileName ("Elenco Inneschi - " + profileName) + ".txt");
                chooser = std::make_unique<FileChooser> ("Salva elenco come testo", def, "*.txt");
                chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                                      | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc) {
                    auto f = fc.getResult();
                    if (f == File()) return;
                    if (! f.hasFileExtension ("txt")) f = f.withFileExtension ("txt");
                    const bool ok = f.replaceWithText (editor.getText());
                    saveBtn.setButtonText (ok ? "Salvato" : "Errore nel salvataggio");
                });
            };
            closeBtn.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };
            addAndMakeVisible (saveBtn);
            addAndMakeVisible (closeBtn);
            setSize (700, 520);
        }
        void paint (Graphics& g) override { g.fillAll (col::panel); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (10);
            auto b = r.removeFromBottom (48);
            closeBtn.setBounds (b.removeFromRight (160).reduced (3));
            saveBtn.setBounds (b.removeFromRight (240).reduced (3));
            editor.setBounds (r.withTrimmedBottom (6));
        }
    private:
        String profileName;
        TextEditor editor;
        TextButton saveBtn { "Salva come testo" }, closeBtn { "Chiudi" };
        std::unique_ptr<FileChooser> chooser;
    };
}

String PafEditor::mixerListText() const
{
    auto list = proc.engine.getFixedNotches();
    const auto name = proc.hasProfile() ? proc.getProfileName() : String::fromUTF8 ("Profilo non salvato");
    String t;
    t << "Elenco Inneschi - " << name << "\n" << Time::getCurrentTime().formatted ("%d/%m/%Y") << "\n";
    t << String::fromUTF8 ("Ordinate per rischio (le prime sono le pi\xc3\xb9 importanti)") << "\n\n";
    if (list.empty()) { t << "Nessuna frequenza nel profilo.\n"; return t; }
    int i = 1;
    for (auto& n : list)
    {
        const int lvl = riskLevel (notchRisk (n.count, n.needDb, n.peakDb));
        const double oct = 2.0 / std::log (2.0) * std::asinh (1.0 / (2.0 * n.q));
        String oct10 = oct > 0.09 && oct < 0.11 ? "1/10 ottava" : String (oct, 2) + " ottave";
        t << String (i++).paddedLeft (' ', 2) << ". "
          << fmtFreq (n.freq).paddedRight (' ', 10)
          << "taglio " << String (n.depthDb, 0).paddedLeft (' ', 3) << " dB   "
          << "Q " << String (n.q, 0) << " (" << oct10 << ")   "
          << "Rischio " << (lvl == 2 ? "ALTO" : lvl == 1 ? "MEDIO" : "BASSO") << "\n";
    }
    return t;
}

void PafEditor::showMixerList()
{
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new MixerListContent (mixerListText(), proc.hasProfile() ? proc.getProfileName() : String ("Profilo")));
    o.dialogTitle = "Elenco Inneschi - " + (proc.hasProfile() ? proc.getProfileName() : String::fromUTF8 ("Profilo non salvato"));
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = false;
    o.resizable = true;
    o.componentToCentreAround = this;
    o.launchAsync();
}

void PafEditor::timerCallback()
{
    if (standalone) hideOptionsButton();
    const auto st = proc.engine.getStatus();
    micBtn.setButtonText (micBtn.getToggleState() ? "MIC MUTO" : "MIC");
    meter.setLevel (st.inputDb);

    const auto pname = proc.getProfileName();
    if (pname != lastProfileShown)
    {
        lastProfileShown = pname;
        profileLabel.setText (pname.isEmpty() ? "Nessun profilo" : "Profilo: " + pname, dontSendNotification);
    }

    const int preset = (int) proc.apvts.getRawParameterValue ("preset")->load();
    if (preset != lastPresetShown)
    {
        lastPresetShown = preset;
        for (int i = 0; i < 4; ++i) presetBtns[i].setToggleState (i == preset, dontSendNotification);
    }

    if (currentPage == 0)
    {
        const bool lv = liveBtn.getToggleState();
        liveBtn.setButtonText (lv ? "LIVE ACCESO" : "LIVE SPENTO");
        liveModeInfo.setText (lv ? "Profilo + controllo continuo degli inneschi"
                                 : "Solo profilo: notch fissi attivi, nessun controllo degli inneschi", dontSendNotification);
        liveInfo.setText ("Filtri live attivi: " + String (st.dynamicCount) + "      Notch del profilo: " + String (st.fixedCount)
                          + (st.mode != EngineMode::Live ? "      (calibrazione in corso)" : ""), dontSendNotification);
        learnedInfo.setText ("Inneschi ricorrenti trovati: " + String (st.learnedRecurrent), dontSendNotification);
        reviewBtn.setEnabled (st.learnedRecurrent > 0);
    }
    else if (currentPage == 1)
    {
        const bool man = st.mode == EngineMode::CalManual, aut = st.mode == EngineMode::CalAuto;
        manBtn.setButtonText (man ? "FERMA" : "AVVIA MANUALE");
        autoBtn.setButtonText (aut ? "FERMA" : "AVVIA COMPLETA");
        manBtn.setColour (TextButton::buttonColourId, man ? col::red.darker (0.3f) : col::panel.brighter (0.08f));
        autoBtn.setColour (TextButton::buttonColourId, aut ? col::red.darker (0.3f) : col::panel.brighter (0.08f));
        manBtn.setEnabled (! aut);
        autoBtn.setEnabled (! man);

        String warn;
        if (st.warnLimit) warn << "\nLIMITE NOTCH RAGGIUNTO: gain eccessivo, oppure rivedi la posizione di microfono e casse.";
        if (st.warnClip)  warn << "\nIngresso vicino alla saturazione: abbassa il gain d'ingresso.";
        if (st.replaced > 0) warn << "\nLimite pieno: sostituiti " << st.replaced << " notch meno a rischio.";
        const String saveHint = "\nRicordati di salvare il profilo nella pagina PROFILI.";

        String m;
        if (man)
        {
            m << "In corso: alza piano il gain. Notch: " << st.fixedCount << " / " << st.calNotchLimit << warn;
            if (st.ready) m << "\nPROFILO PRONTO. Margine guadagnato stimato: " << String (st.marginDb, 1) << " dB" << saveHint;
        }
        else m << "Ferma.";
        manStatus.setText (m, dontSendNotification);

        String a;
        if (aut)
        {
            switch (st.phase)
            {
                case AutoPhase::Silence: a << "Misura del rumore di fondo (silenzio)... " << (int) (st.phaseProgress * 100) << "%"; break;
                case AutoPhase::Sweep:   a << "Sweep in corso (20 Hz - 20 kHz)... " << (int) jmin (100.0f, st.phaseProgress * 100) << "%"; break;
                case AutoPhase::Noise:   a << "Rumore rosa in corso... " << (int) jmin (100.0f, st.phaseProgress * 100) << "%"; break;
                case AutoPhase::Ramp:    a << "Aumento gain: " << (st.rampGainDb >= 0 ? "+" : "") << String (st.rampGainDb, 0)
                                           << " dB   Frequenze trovate dalla misura: " << st.candidates
                                           << "   Notch: " << st.fixedCount << " / " << st.calNotchLimit; break;
                default: break;
            }
            a << warn;
        }
        else if (st.autoFinished)
            a << "Completata. Frequenze trovate dalla misura: " << st.candidates << ".  Margine raggiunto: +" << String (st.marginDb, 0)
              << " dB" << (st.ready ? "\nPROFILO PRONTO." : "") << warn << saveHint;
        else a << "Ferma.";
        autoStatus.setText (a, dontSendNotification);
    }
    else
    {
        refreshNotches();
        if (profModel.current != pname) refreshProfiles();
    }

    if (spectrum.isVisible())
    {
        std::array<float, Engine::specPoints> s;
        proc.engine.getSpectrum (s);
        spectrum.setData (s, proc.engine.getFixedNotches(), proc.engine.getDynamicNotches());
    }
}

void PafEditor::paint (Graphics& g)
{
    g.fillAll (col::bg);
    g.setColour (col::panel);
    g.fillRect (getLocalBounds().removeFromTop (110 + barHeight()));
}

void PafEditor::resized()
{
    auto r = getLocalBounds();
    if (menuBar) menuBar->setBounds (r.removeFromTop (barHeight()));
    auto top = r.removeFromTop (110).reduced (10, 8);

    auto row1 = top.removeFromTop (44);
    onBtn.setBounds (row1.removeFromLeft (90));
    row1.removeFromLeft (8);
    micBtn.setBounds (row1.removeFromLeft (130));
    row1.removeFromLeft (12);
    {
        auto t = row1.removeFromLeft (290);
        title.setBounds (t.removeFromTop (28));
        credit.setBounds (t);
    }
    specToggle.setBounds (row1.removeFromRight (120));
    meter.setBounds (row1.removeFromRight (140).reduced (0, 14));
    row1.removeFromRight (10);
    profileLabel.setBounds (row1);

    top.removeFromTop (8);
    auto row2 = top;
    const int tw = row2.getWidth() / 3;
    for (int i = 0; i < 3; ++i) tabBtns[i].setBounds (row2.removeFromLeft (tw).reduced (3, 0));

    const bool showSpec = proc.apvts.getRawParameterValue ("spectrum")->load() > 0.5f || specToggle.getToggleState();
    spectrum.setVisible (showSpec && specToggle.getToggleState());
    if (spectrum.isVisible())
        spectrum.setBounds (r.removeFromBottom (jmax (140, getHeight() / 4)).reduced (10, 6));

    for (auto& p : pages) p.setBounds (r.reduced (12, 8));

    auto knobRow = [] (Knob& k, Rectangle<int> b) {
        k.label.setBounds (b.removeFromLeft (220));
        k.slider.setBounds (b);
    };

    // LIVE
    {
        auto b = pages[0].getLocalBounds();
        auto lr0 = b.removeFromTop (50);
        liveBtn.setBounds (lr0.removeFromLeft (220).reduced (4, 2));
        liveModeInfo.setBounds (lr0.withTrimmedLeft (12));
        b.removeFromTop (6);
        auto pr = b.removeFromTop (54);
        const int pw = pr.getWidth() / 4;
        for (int i = 0; i < 4; ++i) presetBtns[i].setBounds (pr.removeFromLeft (pw).reduced (4, 2));
        b.removeFromTop (8);
        const int rh = jmax (32, jmin (46, (b.getHeight() - 150) / 5));
        for (auto* k : { &kSens, &kConfirm, &kDepth, &kNum, &kRelease })
            knobRow (*k, b.removeFromTop (rh).reduced (4, 3));
        b.removeFromTop (6);
        learnToggle.setBounds (b.removeFromTop (34));
        liveInfo.setBounds (b.removeFromTop (28));
        auto lr = b.removeFromTop (44);
        reviewBtn.setBounds (lr.removeFromRight (300).reduced (2));
        learnedInfo.setBounds (lr);
    }

    // CALIBRAZIONE
    {
        auto b = pages[1].getLocalBounds();
        const int rh = 34;
        autoTitle.setBounds (b.removeFromTop (26));
        auto a1 = b.removeFromTop (rh + 6);
        autoBtn.setBounds (a1.removeFromRight (220).reduced (2));
        a1 = a1.reduced (4, 3);
        testSigLabel.setBounds (a1.removeFromLeft (220));
        testSigBox.setBounds (a1.removeFromLeft (320));
        knobRow (kTest, b.removeFromTop (rh).reduced (4, 3).withTrimmedRight (220));
        knobRow (kRamp, b.removeFromTop (rh).reduced (4, 3).withTrimmedRight (220));
        autoStatus.setBounds (b.removeFromTop (54));

        manTitle.setBounds (b.removeFromTop (26));
        auto m1 = b.removeFromTop (60);
        manBtn.setBounds (m1.removeFromRight (220).removeFromTop (rh + 6).reduced (2));
        manStatus.setBounds (m1.reduced (0, 2));
        b.removeFromTop (4);

        commonTitle.setBounds (b.removeFromTop (26));
        knobRow (kLimit, b.removeFromTop (rh).reduced (4, 3).withTrimmedRight (220));
        knobRow (kCeiling, b.removeFromTop (rh).reduced (4, 3).withTrimmedRight (220));
    }

    // PROFILI
    {
        auto b = pages[2].getLocalBounds();
        auto left = b.removeFromLeft (b.getWidth() / 2).reduced (0, 0).withTrimmedRight (8);
        profTitle.setBounds (left.removeFromTop (26));
        auto btns1 = left.removeFromBottom (standalone ? 0 : 48);      // da solo: una riga sola, il resto e nel menu
        auto btns2 = left.removeFromBottom (48);
        profList.setBounds (left.withTrimmedBottom (6));
        const int bw1 = btns1.getWidth() / (standalone ? 3 : 4), bw2 = btns2.getWidth() / 3;
        for (auto* bt : { &bNew, &bLoad, &bSave, &bRename }) if (bt->isVisible()) bt->setBounds (btns2.removeFromLeft (bt == &bNew ? bw1 : bw1).reduced (3));
        for (auto* bt : { &bDelete, &bImport, &bExport }) bt->setBounds (btns1.removeFromLeft (bw2).reduced (3));

        auto right = b.withTrimmedLeft (8);
        notchTitle.setBounds (right.removeFromTop (26));
        auto rb = right.removeFromBottom (48);
        auto ds = right.removeFromBottom (44);
        notchList.setBounds (right.withTrimmedBottom (6));
        notchDepth.setBounds (ds.reduced (2, 6));
        if (bReport.isVisible()) bReport.setBounds (rb.removeFromRight (rb.getWidth() / 3).reduced (3));
        if (bMixerList.isVisible()) bMixerList.setBounds (rb.removeFromRight (rb.getWidth() / 2).reduced (3));
        bRemoveNotch.setBounds (rb.reduced (3));
    }
}
