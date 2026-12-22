#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"
#include "StartScreen.h"
#include "ProjectView.h"
#include "RemotePanel.h"
#include "Diag.h"

using namespace juce;

// Contenuto della finestra: menu iniziale oppure progetto aperto
class MainComponent : public Component
{
public:
    MainComponent()
    {
        recent.restoreFromString (engine.settings().getValue ("recenti"));
        recent.removeNonExistentFiles();
        start.onCreate = [this] (Project p) { openProject (p); };
        start.onOpen = [this] (File f) { openFile (f); };
        start.onAudioSettings = [this] { showAudioSettings(); };
        start.getOutputNames = [this] { return engine.getOutputNames(); };
        start.getCardRate = [this] { return engine.deviceRate(); };
        start.onReport = [this] { createReport(); };
        start.isDebug = [] { return Diag::isDebug(); };
        start.setDebug = [] (bool b) { Diag::setDebug (b); };
        addAndMakeVisible (start);
        start.setRecent (recent.getAllFilenames());
        remote.onChanged = [this] { if (view) view->setRemoteStatus (remote.isOn(), remote.numClients()); };
        setSize (1200, 760);
        Diag::log ("Scheda audio: " + engine.deviceDescription());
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
            if (! view && act == "new") start.showNewPanelForShots();
            if (view && (act == "out" || act == "matrix")) { project->rehearsalView = act == "out" ? 1 : 2; view->structureChanged(); }
        });
        // PALCO_DROP="file;x;y": come trascinare un file nella finestra
        auto drop = StringArray::fromTokens (env ("PALCO_DROP"), ";", "");
        if (drop.size() == 3)
            Timer::callAfterDelay (2500, [this, drop] { if (view) { StringArray f { drop[0] }; if (view->isInterestedInFileDrag (f)) view->filesDropped (f, drop[1].getIntValue(), drop[2].getIntValue()); } });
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
        if (act == "stress") Timer::callAfterDelay (2200, [this] { if (view) view->showStress(); });
        if (act == "report") Timer::callAfterDelay (2200, [this] { createReport(); });
        if (act == "remote")
            Timer::callAfterDelay (2200, [this] {
                engine.settings().setValue ("telecomando_pin", "123456");
                String err;
                remote.setOn (true, err);
                if (getenv ("PALCO_PANEL") != nullptr) remote.showPanel (this);
            });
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

    ~MainComponent() override { if (scanner) scanner->stopThread (40000); closeProject(); }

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
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Plugin",
            (names.size() == 1 ? String ("Trovato 1 nuovo plugin:\n") : "Trovati " + String (names.size()) + " nuovi plugin:\n")
            + names.joinIntoString ("\n"));
    }

    // chiede se salvare le modifiche, poi esegue then (chiusura, uscita...)
    void requestClose (std::function<void()> then)
    {
        if (view == nullptr || project == nullptr || ! project->dirty) { then(); return; }
        engine.stop();
        auto* aw = new AlertWindow ("Modifiche non salvate",
                                    String::fromUTF8 ("Il progetto ha modifiche non salvate.") + (project->untitled ? String::fromUTF8 ("\nNon \xc3\xa8 ancora mai stato salvato: senza salvare si perdono anche le registrazioni.") : String()),
                                    MessageBoxIconType::WarningIcon, this);
        aw->addButton ("Salva", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Non salvare", 2);
        aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([this, then] (int r) {
            if (r == 2) { project->dirty = false; then(); return; }
            if (r == 1 && view != nullptr) view->saveCommand ([this, then] (File) { if (project) project->dirty = false; then(); });
        }), true);
    }

    // backup trovato all'avvio = il programma si era chiuso male
    void checkRecovery()
    {
        auto backup = AudioEngine::backupFile();
        auto afterRestore = [this] {
            if (! Diag::previousSessionCrashed()) return;
            auto* aw = new AlertWindow ("Diagnostica", String::fromUTF8 ("L'ultima volta il programma non si \xc3\xa8 chiuso correttamente.\nCreare il rapporto per l'assistenza?"),
                                        MessageBoxIconType::QuestionIcon, nullptr);
            aw->addButton (String::fromUTF8 ("S\xc3\xac, crea il rapporto"), 1);
            aw->addButton ("No", 0, KeyPress (KeyPress::escapeKey));
            aw->enterModalState (true, ModalCallbackFunction::create ([this] (int r) {
                if (r != 1) return;
                auto z = Diag::createReport (reportFiles(), "Rapporto dopo una chiusura non corretta");
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rapporto", z.existsAsFile() ? "Rapporto creato sul desktop:\n" + z.getFileName() + "\n\nMandalo in chat." : String ("Rapporto non creato."));
                if (z.existsAsFile()) z.revealToUser();
            }), true);
        };
        cleanWorkFolder (backup);
        if (! backup.existsAsFile()) { afterRestore(); return; }
        auto* aw = new AlertWindow ("Ripristino", String::fromUTF8 ("C'\xc3\xa8 del lavoro non salvato della sessione precedente.\nRipristinarlo?"),
                                    MessageBoxIconType::QuestionIcon, this);
        aw->addButton (String::fromUTF8 ("S\xc3\xac, ripristina"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("No, scarta", 0, KeyPress (KeyPress::escapeKey));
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
        // ultime prove di tenuta
        auto tests = StressTest::folder().findChildFiles (File::findFiles, false, "Prova *");
        tests.sort();
        for (int i = jmax (0, tests.size() - 6); i < tests.size(); ++i) extra.add (tests[i]);
        return extra;
    }

    void createReport()
    {
        auto extra = reportFiles();
        if (project) { engine.backupProject(); extra.add (AudioEngine::backupFile()); }
        String info;
        info << "PalcoDaw Lite " << DAW_VERSION_TEXT << "\n" << "Scheda: " << engine.deviceDescription() << "\n"
             << "CPU audio: " << String (engine.getCpuLoad() * 100.0, 1) << "%   picchi: " << engine.getXRuns() << "\n";
        if (project) info << "Progetto: " << project->name << "  (" << Project::modeName (project->mode) << ")  " << project->folder.getFullPathName() << "\n";
        auto z = Diag::createReport (extra, info);
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Rapporto per l'assistenza",
            z.existsAsFile() ? "Rapporto creato sul desktop:\n" + z.getFileName() + "\n\nMandalo in chat: contiene registri, impostazioni e progetto, senza audio." : String ("Rapporto non creato."));
        if (z.existsAsFile()) z.revealToUser();
    }

    void resized() override
    {
        start.setBounds (getLocalBounds());
        if (view) view->setBounds (getLocalBounds());
    }

    void closeProject()
    {
        if (view == nullptr) return;
        engine.stop();
        remote.setView (nullptr);
        view.reset();
        const bool dropWork = project != nullptr && project->untitled && isWorkFolder (project->folder);
        const File work = project != nullptr ? project->folder : File();
        engine.setProject (nullptr);
        project.reset();
        // chiusura voluta: il backup non serve piu; un progetto mai salvato si cancella
        AudioEngine::backupFile().deleteFile();
        if (dropWork) work.deleteRecursively();
        Diag::log ("Progetto chiuso");
        start.setVisible (true);
        start.setRecent (recent.getAllFilenames());
        if (auto* w = dynamic_cast<DocumentWindow*> (getTopLevelComponent()))
            w->setName (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT);
    }

    void openFile (const File& f)
    {
        Project p;
        if (Project::load (f, p)) openProject (p);
        else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "PalcoDaw Lite", "Impossibile aprire il progetto.");
    }

