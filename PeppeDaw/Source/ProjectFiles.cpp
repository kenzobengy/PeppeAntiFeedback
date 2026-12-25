#include "ProjectFiles.h"
#include "Lang.h"
#include <set>

using namespace juce;

File ProjectFiles::uniqueFolder (const File& parent, const String& base)
{
    auto f = parent.getChildFile (base);
    int k = 2;
    while (f.exists()) f = parent.getChildFile (base + " (" + String (k++) + ")");
    return f;
}

String ProjectFiles::pluginList (const Project& p)
{
    String s;
    s << TR ("Plugin usati nel progetto \"") << p.name << "\" (" APP_NAME ")\n\n";
    bool any = false;
    for (auto& t : p.tracks)
        for (int i = 0; i < kSlots; ++i)
        {
            auto& ps = t.plugins[(size_t) i];
            if (ps.id.isEmpty()) continue;
            any = true;
            s << t.name << "  slot " << (i + 1) << ":  " << ps.name << "  (" << PluginHost::formatOf (ps.id) << ")";
            if (ps.alt.id.isNotEmpty())
                s << TR ("   su ") << (ps.alt.platform == "win" ? "Windows" : "Mac") << ": " << ps.alt.name << " (" << PluginHost::formatOf (ps.alt.id) << ")";
            s << "\n";
        }
    if (! any) s << TR ("Nessun plugin.\n");
    s << TR ("\nSul computer dove apri il progetto devono essere installati gli stessi plugin.\n");
    return s;
}

bool ProjectFiles::copyTo (AudioEngine& engine, Project& p, const File& parent, const String& newName, File& outPdaw, String& error)
{
    auto name = File::createLegalFileName (newName.trim());
    if (name.isEmpty()) { error = TR ("Nome non valido"); return false; }
    auto dest = parent.getChildFile (name);
    if (dest.getChildFile (name + ".pdaw").exists()) { error = TR ("Esiste gi\xc3\xa0 un progetto con questo nome in quella cartella."); return false; }
    if (! dest.createDirectory()) { error = TR ("Impossibile creare la cartella ") + dest.getFullPathName(); return false; }

    engine.capturePluginStates();
    Project copy = p;
    copy.name = name;
    copy.folder = dest;
    std::set<String> done;
    for (auto& t : copy.tracks)
        for (auto& c : t.clips)
            for (auto* rel : { &c.file, &c.fxFile, &c.cleanFile })
            {
                if (rel->isEmpty() || done.count (*rel) > 0) continue;
                done.insert (*rel);
                auto src = p.folder.getChildFile (*rel);
                auto dst = dest.getChildFile (*rel);
                dst.getParentDirectory().createDirectory();
                if (src.existsAsFile() && ! src.copyFileTo (dst)) { error = TR ("Impossibile copiare ") + src.getFileName(); return false; }
            }
    if (! copy.save()) { error = TR ("Impossibile salvare il progetto nella nuova cartella."); return false; }
    dest.getChildFile (TR ("Plugin usati.txt")).replaceWithText (pluginList (copy));
    outPdaw = copy.projectFile();
    return true;
}

bool ProjectFiles::zipFolder (const File& folder, const File& zip, String& error)
{
    ZipFile::Builder b;
    for (auto& f : folder.findChildFiles (File::findFiles, true))
        b.addFile (f, 6, folder.getFileName() + "/" + f.getRelativePathFrom (folder).replaceCharacter ('\\', '/'));
    zip.deleteFile();
    FileOutputStream os (zip);
    if (! os.openedOk()) { error = TR ("Impossibile creare ") + zip.getFileName(); return false; }
    if (! b.writeToStream (os, nullptr)) { error = TR ("Errore nella scrittura dello ZIP"); return false; }
    return true;
}
