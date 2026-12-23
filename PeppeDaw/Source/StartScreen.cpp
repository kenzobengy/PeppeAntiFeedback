#include "StartScreen.h"
#include "PluginHost.h"
#include "Lang.h"

using namespace juce;

static const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
static const int bitsList[] = { 16, 24, 32 };

StartScreen::StartScreen()
{
    title.setText (String (APP_NAME " ") + DAW_VERSION_TEXT, dontSendNotification);
    title.setFont (FontOptions (34.0f, Font::bold));
   #if PALCO_STUDIO_FREE
    subtitle.setText (TR ("Daw leggera per registrare, montare e mixare"), dontSendNotification);
    addAndMakeVisible (bLang);
    bLang.onClick = [this] {
        PopupMenu m;
        const String names[] = { TR ("Come il sistema"), "Italiano", "English" };
        for (int i = 0; i < 3; ++i) m.addItem (1 + i, names[i], true, languageChoice == i);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bLang), [this] (int r) { if (r > 0 && onLanguage) onLanguage (r - 1); });
    };
   #else
    subtitle.setText ("Daw leggera per il palco, la sala prove e lo studio", dontSendNotification);
   #endif
    footer.setText (String::fromUTF8 ("\xc2\xa9 2026 Giuseppe Madonia"), dontSendNotification);
    footer.setFont (FontOptions (12.0f));
    footer.setColour (Label::textColourId, col::dim.withAlpha (0.7f));
    footer.setJustificationType (Justification::centredRight);
    subtitle.setFont (FontOptions (17.0f));
    subtitle.setColour (Label::textColourId, col::dim);
    recentTitle.setText (TR ("Progetti recenti"), dontSendNotification);
    recentTitle.setFont (FontOptions (17.0f, Font::bold));
    recentTitle.setColour (Label::textColourId, col::accent);
    for (auto* c : { (Component*) &title, (Component*) &subtitle, (Component*) &footer, (Component*) &recentTitle, (Component*) &bNew,
                     (Component*) &bOpen, (Component*) &bOpenRecent, (Component*) &bAudio, (Component*) &bTheme, (Component*) &bInfo, (Component*) &recentList })
        addAndMakeVisible (c);
    recentList.setRowHeight (40);

    bNew.onClick = [this] { showNewPanel (true); };
    bOpen.onClick = [this] {
        chooser = std::make_unique<FileChooser> (TR ("Apri progetto"),
                    parentFolder, "*.pdaw;*.zip");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f.existsAsFile() && onOpen) onOpen (f);
        });
    };
    bOpenRecent.onClick = [this] {
        const int r = recentList.getSelectedRow();
        if (r >= 0 && r < recent.size() && onOpen) onOpen (File (recent[r]));
    };
    bTheme.onClick = [this] {
        PopupMenu m;
        const String names[] = { TR ("Scuro"), TR ("Chiaro"), TR ("Sole (contrasto massimo)") };
        for (int i = 0; i < 3; ++i) m.addItem (1 + i, names[i], true, col::theme == i);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bTheme), [this] (int r) { if (r > 0 && onTheme) onTheme (r - 1); });
    };
    bAudio.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    bInfo.onClick = [this] {
        const bool dbg = isDebug && isDebug();
        auto* aw = new AlertWindow (TR ("Informazioni"),
            String (APP_NAME " ") + DAW_VERSION_TEXT + String::fromUTF8 ("\n\xc2\xa9 2026 Giuseppe Madonia\n\n"
           #if ! PALCO_STUDIO_FREE
            "Tre modalit\xc3\xa0:\n"
            "Bridge Mixer: ponte tra mixer digitale e computer (In N -> plugin -> Out N)\n"
            "Rehearsal Room: sala prove, ogni traccia va alle uscite con le sue manopole\n"
            "Studio: registrazione e modifica delle tracce\n\n"
           #endif
            ) + TR ("Diagnostica: ") + (dbg ? TR ("modalita debug ACCESA") : TR ("registro normale")),
            MessageBoxIconType::InfoIcon, this);
        aw->addButton ("OK", 0, KeyPress (KeyPress::returnKey), KeyPress (KeyPress::escapeKey));
        aw->addButton (dbg ? TR ("Spegni debug") : TR ("Accendi debug"), 1);
        aw->addButton (TR ("Crea rapporto per l'assistenza"), 2);
        aw->enterModalState (true, ModalCallbackFunction::create ([this, dbg] (int r) {
            if (r == 1 && setDebug) setDebug (! dbg);
            if (r == 2 && onReport) onReport();
        }), true);
    };

    // ---- pannello nuovo progetto
    addChildComponent (newPanel);
    nTitle.setText (TR ("NUOVO PROGETTO"), dontSendNotification);
    nTitle.setFont (FontOptions (20.0f, Font::bold));
    nTitle.setColour (Label::textColourId, col::accent);
    lName.setText (TR ("Nome"), dontSendNotification);
    lFolder.setText (TR ("Cartella"), dontSendNotification);
    lMode.setText (String::fromUTF8 ("Modalit\xc3\xa0"), dontSendNotification);
    modeBox.addItem ("Bridge Mixer  (ponte con il mixer dal vivo)", 1);
    modeBox.addItem ("Rehearsal Room  (sala prove)", 2);
    modeBox.addItem ("Studio  (registrazione e modifica)", 3);
    modeBox.setSelectedId (3, dontSendNotification);
    modeBox.onChange = [this] {
        updateModeInfo();
        // la Rehearsal Room parte con una traccia sola (ingresso 1): le altre si aggiungono
        if (modeBox.getSelectedId() == 2) tracksSl.setValue (1, dontSendNotification);
        lOuts.setVisible (modeBox.getSelectedId() == 2);
        outsBox.setVisible (modeBox.getSelectedId() == 2);
        fillOutputs();
        resized();
    };
    lOuts.setText ("Uscite", dontSendNotification);
    outsBox.setTooltip ("Le uscite della scheda da controllare: altre si aggiungono dopo con \"+ Uscita\"");
    newPanel.addChildComponent (lOuts);
    newPanel.addChildComponent (outsBox);
    modeInfo.setColour (Label::textColourId, col::dim);
    modeInfo.setJustificationType (Justification::topLeft);
    lRate.setText (TR ("Frequenza"), dontSendNotification);
    lBits.setText (TR ("Bit"), dontSendNotification);
    lTracks.setText (TR ("Tracce"), dontSendNotification);
    for (auto* l : { &lName, &lFolder, &lMode, &modeInfo, &lRate, &lBits, &lTracks, &resInfo, &folderPath })
    { l->setFont (FontOptions (16.0f)); newPanel.addAndMakeVisible (*l); }
    resInfo.setJustificationType (Justification::topLeft);
    resInfo.setColour (Label::textColourId, col::orange);
    folderPath.setColour (Label::textColourId, col::dim);
    nameEd.setFont (FontOptions (17.0f));
    rateBox.addItemList ({ TR ("44,1 kHz"), "48 kHz", TR ("88,2 kHz"), "96 kHz" }, 1);
    bitsBox.addItemList ({ "16 bit", "24 bit", "32 bit float" }, 1);
    tracksSl.setRange (1, 64, 1);
    tracksSl.setTextBoxStyle (Slider::TextBoxRight, false, 70, 28);
    modeInfo.setFont (FontOptions (13.0f));
    for (auto* c : { (Component*) &nTitle, (Component*) &nameEd, (Component*) &bFolder, (Component*) &modeBox, (Component*) &rateBox,
                     (Component*) &bitsBox, (Component*) &tracksSl, (Component*) &bCreate, (Component*) &bCancel,
                     (Component*) &bUseSuggested })
        newPanel.addAndMakeVisible (c);

   #if PALCO_STUDIO_FREE
    // c'e solo lo Studio: niente da scegliere
    for (auto* c : { (Component*) &lMode, (Component*) &modeBox, (Component*) &modeInfo }) newPanel.removeChildComponent (c);
   #endif
    parentFolder = dawDocumentsFolder();
    updateModeInfo();
    bFolder.onClick = [this] {
        chooser = std::make_unique<FileChooser> (TR ("Cartella dei progetti"), parentFolder);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f.isDirectory()) { parentFolder = f; folderPath.setText (f.getFullPathName(), dontSendNotification); }
        });
    };
    bUseSuggested.onClick = [this] {
        tracksSl.setValue (suggestion.tracks, dontSendNotification);
        for (int i = 0; i < 4; ++i) if (std::abs (rates[i] - suggestion.sampleRate) < 1.0) rateBox.setSelectedItemIndex (i, dontSendNotification);
        bitsBox.setSelectedItemIndex (suggestion.bits == 16 ? 0 : 1, dontSendNotification);
    };
    bCancel.onClick = [this] { showNewPanel (false); };
    bCreate.onClick = [this] { create(); };
}

