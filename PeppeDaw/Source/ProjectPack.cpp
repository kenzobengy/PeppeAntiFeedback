#include "ProjectPack.h"
#include "ProjectFiles.h"
#include "Edition.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <set>

using namespace juce;

namespace
{
    constexpr int blockN = 65536;

    // impronta dei campioni (interi a 32 bit, canali alternati): se combacia il suono e identico
    struct Fingerprint
    {
        uint64 a = 0xcbf29ce484222325ull, b = 0x9e3779b97f4a7c15ull;
        void add (const int* const* ch, int chans, int n)
        {
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < chans; ++c)
                {
                    const auto v = (uint64) (uint32) ch[c][i];
                    a = (a ^ v) * 0x100000001b3ull;
                    b = (b + v) * 0xff51afd7ed558ccdull; b ^= b >> 33;
                }
        }
        void add (const uint8* d, int n)
        {
            for (int i = 0; i < n; ++i) { a = (a ^ d[i]) * 0x100000001b3ull; b = (b + d[i]) * 0xff51afd7ed558ccdull; b ^= b >> 33; }
        }
        String text() const { return String::toHexString ((int64) a) + String::toHexString ((int64) b); }
    };

    // solo percorsi dentro la cartella del progetto: uno ZIP ricevuto non puo scrivere altrove
    bool safePath (const String& rel)
    {
        if (rel.isEmpty() || File::isAbsolutePath (rel) || rel.containsChar (':') || rel.containsChar ('\\')) return false;
        for (auto& p : StringArray::fromTokens (rel, "/", "")) if (p == ".." || p == "." || p.isEmpty()) return false;
        return true;
    }

    String jsonText (DynamicObject* o) { return JSON::toString (var (o)); }

    std::set<String> usedFiles (const Project& p)
    {
        std::set<String> s;
        for (auto& t : p.tracks) for (auto& c : t.clips) for (auto* r : { &c.file, &c.fxFile, &c.cleanFile }) if (r->isNotEmpty()) s.insert (*r);
        return s;
    }

    bool copyBytes (InputStream& in, OutputStream& out, int64 n, Fingerprint* fp, const std::function<bool (int64)>& step)
    {
        HeapBlock<uint8> buf (1 << 20);
        while (n > 0)
        {
            const int got = in.read (buf, (int) jmin (n, (int64) (1 << 20)));
            if (got <= 0) return false;
            if (! out.write (buf, (size_t) got)) return false;
            if (fp != nullptr) fp->add (buf.get(), got);
            n -= got;
            if (! step (got)) return false;
        }
        return true;
    }

    struct TempFolder
    {
        File f;
        ~TempFolder() { if (f != File()) f.deleteRecursively(); }
    };
}

int64 ProjectPack::audioBytes (const Project& p)
{
    int64 t = 0;
    for (auto& rel : usedFiles (p)) t += p.folder.getChildFile (rel).getSize();
    return t;
}

