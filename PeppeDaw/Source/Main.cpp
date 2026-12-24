#include <juce_gui_extra/juce_gui_extra.h>
#include "ProjectPack.h"
#include "Updater.h"
#include "Style.h"
#include "AudioEngine.h"
#include "StartScreen.h"
#include "ProjectView.h"
#if ! PALCO_STUDIO_FREE
 #include "RemotePanel.h"
#endif
#include "SystemProbe.h"
#include "Diag.h"
#include "MidiEditor.h"
#include "Lang.h"

using namespace juce;

#if PALCO_STUDIO_FREE
 #define REPORT_NOTE TR ("\n\nPuoi allegarlo quando segnali il problema: contiene registri, impostazioni e progetto, senza audio.")
 #define REPORT_NOTE2 REPORT_NOTE
#else
 #define REPORT_NOTE "\n\nMandalo in chat."
 #define REPORT_NOTE2 "\n\nMandalo in chat: contiene registri, impostazioni e progetto, senza audio."
#endif

// Contenuto della finestra: menu iniziale oppure progetto aperto
class MainComponent : public Component, public FileDragAndDropTarget, public MenuBarModel
{
public:
    MainComponent()
    {
        updater.settings = [this] () -> PropertiesFile& { return engine.settings(); };
        updater.quietNow = [this] { return engine.liveInUse() || ModalComponentManager::getInstance()->getNumModalComponents() > 0; };
        Timer::callAfterDelay (6000, [sp = Component::SafePointer<MainComponent> (this)] { if (sp != nullptr) sp->updater.check (false); });

        lang::init (engine.settings().getIntValue ("lingua", 0));
        setTheme (engine.settings().getIntValue ("tema", 0));
        recent.restoreFromString (engine.settings().getValue ("recenti"));
        recent.removeNonExistentFiles();
        makeStart();
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (this);              // sul Mac i menu stanno nella barra in alto dello schermo
       #else
        menuBar = std::make_unique<MenuBarComponent> (this);
        addChildComponent (*menuBar);
       #endif
        addChildComponent (dropHint);
       #if ! PALCO_STUDIO_FREE
        remote.onChanged = [this] { if (view) view->setRemoteStatus (remote.isOn(), remote.numClients()); };
       #endif
        setSize (1200, 760);
        Diag::log ("Scheda audio: " + engine.deviceDetails());
        // dopo una chiusura brutta: ripristino del lavoro e rapporto
        MessageManager::callAsync ([this] { checkRecovery(); });
        // controllo silenzioso dei plugin nuovi poco dopo l'avvio
        Timer::callAfterDelay (1500, [sp = SafePointer<MainComponent> (this)] { if (sp) sp->quietScan(); });
       #if PALCO_SHOTS
        shots();
       #endif
    }