// proposte basate sulle uscite vere della scheda collegata
void StartScreen::fillOutputs()
{
    const int n = getOutputNames ? getOutputNames().size() : 0;
    outsBox.clear (dontSendNotification);
    if (n <= 0) { outsBox.addItem ("Nessuna uscita: scegli la scheda in Impostazioni audio", 999); outsBox.setSelectedId (999, dontSendNotification); return; }
    if (n == 1) { outsBox.addItem ("1 uscita singola (1)", 501); outsBox.setSelectedId (501, dontSendNotification); return; }
    for (int k = 1; k <= n / 2; ++k)
    {
        String t;
        for (int j = 0; j < k; ++j) t << (j ? ", " : "") << (j * 2 + 1) << "-" << (j * 2 + 2);
        outsBox.addItem (String (k) + (k == 1 ? " coppia (" : " coppie (") + t + ")", k);
    }
    if (n == 2) outsBox.addItem ("2 uscite singole (1 e 2)", 502);
    outsBox.setSelectedId (1, dontSendNotification);
}

void StartScreen::updateModeInfo()
{
    const int m = modeBox.getSelectedId();
    modeInfo.setText (m == 1 ? String::fromUTF8 ("Ogni ingresso passa dai plugin e torna al mixer sulla sua uscita. Registrazione pulita, riascolto in cuffia, soundcheck virtuale.")
                      : m == 2 ? String::fromUTF8 ("Ogni traccia (audio o MIDI) va alle uscite con le sue manopole, Uscite singole o in coppia, effetti condivisi, modelli, EQ leggero.")
                               : String::fromUTF8 ("Mixer con master, pan e plugin. Taglia, copia, incolla, dissolvenze, annulla."),
                      dontSendNotification);
}