//==============================================================================
bool ProjectPack::create (const Project& p, const File& destFolder, int64 maxBytes, Array<File>& zips, Progress progress, String& error)
{
    const String cancelled = TR ("Operazione annullata.");
    const auto files = usedFiles (p);
    int64 total = 0;
    for (auto& rel : files)
    {
        const auto f = p.folder.getChildFile (rel);
        if (! f.existsAsFile()) { error = TR ("Manca una registrazione: ") + rel; return false; }
        if (! safePath (rel.replaceCharacter ('\\', '/'))) { error = TR ("Manca una registrazione: ") + rel; return false; }
        total += f.getSize();
    }
    const auto free = destFolder.getBytesFreeOnVolume();
    if (free > 0 && free < total + maxBytes)
    {
        error = TR ("Nella cartella scelta non c'\xc3\xa8 abbastanza spazio libero. Servono almeno ") + File::descriptionOfSizeInBytes (total + maxBytes) + ".";
        return false;
    }

    const auto name = File::createLegalFileName (p.name).trim();
    TempFolder tmp { ProjectFiles::uniqueFolder (destFolder, name + " (in preparazione)") };
    if (! tmp.f.createDirectory()) { error = TR ("Impossibile creare la cartella ") + tmp.f.getFullPathName(); return false; }
    const auto pieces = tmp.f.getChildFile (piecesFolder);
    pieces.createDirectory();

    // 1. registrazioni in FLAC, a pezzi: ognuno sta comodo in una parte
    const int64 pieceRaw = jmax ((int64) (1 << 20), (int64) ((double) maxBytes * 0.45));
    int64 doneBytes = 0;
    auto step = [&] (int64 add) { doneBytes += add; return progress (total > 0 ? 0.85 * (double) doneBytes / (double) total : 0.0); };
    Array<var> list;
    int index = 0;
    for (auto& rel : files)
    {
        const auto src = p.folder.getChildFile (rel);
        const auto base = String (++index).paddedLeft ('0', 3) + " " + File::createLegalFileName (src.getFileNameWithoutExtension());
        auto* o = new DynamicObject();
        var item (o);
        o->setProperty ("file", rel.replaceCharacter ('\\', '/'));
        Array<var> names;
        Fingerprint fp;

        WavAudioFormat wav;
        std::unique_ptr<AudioFormatReader> rd;
        if (src.hasFileExtension ("wav")) if (auto in = src.createInputStream()) rd.reset (wav.createReaderFor (in.release(), true));
        const bool flac = rd != nullptr && ! rd->usesFloatingPointData && (rd->bitsPerSample == 16 || rd->bitsPerSample == 24)
                          && rd->numChannels >= 1 && rd->numChannels <= 2 && rd->lengthInSamples > 0 && rd->sampleRate <= 192000.0;
        if (flac)
        {
            const int ch = (int) rd->numChannels, bits = (int) rd->bitsPerSample, frame = ch * bits / 8;
            const int64 perPiece = jmax ((int64) blockN, pieceRaw / frame / blockN * blockN);
            HeapBlock<int> data ((size_t) blockN * 2);
            int* chans[2] = { data.get(), data.get() + blockN };
            int64 pos = 0;
            for (int k = 1; pos < rd->lengthInSamples; ++k)
            {
                const auto f = pieces.getChildFile (base + " p" + String (k) + ".flac");
                names.add (f.getFileName());
                auto os = f.createOutputStream();
                if (os == nullptr) { error = TR ("Impossibile scrivere ") + f.getFileName(); return false; }
                FlacAudioFormat fmt;
                std::unique_ptr<AudioFormatWriter> w (fmt.createWriterFor (os.get(), rd->sampleRate, (unsigned) ch, bits, {}, 5));
                if (w == nullptr) { error = TR ("Impossibile scrivere ") + f.getFileName(); return false; }
                os.release();
                for (const int64 end = jmin (rd->lengthInSamples, pos + perPiece); pos < end;)
                {
                    const int n = (int) jmin ((int64) blockN, end - pos);
                    if (! rd->read (chans, ch, pos, n, false)) { error = TR ("Impossibile leggere ") + src.getFileName(); return false; }
                    fp.add (chans, ch, n);
                    if (! w->write (const_cast<const int**> (chans), n)) { error = TR ("Impossibile scrivere ") + f.getFileName(); return false; }
                    pos += n;
                    if (! step ((int64) n * frame)) { error = cancelled; return false; }
                }
            }
            o->setProperty ("tipo", "flac");
            o->setProperty ("campioni", rd->lengthInSamples);
            o->setProperty ("frequenza", rd->sampleRate);
            o->setProperty ("canali", ch);
            o->setProperty ("bit", bits);
        }
        else
        {
            // MIDI, 32 bit in virgola mobile e altro: copiati cosi come sono
            auto in = src.createInputStream();
            if (in == nullptr) { error = TR ("Impossibile leggere ") + src.getFileName(); return false; }
            int64 left = src.getSize();
            for (int k = 1; left > 0 || k == 1; ++k)
            {
                const auto f = pieces.getChildFile (base + " p" + String (k) + ".dat");
                names.add (f.getFileName());
                FileOutputStream os (f);
                const int64 n = jmin (left, pieceRaw);
                bool stop = false;
                if (! os.openedOk() || ! copyBytes (*in, os, n, &fp, [&] (int64 a) { stop = ! step (a); return ! stop; }))
                { error = stop ? cancelled : TR ("Impossibile copiare ") + src.getFileName(); return false; }
                left -= n;
            }
            o->setProperty ("tipo", "copia");
        }
        o->setProperty ("pezzi", names);
        o->setProperty ("impronta", fp.text());
        list.add (item);
    }

    // 2. progetto ed elenco
    Project copy = p;
    copy.name = name;
    copy.folder = tmp.f;
    copy.untitled = false;
    if (! copy.save()) { error = TR ("Impossibile salvare il progetto nella nuova cartella."); return false; }
    tmp.f.getChildFile (TR ("Plugin usati.txt")).replaceWithText (ProjectFiles::pluginList (copy));
    {
        auto* o = new DynamicObject();
        o->setProperty ("formato", 1);
        o->setProperty ("registrazioni", list);
        tmp.f.getChildFile (manifestName).replaceWithText (jsonText (o));
    }

    // 3. in quali parti: prima i pezzi grandi, ognuno nella prima parte dove entra
    struct Part { int64 size = 0; Array<File> files; };
    std::vector<Part> parts (1);
    const int64 room = maxBytes - jmin (maxBytes / 20, (int64) 1 << 20);
    for (auto& f : tmp.f.findChildFiles (File::findFiles, false)) { parts[0].files.add (f); parts[0].size += f.getSize(); }
    auto all = pieces.findChildFiles (File::findFiles, false);
    std::sort (all.begin(), all.end(), [] (const File& x, const File& y)
               { const auto a = x.getSize(), b = y.getSize(); return a != b ? a > b : x.getFileName() < y.getFileName(); });
    for (auto& f : all)
    {
        size_t k = 0;
        while (k < parts.size() && parts[k].size + f.getSize() + 1024 > room) ++k;
        if (k == parts.size()) parts.emplace_back();
        parts[k].files.add (f);
        parts[k].size += f.getSize() + 1024;
    }

    // 4. i file ZIP (gli audio sono gia compressi: dentro si copiano soltanto)
    const auto id = Uuid().toDashedString();
    const int n = (int) parts.size();
    auto zipName = [&] (int k) { return n == 1 ? name + TR (" - compresso") : name + TR (" - parte ") + String (k) + TR (" di ") + String (n); };
    String suffix;
    for (int tryN = 2;; ++tryN)
    {
        bool used = false;
        for (int k = 1; k <= n; ++k) used = used || destFolder.getChildFile (zipName (k) + suffix + ".zip").exists();
        if (! used) break;
        suffix = " (" + String (tryN) + ")";
    }
    auto fail = [&] (const String& e) { for (auto& z : zips) z.deleteFile(); zips.clear(); error = e; return false; };
    for (int k = 1; k <= n; ++k)
    {
        if (! progress (0.85 + 0.15 * (k - 1) / n)) return fail (cancelled);
        const auto partFile = tmp.f.getChildFile (partName);
        {
            auto* o = new DynamicObject();
            o->setProperty ("id", id);
            o->setProperty ("parte", k);
            o->setProperty ("di", n);
            o->setProperty ("progetto", name);
            partFile.replaceWithText (jsonText (o));
        }
        const auto readme = tmp.f.getChildFile (TR ("LEGGIMI.txt"));
        readme.replaceWithText (TR ("Progetto fatto con ") + String (APP_NAME ".\r\n\r\n")
            + TR ("Per aprirlo: metti tutte le parti nella stessa cartella, poi in PalcoDaw premi Apri e scegli uno qualsiasi dei file ZIP, senza estrarlo.\r\n"));
        ZipFile::Builder b;
        b.addFile (partFile, 9, name + "/" + partName);
        b.addFile (readme, 9, name + "/" + readme.getFileName());
        for (auto& f : parts[(size_t) k - 1].files)
        {
            const auto rel = f.getRelativePathFrom (tmp.f).replaceCharacter ('\\', '/');
            b.addFile (f, f.hasFileExtension ("flac") ? 0 : 6, name + "/" + rel);
        }
        const auto z = destFolder.getChildFile (zipName (k) + suffix + ".zip");
        zips.add (z);
        bool okZip = false;
        {
            FileOutputStream os (z);
            okZip = os.openedOk() && b.writeToStream (os, nullptr);
            os.flush();
            okZip = okZip && os.getStatus().wasOk();
        }
        if (! okZip) return fail (TR ("Errore nella scrittura dello ZIP"));
        for (auto& f : parts[(size_t) k - 1].files) if (f.isAChildOf (pieces)) f.deleteFile();   // libera spazio
    }
    progress (1.0);
    return true;
}

