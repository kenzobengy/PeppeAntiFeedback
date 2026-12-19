#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "AudioEngine.h"
#include "StartScreen.h"
#include "ProjectView.h"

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
        addAndMakeVisible (start);
        start.setRecent (recent.getAllFilenames());
        setSize (1200, 760);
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
        Timer::callAfterDelay (800, [this, open] { if (open.isNotEmpty()) openFile (File (open)); });
        Timer::callAfterDelay (1800, [this, viewS, act] {
            if (view && viewS.isNotEmpty()) view->setViewMode (viewS.getIntValue());
            if (view && act == "eq") view->openEqEditor (0);
            if (view && act == "eq2") { project->tracks[0].eq.style = 1; view->openEqEditor (0); }
            if (! view && act == "new") start.showNewPanelForShots();
            if (view && (act == "out" || act == "matrix")) { project->rehearsalView = act == "out" ? 1 : 2; view->structureChanged(); }
        });
        Timer::callAfterDelay (3200, [this, out, act] {
            Component* c = getTopLevelComponent();
            if (act.startsWith ("eq"))
                for (int i = 0; i < Desktop::getInstance().getNumComponents(); ++i)
                    if (Desktop::getInstance().getComponent (i)->getName().startsWith ("EQ")) c = Desktop::getInstance().getComponent (i);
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

    ~MainComponent() override { closeProject(); }

    void resized() override
    {
        start.setBounds (getLocalBounds());
        if (view) view->setBounds (getLocalBounds());
    }

    void closeProject()
    {
        if (view == nullptr) return;
        engine.stop();
        view.reset();
        engine.saveProject();
        engine.setProject (nullptr);
        project.reset();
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
        recent.addFile (project->projectFile());
        engine.settings().setValue ("recenti", recent.toString());
        engine.settings().saveIfNeeded();
        createView();
        if (view) view->checkPluginsAfterOpen();
    }

    void createView()
    {
        view.reset();
        view = std::make_unique<ProjectView> (engine, *project);
        view->onHome = [this] { MessageManager::callAsync ([this] { closeProject(); }); };
        view->onAudioSettings = [this] { showAudioSettings(); };
        view->onRebuild = [this] { MessageManager::callAsync ([this] { if (project) { engine.rebuild(); createView(); } }); };
        view->onOpenFile = [this] (File f) { MessageManager::callAsync ([this, f] { openFile (f); }); };
        start.setVisible (false);
        addAndMakeVisible (*view);
        resized();
        if (auto* w = dynamic_cast<DocumentWindow*> (getTopLevelComponent()))
            w->setName (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT + "  -  " + project->projectFile().getFullPathName());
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
            if (view) view->deviceChanged();
        }), true);
    }

    AudioEngine engine;
    RecentlyOpenedFilesList recent;
    StartScreen start;
    std::unique_ptr<Project> project;
    std::unique_ptr<ProjectView> view;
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
        window = std::make_unique<MainWindow>();
    }
    void shutdown() override
    {
        window.reset();
        LookAndFeel::setDefaultLookAndFeel (nullptr);
    }
    void systemRequestedQuit() override { quit(); }

    class MainWindow : public DocumentWindow
    {
    public:
        MainWindow() : DocumentWindow (String ("PalcoDaw Lite ") + DAW_VERSION_TEXT, col::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (900, 600, 4000, 3000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

private:
    DawLookAndFeel lnf;
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (PalcoDawApp)
