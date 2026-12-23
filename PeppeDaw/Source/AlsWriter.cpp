#include "AlsWriter.h"
#include "Lang.h"
#include "Edition.h"
#include "BinaryData.h"
#include <cmath>
#include <map>

using namespace juce;

namespace
{
    XmlElement* at (XmlElement& e, const String& path)
    {
        auto* x = &e;
        for (auto& p : StringArray::fromTokens (path, "/", ""))
            if (x != nullptr) x = x->getChildByName (p);
        jassert (x != nullptr);
        return x;
    }

    // numeri come li scrive Ableton: interi senza virgola, gli altri con tutte le cifre
    String num (double v)
    {
        if (v == std::floor (v) && std::abs (v) < 1e15) return String ((int64) v);
        return String (v, 12).trimCharactersAtEnd ("0");
    }

    struct Setter
    {
        bool ok = true;
        void set (XmlElement& e, const String& path, const String& value)
        {
            if (auto* x = at (e, path)) x->setAttribute ("Value", value); else ok = false;
        }
    };

    // ogni comando della traccia ha un numero suo in tutto il progetto
    void renumber (XmlElement& e, int& next)
    {
        const auto tag = e.getTagName();
        if (e.hasAttribute ("Id") && (tag.endsWith ("Target") || tag == "Pointee" || tag.startsWith ("ControllerTargets")))
            e.setAttribute ("Id", next++);
        for (auto* c : e.getChildIterator()) renumber (*c, next);
    }
}

bool AlsWriter::isSafe (const XmlElement& e)
{
    if (e.hasTagName ("IsArmed") && e.getStringAttribute ("Value") != "false") return false;
    if (e.hasTagName ("AudioTrack"))
    {
        auto* dc = e.getChildByName ("DeviceChain");
        auto* in = dc != nullptr ? dc->getChildByName ("AudioInputRouting") : nullptr;
        auto* t = in != nullptr ? in->getChildByName ("Target") : nullptr;
        if (t == nullptr || t->getStringAttribute ("Value") != "AudioIn/None") return false;
    }
    for (auto* c : e.getChildIterator()) if (! isSafe (*c)) return false;
    return true;
}