//==============================================================================
bool ProjectPack::expandFolder (const File& folder, Progress progress, String& error)
{
    const auto manifest = JSON::parse (folder.getChildFile (manifestName));
    auto* list = manifest.getProperty ("registrazioni", {}).getArray();
    if (list == nullptr) { error = TR ("Il progetto compresso \xc3\xa8 rovinato: scaricalo di nuovo."); return false; }

    // parti estratte ognuna nella sua cartella (come fa Windows): si cercano anche li accanto
    Array<File> where { folder.getChildFile (piecesFolder) };
    {
        const auto up = folder.getParentDirectory().getParentDirectory();
        auto near = up.findChildFiles (File::findDirectories, false);
        for (int i = 0; i < jmin (300, near.size()); ++i)
        {
            const auto d = near[i].getChildFile (folder.getFileName()).getChildFile (piecesFolder);
            if (d.isDirectory()) where.addIfNotAlreadyThere (d);
        }
    }
    auto find = [&] (const String& n) { for (auto& d : where) if (d.getChildFile (n).existsAsFile()) return d.getChildFile (n); return File(); };

    int64 total = 0, doneB = 0;
    for (auto& it : *list)
    {
        const auto rel = it.getProperty ("file", {}).toString();
        auto* names = it.getProperty ("pezzi", {}).getArray();
        if (! safePath (rel) || names == nullptr) { error = TR ("Il progetto compresso \xc3\xa8 rovinato: scaricalo di nuovo."); return false; }
        if (folder.getChildFile (rel).existsAsFile()) continue;
        for (auto& n : *names)
        {
            const auto f = safePath (n.toString()) ? find (n.toString()) : File();
            if (f == File()) { error = TR ("Mancano delle registrazioni: metti tutte le parti del progetto nella stessa cartella, poi riprova."); return false; }
            total += f.getSize();
        }
    }
    auto step = [&] (int64 b) { doneB += b; return progress (total > 0 ? (double) doneB / (double) total : 0.0); };

    const String cancelled = TR ("Operazione annullata."), broken = TR ("Una registrazione \xc3\xa8 arrivata rovinata: scarica di nuovo le parti del progetto. File: ");
    for (auto& it : *list)
    {
        const auto rel = it.getProperty ("file", {}).toString();
        const auto dst = folder.getChildFile (rel);
        if (dst.existsAsFile()) continue;                       // gia fatta (ripresa dopo un annullamento)
        dst.getParentDirectory().createDirectory();
        const auto part = dst.getSiblingFile (dst.getFileName() + ".incompleto");
        part.deleteFile();
        struct Cleanup { File f; ~Cleanup() { f.deleteFile(); } } cleanup { part };
        auto& names = *it.getProperty ("pezzi", {}).getArray();
        Fingerprint fp;
        if (it.getProperty ("tipo", {}).toString() == "flac")
        {
            const int ch = jlimit (1, 2, (int) it["canali"]), bits = (int) it["bit"];
            auto os = part.createOutputStream();
            if (os == nullptr) { error = TR ("Impossibile scrivere ") + dst.getFileName(); return false; }
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (os.get(), (double) it["frequenza"], (unsigned) ch, bits, {}, 0));
            if (w == nullptr) { error = TR ("Impossibile scrivere ") + dst.getFileName(); return false; }
            os.release();
            HeapBlock<int> data ((size_t) blockN * 2);
            int* chans[2] = { data.get(), data.get() + blockN };
            int64 written = 0;
            for (auto& nm : names)
            {
                const auto f = find (nm.toString());
                FlacAudioFormat fmt;
                std::unique_ptr<AudioFormatReader> rd;
                if (auto in = f.createInputStream()) rd.reset (fmt.createReaderFor (in.release(), true));
                if (rd == nullptr || (int) rd->numChannels != ch) { error = broken + dst.getFileName(); return false; }
                const double perSample = (double) f.getSize() / (double) jmax ((int64) 1, rd->lengthInSamples);
                for (int64 pos = 0; pos < rd->lengthInSamples;)
                {
                    const int n = (int) jmin ((int64) blockN, rd->lengthInSamples - pos);
                    if (! rd->read (chans, ch, pos, n, false)) { error = broken + dst.getFileName(); return false; }
                    fp.add (chans, ch, n);
                    if (! w->write (const_cast<const int**> (chans), n)) { error = TR ("Impossibile scrivere ") + dst.getFileName(); return false; }
                    pos += n; written += n;
                    if (! step ((int64) (n * perSample))) { error = cancelled; return false; }
                }
            }
            if (written != (int64) it["campioni"]) { error = broken + dst.getFileName(); return false; }
        }
        else
        {
            FileOutputStream os (part);
            if (! os.openedOk()) { error = TR ("Impossibile scrivere ") + dst.getFileName(); return false; }
            for (auto& nm : names)
            {
                const auto f = find (nm.toString());
                auto in = f.createInputStream();
                bool stop = false;
                if (in == nullptr || ! copyBytes (*in, os, f.getSize(), &fp, [&] (int64 a) { stop = ! step (a); return ! stop; }))
                { error = stop ? cancelled : broken + dst.getFileName(); return false; }
            }
        }
        if (fp.text() != it.getProperty ("impronta", {}).toString()) { error = broken + dst.getFileName(); return false; }
        if (! part.moveFileTo (dst)) { error = TR ("Impossibile scrivere ") + dst.getFileName(); return false; }
    }
    // tutto ricostruito e controllato: i pezzi compressi di questa cartella non servono piu
    folder.getChildFile (piecesFolder).deleteRecursively();
    for (auto* n : { manifestName, partName }) folder.getChildFile (n).deleteFile();
    return true;
}