private:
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
        if (! project->untitled) recent.addFile (project->projectFile());
        engine.settings().setValue ("recenti", recent.toString());
        engine.settings().saveIfNeeded();
        createView();
        if (view) view->checkPluginsAfterOpen();
    }

    void createView()
    {
        remote.setView (nullptr);
        view.reset();
        view = std::make_unique<ProjectView> (engine, *project);
        remote.setView (view.get());
        view->setRemoteStatus (remote.isOn(), remote.numClients());
        view->onRemote = [this] { remote.showPanel (this); };
        view->onHome = [this] { MessageManager::callAsync ([this] { requestClose ([this] { closeProject(); }); }); };
        view->onReport = [this] { createReport(); };
        view->onAudioSettings = [this] { showAudioSettings(); };
        view->onRebuild = [this] { MessageManager::callAsync ([this] { if (project) { engine.rebuild(); createView(); } }); };
        view->onOpenFile = [this] (File f) { MessageManager::callAsync ([this, f] { openFile (f); }); };
        start.setVisible (false);
        addAndMakeVisible (*view);
        resized();
        if (auto* w = dynamic_cast<DocumentWindow*> (getTopLevelComponent()))
            w->setName (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT + "  -  "
                        + (project->untitled ? String ("nuovo progetto, non ancora salvato") : project->projectFile().getFullPathName()));
        view->grabKeyboardFocus();
    }

    void showAudioSettings()
    {
        auto* sel = new AudioDeviceSelectorComponent (engine.deviceManager, 0, 256, 0, 256, false, false, false, false);
        sel->setSize (600, 520);
        DialogWindow::LaunchOptions o;
        o.content.setOwned (sel);
        o.dialogTitle = "Impostazioni audio";
        o.dialogBackgroundColour = col::panel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = true;
        o.componentToCentreAround = this;
        auto* dw = o.create();
        dw->enterModalState (true, ModalCallbackFunction::create ([this] (int) {
            engine.saveDeviceState();
            Diag::log ("Scheda audio: " + engine.deviceDescription());
            if (view) view->deviceChanged();
        }), true);
    }

    AudioEngine engine;
    std::unique_ptr<QuietScan> scanner;
    uint32 lastScan = 0;
    RecentlyOpenedFilesList recent;
    StartScreen start;
    std::unique_ptr<Project> project;
    std::unique_ptr<ProjectView> view;
    RemoteManager remote { engine };       // ultimo: si spegne per primo
};

class PalcoDawApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "PalcoDaw Lite"; }
    const String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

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
        LookAndFeel::setDefaultLookAndFeel (&lnf);
        Diag::init (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT, dawDocumentsFolder());
        window = std::make_unique<MainWindow>();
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
        MainWindow() : DocumentWindow (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT, col::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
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