void StartScreen::setRecent (const StringArray& files)
{
    recent = files;
    recentList.updateContent();
    recentList.repaint();
    if (recent.size() > 0) recentList.selectRow (0);
}

void StartScreen::paintListBoxItem (int row, Graphics& g, int w, int h, bool sel)
{
    if (row < 0 || row >= recent.size()) return;
    if (sel) g.fillAll (col::accent.withAlpha (0.45f));
    File f (recent[row]);
    g.setColour (col::text);
    g.setFont (FontOptions (17.0f, Font::bold));
    g.drawText (f.getFileNameWithoutExtension(), 12, 0, w / 2, h, Justification::centredLeft);
    g.setColour (col::dim);
    g.setFont (FontOptions (13.0f));
    g.drawText (f.getParentDirectory().getFullPathName(), w / 2, 0, w / 2 - 12, h, Justification::centredRight);
}

void StartScreen::listBoxItemDoubleClicked (int row, const MouseEvent&)
{
    if (row >= 0 && row < recent.size() && onOpen) onOpen (File (recent[row]));
}

void StartScreen::showNewPanel (bool show)
{
    newPanel.setVisible (show);
    for (auto* c : { (Component*) &bNew, (Component*) &bOpen, (Component*) &bOpenRecent, (Component*) &recentList,
                     (Component*) &bAudio, (Component*) &bTheme, (Component*) &bLang, (Component*) &bInfo, (Component*) &recentTitle })
        c->setVisible (! show);
    if (! show) return;

    // nome e cartella si scelgono al primo salvataggio
    for (auto* c : { (Component*) &lName, (Component*) &nameEd, (Component*) &lFolder, (Component*) &bFolder, (Component*) &folderPath })
        c->setVisible (false);
    fillOutputs();
    resInfo.setText (TR ("Controllo del computer in corso..."), dontSendNotification);
    repaint();
    suggestion = runResourceCheck (getCardRate ? getCardRate() : 0.0);
    resInfo.setText (suggestion.description, dontSendNotification);
    bUseSuggested.onClick();
    resized();
}

