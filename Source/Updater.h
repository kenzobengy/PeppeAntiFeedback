#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>

// Avviso di versione nuova. Dentro una DAW controlla solo quando lo chiedi; aperto da solo anche all'avvio, in silenzio.
// Scarica e apre l'installazione solo dopo la tua conferma.
class Updater : private juce::Thread
{
public:
    Updater() : Thread ("aggiornamenti") {}
    ~Updater() override { stopThread (7000); }

    static bool available()
    {
       #if JUCE_LINUX
        return false;                                        // qui il programma non sa aprire pagine https
       #else
        return true;
       #endif
    }

    void check (bool asked, bool insideHost)
    {
        if (! available() || isThreadRunning()) return;
        byHand = asked; host = insideHost;
        startThread (Priority::background);
    }

    struct Found { int version = 0; juce::String url, file; };
    static Found newest (const juce::var& list, const juce::String& suffix)
    {
        Found best;
        if (auto* a = list.getArray())
            for (auto& r : *a)
            {
                // le versioni di questo programma si chiamano "V20", "V21"...
                const auto tag = r["tag_name"].toString(), num = tag.substring (1);
                if (! tag.startsWithChar ('V') || num.isEmpty() || ! num.containsOnly ("0123456789") || (bool) r["draft"] || (bool) r["prerelease"]) continue;
                if (num.getIntValue() <= best.version) continue;
                if (auto* files = r["assets"].getArray())
                    for (auto& f : *files)
                    {
                        const auto u = f["browser_download_url"].toString();
                        if (f["name"].toString().endsWith (suffix) && u.startsWith ("https://github.com/kenzobengy/PeppeAntiFeedback/releases/download/V"))
                            best = { num.getIntValue(), u, f["name"].toString() };
                    }
            }
        return best;
    }

private:
    void run() override
    {
        juce::var list;
        if (auto in = juce::URL ("https://api.github.com/repos/kenzobengy/PeppeAntiFeedback/releases?per_page=100")
                          .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                              .withConnectionTimeoutMs (5000).withExtraHeaders ("User-Agent: PeppeAntiFeedback\r\nAccept: application/vnd.github+json")))
            list = juce::JSON::parse (in->readEntireStreamAsString());
        if (threadShouldExit()) return;
       #if JUCE_MAC
        const juce::String suffix ("_Mac.pkg");
       #else
        const juce::String suffix ("_Windows_x64_Setup.exe");
       #endif
        const auto f = newest (list, suffix);
        const bool online = list.isArray();
        juce::MessageManager::callAsync ([ref = juce::WeakReference<Updater> (this), f, online] { if (ref != nullptr) ref->tell (f, online); });
    }

    void tell (Found f, bool online)
    {
        using namespace juce;
        const int mine = String (PAF_VERSION_TEXT).retainCharacters ("0123456789").getIntValue();
        if (f.version <= mine)
        {
            if (byHand)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Aggiornamenti",
                    online ? String::fromUTF8 ("Hai gi\xc3\xa0 l'ultima versione: ") + PAF_VERSION_TEXT : String ("Non riesco a controllare: serve internet. Riprova tra poco."));
            return;
        }
        auto* aw = new AlertWindow (String::fromUTF8 ("C'\xc3\xa8 una versione nuova"),
                                    String ("Hai la ") + PAF_VERSION_TEXT + String::fromUTF8 (", \xc3\xa8 uscita la V") + String (f.version)
                                    + ".\n\nLa scarico e apro l'installazione, poi confermi tu. I profili restano al loro posto.", MessageBoxIconType::InfoIcon);
        aw->addButton ("Scarica", 1, KeyPress (KeyPress::returnKey));
        aw->addButton (String::fromUTF8 ("Pi\xc3\xb9 tardi"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([f, h = host] (int r) { if (r == 1) (new Job (f, h))->launchThread(); }), true);
    }

    struct Job : juce::ThreadWithProgressWindow
    {
        Job (Found f, bool h) : ThreadWithProgressWindow ("Scarico la V" + juce::String (f.version) + "...", true, true, 10000, "Annulla"), found (f), host (h),
            dest (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Downloads").getChildFile (juce::File::createLegalFileName (f.file))) {}
        void run() override
        {
            using namespace juce;
            dest.getParentDirectory().createDirectory();
            TemporaryFile tmp (dest);
            auto in = URL (found.url).createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress).withConnectionTimeoutMs (15000).withNumRedirectsToFollow (8));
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
                    if (! os.write (buf, (size_t) n) || threadShouldExit()) return;
                    done += n;
                    setProgress (total > 0 ? (double) done / (double) total : 0.0);
                }
            }
            if (done < 1000000 || (total > 0 && done != total)) return;           // un file tagliato a meta non va aperto
            ok = tmp.overwriteTargetFileWithTemporary();
        }
        void threadComplete (bool cancelled) override
        {
            using namespace juce;
            if (! cancelled && ! ok)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Aggiornamenti", String::fromUTF8 ("Non sono riuscito a scaricarla. Riprova pi\xc3\xb9 tardi."));
            if (! cancelled && ok)
            {
                auto* aw = new AlertWindow ("Pronta da installare", String::fromUTF8 ("Il file \xc3\xa8 nella cartella Download:\n") + dest.getFileName()
                    + (host ? "\n\nSalva il lavoro e chiudi il programma che sta usando il plugin (Ableton, PalcoDaw...) prima di confermare l'installazione."
                            : "\n\nChiudi il programma prima di confermare l'installazione."), MessageBoxIconType::InfoIcon);
                aw->addButton ("Apri l'installazione", 1, KeyPress (KeyPress::returnKey));
                aw->addButton (String::fromUTF8 ("Pi\xc3\xb9 tardi"), 0, KeyPress (KeyPress::escapeKey));
                aw->enterModalState (true, ModalCallbackFunction::create ([d = dest] (int r) { if (r == 1) d.startAsProcess(); }), true);
            }
            delete this;
        }
        Found found;
        bool host, ok = false;
        juce::File dest;
    };

    bool byHand = false, host = false;
    JUCE_DECLARE_WEAK_REFERENCEABLE (Updater)
};
