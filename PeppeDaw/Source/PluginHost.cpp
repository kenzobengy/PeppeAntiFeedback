#include "PluginHost.h"
#include "../../Source/PluginProcessor.h"

using namespace juce;

PluginHost::PluginHost()
{
    formats.addDefaultFormats();
    loadList();
}

File PluginHost::dataFolder() const
{
    auto f = File::getSpecialLocation (File::userApplicationDataDirectory)
               #if JUCE_MAC
                 .getChildFile ("Application Support")
               #endif
                 .getChildFile ("PeppeDaw");
    f.createDirectory();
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

int PluginHost::scan (std::function<void (double, String)> progress, std::function<bool()> shouldStop)
{
    const auto exe = File::getSpecialLocation (File::currentExecutableFile);
    const auto tmp = dataFolder().getChildFile ("scan_result.xml");
    int added = 0;

    for (int fi = 0; fi < formats.getNumFormats(); ++fi)
    {
        auto* format = formats.getFormat (fi);
        auto files = format->searchPathsForPlugins (format->getDefaultLocationsToSearch(), true, false);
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

std::unique_ptr<AudioProcessor> PluginHost::create (const PluginSlot& slot, double sr, int block, String& error)
{
    std::unique_ptr<AudioProcessor> p;
    if (slot.id == builtinId)
    {
        p = std::make_unique<PafProcessor>();
    }
    else
    {
        PluginDescription d;
        if (auto xml = parseXML (slot.id); xml == nullptr || ! d.loadFromXml (*xml))
        {
            error = "Descrizione del plugin non valida";
            return {};
        }
        p = formats.createPluginInstance (d, sr, block, error);
        if (p == nullptr) return {};
    }
    // catena mono: prova mono/mono, altrimenti stereo/stereo
    AudioProcessor::BusesLayout mono, stereo;
    mono.inputBuses.add (AudioChannelSet::mono());   mono.outputBuses.add (AudioChannelSet::mono());
    stereo.inputBuses.add (AudioChannelSet::stereo()); stereo.outputBuses.add (AudioChannelSet::stereo());
    if (! p->setBusesLayout (stereo)) p->setBusesLayout (mono);
    p->setRateAndBufferSizeDetails (sr, block);
    p->prepareToPlay (sr, block);
    if (slot.state.isNotEmpty())
    {
        MemoryBlock mb;
        if (mb.fromBase64Encoding (slot.state)) p->setStateInformation (mb.getData(), (int) mb.getSize());
    }
    return p;
}
