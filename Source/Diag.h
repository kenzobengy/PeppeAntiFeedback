#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <cstdio>

// Diagnostica: registro sempre acceso (ultime 5 sessioni), modalita debug, rapporto per l'assistenza.
// Si usa solo dal thread dei messaggi o da thread normali, mai dal thread audio.
namespace Diag
{
    struct State
    {
        juce::File folder, current, flag;
        std::unique_ptr<juce::FileOutputStream> out;
        juce::CriticalSection lock;
        bool debug = false;
        bool previousCrashed = false;
        juce::String appName;
    };

    inline State& state() { static State s; return s; }

    // ultimo plugin che il thread audio stava facendo lavorare (per capire chi causa un crash)
    inline std::atomic<const char*>& audioSpot() { static std::atomic<const char*> p { nullptr }; return p; }
    inline char* spotName (int i) { static char names[256][96] {}; return names[i & 255]; }

    // se il programma si chiude male scrive nel registro dove e successo
    inline void crashHandler (void*)
    {
        auto& s = state();
        juce::String t = "\n*** CHIUSURA IMPROVVISA ***\n";
        if (auto* spot = audioSpot().load()) t << "Plugin al lavoro in quel momento: " << spot << "\n";
        t << juce::SystemStats::getStackBacktrace() << "\n";
        if (auto* f = fopen (s.current.getFullPathName().toRawUTF8(), "a"))
        {
            fputs (t.toRawUTF8(), f);
            fclose (f);
        }
    }

    inline juce::File folder() { return state().folder; }
    inline bool previousSessionCrashed() { return state().previousCrashed; }
    inline bool isDebug() { return state().debug; }

    inline void write (const juce::String& level, const juce::String& text)
    {
        auto& s = state();
        const juce::ScopedLock sl (s.lock);
        if (s.out == nullptr) return;
        s.out->writeText (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + "."
                          + juce::String (juce::Time::getCurrentTime().getMilliseconds()).paddedLeft ('0', 3)
                          + "  " + level + "  " + text + "\n", false, false, nullptr);
        s.out->flush();
    }

    inline void log (const juce::String& text)   { write ("INFO ", text); }
    inline void error (const juce::String& text) { write ("ERRORE", text); }
    inline void debug (const juce::String& text) { if (state().debug) write ("DEBUG", text); }

    inline void setDebug (bool on)
    {
        state().debug = on;
        write ("INFO ", on ? "Modalita debug ACCESA" : "Modalita debug spenta");
    }

    // da chiamare all'avvio: apre il registro della sessione e controlla se la precedente si e chiusa male
    inline void init (const juce::String& appName, const juce::File& baseFolder)
    {
        auto& s = state();
        s.appName = appName;
        s.folder = baseFolder.getChildFile ("Diagnostica");
        s.folder.createDirectory();
        s.flag = s.folder.getChildFile ("sessione_in_corso.flag");
        s.previousCrashed = s.flag.existsAsFile();
        s.flag.replaceWithText (juce::Time::getCurrentTime().toString (true, true));

        // tiene solo le ultime 5 sessioni
        auto logs = s.folder.findChildFiles (juce::File::findFiles, false, "sessione_*.txt");
        logs.sort();
        while (logs.size() >= 5) { logs.getReference (0).deleteFile(); logs.remove (0); }

        s.current = s.folder.getChildFile ("sessione_" + juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".txt");
        s.out = std::make_unique<juce::FileOutputStream> (s.current);
        if (! s.out->openedOk()) { s.out.reset(); return; }
        log (appName + "  avvio");
        log ("Sistema: " + juce::SystemStats::getOperatingSystemName() + "  CPU: " + juce::SystemStats::getCpuModel()
             + "  core: " + juce::String (juce::SystemStats::getNumCpus())
             + "  memoria: " + juce::String (juce::SystemStats::getMemorySizeInMegabytes()) + " MB");
        if (s.previousCrashed) error ("La sessione precedente non si e chiusa correttamente");
        juce::SystemStats::setApplicationCrashHandler (crashHandler);
    }

    // da chiamare alla chiusura normale
    inline void shutdown()
    {
        auto& s = state();
        log (s.appName + "  chiusura normale");
        {
            const juce::ScopedLock sl (s.lock);
            s.out.reset();
        }
        s.flag.deleteFile();
    }

    // ZIP con i registri e i file indicati, da mandare all'assistenza
    inline juce::File createReport (const juce::Array<juce::File>& extra, const juce::String& info)
    {
        auto& s = state();
        log ("Creazione del rapporto per l'assistenza");
        juce::ZipFile::Builder b;
        for (auto& f : s.folder.findChildFiles (juce::File::findFiles, false, "sessione_*.txt"))
            b.addFile (f, 6, "registri/" + f.getFileName());
        for (auto& f : extra)
            if (f.existsAsFile()) b.addFile (f, 6, "file/" + f.getFileName());
        auto infoFile = s.folder.getChildFile ("informazioni.txt");
        infoFile.replaceWithText (info);
        b.addFile (infoFile, 6, "informazioni.txt");
        auto zip = juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                       .getChildFile ("Rapporto " + s.appName + " " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M") + ".zip");
        zip.deleteFile();
        juce::FileOutputStream os (zip);
        if (! os.openedOk() || ! b.writeToStream (os, nullptr)) return {};
        return zip;
    }
}
