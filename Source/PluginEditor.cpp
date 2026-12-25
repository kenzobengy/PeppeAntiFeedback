#include "PluginEditor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "Touch.h"
#include "Diag.h"

using namespace juce;

static String fmtFreq (float f)
{
    return f >= 1000.0f ? String (f / 1000.0f, 2).replaceCharacter ('.', ',') + " kHz" : String ((int) std::round (f)) + " Hz";
}

static String srcName (NotchSource s)
{
    switch (s) { case NotchSource::Auto: return "Automatica"; case NotchSource::Manuale: return "Manuale"; default: return "Live"; }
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
    g.fillAll (col::bg);
    g.setColour (col::graph);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 11.0f);
    g.setFont (FontOptions (11.0f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        float x = xFor (f);
        g.setColour (col::line (0.07f));
        g.drawVerticalLine ((int) x, 0.0f, (float) getHeight());
        g.setColour (col::dim);
        g.drawText (f >= 1000 ? String ((int) (f / 1000)) + "k" : String ((int) f), (int) x + 2, getHeight() - 14, 40, 12, Justification::left);
    }
    for (int db = -20; db >= -100; db -= 20)
    {
        float y = yFor ((float) db);
        g.setColour (col::line (0.05f));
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
        g.fillRect (x - 1.5f, 0.0f, 3.0f, (float) getHeight() * jlimit (0.1f, 1.0f, -n.depthDb / 18.0f));
    }
    for (auto& d : dyn)
    {
        float x = xFor (d.first);
        g.setColour (col::red);
        g.fillRect (x - 1.5f, 0.0f, 3.0f, (float) getHeight() * jlimit (0.05f, 1.0f, -d.second / 18.0f));
    }
    int x = getWidth() - 128;
    g.setColour (col::graph.withAlpha (0.9f));
    g.fillRoundedRectangle ((float) x - 8.0f, 3.0f, 132.0f, 23.0f, 6.0f);
    for (auto& l : { std::pair<const char*, Colour> ("Profilo", col::orange), { "Live", col::red } })
    {
        g.setColour (l.second); g.fillRoundedRectangle ((float) x, 10.0f, 9.0f, 9.0f, 3.0f);
        g.setColour (col::dim); g.drawText (l.first, x + 14, 6, 50, 17, Justification::centredLeft);
        x += 66;
    }
}

void LevelMeter::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (col::line (0.13f));
    g.fillRoundedRectangle (r, 3.0f);
    float frac = jlimit (0.0f, 1.0f, (level + 60.0f) / 60.0f);
    g.setColour (level > -6.0f ? col::red : level > -18.0f ? col::orange : col::green);
    if (frac > 0.02f) g.fillRoundedRectangle (r.withWidth (jmax (6.0f, r.getWidth() * frac)), 3.0f);
}

//==============================================================================
static void listRow (Graphics& g, int w, int h, bool sel)
{
    if (! sel) return;
    g.setColour (col::accent.withAlpha (0.22f));
    g.fillRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.0f, 1.5f), 8.0f);
}

void PafEditor::ProfileListModel::paintListBoxItem (int row, Graphics& g, int w, int h, bool sel)
{
    if (row < 0 || row >= items.size()) return;
    listRow (g, w, h, sel);
    auto r = Rectangle<int> (w, h).reduced (12, 0);
    if (items[row] == current)
    {
        g.setColour (col::ink (col::green));
        g.setFont (FontOptions (13.0f));
        g.drawText ("caricato", r.removeFromRight (62), Justification::centredRight);
    }
    g.setColour (col::text);
    g.setFont (FontOptions (15.5f));
    g.drawFittedText (items[row], r, Justification::centredLeft, 1, 0.8f);
}