//==============================================================================
bool ProjectPack::openZip (const File& anyPart, const File& parent, File& pdaw, Progress progress, String& error)
{
    // carta d'identita della parte
    auto info = [] (const File& z) -> var {
        ZipFile zip (z);
        for (int i = 0; i < zip.getNumEntries(); ++i)
            if (zip.getEntry (i)->filename.endsWith (String ("/") + partName))
                if (std::unique_ptr<InputStream> in { zip.createStreamForEntry (i) }) return JSON::parse (in->readEntireStreamAsString());
        return {};
    };
    Array<File> zips;
    String name;
    const auto me = info (anyPart);
    if (me.isObject())
    {
        const auto id = me["id"].toString();
        const int n = jlimit (1, 1000, (int) me["di"]);
        name = me["progetto"].toString();
        std::vector<File> found ((size_t) n);
        found[(size_t) jlimit (1, n, (int) me["parte"]) - 1] = anyPart;
        for (auto& z : anyPart.getParentDirectory().findChildFiles (File::findFiles, false, "*.zip"))
        {
            const auto v = info (z);
            const int k = v.isObject() && v["id"].toString() == id ? (int) v["parte"] : 0;
            if (k >= 1 && k <= n && found[(size_t) k - 1] == File()) found[(size_t) k - 1] = z;
        }
        StringArray missing;
        for (int k = 1; k <= n; ++k) if (found[(size_t) k - 1] == File()) missing.add (String (k));
        if (! missing.isEmpty())
        {
            error = (missing.size() == 1 ? TR ("Manca la parte ") : TR ("Mancano le parti ")) + missing.joinIntoString (", ") + TR (" di ") + String (n)
                    + TR (".\nMetti tutte le parti nella stessa cartella, poi riprova.");
            return false;
        }
        for (auto& f : found) zips.add (f);
    }
    else
    {
        // ZIP normale di un progetto
        ZipFile zip (anyPart);
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto e = zip.getEntry (i)->filename.replaceCharacter ('\\', '/');
            if (e.endsWithIgnoreCase (".pdaw") && ! e.contains ("__MACOSX")) name = e.containsChar ('/') ? e.upToFirstOccurrenceOf ("/", false, false) : anyPart.getFileNameWithoutExtension();
        }
        if (name.isEmpty()) { error = TR ("In questo ZIP non c'\xc3\xa8 un progetto di PalcoDaw."); return false; }
        zips.add (anyPart);
    }
    name = File::createLegalFileName (name).trim();
    if (name.isEmpty()) name = TR ("Progetto");

    int64 total = 0, doneB = 0;
    for (auto& z : zips) { ZipFile zip (z); for (int i = 0; i < zip.getNumEntries(); ++i) total += zip.getEntry (i)->uncompressedSize; }
    parent.createDirectory();
    const auto free = parent.getBytesFreeOnVolume();
    if (free > 0 && free < total * 3) { error = TR ("Non c'\xc3\xa8 abbastanza spazio libero sul disco. Servono almeno ") + File::descriptionOfSizeInBytes (total * 3) + "."; return false; }

    const auto dest = ProjectFiles::uniqueFolder (parent, name);
    if (! dest.createDirectory()) { error = TR ("Impossibile creare la cartella ") + dest.getFullPathName(); return false; }
    TempFolder undo { dest };                                   // se qualcosa va storto non resta niente a meta
    for (auto& z : zips)
    {
        ZipFile zip (z);
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* e = zip.getEntry (i);
            auto rel = e->filename.replaceCharacter ('\\', '/');
            if (rel.endsWithChar ('/') || rel.contains ("__MACOSX") || e->isSymbolicLink) continue;
            if (rel.containsChar ('/')) rel = rel.fromFirstOccurrenceOf ("/", false, false);
            if (! safePath (rel)) { error = TR ("Il progetto compresso \xc3\xa8 rovinato: scaricalo di nuovo."); return false; }
            const auto f = dest.getChildFile (rel);
            f.getParentDirectory().createDirectory();
            f.deleteFile();
            std::unique_ptr<InputStream> in (zip.createStreamForEntry (i));
            FileOutputStream os (f);
            bool stop = false;
            if (in == nullptr || ! os.openedOk()
                || ! copyBytes (*in, os, e->uncompressedSize, nullptr, [&] (int64 a) { doneB += a; stop = ! progress (total > 0 ? 0.3 * (double) doneB / (double) total : 0.0); return ! stop; }))
            {
                error = stop ? TR ("Operazione annullata.") : TR ("Il progetto compresso \xc3\xa8 rovinato: scaricalo di nuovo.");
                return false;
            }
        }
    }
    if (isPacked (dest) && ! expandFolder (dest, [&] (double p) { return progress (0.3 + 0.7 * p); }, error)) return false;
    auto found = dest.findChildFiles (File::findFiles, false, "*.pdaw");
    if (found.isEmpty()) { error = TR ("In questo ZIP non c'\xc3\xa8 un progetto di PalcoDaw."); return false; }
    pdaw = found[0];
    undo.f = File();
    return true;
}
