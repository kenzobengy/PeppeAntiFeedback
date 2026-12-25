#include "PluginHost.h"
#include "OurPlugins.h"
#include "Lang.h"
#include "Diag.h"
#include "Edition.h"

using namespace juce;

PluginHost::PluginHost()
{
    formats.addDefaultFormats();
    formats.addFormat (new OurFormat());
    loadList();
}

File PluginHost::dataFolder()
{
    auto base = File::getSpecialLocation (File::userApplicationDataDirectory)
               #if JUCE_MAC
                 .getChildFile ("Application Support")
               #endif
                 ;
    auto f = base.getChildFile (APP_DATA);
    if (! f.isDirectory())
    {
        f.createDirectory();
       #if ! PALCO_STUDIO_FREE
        // la prima volta riprende l'elenco dei plugin di Peppe Daw
        auto old = base.getChildFile ("PeppeDaw").getChildFile ("plugins.xml");
        if (old.existsAsFile()) old.copyFileTo (f.getChildFile ("plugins.xml"));
       #endif
    }
    return f;
}

void PluginHost::loadList()
{
    if (auto xml = parseXML (dataFolder().getChildFile ("plugins.xml")))
        known.recreateFromXml (*xml);
}

void PluginHost::saveList()
{
    if (auto xml = known.createXml())
        xml->writeTo (dataFolder().getChildFile ("plugins.xml"));
}

String PluginHost::idFor (const PluginDescription& d)
{
    if (auto xml = d.createXml()) return xml->toString (XmlElement::TextFormat().singleLine().withoutHeader());
    return {};
}

bool PluginHost::describe (const String& id, PluginDescription& d)
{
    if (id.isEmpty() || id == oldBuiltinId) return false;
    auto xml = parseXML (id);
    return xml != nullptr && d.loadFromXml (*xml);
}

String PluginHost::formatOf (const String& id)
{
    PluginDescription d;
    return describe (id, d) ? d.pluginFormatName : String();
}

static String normalised (const String& s)
{
    return s.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789");
}

bool PluginHost::findHere (const PluginDescription& d, PluginDescription& out) const
{
    // prima col codice del plugin, poi per nome e produttore
    for (int pass = 0; pass < 2; ++pass)
        for (auto& t : known.getTypes())
            if (t.pluginFormatName == d.pluginFormatName && normalised (t.name) == normalised (d.name)
                && (pass == 0 ? d.uniqueId != 0 && t.uniqueId == d.uniqueId
                              : normalised (t.manufacturerName) == normalised (d.manufacturerName) && t.isInstrument == d.isInstrument))
            { out = t; return true; }
    return false;
}

bool PluginHost::isAvailable (const String& id) const
{
    PluginDescription d, here;
    if (! describe (id, d)) return false;
    if (findHere (d, here)) return true;
    for (auto& t : known.getTypes())
        if (t.pluginFormatName == d.pluginFormatName && (t.fileOrIdentifier == d.fileOrIdentifier || t.createIdentifierString() == d.createIdentifierString()))
            return true;
    // non ancora nell'elenco: controlla che il formato esista su questo computer
    for (int i = 0; i < formats.getNumFormats(); ++i)
        if (formats.getFormat (i)->getName() == d.pluginFormatName)
            return formats.getFormat (i)->doesPluginStillExist (d);
    return false;
}


bool PluginHost::findOtherFormat (const String& id, PluginDescription& out) const
{
    PluginDescription d;
    if (! describe (id, d)) return false;
    for (auto& t : known.getTypes())
        if (t.pluginFormatName != d.pluginFormatName && normalised (t.name) == normalised (d.name)
            && (d.manufacturerName.isEmpty() || normalised (t.manufacturerName) == normalised (d.manufacturerName)))
        { out = t; return true; }
    return false;
}

bool PluginHost::findByName (const String& name, PluginDescription& out) const
{
    for (auto& t : known.getTypes())
        if (normalised (t.name) == normalised (name)) { out = t; return true; }
    return false;
}

