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
        start.onOpen = [this] (File f) {
            Project p;
            if (Project::load (f, p)) openProject (p);
            else AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Peppe Daw", "Impossibile aprire il progetto.");
        };
        start.onAudioSettings = [this] { showAudioSettings(); };
        addAndMakeVisible (start);
        start.setRecent (recent.getAllFilenames());
        setSize (1200, 760);
    }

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
    }

private:
    void openProject (const Project& p)
    {
        closeProject();
        project = std::make_unique<Project> (p);
        engine.setProject (project.get());
        recent.addFile (project->projectFile());
        engine.settings().setValue ("recenti", recent.toString());
        engine.settings().saveIfNeeded();
        view = std::make_unique<ProjectView> (engine, *project);
        view->onHome = [this] { MessageManager::callAsync ([this] { closeProject(); }); };
        view->onAudioSettings = [this] { showAudioSettings(); };
        start.setVisible (false);
        addAndMakeVisible (*view);
        resized();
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

class PeppeDawApp : public JUCEApplication
{
public:
    const String getApplicationName() override { return "Peppe Daw"; }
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
        MainWindow() : DocumentWindow (String ("Peppe Daw ") + DAW_VERSION_TEXT, col::bg, DocumentWindow::allButtons)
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

START_JUCE_APPLICATION (PeppeDawApp)
