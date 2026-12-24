#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Edition.h"
#include "Lang.h"
#include "ProjectPack.h"
#include <functional>

// Avviso di versione nuova. Controlla le pubblicazioni su GitHub; scarica e apre l'installazione solo se lo chiedi.
// Non interrompe mai: se si sta suonando o registrando tace, senza internet non dice niente.
class Updater : private juce::Thread
{
public:
    Updater() : Thread ("aggiornamenti") {}
    ~Updater() override { stopThread (12000); }

    struct Found { int version = 0; juce::String url, file; };
    std::function<bool()> quietNow;                          // vero = adesso non disturbare
    std::function<juce::PropertiesFile&()> settings;

    static bool available()
    {
       #if JUCE_LINUX
        return false;                                        // qui il programma non sa aprire pagine https
       #else
        return true;
       #endif
    }

    void check (bool asked)
    {
        if (! available() || isThreadRunning()) return;
        byHand = asked;
        startThread (Priority::background);
    }

    // dall'elenco delle pubblicazioni: la piu alta con l'installazione per questo sistema
    static Found newest (const juce::var& list, const juce::String& prefix, const juce::String& suffix)
    {
        Found best;
        if (auto* a = list.getArray())
            for (auto& r : *a)
            {
                const auto tag = r["tag_name"].toString();
                if (! tag.startsWith (prefix) || (bool) r["draft"] || (bool) r["prerelease"]) continue;
                const auto num = tag.substring (prefix.length());
                if (num.isEmpty() || ! num.containsOnly ("0123456789") || num.getIntValue() <= best.version) continue;
                if (auto* files = r["assets"].getArray())
                    for (auto& f : *files)
                    {
                        const auto u = f["browser_download_url"].toString();
                        if (f["name"].toString().endsWith (suffix) && u.startsWith ("https://github.com/kenzobengy/PeppeAntiFeedback/releases/download/"))
                            best = { num.getIntValue(), u, f["name"].toString() };
                    }
            }
        return best;
    }

private:
    void run() override
    {
        juce::var list;
        if (auto in = juce::URL ("https://api.github.com/repos/kenzobengy/PeppeAntiFeedback/releases?per_page=60")
                          .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                              .withConnectionTimeoutMs (8000).withExtraHeaders ("User-Agent: PalcoDaw\r\nAccept: application/vnd.github+json")))
            list = juce::JSON::parse (in->readEntireStreamAsString());
        if (threadShouldExit()) return;
       #if PALCO_STUDIO_FREE
        const juce::String prefix ("StudioFree-V");
       #else
        const juce::String prefix ("PalcoDawLite-V");
       #endif
       #if JUCE_MAC
        const juce::String suffix ("_Mac.pkg");
       #else
        const juce::String suffix ("_Windows_x64_Setup.exe");
       #endif
        const auto f = newest (list, prefix, suffix);
        const bool online = list.isArray();
        juce::MessageManager::callAsync ([ref = juce::WeakReference<Updater> (this), f, online] { if (ref != nullptr) ref->tell (f, online); });
    }

    void tell (Found f, bool online)
    {
        using namespace juce;
        const int mine = String (DAW_VERSION_TEXT).retainCharacters ("0123456789").getIntValue();
        if (f.version <= mine)
        {
            if (byHand)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Aggiornamenti"),
                    online ? TR ("Hai gi\xc3\xa0 l'ultima versione: ") + DAW_VERSION_TEXT : TR ("Non riesco a controllare: serve internet. Riprova tra poco."));
            return;
        }
        if (! byHand && ((quietNow && quietNow()) || (settings && settings().getIntValue ("aggiornamento_saltato") == f.version))) return;
        auto* aw = new AlertWindow (TR ("C'\xc3\xa8 una versione nuova"),
                                    TR ("Hai la ") + DAW_VERSION_TEXT + TR (", \xc3\xa8 uscita la V") + String (f.version)
                                    + TR (".\n\nLa scarico e apro l'installazione, poi confermi tu. I progetti e le impostazioni restano al loro posto."), MessageBoxIconType::InfoIcon);
        aw->addButton (TR ("Scarica"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Pi\xc3\xb9 tardi"), 0, KeyPress (KeyPress::escapeKey));
        aw->addButton (TR ("Salta questa versione"), 2);
        aw->enterModalState (true, ModalCallbackFunction::create ([ref = WeakReference<Updater> (this), f] (int r) {
            if (ref == nullptr) return;
            if (r == 2 && ref->settings) { ref->settings().setValue ("aggiornamento_saltato", f.version); ref->settings().saveIfNeeded(); }
            if (r == 1) download (f);
        }), true);
    }

    static void download (Found f)
    {
        using namespace juce;
        const auto dest = File::getSpecialLocation (File::userHomeDirectory).getChildFile ("Downloads").getChildFile (File::createLegalFileName (f.file));
        auto ok = std::make_shared<bool> (false);
        auto* job = new PackJob (TR ("Scarico la V") + String (f.version) + "...",
            [f, dest, ok] (ProjectPack::Progress progress) {
                dest.getParentDirectory().createDirectory();
                TemporaryFile tmp (dest);
                auto in = URL (f.url).createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress).withConnectionTimeoutMs (15000).withNumRedirectsToFollow (8));
                if (in == nullptr) return;
                const auto total = in->getTotalLength();
                int64 done = 0;
                {
                    FileOutputStream os (tmp.getFile());
                    if (! os.openedOk()) return;
                    HeapBlock<char> buf (65536);
                    for (;;)
                    {
                        const int n = in->read (buf, 65536);
                        if (n <= 0) break;
                        if (! os.write (buf, (size_t) n)) return;
                        done += n;
                        if (! progress (total > 0 ? (double) done / (double) total : 0.0)) return;
                    }
                }
                // un file tagliato a meta non va aperto
                if (done < 1000000 || (total > 0 && done != total)) return;
                *ok = tmp.overwriteTargetFileWithTemporary();
            },
            [f, dest, ok] (bool cancelled) {
                if (cancelled) return;
                if (! *ok)
                {
                    AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, TR ("Aggiornamenti"), TR ("Non sono riuscito a scaricarla. Riprova pi\xc3\xb9 tardi."));
                    return;
                }
                auto* aw = new AlertWindow (TR ("Pronta da installare"),
                    TR ("Il file \xc3\xa8 nella cartella Download:\n") + dest.getFileName()
                    + TR ("\n\nSalva il lavoro e chiudi il programma prima di confermare l'installazione."), MessageBoxIconType::InfoIcon);
                aw->addButton (TR ("Apri l'installazione"), 1, KeyPress (KeyPress::returnKey));
                aw->addButton (TR ("Pi\xc3\xb9 tardi"), 0, KeyPress (KeyPress::escapeKey));
                aw->enterModalState (true, ModalCallbackFunction::create ([dest] (int r) { if (r == 1) dest.startAsProcess(); }), true);
            });
        job->launchThread();
    }

    std::atomic<bool> byHand { false };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Updater)
};