void PafEditor::NotchListModel::paintListBoxItem (int row, Graphics& g, int w, int h, bool sel)
{
    if (row < 0 || row >= (int) items.size()) return;
    listRow (g, w, h, sel);
    auto& n = items[(size_t) row];
    auto r = Rectangle<int> (w, h).reduced (12, 0);
    const int cw = r.getWidth() / 4;
    g.setColour (col::text);
    g.setFont (FontOptions (15.5f, Font::bold));
    g.drawText (fmtFreq (n.freq), r.removeFromLeft (cw), Justification::centredLeft);
    g.setFont (FontOptions (15.0f));
    g.drawText (String (n.depthDb, 1).replaceCharacter ('.', ',') + " dB", r.removeFromLeft (cw), Justification::centredLeft);
    const int lvl = riskLevel (notchRisk (n.count, n.needDb, n.peakDb));
    const auto c = lvl == 2 ? col::red : lvl == 1 ? col::orange : col::green;
    const auto tag = r.removeFromLeft (cw).removeFromLeft (58).toFloat().withSizeKeepingCentre (56.0f, 23.0f);
    g.setColour (col::tint (c));
    g.fillRoundedRectangle (tag, 6.0f);
    g.setColour (col::ink (c));
    g.setFont (FontOptions (13.0f, Font::bold));
    g.drawText (lvl == 2 ? "Alto" : lvl == 1 ? "Medio" : "Basso", tag, Justification::centred);
    g.setColour (col::dim);
    g.setFont (FontOptions (14.0f));
    g.drawFittedText (srcName (n.source), r, Justification::centredLeft, 1, 0.8f);
}

//==============================================================================
void PafEditor::setupKnob (Knob& k, Component& parent, const String& id, const String& text, const String& unit)
{
    k.label.setText (text, dontSendNotification);
    k.label.setFont (FontOptions (15.0f));
    k.label.setMinimumHorizontalScale (0.75f);
    k.label.setJustificationType (k.slider.isRotary() ? Justification::centred : Justification::centredLeft);
    k.slider.unit = unit;
    k.slider.setTooltip ("Doppio clic: valore di partenza. Shift o due dita: regolazione fine. Clic sul numero: lo scrivi.");
    parent.addAndMakeVisible (k.slider);
    parent.addAndMakeVisible (k.label);
    k.att = std::make_unique<SA> (proc.apvts, id, k.slider);
}