int PluginHost::scan (std::function<void (double, String)> progress, std::function<bool()> shouldStop)
{
    // una ricerca alla volta (quella silenziosa all'avvio e quella del pulsante Plugin)
    while (busy.exchange (true))
    {
        if (shouldStop()) return 0;
        Thread::sleep (100);
    }
    struct Release { std::atomic<bool>& b; ~Release() { b = false; } } release { busy };
    const auto exe = File::getSpecialLocation (File::currentExecutableFile);
    const auto tmp = dataFolder().getChildFile ("scan_result.xml");
    int added = 0;

   #if JUCE_LINUX
    // l'elenco LV2 non si puo leggere da due thread insieme (es. mentre si apre un progetto): la ricerca ne usa uno suo
    LV2PluginFormat ownLv2;
   #endif
    for (int fi = 0; fi < formats.getNumFormats(); ++fi)
    {
        auto* format = formats.getFormat (fi);
       #if JUCE_LINUX
        if (format->getName() == ownLv2.getName()) format = &ownLv2;
       #endif
        auto where = format->getDefaultLocationsToSearch();
       #if JUCE_LINUX
        if (format == &ownLv2) where = FileSearchPath();       // e gia stato letto tutto alla nascita: rileggerlo sopra non serve
       #endif
        auto files = format->searchPathsForPlugins (where, true, false);
        for (int i = 0; i < files.size(); ++i)
        {
            if (shouldStop()) { saveList(); return added; }
            const auto& f = files[i];
            progress ((double) i / jmax (1, files.size()), format->getName() + ": " + format->getNameOfPluginFromIdentifier (f));
            if (known.isListingUpToDate (f, *format) || known.getBlacklistedFiles().contains (f)) continue;

            tmp.deleteFile();
            ChildProcess cp;
            StringArray args { exe.getFullPathName(), "--peppedaw-scan", format->getName(), f, tmp.getFullPathName() };
            bool ok = false;
            if (cp.start (args, 0))
            {
                ok = cp.waitForProcessToFinish (30000);
                if (! ok) cp.kill();
                ok = ok && cp.getExitCode() == 0;
            }
            if (ok && tmp.existsAsFile())
            {
                if (auto xml = parseXML (tmp))
                    for (auto* e : xml->getChildIterator())
                    {
                        PluginDescription d;
                        if (d.loadFromXml (*e) && known.addType (d)) ++added;
                    }
            }
            else
            {
                known.addToBlacklist (f);   // il plugin si e bloccato o non risponde: escluso
            }
        }
    }
    tmp.deleteFile();
    saveList();
    return added;
}

int PluginHost::runChildScan (const StringArray& args)
{
    // args: --peppedaw-scan <formato> <file> <uscita>
    const int i = args.indexOf ("--peppedaw-scan");
    if (i < 0 || i + 3 >= args.size()) return 2;
    AudioPluginFormatManager fm;
    fm.addDefaultFormats();
    XmlElement root ("PLUGINS");
    for (int f = 0; f < fm.getNumFormats(); ++f)
    {
        auto* format = fm.getFormat (f);
        if (format->getName() != args[i + 1]) continue;
        OwnedArray<PluginDescription> found;
        format->findAllTypesForFile (found, args[i + 2]);
        for (auto* d : found) root.addChildElement (d->createXml().release());
    }
    return root.writeTo (File (args[i + 3].unquoted())) ? 0 : 1;
}