   #if PALCO_SHOTS
    // solo per le prove: apre un progetto, sceglie la vista e salva una foto della finestra
    void shots()
    {
        auto env = [] (const char* n) { auto* v = getenv (n); return v != nullptr ? String (v) : String(); };
        auto open = env ("PALCO_OPEN"), out = env ("PALCO_SHOT"), viewS = env ("PALCO_VIEW"), act = env ("PALCO_ACTION");
        auto size = env ("PALCO_SIZE");
        if (size.contains ("x"))
            Timer::callAfterDelay (300, [this, size] {
                if (auto* tl = getTopLevelComponent()) tl->setSize (size.upToFirstOccurrenceOf ("x", false, false).getIntValue(),
                                                                    size.fromFirstOccurrenceOf ("x", false, false).getIntValue());
            });
        Timer::callAfterDelay (800, [this, open] { if (open.isNotEmpty()) openFile (File (open)); });
        Timer::callAfterDelay (1800, [this, viewS, act] {
            if (view && viewS.isNotEmpty()) view->setViewMode (viewS.getIntValue());
            if (view && act == "eq") view->openEqEditor (0);
            if (view && act == "eq2") { project->tracks[0].eq.style = 1; view->openEqEditor (0); }
            if (! view && act == "new") start->startNewProject();
            if (view && (act == "out" || act == "matrix")) { project->rehearsalView = act == "out" ? 1 : 2; view->structureChanged(); }
        });
        // PALCO_DROP="file;x;y": come trascinare un file nella finestra
        auto drop = StringArray::fromTokens (env ("PALCO_DROP"), ";", "");
        if (drop.size() == 3)
            Timer::callAfterDelay (2500, [this, drop] { StringArray f { drop[0] }; if (view && view->isInterestedInFileDrag (f)) { view->filesDropped (f, drop[1].getIntValue(), drop[2].getIntValue()); }
                                                              else if (isInterestedInFileDrag (f)) { fileDragEnter (f, 0, 0); Timer::callAfterDelay (2500, [this, f] { filesDropped (f, 0, 0); }); } });
        // scheda audio finta a tempo reale (PALCO_FAKEAUDIO = secondi dopo cui creare un rallentamento)
        if (getenv ("PALCO_FAKEAUDIO") != nullptr)
        {
            struct Fake : Thread
            {
                Fake (AudioEngine& e, int s) : Thread ("scheda finta"), engine (e), slowAt (s) {}
                ~Fake() override { stopThread (2000); }
                void run() override
                {
                    AudioBuffer<float> in (8, 256), o (6, 256);
                    in.clear();
                    if (auto* l = getenv ("PALCO_FAKELOUD")) FloatVectorOperations::fill (in.getWritePointer (String (l).getIntValue()), 1.0f, 256);
                    double next = Time::getMillisecondCounterHiRes();
                    const double t0 = next;
                    while (! threadShouldExit())
                    {
                        engine.audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), 8, o.getArrayOfWritePointers(), 6, 256, {});
                        loudest = jmax (loudest, o.getMagnitude (0, 256));
                        if (slowAt > 0 && Time::getMillisecondCounterHiRes() - t0 > slowAt * 1000.0) { Thread::sleep (60); next += 60; slowAt = 0; }
                        next += 256000.0 / 48000.0;
                        const double w = next - Time::getMillisecondCounterHiRes();
                        if (w > 0) Thread::sleep (jmax (1, (int) w));
                    }
                }
                AudioEngine& engine; int slowAt; float loudest = 0;
            };
            static std::unique_ptr<Fake> f;
            f = std::make_unique<Fake> (engine, env ("PALCO_FAKEAUDIO").getIntValue());
            f->startThread (Thread::Priority::highest);
        }
       #if ! PALCO_STUDIO_FREE
        if (act == "stress") Timer::callAfterDelay (2200, [this] { if (view) view->showStress(); });
        if (act == "remote")
            Timer::callAfterDelay (2200, [this] {
                engine.settings().setValue ("telecomando_pin", "123456");
                String err;
                remote.setOn (true, err);
                if (getenv ("PALCO_PANEL") != nullptr) remote.showPanel (this);
            });
       #endif
        if (act == "report") Timer::callAfterDelay (2200, [this] { createReport(); });
        if (out.isEmpty()) return;        // senza foto resta aperto (prove con mouse e tastiera simulati)
        Timer::callAfterDelay (3200, [this, out, act] {
            Component* c = getTopLevelComponent();
            if (act.startsWith ("eq"))
                for (int i = 0; i < Desktop::getInstance().getNumComponents(); ++i)
                    if (Desktop::getInstance().getComponent (i)->getName().endsWith ("EQ")) c = Desktop::getInstance().getComponent (i);
            auto img = c->createComponentSnapshot (c->getLocalBounds());
            File f (out);
            f.deleteFile();
            FileOutputStream os (f);
            PNGImageFormat().writeImageToStream (img, os);
            os.flush();
            JUCEApplication::quit();
        });
    }
   #endif

    void makeStart()
    {
        start = std::make_unique<StartScreen>();
        start->onCreate = [this] (Project p) { openProject (p); };
        start->onOpen = [this] (File f) { openFile (f); };
        start->onAudioSettings = [this] { showAudioSettings(); };
        start->getOutputNames = [this] { return engine.getOutputNames(); };
        start->getCardRate = [this] { return engine.deviceRate(); };
        start->onReport = [this] { createReport(); };
        start->isDebug = [] { return Diag::isDebug(); };
        start->setDebug = [] (bool b) { Diag::setDebug (b); };
        addAndMakeVisible (*start);
        start->setRecent (recent.getAllFilenames());
        Component::SafePointer<MainComponent> sp (this);
        start->onTheme = [sp] (int t) { MessageManager::callAsync ([sp, t] { if (sp != nullptr) sp.getComponent()->changeTheme (t); }); };
        start->onLanguage = [sp] (int l) { MessageManager::callAsync ([sp, l] { if (sp != nullptr) sp.getComponent()->changeLanguage (l); }); };
        start->languageChoice = engine.settings().getIntValue ("lingua", 0);
        start->setVisible (view == nullptr);
        start->setBounds (getLocalBounds());
    }

    //==============================================================================
    // aspetto: scuro, chiaro, sole
    static void setTheme (int t)
    {
        col::setTheme (t);
        if (auto* l = dynamic_cast<DawLookAndFeel*> (&LookAndFeel::getDefaultLookAndFeel())) l->applyTheme();
    }

    void changeTheme (int t)
    {
        if (t == col::theme || engine.isRecording() || engine.isCounting() || (view && view->stressRunning())) return;
        setTheme (t);
        engine.settings().setValue ("tema", t);
        engine.settings().saveIfNeeded();
        rebuildWindow();
    }

    void changeLanguage (int l)
    {
        if (engine.isRecording() || engine.isCounting()) return;
        engine.settings().setValue ("lingua", l);
        engine.settings().saveIfNeeded();
        lang::init (l);
        rebuildWindow();
        menuItemsChanged();
        if (view == nullptr) return;
        updateTitle();
    }

    void updateTitle()
    {
        if (auto* w = dynamic_cast<DocumentWindow*> (getTopLevelComponent()))
            w->setName (String (APP_NAME " ") + DAW_VERSION_TEXT + "  -  "
                        + (project->untitled ? String (TR ("nuovo progetto, non ancora salvato")) : project->projectFile().getFullPathName()));
    }

    void rebuildWindow()
    {
       #if ! PALCO_STUDIO_FREE
        remote.closePanel();
       #endif
        makeStart();
        if (view)
        {
            // si ricostruisce solo la finestra: il suono e il soundcheck continuano
           #if ! PALCO_STUDIO_FREE
            remote.setView (nullptr);
           #endif
            view->keepSoundcheck = true;
            auto old = std::move (view);
            createView (old.get());
            old.reset();
        }
        if (auto* w = dynamic_cast<DocumentWindow*> (getTopLevelComponent())) w->setBackgroundColour (col::bg);
        for (int i = 0; i < Desktop::getInstance().getNumComponents(); ++i)
            Desktop::getInstance().getComponent (i)->sendLookAndFeelChange();
        repaint();
    }

    //==============================================================================
    // apertura da fuori: doppio clic su un .pdaw, file o cartella trascinati
    static bool isProject (const File& f) { return f.hasFileExtension ("pdaw;zip") && f.existsAsFile(); }

    static Array<File> projectsIn (const StringArray& paths)
    {
        Array<File> r;
        for (auto& p : paths)
        {
            if (! File::isAbsolutePath (p)) continue;
            const File f (p);
            if (isProject (f)) r.addIfNotAlreadyThere (f);
            else if (f.isDirectory())
            {
                // dentro la cartella del progetto, oppure un livello sotto (cartella che contiene piu progetti)
                auto in = f.findChildFiles (File::findFiles, false, "*.pdaw");
                if (in.isEmpty()) for (auto& d : f.findChildFiles (File::findDirectories, false)) in.addArray (d.findChildFiles (File::findFiles, false, "*.pdaw"));
                in.sort();
                for (auto& x : in) if (! x.getFileName().startsWith ("._")) r.addIfNotAlreadyThere (x);
            }
        }
        return r;
    }

    bool isInterestedInFileDrag (const StringArray& files) override
    {
        for (auto& p : files) if (File::isAbsolutePath (p) && (isProject (File (p)) || File (p).isDirectory())) return true;
        return false;
    }
    void fileDragEnter (const StringArray&, int, int) override { dropHint.show (getLocalBounds()); }
    void fileDragMove (const StringArray&, int, int) override { dropHint.show (getLocalBounds()); }
    void fileDragExit (const StringArray&) override { dropHint.setVisible (false); }
    void filesDropped (const StringArray& files, int, int) override
    {
        dropHint.setVisible (false);
        openFromOutside (files);
    }

    void openFromOutside (const StringArray& paths)
    {
        const auto list = projectsIn (paths);
        if (auto* w = getTopLevelComponent()) w->toFront (true);
        if (list.isEmpty())
        {
            if (! paths.isEmpty()) AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Apri progetto"), TR ("Qui non c'e un progetto di PalcoDaw (file .pdaw)."));
            return;
        }
        if (list.size() == 1) { openAsking (list[0]); return; }
        auto* aw = new AlertWindow (TR ("Apri progetto"), TR ("Ci sono pi\xc3\xb9 progetti: quale apro?"), MessageBoxIconType::QuestionIcon, this);
        StringArray names;
        for (auto& f : list) names.add (f.getFileNameWithoutExtension() + "   (" + f.getParentDirectory().getFileName() + ")");
        aw->addComboBox ("p", names);
        aw->addButton (TR ("Apri"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, aw, list] (int r) {
            if (r == 1) openAsking (list[jlimit (0, list.size() - 1, aw->getComboBoxComponent ("p")->getSelectedItemIndex())]);
        }), true);
    }

    void openAsking (const File& f)
    {
        if (! ready) { pendingOpen = f; return; }
        if (engine.isRecording() || engine.isCounting())
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Apri progetto"), TR ("C'\xc3\xa8 una registrazione in corso: fermala, poi apri l'altro progetto."));
            return;
        }
        if (project != nullptr && ! project->untitled && project->projectFile() == f) return;     // e gia aperto
        Component::SafePointer<MainComponent> sp (this);
        requestClose ([sp, f] { MessageManager::callAsync ([sp, f] { if (sp != nullptr) sp.getComponent()->openFile (f); }); });
    }

    // la finestra e pronta (dopo l'eventuale ripristino): si apre il progetto chiesto all'avvio
    void nowReady()
    {
        ready = true;
        const auto f = pendingOpen;
        pendingOpen = File();
        if (f != File()) openAsking (f);
    }

    // si spegne da solo se il trascinamento finisce senza avvisare (col tocco, o con un avviso aperto davanti)
    struct DropHint : public Component, private Timer
    {
        DropHint() { setInterceptsMouseClicks (false, false); }
        void show (Rectangle<int> area)
        {
            startTimer (1500);
            if (isVisible()) return;
            setBounds (area);
            setVisible (true);
            toFront (false);
        }
        void visibilityChanged() override { if (! isVisible()) stopTimer(); }
        void timerCallback() override { setVisible (false); }
        void paint (Graphics& g) override
        {
            g.fillAll (col::bg.withAlpha (0.8f));
            auto r = getLocalBounds().toFloat().reduced (24.0f);
            g.setColour (col::accent);
            const float dash[] = { 14.0f, 9.0f };
            Path p, d;
            p.addRoundedRectangle (r, 14.0f);
            PathStrokeType (3.0f).createDashedStroke (d, p, dash, 2);
            g.fillPath (d);
            g.setColour (col::text);
            g.setFont (FontOptions (28.0f, Font::bold));
            g.drawText (TR ("Rilascia per aprire il progetto"), getLocalBounds(), Justification::centred);
        }
    };

    //==============================================================================
    // barra dei menu: le voci del progetto le riempie ProjectView
    StringArray getMenuBarNames() override
    {
        if (view) return { "File", TR ("Modifica"), TR ("Traccia"), "Audio", TR ("Vista"), TR ("Aiuto") };
        return { "File", "Audio", TR ("Vista"), TR ("Aiuto") };
    }

    PopupMenu getMenuForIndex (int, const String& name) override
    {
        PopupMenu m;
        Component::SafePointer<MainComponent> sp (this);
        const bool ok = ! engine.isRecording() && ! engine.isCounting();
        auto add = [sp] (PopupMenu& menu, int id, const String& text, std::function<void (MainComponent&)> f, bool enabled = true, bool ticked = false) {
            PopupMenu::Item i (text);
            i.itemID = id;
            i.isEnabled = enabled;
            i.isTicked = ticked;
            i.action = [sp, f] { if (sp != nullptr) f (*sp.getComponent()); };
            menu.addItem (std::move (i));
        };
        if (name == "File")
        {
            add (m, 9001, TR ("Nuovo progetto"), [] (MainComponent& c) { c.newProject(); }, ok);
            add (m, 9002, TR ("Apri..."), [] (MainComponent& c) { c.chooseProject(); }, ok);
            PopupMenu r;
            const auto names = recent.getAllFilenames();
            for (int i = 0; i < names.size(); ++i)
            {
                const File f (names[i]);
                add (r, 9100 + i, f.getFileNameWithoutExtension(), [f] (MainComponent& c) { c.openAsking (f); }, ok && f.existsAsFile());
            }
            m.addSubMenu (TR ("Progetti recenti"), r, names.size() > 0);
            if (view) m.addSeparator();
        }
        if (view)
        {
            view->fillMenu (name, m);
            if (name == TR ("Aiuto") && Updater::available()) add (m, 9402, TR ("Controlla gli aggiornamenti..."), [] (MainComponent& c) { c.updater.check (true); }, ok);
            return m;
        }
        if (name == "Audio") add (m, 9201, TR ("Scheda audio..."), [] (MainComponent& c) { c.showAudioSettings(); });
        if (name == TR ("Vista"))
        {
            const String names[] = { TR ("Aspetto scuro"), TR ("Aspetto chiaro"), TR ("Aspetto sole (contrasto massimo)") };
            for (int i = 0; i < 3; ++i) add (m, 9301 + i, names[i], [i] (MainComponent& c) { c.changeTheme (i); }, true, col::theme == i);
           #if PALCO_STUDIO_FREE
            m.addSeparator();
            const int cur = engine.settings().getIntValue ("lingua", 0);
            const String langs[] = { TR ("Come il sistema"), "Italiano", "English" };
            for (int i = 0; i < 3; ++i) add (m, 9311 + i, langs[i], [i] (MainComponent& c) { c.changeLanguage (i); }, true, cur == i);
           #endif
        }
        if (name == TR ("Aiuto") && Updater::available()) add (m, 9402, TR ("Controlla gli aggiornamenti..."), [] (MainComponent& c) { c.updater.check (true); }, ok);
        if (name == TR ("Aiuto")) add (m, 9401, TR ("Crea rapporto per l'assistenza"), [] (MainComponent& c) { c.createReport(); });
        return m;
    }
    void menuItemSelected (int, int) override {}          // ogni voce ha la sua azione

    void newProject()
    {
        Component::SafePointer<MainComponent> sp (this);
        requestClose ([sp] { MessageManager::callAsync ([sp] {
            if (sp == nullptr) return;
            sp.getComponent()->closeProject();
            sp.getComponent()->start->startNewProject();
        }); });
    }

    void chooseProject()
    {
        chooser = std::make_unique<FileChooser> (TR ("Apri progetto"), project != nullptr && ! project->untitled ? project->folder : dawDocumentsFolder(), "*.pdaw;*.zip");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc) {
            if (fc.getResult().existsAsFile()) openAsking (fc.getResult());
        });
    }

    ~MainComponent() override
    {
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (nullptr);
       #endif
        if (scanner) scanner->stopThread (40000);
        closeProject();
        menuBar.reset();
    }

    // ricerca dei soli plugin nuovi o cambiati, in sottofondo (mai durante play o registrazione)
    struct QuietScan : public Thread
    {
        QuietScan (MainComponent& m) : Thread ("PalcoDaw plugin nuovi"), owner (m) {}
        void run() override
        {
            StringArray before;
            for (auto& t : owner.engine.plugins.known.getTypes()) before.add (t.pluginFormatName + t.fileOrIdentifier + t.name);
            const int found = owner.engine.plugins.scan ([] (double, String) {}, [this] { return threadShouldExit(); });
            StringArray names;
            if (found > 0)
                for (auto& t : owner.engine.plugins.known.getTypes())
                    if (! before.contains (t.pluginFormatName + t.fileOrIdentifier + t.name)) names.addIfNotAlreadyThere (t.name);
            auto sp = SafePointer<MainComponent> (&owner);
            MessageManager::callAsync ([sp, names] { if (sp) sp->quietScanDone (names); });
        }
        MainComponent& owner;
    };

    void quietScan()
    {
        if (engine.isPlaying() || engine.isRecording() || engine.isCounting()) return;
        if (scanner != nullptr && scanner->isThreadRunning()) return;
        if (Time::getMillisecondCounter() - lastScan < 10000) return;
        lastScan = Time::getMillisecondCounter();
        scanner = std::make_unique<QuietScan> (*this);
        scanner->startThread (Thread::Priority::low);
    }

    void quietScanDone (const StringArray& names)
    {
        if (names.isEmpty()) return;
        Diag::log ("Plugin nuovi trovati: " + names.joinIntoString (", "));
        if (view) { engine.syncChains(); view->modelChanged(); }
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"),
            (names.size() == 1 ? String (TR ("Trovato 1 nuovo plugin:\n")) : TR ("Trovati ") + String (names.size()) + TR (" nuovi plugin:\n"))
            + (names.size() <= 14 ? names.joinIntoString ("\n") : names.joinIntoString ("\n", 0, 12) + "\n...  (+" + String (names.size() - 12) + ")"));
    }

    // chiede se salvare le modifiche, poi esegue then (chiusura, uscita...)
    void requestClose (std::function<void()> then)
    {
        if (view == nullptr || project == nullptr || ! project->dirty) { then(); return; }
        engine.stop();
        auto* aw = new AlertWindow (TR ("Modifiche non salvate"),
                                    TR ("Il progetto ha modifiche non salvate.") + (project->untitled ? TR ("\nNon \xc3\xa8 ancora mai stato salvato: senza salvare si perdono anche le registrazioni.") : String()),
                                    MessageBoxIconType::WarningIcon, this);
        aw->addButton (TR ("Salva"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Non salvare"), 2);
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, then] (int r) {
            if (r == 2) { project->dirty = false; then(); return; }
            if (r == 1 && view != nullptr) view->saveCommand ([this, then] (File f) { if (f != File()) rememberRecent (f); if (project) project->dirty = false; then(); });
        }), true);
    }

    // backup trovato all'avvio = il programma si era chiuso male
    void checkRecovery()
    {
        auto backup = AudioEngine::backupFile();
        auto afterRestore = [this] {
            if (! Diag::previousSessionCrashed()) { nowReady(); return; }
            auto* aw = new AlertWindow (TR ("Diagnostica"), TR ("L'ultima volta il programma non si \xc3\xa8 chiuso correttamente.\nCreare il rapporto per l'assistenza?"),
                                        MessageBoxIconType::QuestionIcon, nullptr);
            aw->addButton (TR ("S\xc3\xac, crea il rapporto"), 1);
            aw->addButton ("No", 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([this] (int r) {
                if (r != 1) { nowReady(); return; }
                auto z = Diag::createReport (reportFiles(), TR ("Rapporto dopo una chiusura non corretta"));
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Rapporto"), z.existsAsFile() ? TR ("Rapporto creato sul desktop:\n") + z.getFileName() + REPORT_NOTE : String (TR ("Rapporto non creato.")));
                if (z.existsAsFile()) z.revealToUser();
                nowReady();
            }), true);
        };
        cleanWorkFolder (backup);
        if (! backup.existsAsFile()) { afterRestore(); return; }
        auto* aw = new AlertWindow (TR ("Ripristino"), TR ("C'\xc3\xa8 del lavoro non salvato della sessione precedente.\nRipristinarlo?"),
                                    MessageBoxIconType::QuestionIcon, this);
        aw->addButton (TR ("S\xc3\xac, ripristina"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("No, scarta"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, backup, afterRestore] (int r) {
            Project p;
            const bool ok = Project::load (backup, p);
            if (r == 1 && ok)
            {
                Diag::log ("Lavoro ripristinato dal backup");
                openProject (p);
                if (project) project->dirty = true;
            }
            else
            {
                backup.deleteFile();
                if (ok && p.untitled && isWorkFolder (p.folder)) p.folder.deleteRecursively();
            }
            afterRestore();
        }), true);
    }

    static File workRoot() { return PluginHost::dataFolder().getChildFile ("Lavoro"); }
    static bool isWorkFolder (const File& f) { return f.isAChildOf (workRoot()); }

    // cartelle di lavoro rimaste da progetti mai salvati (tranne quella del backup)
    void cleanWorkFolder (const File& backup)
    {
        String keep;
        Project p;
        if (backup.existsAsFile() && Project::load (backup, p)) keep = p.folder.getFullPathName();
        for (auto& d : workRoot().findChildFiles (File::findDirectories, false))
            if (d.getFullPathName() != keep) d.deleteRecursively();
    }

    // impostazioni, elenco dei plugin e ultime prove di tenuta: vanno in ogni rapporto
    Array<File> reportFiles()
    {
        Array<File> extra;
        extra.add (PluginHost::dataFolder().getChildFile ("plugins.xml"));
        // le impostazioni vanno nel rapporto senza PIN e password del Wi-Fi
        {
            StringArray keep;
            for (auto& l : StringArray::fromLines (engine.settings().getFile().loadFileAsString()))
                if (! l.contains ("telecomando_pin") && ! l.contains ("telecomando_wifi")) keep.add (l);
            auto f = PluginHost::dataFolder().getChildFile ("impostazioni_per_rapporto.txt");
            f.replaceWithText (keep.joinIntoString ("\n"));
            extra.add (f);
        }
       #if ! PALCO_STUDIO_FREE
        // ultime prove di tenuta
        auto tests = StressTest::folder().findChildFiles (File::findFiles, false, "Prova *");
        tests.sort();
        for (int i = jmax (0, tests.size() - 6); i < tests.size(); ++i) extra.add (tests[i]);
       #endif
        return extra;
    }

    void createReport()
    {
        auto extra = reportFiles();
        if (project) { engine.backupProject(); extra.add (AudioEngine::backupFile()); }
        String info;
        info << APP_NAME " " << DAW_VERSION_TEXT << "\n" << "Scheda: " << engine.deviceDetails() << "\n"
             << "CPU audio: " << String (engine.getCpuLoad() * 100.0, 1) << "%   picchi: " << engine.getXRuns() << "\n";
        if (project) info << "Progetto: " << project->name << "  (" << Project::modeName (project->mode) << ")  " << project->folder.getFullPathName() << "\n";
        auto z = Diag::createReport (extra, info);
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Rapporto per l'assistenza"),
            z.existsAsFile() ? TR ("Rapporto creato sul desktop:\n") + z.getFileName() + REPORT_NOTE2 : String (TR ("Rapporto non creato.")));
        if (z.existsAsFile()) z.revealToUser();
    }

    void resized() override
    {
        if (start) start->setBounds (getLocalBounds());
        dropHint.setBounds (getLocalBounds());
        auto r = getLocalBounds();
        if (menuBar)
        {
            menuBar->setVisible (view != nullptr);        // il menu iniziale ha gia i suoi pulsanti
            if (view) menuBar->setBounds (r.removeFromTop (col::touch ? 36 : 27));
        }
        if (view) view->setBounds (r);
    }

    void closeProject()
    {
        if (view == nullptr) return;
        engine.stop();
       #if ! PALCO_STUDIO_FREE
        remote.setView (nullptr);
       #endif
        view.reset();
        const bool dropWork = project != nullptr && project->untitled && isWorkFolder (project->folder);
        const File work = project != nullptr ? project->folder : File();
        engine.setProject (nullptr);
        project.reset();
        // chiusura voluta: il backup non serve piu; un progetto mai salvato si cancella
        AudioEngine::backupFile().deleteFile();
        if (dropWork) work.deleteRecursively();
        Diag::log ("Progetto chiuso");
        menuItemsChanged();
        resized();
        start->setVisible (true);
        start->setRecent (recent.getAllFilenames());
        if (auto* w = dynamic_cast<DocumentWindow*> (getTopLevelComponent()))
            w->setName (String (APP_NAME " ") + DAW_VERSION_TEXT);
    }

    // progetto ricevuto compresso: si ricostruiscono le registrazioni, poi si apre
    bool unpackFirst (const File& f)
    {
        const bool zip = f.hasFileExtension ("zip");
        if (! zip && ! ProjectPack::isPacked (f.getParentDirectory())) return false;
        struct Result { File pdaw; String error; bool ok = false; };
        auto res = std::make_shared<Result>();
        res->pdaw = f;
        Component::SafePointer<MainComponent> sp (this);
        auto* job = new PackJob (TR ("Apro il progetto compresso..."),
            [res, f, zip] (ProjectPack::Progress p) {
                res->ok = zip ? ProjectPack::openZip (f, dawDocumentsFolder(), res->pdaw, p, res->error)
                              : ProjectPack::expandFolder (f.getParentDirectory(), p, res->error);
            },
            [res, sp] (bool) {
                if (sp == nullptr) return;
                if (res->ok) sp->openFile (res->pdaw);
                else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Apri progetto"), res->error);
            });
        job->launchThread();
        return true;
    }

    void openFile (const File& f)
    {
        if (unpackFirst (f)) return;
        Project p;
        const bool ok = Project::load (f, p);
       #if PALCO_STUDIO_FREE
        // progetti nati dal vivo o in sala prove: si aprono come Studio e le impostazioni di partenza restano nel file
        if (ok && p.mode != Mode::Studio)
        {
            if (p.mode == Mode::Bridge)
            {
                Array<var> snap;
                for (auto& t : p.tracks) snap.add (Project::trackSettingsToVar (t));
                p.liveSnapshot = JSON::toString (var (snap), true);
                for (auto& t : p.tracks) t.monitor = false;
            }
            p.mode = Mode::Studio;
        }
       #endif
        if (ok) openProject (p);
        else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, APP_NAME, TR ("Impossibile aprire il progetto."));
    }