PafEditor::PafEditor (PafProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lnf);

    title.setText (String ("Peppe AntiFeedback ") + PAF_VERSION_TEXT, dontSendNotification);
    title.setFont (FontOptions (13.0f));
    addAndMakeVisible (title);

    onBtn.svg = "M12 3v8M6.5 6.5a8 8 0 1 0 11 0";
    onBtn.setClickingTogglesState (true);
    onAtt = std::make_unique<BA> (proc.apvts, "on", onBtn);
    addAndMakeVisible (onBtn);
    micBtn.svg = "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1 -6 0v-5a3 3 0 0 1 3 -3M6 11a6 6 0 0 0 12 0M12 17v4";
    micBtn.setClickingTogglesState (true);
    micAtt = std::make_unique<BA> (proc.apvts, "micmute", micBtn);
    addAndMakeVisible (micBtn);
    moreBtn.setTooltip ("Informazioni, aggiornamenti e aspetto");
    moreBtn.onClick = [this] { moreMenu(); };
    addAndMakeVisible (moreBtn);

    const char* tabNames[3] = { "Live", "Calibrazione", "Profili" };
    for (int i = 0; i < 3; ++i)
    {
        tabBtns[i].setButtonText (tabNames[i]);
        tabBtns[i].getProperties().set ("segmento", true);
        tabBtns[i].setRadioGroupId (100);
        tabBtns[i].setClickingTogglesState (true);
        tabBtns[i].onClick = [this, i] { showPage (i); };
        addAndMakeVisible (tabBtns[i]);
        addChildComponent (pages[i]);
    }

    profileLabel.setFont (FontOptions (16.5f, Font::bold));
    profileLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (profileLabel);
    meterLabel.setText ("Ingresso", dontSendNotification);
    meterLabel.setFont (FontOptions (12.5f));
    addAndMakeVisible (meterLabel);

    specToggle.getProperties().set ("interruttore", true);
    specAtt = std::make_unique<BA> (proc.apvts, "spectrum", specToggle);
    specToggle.onClick = [this] { resized(); };
    addAndMakeVisible (specToggle);
    addAndMakeVisible (meter);
    addChildComponent (spectrum);

    // ---- LIVE
    auto& lp = pages[0];
    liveBtn.setClickingTogglesState (true);
    liveBtn.getProperties().set ("velo", true);
    liveAtt = std::make_unique<BA> (proc.apvts, "livemode", liveBtn);
    lp.addAndMakeVisible (liveBtn);
    nLive.line1 = "filtri live"; nLive.line2 = "attivi ora";
    nFixed.line1 = "notch"; nFixed.line2 = "del profilo";
    nLearned.line1 = "inneschi"; nLearned.line2 = "ricorrenti";
    for (auto* c : { &nLive, &nFixed, &nLearned }) lp.addAndMakeVisible (*c);
    const char* pn[4] = { "Morbido", "Normale", "Aggressivo", "Personalizzato" };
    for (int i = 0; i < 4; ++i)
    {
        presetBtns[i].setButtonText (pn[i]);
        presetBtns[i].getProperties().set ("segmento", true);
        presetBtns[i].onClick = [this, i] {
            if (i < 3) proc.applyPreset (i);
            else if (auto* prm = proc.apvts.getParameter ("preset")) prm->setValueNotifyingHost (prm->convertTo0to1 (3.0f));
        };
        lp.addAndMakeVisible (presetBtns[i]);
    }
    setupKnob (kSens, lp, "sens", String::fromUTF8 ("Sensibilit\xc3\xa0"), "");
    setupKnob (kConfirm, lp, "confirm", "Conferma", "ms");
    setupKnob (kDepth, lp, "maxdepth", String::fromUTF8 ("Profondit\xc3\xa0 max"), "dB");
    setupKnob (kNum, lp, "numlive", "Filtri live", "");
    setupKnob (kRelease, lp, "release", "Rilascio", "s");
    learnAtt = std::make_unique<BA> (proc.apvts, "learn", learnToggle);
    lp.addAndMakeVisible (learnToggle);
    reviewBtn.onClick = [this] { reviewLearned(); };
    lp.addAndMakeVisible (reviewBtn);

    // ---- CALIBRAZIONE
    auto& cp = pages[1];
    manTitle.setText ("2. Calibrazione manuale", dontSendNotification);
    autoTitle.setText ("1. Calibrazione completa", dontSendNotification);
    commonTitle.setText ("Limiti e sicurezza", dontSendNotification);
    for (auto* l : { &manTitle, &autoTitle, &commonTitle })
    { l->setFont (FontOptions (16.5f, Font::bold)); cp.addAndMakeVisible (*l); }
    for (auto* l : { &manStatus, &autoStatus })
    { l->setFont (FontOptions (14.0f)); l->setMinimumHorizontalScale (0.8f); l->setBorderSize ({}); l->setJustificationType (Justification::topLeft); cp.addAndMakeVisible (*l); }
    setupKnob (kLimit, cp, "callimit", "Limite notch", "");
    setupKnob (kTest, cp, "testlevel", "Livello segnale di test", "dB");
    setupKnob (kRamp, cp, "maxramp", "Aumento gain massimo", "dB");
    testSigLabel.setText ("Segnale di test", dontSendNotification);
    testSigLabel.setFont (FontOptions (15.0f));
    testSigBox.addItemList ({ "Sweep", "Rumore rosa", "Entrambi (sweep + rumore rosa)" }, 1);
    cp.addAndMakeVisible (testSigLabel);
    cp.addAndMakeVisible (testSigBox);
    testSigAtt = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "testsignal", testSigBox);
    setupKnob (kCeiling, cp, "ceiling", "Limiter di sicurezza", "dB");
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
    notchTitle.setText (String::fromUTF8 ("Frequenze del profilo, dalla pi\xc3\xb9 a rischio"), dontSendNotification);
    for (auto* l : { &profTitle, &notchTitle })
    { l->setFont (FontOptions (16.5f, Font::bold)); l->setMinimumHorizontalScale (0.75f); pp.addAndMakeVisible (*l); }
    depthLabel.setText (String::fromUTF8 ("Profondit\xc3\xa0"), dontSendNotification);
    depthLabel.setFont (FontOptions (15.0f));
    pp.addAndMakeVisible (depthLabel);
    profList.setRowHeight (38);
    notchList.setRowHeight (34);
    pp.addAndMakeVisible (profList);
    pp.addAndMakeVisible (notchList);
    for (auto* b : { &bNew, &bLoad, &bSave, &bRename, &bDelete, &bImport, &bExport, &bRemoveNotch, &bMixerList })
        pp.addAndMakeVisible (*b);
    notchDepth.setRange (-24.0, -1.0, 0.5);
    notchDepth.unit = "dB";
    notchDepth.setDoubleClickReturnValue (true, -12.0);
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

    applyTheme();
    tabBtns[0].setToggleState (true, dontSendNotification);
    showPage (0);
    refreshProfiles();
    refreshNotches();

    setResizable (true, true);
    setResizeLimits (760, 600 + barHeight(), 1800, 1200);
    setSize (960, 680 + barHeight());
    startTimerHz (15);
    // aperto da solo controlla all'avvio, in silenzio; dentro una DAW mai, solo se lo chiedi
    if (standalone) Timer::callAfterDelay (4000, [sp = Component::SafePointer<PafEditor> (this)] { if (sp != nullptr) sp->updater.check (false, false); });
}