bool AlsWriter::write (const File& als, const std::vector<TrackInfo>& tracks, double rate, double bpm, int sigNum, int sigDen, String& error, bool live10)
{
    error = TR ("Impossibile scrivere il progetto Ableton.");
    auto doc = parseXML (live10 ? String::fromUTF8 (BinaryData::ableton10_xml, BinaryData::ableton10_xmlSize)
                                : String::fromUTF8 (BinaryData::ableton12_xml, BinaryData::ableton12_xmlSize));
    auto* set = doc != nullptr ? doc->getChildByName ("LiveSet") : nullptr;
    auto* list = set != nullptr ? set->getChildByName ("Tracks") : nullptr;
    if (list == nullptr) return false;
    const auto audioModel = std::make_unique<XmlElement> (*list->getChildByName ("AudioTrack"));
    const auto midiModel = live10 ? nullptr : std::make_unique<XmlElement> (*list->getChildByName ("MidiTrack"));
    list->deleteAllChildElements();

    Setter s;
    int next = 30000, id = 12;
    const auto wav = als.getParentDirectory();
    for (auto& tr : tracks)
    {
        if (live10 && tr.midi) continue;
        auto* t = new XmlElement (tr.midi ? *midiModel : *audioModel);
        list->addChildElement (t);
        t->setAttribute ("Id", id++);
        s.set (*t, "Name/EffectiveName", tr.name);
        s.set (*t, "Name/UserName", tr.name);
        s.set (*t, "DeviceChain/Mixer/Volume/Manual", num (jlimit (0.0003162277571, 1.99526238, std::pow (10.0, (double) tr.volumeDb / 20.0))));
        s.set (*t, "DeviceChain/Mixer/Pan/Manual", num (jlimit (-1.0, 1.0, (double) tr.pan)));

        auto* events = at (*t, String ("DeviceChain/MainSequencer/") + (tr.midi ? "ClipTimeable" : "Sample") + "/ArrangerAutomation/Events");
        auto* c = events != nullptr ? events->getFirstChildElement() : nullptr;
        if (c == nullptr) return false;
        const double beats = (double) tr.lengthSamples / rate * bpm / 60.0;
        s.set (*c, "Name", tr.name);
        for (auto* p : { "CurrentEnd", "Loop/LoopEnd", "Loop/OutMarker", "Loop/HiddenLoopEnd" }) s.set (*c, p, num (beats));
        s.set (*c, "TimeSignature/TimeSignatures/RemoteableTimeSignature/Numerator", String (sigNum));
        s.set (*c, "TimeSignature/TimeSignatures/RemoteableTimeSignature/Denominator", String (sigDen));

        if (! tr.midi)
        {
            const auto f = wav.getChildFile (tr.file);
            if (live10)
            {
                // il file sta accanto al .als: nessuna cartella nel percorso relativo
                s.set (*c, "SampleRef/FileRef/Name", tr.file);
                s.set (*c, "SampleRef/FileRef/SearchHint/FileSize", String (f.getSize()));
                s.set (*c, "ScrollerTimePreserver/RightTime", num (beats));
                if (auto* hint = at (*c, "SampleRef/FileRef/SearchHint/PathHint"))
                {
                    int k = 0;
                    for (auto& dir : StringArray::fromTokens (wav.getFullPathName().replaceCharacter ('\\', '/'), "/", ""))
                    {
                        if (dir.isEmpty()) continue;
                        auto* e = hint->createNewChildElement ("RelativePathElement");
                        e->setAttribute ("Id", k++);
                        e->setAttribute ("Dir", dir);
                    }
                }
                else s.ok = false;
            }
            else
            {
                s.set (*c, "SampleRef/FileRef/RelativePath", tr.file);
                s.set (*c, "SampleRef/FileRef/Path", f.getFullPathName().replaceCharacter ('\\', '/'));
                s.set (*c, "SampleRef/FileRef/OriginalFileSize", String (f.getSize()));
            }
            s.set (*c, "SampleRef/LastModDate", String (f.getLastModificationTime().toMilliseconds() / 1000));
            s.set (*c, "SampleRef/DefaultDuration", String (tr.lengthSamples));
            s.set (*c, "SampleRef/DefaultSampleRate", String ((int) rate));
            // al tempo del progetto la clip suona alla velocita originale
            auto* w = at (*c, "WarpMarkers");
            if (w != nullptr && w->getNumChildElements() == 2) w->getChildElement (1)->setAttribute ("BeatTime", num (0.015625 * bpm / 60.0));
            else s.ok = false;
        }
        else if (auto* keys = at (*c, "Notes/KeyTracks"))
        {
            keys->deleteAllChildElements();
            std::map<int, std::vector<const Note*>> byKey;
            for (auto& n : tr.notes) byKey[n.key].push_back (&n);
            int k = 0, noteId = 1;
            for (auto& [key, notes] : byKey)
            {
                auto* kt = keys->createNewChildElement ("KeyTrack");
                kt->setAttribute ("Id", k++);
                auto* ns = kt->createNewChildElement ("Notes");
                for (auto* n : notes)
                {
                    auto* e = ns->createNewChildElement ("MidiNoteEvent");
                    e->setAttribute ("Time", num (n->timeBeats));
                    e->setAttribute ("Duration", num (jmax (0.01, n->durBeats)));
                    e->setAttribute ("Velocity", jlimit (1, 127, n->velocity));
                    e->setAttribute ("VelocityDeviation", 0);
                    e->setAttribute ("OffVelocity", 64);
                    e->setAttribute ("Probability", 1);
                    e->setAttribute ("IsEnabled", "true");
                    e->setAttribute ("NoteId", noteId++);
                }
                kt->createNewChildElement ("MidiKey")->setAttribute ("Value", key);
            }
            s.set (*c, "Notes/NoteIdGenerator/NextId", String (noteId));
        }
        renumber (*t, next);
    }

    // tempo e misura: nel comando e nella sua automazione di partenza
    const int sig = (sigNum - 1) + 99 * (int) std::round (std::log2 ((double) sigDen));
    const String main (live10 ? "MasterTrack/" : "MainTrack/");
    s.set (*set, main + "DeviceChain/Mixer/Tempo/Manual", num (bpm));
    s.set (*set, main + "DeviceChain/Mixer/TimeSignature/Manual", String (sig));
    if (auto* env = at (*set, main + "AutomationEnvelopes/Envelopes"))
        for (auto* e : env->getChildIterator())
            if (auto* ev = at (*e, "Automation/Events"))
                for (auto* x : ev->getChildIterator())
                    x->setAttribute ("Value", x->hasTagName ("FloatEvent") ? num (bpm) : String (sig));
    s.set (*set, "NextPointeeId", String (next + 10));
    if (! s.ok) return false;

    if (! isSafe (*doc))
    {
        error = TR ("Progetto Ableton non creato: una traccia risulta armata o con un ingresso acceso, e aprendolo il microfono potrebbe andare nelle casse.");
        return false;
    }

    // senza questa cartella Ableton non considera i file parte del progetto e non trova gli audio
    const auto info = wav.getChildFile ("Ableton Project Info");
    info.createDirectory();
    info.getChildFile ("PalcoDaw.txt").replaceWithText (TR ("Progetto esportato da ") + APP_NAME ".\n");

    XmlElement::TextFormat tf;
    tf.customHeader = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";
    tf.lineWrapLength = 1 << 20;
    als.deleteFile();
    FileOutputStream os (als);
    if (! os.openedOk()) return false;
    {
        GZIPCompressorOutputStream gz (os, 9, GZIPCompressorOutputStream::windowBitsGZIP);
        gz.writeText (doc->toString (tf), false, false, "\n");
        gz.flush();
    }
    os.flush();
    error = {};
    return os.getStatus().wasOk();
}
