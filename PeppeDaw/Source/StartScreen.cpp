#include "StartScreen.h"

using namespace juce;

static const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
static const int bitsList[] = { 16, 24, 32 };

StartScreen::StartScreen()
{
    title.setText (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT, dontSendNotification);
    title.setFont (FontOptions (34.0f, Font::bold));
    subtitle.setText ("Daw leggera per il palco, la sala prove e lo studio", dontSendNotification);
    credit.setText (String::fromUTF8 ("Un'idea di Giuseppe Madonia"), dontSendNotification);
    credit.setFont (FontOptions (15.0f, Font::italic));
    credit.setColour (Label::textColourId, col::orange);
    credit.setJustificationType (Justification::centredRight);
    subtitle.setFont (FontOptions (17.0f));
    subtitle.setColour (Label::textColourId, col::dim);
    recentTitle.setText ("Progetti recenti", dontSendNotification);
    recentTitle.setFont (FontOptions (17.0f, Font::bold));
    recentTitle.setColour (Label::textColourId, col::accent);
    for (auto* c : { (Component*) &title, (Component*) &subtitle, (Component*) &credit, (Component*) &recentTitle, (Component*) &bNew,
                     (Component*) &bOpen, (Component*) &bOpenRecent, (Component*) &bAudio, (Component*) &bInfo, (Component*) &recentList })
        addAndMakeVisible (c);
    recentList.setRowHeight (40);

    bNew.onClick = [this] { showNewPanel (true); };
    bOpen.onClick = [this] {
        chooser = std::make_unique<FileChooser> ("Apri progetto",
                    parentFolder, "*.pdaw");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f.existsAsFile() && onOpen) onOpen (f);
        });
    };
    bOpenRecent.onClick = [this] {
        const int r = recentList.getSelectedRow();
        if (r >= 0 && r < recent.size() && onOpen) onOpen (File (recent[r]));
    };
    bAudio.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    bInfo.onClick = [] {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Informazioni",
            String ("PalcoDaw Lite ") + DAW_VERSION_TEXT + String::fromUTF8 ("\nUn'idea di Giuseppe Madonia\n\n"
            "Tre modalit\xc3\xa0:\n"
            "Bridge Mixer: ponte tra mixer digitale e computer (In N -> plugin -> Out N)\n"
            "Rehearsal Room: sala prove, ogni ingresso va alle uscite con le sue manopole\n"
            "Studio: registrazione e modifica delle tracce\n\n"
            "I progetti stanno in Documenti/PalcoDawLite."));
    };

    // ---- pannello nuovo progetto
    addChildComponent (newPanel);
    nTitle.setText ("NUOVO PROGETTO", dontSendNotification);
    nTitle.setFont (FontOptions (20.0f, Font::bold));
    nTitle.setColour (Label::textColourId, col::accent);
    lName.setText ("Nome", dontSendNotification);
    lFolder.setText ("Cartella", dontSendNotification);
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
        resized();
    };
    lOuts.setText ("Uscite", dontSendNotification);
    for (int n = 1; n <= 4; ++n)
    {
        String t;
        for (int k = 0; k < n; ++k) t << (k ? ", " : "") << (k * 2 + 1) << "-" << (k * 2 + 2);
        outsBox.addItem (String (n) + (n == 1 ? " coppia (" : " coppie (") + t + ")", n);
    }
    outsBox.setSelectedId (1, dontSendNotification);
    outsBox.setTooltip ("Le uscite da controllare: altre si aggiungono dopo con \"+ Uscita\" (singole o in coppia)");
    addChildComponent (lOuts);
    addChildComponent (outsBox);
    modeInfo.setColour (Label::textColourId, col::dim);
    modeInfo.setJustificationType (Justification::topLeft);
    lRate.setText ("Frequenza", dontSendNotification);
    lBits.setText ("Bit", dontSendNotification);
    lTracks.setText ("Tracce", dontSendNotification);
    for (auto* l : { &lName, &lFolder, &lMode, &modeInfo, &lRate, &lBits, &lTracks, &resInfo, &folderPath })
    { l->setFont (FontOptions (16.0f)); newPanel.addAndMakeVisible (*l); }
    resInfo.setJustificationType (Justification::topLeft);
    resInfo.setColour (Label::textColourId, col::orange);
    folderPath.setColour (Label::textColourId, col::dim);
    nameEd.setFont (FontOptions (17.0f));
    rateBox.addItemList ({ "44,1 kHz", "48 kHz", "88,2 kHz", "96 kHz" }, 1);
    bitsBox.addItemList ({ "16 bit", "24 bit", "32 bit float" }, 1);
    tracksSl.setRange (1, 64, 1);
    tracksSl.setTextBoxStyle (Slider::TextBoxRight, false, 70, 28);
    modeInfo.setFont (FontOptions (13.0f));
    for (auto* c : { (Component*) &nTitle, (Component*) &nameEd, (Component*) &bFolder, (Component*) &modeBox, (Component*) &rateBox,
                     (Component*) &bitsBox, (Component*) &tracksSl, (Component*) &bCreate, (Component*) &bCancel,
                     (Component*) &bUseSuggested })
        newPanel.addAndMakeVisible (c);

    parentFolder = dawDocumentsFolder();
    updateModeInfo();
    bFolder.onClick = [this] {
        chooser = std::make_unique<FileChooser> ("Cartella dei progetti", parentFolder);
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f.isDirectory()) { parentFolder = f; folderPath.setText (f.getFullPathName(), dontSendNotification); }
        });
    };
    bUseSuggested.onClick = [this] {
        tracksSl.setValue (suggestion.tracks, dontSendNotification);
        rateBox.setSelectedItemIndex (suggestion.sampleRate == 44100.0 ? 0 : 1, dontSendNotification);
        bitsBox.setSelectedItemIndex (suggestion.bits == 16 ? 0 : 1, dontSendNotification);
    };
    bCancel.onClick = [this] { showNewPanel (false); };
    bCreate.onClick = [this] { create(); };
}