std::unique_ptr<AudioProcessor> PluginHost::create (const String& id, const String& state, double sr, int block, String& error)
{
    PluginDescription d;
    if (! describe (id, d))
    {
        error = TR ("Descrizione del plugin non valida");
        return {};
    }
    // il progetto ricorda dove stava il plugin sul computer di partenza (es. C:\\...\\Raum.vst3): se qui quel posto
    // non esiste si usa lo stesso plugin installato qui, con le sue impostazioni complete
    {
        bool there = false;
        for (auto* fm : formats.getFormats()) there = there || (fm->getName() == d.pluginFormatName && fm->doesPluginStillExist (d));
        if (PluginDescription here; ! there && findHere (d, here)) d = here;
    }
    auto p = formats.createPluginInstance (d, sr, block, error);
   #if JUCE_LINUX
    // LV2 installato mentre il programma era aperto: si rilegge l'elenco e si riprova
    if (p == nullptr && d.pluginFormatName == "LV2")
        for (int i = 0; i < formats.getNumFormats(); ++i)
            if (auto* fm = formats.getFormat (i); fm->getName() == d.pluginFormatName)
            {
                fm->searchPathsForPlugins (fm->getDefaultLocationsToSearch(), true, false);
                p = formats.createPluginInstance (d, sr, block, error);
            }
   #endif
    if (p == nullptr) return {};

    // effetti: stereo/stereo o mono/mono; strumenti: nessun ingresso e uscita stereo
    AudioProcessor::BusesLayout mono, stereo, instr;
    mono.inputBuses.add (AudioChannelSet::mono());     mono.outputBuses.add (AudioChannelSet::mono());
    stereo.inputBuses.add (AudioChannelSet::stereo()); stereo.outputBuses.add (AudioChannelSet::stereo());
    instr.outputBuses.add (AudioChannelSet::stereo());
    // layout con il numero di bus che il plugin ha già (molti strumenti, es. Kontakt,
    // non permettono di togliere bus): bus principali stereo, tutti gli altri spenti
    auto mainOnly = [&p] (bool withInput, const AudioChannelSet& set)
    {
        auto l = p->getBusesLayout();
        for (int i = 0; i < l.inputBuses.size(); ++i)
            l.inputBuses.getReference (i) = (i == 0 && withInput) ? set : AudioChannelSet::disabled();
        for (int i = 0; i < l.outputBuses.size(); ++i)
            l.outputBuses.getReference (i) = i == 0 ? set : AudioChannelSet::disabled();
        return p->setBusesLayout (l);
    };
    if (d.isInstrument)
    {
        if (! p->setBusesLayout (instr) && ! mainOnly (false, AudioChannelSet::stereo())
            && ! mainOnly (true, AudioChannelSet::stereo()))
            p->setBusesLayout (stereo);
    }
    else if (! p->setBusesLayout (stereo) && ! mainOnly (true, AudioChannelSet::stereo())
             && ! p->setBusesLayout (mono))
        mainOnly (true, AudioChannelSet::mono());
    Diag::log ("Plugin " + d.name + ": ingressi " + String (p->getTotalNumInputChannels())
               + ", uscite " + String (p->getTotalNumOutputChannels()));
    p->setRateAndBufferSizeDetails (sr, block);
    p->prepareToPlay (sr, block);
    if (state.isNotEmpty())
    {
        MemoryBlock mb;
        if (mb.fromBase64Encoding (state)) p->setStateInformation (mb.getData(), (int) mb.getSize());
    }
    return p;
}

String PluginHost::snapshotParams (AudioProcessor& p)
{
    auto* o = new DynamicObject();
    for (auto* prm : p.getParameters())
    {
        auto n = prm->getName (64).trim();
        if (n.isNotEmpty()) o->setProperty (n, prm->getValue());
    }
    return JSON::toString (var (o), true);
}

int PluginHost::applyParams (AudioProcessor& p, const String& snapshot)
{
    auto v = JSON::parse (snapshot);
    auto* o = v.getDynamicObject();
    if (o == nullptr) return 0;
    int done = 0;
    for (auto* prm : p.getParameters())
    {
        auto n = prm->getName (64).trim();
        if (o->hasProperty (n))
        {
            prm->setValueNotifyingHost (jlimit (0.0f, 1.0f, (float) o->getProperty (n)));
            ++done;
        }
    }
    return done;
}