void PafEditor::applyTheme()
{
    for (auto* l : { &title, &meterLabel }) l->setColour (Label::textColourId, col::dim);
    for (auto* l : { &manStatus, &autoStatus }) l->setColour (Label::textColourId, col::dim);
    onBtn.setColour (TextButton::buttonOnColourId, col::green);
    onBtn.setColour (TextButton::buttonColourId, col::button);
    micBtn.setColour (TextButton::buttonOnColourId, col::red);
    liveBtn.setColour (TextButton::buttonOnColourId, col::green);
    liveBtn.setColour (TextButton::buttonColourId, col::panel);
    // questi stanno fuori dai riquadri: sul chiaro devono staccarsi dal fondo
    for (auto* b : { &bNew, &bLoad, &bSave, &bRename, &bDelete, &bImport, &bExport, &bRemoveNotch, &bMixerList, &bReport })
        b->setColour (TextButton::buttonColourId, col::light ? col::panel : col::button);
    lastProfileShown = "\x01";
}

void PafEditor::switchTheme()
{
    col::setTheme (! col::light);
    col::save();
    lnf.applyColours();
    applyTheme();
    sendLookAndFeelChange();
    spectrum.resized();
    resized();
    repaint();
}

void PafEditor::showAbout()
{
    auto* aw = new AlertWindow ("Peppe AntiFeedback " + String (PAF_VERSION_TEXT), String::fromUTF8 ("\xc2\xa9 2026 Giuseppe Madonia"), MessageBoxIconType::NoIcon, this);
    if (Updater::available()) aw->addButton ("Controlla aggiornamenti", 1);
    aw->addButton ("OK", 0, KeyPress (KeyPress::returnKey), KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([sp = Component::SafePointer<PafEditor> (this)] (int r) {
        if (r == 1 && sp != nullptr) sp->updater.check (true, ! sp->standalone);
    }), true);
}

void PafEditor::moreMenu()
{
    PopupMenu m;
    m.addItem (1, "Informazioni (" + String (PAF_VERSION_TEXT) + ")");
    if (Updater::available()) m.addItem (2, "Controlla aggiornamenti...");
    m.addSeparator();
    m.addItem (3, "Aspetto chiaro", true, col::light);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&moreBtn).withParentComponent (this), [sp = Component::SafePointer<PafEditor> (this)] (int r) {
        if (sp == nullptr) return;
        if (r == 1) sp->showAbout();
        if (r == 2) sp->updater.check (true, ! sp->standalone);
        if (r == 3) sp->switchTheme();
    });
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
        add (m, "Aspetto chiaro", [] (PafEditor& e) { e.switchTheme(); }, true, col::light);
    }
    else if (name == "Aiuto")
    {
        add (m, "Informazioni", [] (PafEditor& e) { e.showAbout(); });
        if (Updater::available()) add (m, "Controlla aggiornamenti...", [] (PafEditor& e) { e.updater.check (true, false); });
        add (m, "Crea rapporto per l'assistenza", [] (PafEditor& e) { e.bReport.onClick(); });
    }
    return m;
}