private:
    void rememberRecent (const File& f)
    {
        recent.addFile (f);
        engine.settings().setValue ("recenti", recent.toString());
        engine.settings().saveIfNeeded();
    }

    // il Peppe AntiFeedback integrato in Peppe Daw ora e un plugin da installare a parte
    void convertOldBuiltin (Project& p)
    {
        for (auto& t : p.tracks)
            for (auto& s : t.plugins)
            {
                if (s.id != PluginHost::oldBuiltinId) continue;
                PluginDescription d;
                if (engine.plugins.findByName ("PeppeAntiFeedback", d) || engine.plugins.findByName ("Peppe AntiFeedback", d))
                {
                    s.id = PluginHost::idFor (d);
                    s.name = d.name;
                }
                else s.name = "Peppe AntiFeedback (da installare)";
            }
    }

    void openProject (const Project& p)
    {
        closeProject();
        project = std::make_unique<Project> (p);
        convertOldBuiltin (*project);
        engine.setProject (project.get());
        Diag::log ("Progetto aperto: " + (project->untitled ? String ("(nuovo, non salvato)") : project->projectFile().getFullPathName())
                   + "  modalita " + Project::modeName (project->mode));
       #if PALCO_STUDIO_FREE
        MidiEditor::removeUnusedFiles (*project);
       #endif
        if (! project->untitled) rememberRecent (project->projectFile());
        engine.settings().saveIfNeeded();
        createView();
        if (view) view->checkPluginsAfterOpen();
    }

    void createView (ProjectView* from = nullptr)
    {
       #if ! PALCO_STUDIO_FREE
        remote.setView (nullptr);
       #endif
        view.reset();
        view = std::make_unique<ProjectView> (engine, *project);
        if (from != nullptr) view->takeStateFrom (*from);
        Component::SafePointer<MainComponent> sp (this);
        view->onTheme = [sp] (int t) { MessageManager::callAsync ([sp, t] { if (sp != nullptr) sp.getComponent()->changeTheme (t); }); };
        view->onLanguage = [sp] (int l) { MessageManager::callAsync ([sp, l] { if (sp != nullptr) sp.getComponent()->changeLanguage (l); }); };
       #if ! PALCO_STUDIO_FREE
        remote.setView (view.get());
        view->setRemoteStatus (remote.isOn(), remote.numClients());
        view->onRemote = [this] { remote.showPanel (this); };
       #endif
        view->onHome = [this] { MessageManager::callAsync ([this] { requestClose ([this] { closeProject(); }); }); };
        view->onReport = [this] { createReport(); };
        view->onAudioSettings = [this] { showAudioSettings(); };
        view->onRebuild = [this] { MessageManager::callAsync ([this] { if (project) { engine.rebuild(); createView(); } }); };
        view->onOpenFile = [this] (File f) { MessageManager::callAsync ([this, f] { openFile (f); }); };
        start->setVisible (false);
        addAndMakeVisible (*view);
        menuItemsChanged();
        resized();
        updateTitle();
        view->grabKeyboardFocus();
    }

    void showAudioSettings()
    {
        auto* sel = new AudioDeviceSelectorComponent (engine.deviceManager, 0, 256, 0, 256, false, false, false, false);
        sel->setSize (600, 520);
        DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = TR ("Impostazioni audio");
        o.dialogBackgroundColour = col::panel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        o.componentToCentreAround = this;
        auto* dw = o.create();
        dw->enterModalState (true, ModalCallbackFunction::create ([this] (int) {
            engine.saveDeviceState();
            Diag::log ("Scheda audio: " + engine.deviceDetails());
            if (view) view->deviceChanged();
        }), true);
    }

    AudioEngine engine;
    Updater updater;
    std::unique_ptr<QuietScan> scanner;
    uint32 lastScan = 0;
    RecentlyOpenedFilesList recent;
    std::unique_ptr<StartScreen> start;
    std::unique_ptr<MenuBarComponent> menuBar;      // Windows: dentro la finestra
    std::unique_ptr<FileChooser> chooser;
    DropHint dropHint;
    File pendingOpen;                      // progetto aperto dal Finder o da Esplora file prima che la finestra fosse pronta
    bool ready = false;
    std::unique_ptr<Project> project;
    std::unique_ptr<ProjectView> view;
   #if ! PALCO_STUDIO_FREE
    RemoteManager remote { engine };       // ultimo: si spegne per primo
   #endif
};

class PalcoDawApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return APP_NAME; }
    const String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    // una copia sola: il doppio clic su un progetto lo apre nella finestra che c'e gia.
    // (la ricerca protetta dei plugin invece lavora in un processo a parte)
    bool moreThanOneInstanceAllowed() override { return getCommandLineParameters().contains ("--peppedaw-scan"); }

    void anotherInstanceStarted (const String& cmd) override { openFromCommandLine (cmd); }

    void openFromCommandLine (const String& cmd)
    {
        if (window == nullptr) return;
        StringArray files;
        for (auto& a : StringArray::fromTokens (cmd, true)) if (File::isAbsolutePath (a.unquoted())) files.add (a.unquoted());
        window->toFront (true);
        if (files.isEmpty()) return;
        if (auto* mc = dynamic_cast<MainComponent*> (window->getContentComponent())) mc->openFromOutside (files);
    }

    void initialise (const String& cmd) override
    {
        // processo figlio per la ricerca protetta dei plugin
        if (cmd.contains ("--peppedaw-scan"))
        {
            auto args = getCommandLineParameterArray();
            args.insert (0, "exe");
            setApplicationReturnValue (PluginHost::runChildScan (args));
            quit();
            return;
        }
        col::touch = SystemProbe::touchScreen();
        LookAndFeel::setDefaultLookAndFeel (&lnf);
        Diag::init (String (APP_NAME " ") + DAW_VERSION_TEXT, dawDocumentsFolder());
        window = std::make_unique<MainWindow>();
        openFromCommandLine (cmd);
    }
    void shutdown() override
    {
        window.reset();
        Diag::shutdown();
        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
    void systemRequestedQuit() override
    {
        // con modifiche non salvate chiede prima
        if (window != nullptr)
            if (auto* mc = dynamic_cast<MainComponent*> (window->getContentComponent()))
            {
                mc->requestClose ([] { JUCEApplication::quit(); });
                return;
            }
        quit();
    }

    class MainWindow : public DocumentWindow
    {
    public:
        MainWindow() : DocumentWindow (String (APP_NAME " ") + DAW_VERSION_TEXT, col::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setBackgroundColour (col::bg);
            setResizable (true, true);
            // sempre dentro lo schermo: se e piccolo (tablet) parte ingrandita
            Rectangle<int> area (0, 0, 1280, 800);
            if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) area = d->userArea;
            area.removeFromTop (32);                                   // barra del titolo
            setResizeLimits (jmin (900, area.getWidth()), jmin (600, area.getHeight()), 8000, 6000);
            const bool small = area.getWidth() < getWidth() + 120 || area.getHeight() < getHeight() + 60;
            const int w = jmin (getWidth(), area.getWidth() - 40), h = jmin (getHeight(), area.getHeight() - 30);
            setBounds (Rectangle<int> (w, h).withCentre (area.getCentre()));
            setVisible (true);
            if (small) setFullScreen (true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
        // tornando sulla finestra (es. dopo aver installato un plugin) controlla le novita
        void activeWindowStatusChanged() override
        {
            DocumentWindow::activeWindowStatusChanged();
            if (isActiveWindow())
                if (auto* mc = dynamic_cast<MainComponent*> (getContentComponent())) mc->quietScan();
        }
    };

private:
    DawLookAndFeel lnf;
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (PalcoDawApp)