void StartScreen::create()
{
    // progetto nuovo: sta nella cartella di lavoro finche non lo salvi
    Project p;
    p.name = TR ("Senza titolo");
    p.folder = PluginHost::dataFolder().getChildFile ("Lavoro").getChildFile ("Nuovo " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"));
    p.untitled = true;
    p.sampleRate = rates[jlimit (0, 3, rateBox.getSelectedItemIndex())];
    p.bits = bitsList[jlimit (0, 2, bitsBox.getSelectedItemIndex())];
    p.mode = (Mode) jlimit (0, 2, modeBox.getSelectedId() - 1);
    p.homeMode = p.mode;
    if (p.mode == Mode::Rehearsal)
    {
        const int id = outsBox.getSelectedId();
        if (id == 502) { p.outputs.push_back ({ 0, false, 0.0f }); p.outputs.push_back ({ 1, false, 0.0f }); }
        else if (id == 501) p.outputs.push_back ({ 0, false, 0.0f });
        else if (id >= 1 && id < 500) for (int k = 0; k < id; ++k) p.outputs.push_back ({ k * 2, true, 0.0f });
    }
    if (p.mode == Mode::Bridge) p.masterMode = 2;
    const int nt = (int) tracksSl.getValue();
    for (int i = 0; i < nt; ++i)
    {
        Track t;
        t.name = TR ("Traccia ") + String (i + 1);
        p.setupTrackForMode (t, i);   // ingresso corrispondente, se esiste
        p.tracks.push_back (t);
    }
    p.folder.createDirectory();
    showNewPanel (false);
    if (onCreate) onCreate (p);
}

void StartScreen::paint (Graphics& g)
{
    g.fillAll (col::bg);
    if (newPanel.isVisible())
    {
        g.setColour (col::panel);
        g.fillRoundedRectangle (newPanel.getBounds().toFloat().expanded (2), 8.0f);
    }
}

void StartScreen::resized()
{
    auto r = getLocalBounds().reduced (30, 20);
    title.setBounds (r.removeFromTop (48));
    subtitle.setBounds (r.removeFromTop (26));
    footer.setBounds (getLocalBounds().removeFromBottom (24).reduced (16, 2));
    r.removeFromTop (16);
    auto left = r.removeFromLeft (jmin (320, r.getWidth() / 3));
    for (auto* b : { &bNew, &bOpen, &bAudio, &bTheme, &bLang, &bInfo })
    {
        if (b->getParentComponent() == nullptr) continue;
        b->setBounds (left.removeFromTop (64).reduced (0, 6));
        left.removeFromTop (6);
    }
    r.removeFromLeft (24);
    recentTitle.setBounds (r.removeFromTop (28));
    bOpenRecent.setBounds (r.removeFromBottom (56).removeFromRight (240).reduced (0, 6));
    recentList.setBounds (r.withTrimmedBottom (6));

    // pannello nuovo progetto, centrato
    auto p = getLocalBounds().withTrimmedTop (100).withSizeKeepingCentre (jmin (720, getWidth() - 40), jmin (520, getHeight() - 120));
    newPanel.setBounds (p);
    auto q = newPanel.getLocalBounds().reduced (20);
    nTitle.setBounds (q.removeFromTop (34));
    q.removeFromTop (6);
    auto row = [&] (Label& l, Component& c, int h = 40) {
        auto rr = q.removeFromTop (h);
        l.setBounds (rr.removeFromLeft (120));
        c.setBounds (rr.reduced (0, 4));
        q.removeFromTop (4);
    };
   #if ! PALCO_STUDIO_FREE
    row (lMode, modeBox);
    {
        auto rr = q.removeFromTop (36);
        rr.removeFromLeft (120);
        modeInfo.setBounds (rr);
        q.removeFromTop (4);
    }
   #endif
    row (lRate, rateBox);
    row (lBits, bitsBox);
    row (lTracks, tracksSl);
    if (outsBox.isVisible()) row (lOuts, outsBox);
    q.removeFromTop (8);
    auto info = q.removeFromTop (60);
    bUseSuggested.setBounds (info.removeFromRight (200).removeFromTop (42));
    resInfo.setBounds (info);
    auto btns = q.removeFromBottom (54);
    bCreate.setBounds (btns.removeFromRight (220).reduced (4));
    bCancel.setBounds (btns.removeFromRight (160).reduced (4));
}