void PafEditor::showPage (int p)
{
    currentPage = p;
    for (int i = 0; i < 3; ++i) pages[i].setVisible (i == p);
    if (p == 2) { refreshProfiles(); refreshNotches(); }
    if (getWidth() > 0) resized();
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
    micBtn.setButtonText (micBtn.getToggleState() ? "Mic muto" : "Mic");
    onBtn.setButtonText (onBtn.getToggleState() ? "Acceso" : "Spento");
    meter.setLevel (st.inputDb);

    const auto pname = proc.getProfileName();
    if (pname != lastProfileShown)
    {
        lastProfileShown = pname;
        profileLabel.setText (pname.isEmpty() ? "Nessun profilo" : pname, dontSendNotification);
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
        const String under = st.mode != EngineMode::Live ? "Calibrazione in corso" : lv ? "Profilo e controllo continuo" : "Solo i notch del profilo";
        if (liveBtn.second != under) { liveBtn.second = under; liveBtn.repaint(); }
        liveBtn.setButtonText (lv ? "Live acceso" : "Live spento");
        nLive.set (st.dynamicCount, st.dynamicCount > 0 ? col::ink (col::red) : col::text);
        nFixed.set (st.fixedCount, st.fixedCount > 0 ? col::ink (col::orange) : col::text);
        nLearned.set (st.learnedRecurrent, col::text);
        reviewBtn.setEnabled (st.learnedRecurrent > 0);
    }
    else if (currentPage == 1)
    {
        const bool man = st.mode == EngineMode::CalManual, aut = st.mode == EngineMode::CalAuto;
        manBtn.setButtonText (man ? "Ferma" : "Avvia manuale");
        autoBtn.setButtonText (aut ? "Ferma" : "Avvia completa");
        manBtn.setColour (TextButton::buttonColourId, man ? col::red : col::button);
        autoBtn.setColour (TextButton::buttonColourId, aut ? col::red : col::button);
        // avanzamento: nella salita e quanto gain e stato aggiunto sul massimo scelto
        pages[1].setProgress (! aut ? -1.0f : st.phase == AutoPhase::Ramp ? jlimit (0.0f, 1.0f, st.rampGainDb / jmax (1.0f, proc.apvts.getRawParameterValue ("maxramp")->load())) : jlimit (0.0f, 1.0f, st.phaseProgress));
        manBtn.setEnabled (! aut);
        autoBtn.setEnabled (! man);

        String warn;
        if (st.warnLimit) warn << "\nLimite notch raggiunto: gain eccessivo, oppure rivedi la posizione di microfono e casse.";
        if (st.warnClip)  warn << "\nIngresso vicino alla saturazione: abbassa il gain d'ingresso.";
        if (st.replaced > 0) warn << "\nLimite pieno: sostituiti " << st.replaced << " notch meno a rischio.";
        const String saveHint = "\nRicordati di salvare il profilo nella pagina Profili.";

        String m;
        if (man)
        {
            m << "In corso: alza piano il gain. Notch: " << st.fixedCount << " / " << st.calNotchLimit << warn;
            if (st.ready) m << "\nProfilo pronto. Margine guadagnato stimato: " << String (st.marginDb, 1) << " dB" << saveHint;
        }
        else m << "Alzi tu il gain piano piano, da sola o dopo la completa";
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
              << " dB" << (st.ready ? "\nProfilo pronto." : "") << warn << saveHint;
        else a << "Misura la sala con un segnale di prova, poi alza il gain da sola";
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
    auto r = getLocalBounds().withTrimmedTop (barHeight());
    g.setColour (col::panel);
    g.fillRect (r.removeFromTop (134));
    g.setColour (col::line (0.08f));
    g.fillRect (0, barHeight() + 70, getWidth(), 1);
    g.fillRect (0, barHeight() + 133, getWidth(), 1);
    // fondo delle scelte a segmenti
    g.setColour (col::bg);
    g.fillRoundedRectangle (tabBtns[0].getBounds().getUnion (tabBtns[2].getBounds()).toFloat().expanded (4.0f), 11.0f);
}

void PafEditor::resized()
{
    auto r = getLocalBounds();
    if (menuBar) menuBar->setBounds (r.removeFromTop (barHeight()));
    auto row1 = r.removeFromTop (70).reduced (16, 11);
    const bool narrow = getWidth() < 860;
    onBtn.setBounds (row1.removeFromLeft (124));
    row1.removeFromLeft (10);
    micBtn.setBounds (row1.removeFromLeft (124));
    row1.removeFromLeft (14);
    moreBtn.setBounds (row1.removeFromRight (44));
    row1.removeFromRight (14);
    {
        auto m = row1.removeFromRight (narrow ? 110 : 170).withSizeKeepingCentre (narrow ? 110 : 170, 32);
        meterLabel.setBounds (m.removeFromTop (18));
        meter.setBounds (m.removeFromBottom (8).withHeight (6));
        meterLabel.setBorderSize ({});
    }
    row1.removeFromRight (12);
    {
        auto t = row1.withSizeKeepingCentre (row1.getWidth(), 42);
        profileLabel.setBorderSize ({}); title.setBorderSize ({});
        profileLabel.setBounds (t.removeFromTop (23));
        title.setBounds (t);
    }

    auto row2 = r.removeFromTop (64).reduced (16, 12);
    specToggle.setBounds (row2.removeFromRight (104));
    row2.removeFromRight (18);
    row2 = row2.reduced (4, 0);
    for (int i = 0; i < 3; ++i) tabBtns[i].setBounds (row2.removeFromLeft (row2.getWidth() / (3 - i)));

    // lo spettro lascia sempre il posto ai comandi: se la finestra e bassa, nella calibrazione si nasconde
    const int specH = currentPage == 1 ? jmax (130, getHeight() / 6) : jmax (130, getHeight() / 4), need = currentPage == 1 ? 398 : currentPage == 0 ? 300 : 220;
    const bool showSpec = specToggle.getToggleState() && r.getHeight() - specH >= need;
    spectrum.setVisible (showSpec);
    r = r.reduced (16, 12);
    if (showSpec)
    {
        auto sb = r.removeFromBottom (specH - 12);
        if (spectrum.getBounds() != sb) spectrum.setBounds (sb);
        r.removeFromBottom (12);
    }
    for (auto& p : pages) p.setBounds (r);

    auto barRow = [] (Knob& k, Rectangle<int> b, int lw) {
        k.label.setBounds (b.removeFromLeft (lw));
        k.slider.setBounds (b);
    };

    // LIVE
    {
        auto b = pages[0].getLocalBounds();
        auto top = b.removeFromTop (64);
        const int w = top.getWidth();
        liveBtn.setBounds (top.removeFromLeft (jmax (220, w * 27 / 100)));
        const int nw = (top.getWidth() - 36) * 10 / 35;
        for (auto* c : { &nLive, &nFixed }) { top.removeFromLeft (12); c->setBounds (top.removeFromLeft (nw)); }
        top.removeFromLeft (12);
        nLearned.setBounds (top);
        reviewBtn.setBounds (top.removeFromRight (84).reduced (10, 13));
        reviewBtn.toFront (false);
        b.removeFromTop (10);
        auto pr = b.removeFromTop (48);
        pages[0].cards = { pr };
        pr = pr.reduced (4);
        for (int i = 0; i < 4; ++i) presetBtns[i].setBounds (pr.removeFromLeft (pr.getWidth() / (4 - i)));
        b.removeFromTop (10); b.removeFromBottom (36);
        // le manopole crescono con la finestra, fino a un certo punto
        const int kh = jmin (b.getHeight(), 250);
        auto card = b.withSizeKeepingCentre (b.getWidth(), kh).withY (b.getY());
        pages[0].cards.push_back (card);
        learnToggle.setBounds (card.getX(), card.getBottom() + 8, card.getWidth(), 28);
        card = card.reduced (8, 8);
        Knob* ks[5] = { &kSens, &kConfirm, &kDepth, &kNum, &kRelease };
        for (int i = 0; i < 5; ++i)
        {
            auto c = card.removeFromLeft (card.getWidth() / (5 - i));
            ks[i]->label.setBounds (c.removeFromBottom (20));
            ks[i]->slider.setBounds (c.reduced (4, 0).withTrimmedTop (2));
        }
    }

    // CALIBRAZIONE
    {
        auto b = pages[1].getLocalBounds();
        const int spare = jmax (0, b.getHeight() - 360), rh = jlimit (30, 38, 30 + spare / 12), pad = jlimit (8, 14, 8 + spare / 24), lw = jmax (150, b.getWidth() / 5);
        pages[1].cards.clear();
        auto card = [&] (int inner) { auto c = b.removeFromTop (inner + pad * 2); pages[1].cards.push_back (c); b.removeFromTop (8 + jmin (4, spare / 20)); return c.reduced (16, pad); };
        {
            auto c = card (36 + 52 + rh * 3 + 12);
            auto h = c.removeFromTop (36);
            autoBtn.setBounds (h.removeFromRight (180));
            autoTitle.setBounds (h);
            autoStatus.setBounds (c.removeFromTop (52).withTrimmedLeft (4));
            pages[1].bar = c.removeFromBottom (8);
            c.removeFromBottom (4);
            auto ts = c.removeFromTop (rh);
            testSigLabel.setBounds (ts.removeFromLeft (lw));
            testSigBox.setBounds (ts.removeFromLeft (jmin (320, ts.getWidth())).reduced (0, 1));
            barRow (kTest, c.removeFromTop (rh), lw);
            barRow (kRamp, c.removeFromTop (rh), lw);
        }
        {
            auto c = card (60);
            manBtn.setBounds (c.removeFromRight (180).withHeight (36));
            c.removeFromRight (10);
            manTitle.setBounds (c.removeFromTop (22));
            manStatus.setBounds (c.withTrimmedLeft (4));
        }
        {
            auto c = card (rh * 2);
            auto t = c.removeFromLeft (lw);
            commonTitle.setBounds (t.withHeight (24));
            barRow (kLimit, c.removeFromTop (rh), 150);
            barRow (kCeiling, c.removeFromTop (rh), 150);
        }
    }

    // PROFILI
    {
        auto b = pages[2].getLocalBounds();
        auto left = b.removeFromLeft (b.getWidth() * 45 / 100);
        b.removeFromLeft (12);
        auto place = [] (Rectangle<int> row, std::initializer_list<TextButton*> list) {
            std::vector<TextButton*> v;
            for (auto* t : list) if (t->isVisible()) v.push_back (t);
            const int n = (int) v.size();
            for (int i = 0; i < n; ++i) { v[(size_t) i]->setBounds (row.removeFromLeft ((row.getWidth() - 8 * (n - 1 - i)) / (n - i))); row.removeFromLeft (8); }
        };
        if (! standalone) { place (left.removeFromBottom (40), { &bDelete, &bImport, &bExport }); left.removeFromBottom (8); }
        place (left.removeFromBottom (40), { &bNew, &bLoad, &bSave, &bRename });
        left.removeFromBottom (10);
        pages[2].cards = { left };
        left = left.reduced (8, 10);
        profTitle.setBounds (left.removeFromTop (28));
        profList.setBounds (left);

        place (b.removeFromBottom (40), { &bRemoveNotch, &bMixerList, &bReport });
        b.removeFromBottom (10);
        pages[2].cards.push_back (b);
        b = b.reduced (8, 10);
        notchTitle.setBounds (b.removeFromTop (28));
        auto d = b.removeFromBottom (36);
        depthLabel.setBounds (d.removeFromLeft (100));
        notchDepth.setBounds (d);
        notchList.setBounds (b.withTrimmedBottom (4));
    }
    for (auto& p : pages) p.repaint();
    repaint();
}