void StartScreen::updateModeInfo()
{
    const int m = modeBox.getSelectedId();
    modeInfo.setText (m == 1 ? String::fromUTF8 ("Ogni ingresso passa dai plugin e torna al mixer sulla sua uscita. Registrazione pulita, riascolto in cuffia, soundcheck virtuale.")
                      : m == 2 ? String::fromUTF8 ("Ogni traccia (audio o MIDI) va alle uscite con le sue manopole, a coppie. Pagine, modelli, EQ leggero.")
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
                     (Component*) &bAudio, (Component*) &bInfo, (Component*) &recentTitle })
        c->setVisible (! show);
    if (! show) return;

    // nome proposto e controllo del computer
    String base = "Progetto " + Time::getCurrentTime().formatted ("%d-%m-%Y");
    String n = base; int k = 2;
    while (parentFolder.getChildFile (n).exists()) n = base + " (" + String (k++) + ")";
    nameEd.setText (n);
    folderPath.setText (parentFolder.getFullPathName(), dontSendNotification);
    resInfo.setText ("Controllo del computer in corso...", dontSendNotification);
    repaint();
    suggestion = runResourceCheck();
    resInfo.setText (suggestion.description, dontSendNotification);
    bUseSuggested.onClick();
    nameEd.grabKeyboardFocus();
}

void StartScreen::create()
{
    auto name = File::createLegalFileName (nameEd.getText().trim());
    if (name.isEmpty()) return;
    auto folder = parentFolder.getChildFile (name);
    if (folder.getChildFile (name + ".pdaw").exists())
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "PalcoDaw Lite",
                                          String::fromUTF8 ("Esiste gi\xc3\xa0 un progetto con questo nome in quella cartella."));
        return;
    }
    Project p;
    p.name = name;
    p.folder = folder;
    p.sampleRate = rates[jlimit (0, 3, rateBox.getSelectedItemIndex())];
    p.bits = bitsList[jlimit (0, 2, bitsBox.getSelectedItemIndex())];
    p.mode = (Mode) jlimit (0, 2, modeBox.getSelectedId() - 1);
    p.homeMode = p.mode;
    if (p.mode == Mode::Rehearsal)
        for (int k = 0; k < outsBox.getSelectedId(); ++k) p.outputs.push_back ({ k * 2, true, 0.0f });
    if (p.mode == Mode::Bridge) p.masterMode = 2;
    const int nt = (int) tracksSl.getValue();
    for (int i = 0; i < nt; ++i)
    {
        Track t;
        t.name = "Traccia " + String (i + 1);
        p.setupTrackForMode (t, i);   // ingresso corrispondente, se esiste
        p.tracks.push_back (t);
    }
    if (! p.save())
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "PalcoDaw Lite", "Impossibile creare il progetto in quella cartella.");
        return;
    }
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
    auto sub = r.removeFromTop (26);
    credit.setBounds (sub.removeFromRight (320));
    subtitle.setBounds (sub);
    r.removeFromTop (16);
    auto left = r.removeFromLeft (jmin (320, r.getWidth() / 3));
    for (auto* b : { &bNew, &bOpen, &bAudio, &bInfo })
    {
        b->setBounds (left.removeFromTop (64).reduced (0, 6));
        left.removeFromTop (6);
    }
    r.removeFromLeft (24);
    recentTitle.setBounds (r.removeFromTop (28));
    bOpenRecent.setBounds (r.removeFromBottom (56).removeFromRight (240).reduced (0, 6));
    recentList.setBounds (r.withTrimmedBottom (6));

    // pannello nuovo progetto, centrato
    auto p = getLocalBounds().withTrimmedTop (100).withSizeKeepingCentre (jmin (720, getWidth() - 40), jmin (560, getHeight() - 120));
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
    row (lName, nameEd);
    {
        auto rr = q.removeFromTop (40);
        lFolder.setBounds (rr.removeFromLeft (120));
        bFolder.setBounds (rr.removeFromRight (200).reduced (0, 4));
        folderPath.setBounds (rr);
        q.removeFromTop (4);
    }
    row (lMode, modeBox);
    {
        auto rr = q.removeFromTop (36);
        rr.removeFromLeft (120);
        modeInfo.setBounds (rr);
        q.removeFromTop (4);
    }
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
