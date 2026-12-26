#include "AudioEngine.h"
#include "Lang.h"
#include "Diag.h"
#include "OurAmp.h"
#include "OurMidi.h"
#include <cmath>
#include <map>

using namespace juce;
std::uint64_t midiHardwareStamp();


static PropertiesFile::Options propOptions()
{
    PropertiesFile::Options o;
    o.applicationName = APP_DATA;
    o.filenameSuffix = ".settings";
   #if JUCE_LINUX && PALCO_STUDIO_FREE
    o.folderName = ".config/" APP_DATA;       // non una cartella in vista nella home
   #else
    o.folderName = APP_DATA;
   #endif
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

static inline float dbToGain (float db) { return db <= -60.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

//==============================================================================
SecondOutput::SecondOutput() {}
SecondOutput::~SecondOutput() { close(); }

bool SecondOutput::open (const String& type, const String& name, double r, String& error)
{
    close();
    rate = r;
    if (type.isNotEmpty()) manager.setCurrentAudioDeviceType (type, false);
    manager.initialise (0, 2, nullptr, false);
    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = name;
    setup.inputDeviceName = {};
    setup.sampleRate = r;
    setup.useDefaultOutputChannels = true;
    error = manager.setAudioDeviceSetup (setup, true);
    auto* d = manager.getCurrentAudioDevice();
    if (error.isNotEmpty() || d == nullptr) { if (error.isEmpty()) error = TR ("Scheda non disponibile"); return false; }
    if (std::abs (d->getCurrentSampleRate() - r) > 1.0)
    {
        error = "La seconda scheda non lavora a " + String (r / 1000.0, 1) + " kHz";
        manager.closeAudioDevice();
        return false;
    }
    fifo.reset();
    manager.addAudioCallback (this);
    opened = true;
    return true;
}

void SecondOutput::close()
{
    if (! opened.exchange (false)) return;
    manager.removeAudioCallback (this);
    manager.closeAudioDevice();
}

void SecondOutput::push (const float* l, const float* r, int n)
{
    if (! opened.load()) return;
    // ritardo massimo 0,2 secondi: se la seconda scheda va piu piano si scartano i campioni vecchi
    if (fifo.getNumReady() > (int) (rate * 0.2)) { int s1, n1, s2, n2; fifo.prepareToRead (fifo.getNumReady() / 2, s1, n1, s2, n2); fifo.finishedRead (n1 + n2); }
    int s1, n1, s2, n2;
    fifo.prepareToWrite (n, s1, n1, s2, n2);
    if (n1 > 0) { data.copyFrom (0, s1, l, n1); data.copyFrom (1, s1, r, n1); }
    if (n2 > 0) { data.copyFrom (0, s2, l + n1, n2); data.copyFrom (1, s2, r + n1, n2); }
    fifo.finishedWrite (n1 + n2);
}

void SecondOutput::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                                     const AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);
    const int avail = jmin (n, fifo.getNumReady());
    int s1, n1, s2, n2;
    fifo.prepareToRead (avail, s1, n1, s2, n2);
    for (int c = 0; c < jmin (2, numOut); ++c)
        if (out[c] != nullptr)
        {
            if (n1 > 0) FloatVectorOperations::copy (out[c], data.getReadPointer (c, s1), n1);
            if (n2 > 0) FloatVectorOperations::copy (out[c] + n1, data.getReadPointer (c, s2), n2);
        }
    fifo.finishedRead (n1 + n2);
}

//==============================================================================
AudioEngine::AudioEngine()
{
    formats.registerBasicFormats();
    fxIn.resize (16);
    for (auto& b : fxIn) b.setSize (2, 4096);
    readThread.startThread();
    writeThread.startThread();
    props = std::make_unique<PropertiesFile> (propOptions());
    if (! PALCO_STUDIO_FREE && ! props->containsKey ("audio"))
    {
        // la prima volta riprende la scheda audio scelta in Peppe Daw
        auto o = propOptions(); o.applicationName = "PeppeDaw"; o.folderName = "PeppeDaw";
        PropertiesFile old (o);
        if (old.containsKey ("audio")) { props->setValue ("audio", old.getValue ("audio")); props->setValue ("recenti", old.getValue ("recenti")); }
    }
    std::unique_ptr<XmlElement> saved (props->getXmlValue ("audio"));
    deviceManager.initialise (256, 256, saved.get(), true);
    deviceManager.addAudioCallback (this);
    refreshMidiDevices();
    midiWatch = MidiDeviceListConnection::make ([this] { if (midiTries == 0 && ! isRecording()) reopenMidi(); });
    midiStamp = midiHardwareStamp();
}

AudioEngine::~AudioEngine()
{
    stop();
    second.close();
    deviceManager.removeAudioCallback (this);
    saveDeviceState();
    {
        midiWatch = {};
        std::vector<std::unique_ptr<MidiIn>> gone;
        { const ScopedLock ml (midiLock); std::swap (gone, midiIns); }
        closeMidi (gone);
    }
    midiOuts.clear();
    {
        const ScopedLock sl (lock);
        rt.clear();
    }
    chains.clear();
    readThread.stopThread (2000);
    writeThread.stopThread (2000);
}

void AudioEngine::saveDeviceState()
{
    if (auto xml = deviceManager.createStateXml()) props->setValue ("audio", xml.get());
    props->saveIfNeeded();
}

void AudioEngine::setProject (Project* p)
{
    stop();
    soundcheck = false;
    second.close();
    {
        const ScopedLock sl (lock);
        rt.clear();
    }
    chains.clear();
    project = p;
    position.store (0);
    if (project != nullptr)
    {
        applyProjectRate();
        syncChains();
        // riascolto sull'altra scheda scelta l'ultima volta
        String err;
        if (project->listenOnOtherDevice) openSecondOutput (err);
    }
    rebuild();
}

void AudioEngine::capturePluginState (int track, int s)
{
    if (project == nullptr || track < 0 || track >= (int) project->tracks.size() || track >= (int) chains.size() || s < 0 || s >= kSlots) return;
    if (auto* p = chains[(size_t) track]->slot[(size_t) s].get())
    {
        MemoryBlock mb;
        p->getStateInformation (mb);
        auto& slot = project->tracks[(size_t) track].plugins[(size_t) s];
        slot.setActiveState (mb.toBase64Encoding());
        slot.params = PluginHost::snapshotParams (*p);
    }
}

void AudioEngine::capturePluginStates()
{
    if (project == nullptr) return;
    for (int i = 0; i < (int) project->tracks.size(); ++i)
        for (int s = 0; s < kSlots; ++s) capturePluginState (i, s);
}

bool AudioEngine::liveInUse() const
{
    if (project == nullptr) return false;
    if (playing.load() || recording.load() || isCounting() || project->mode == Mode::Bridge) return true;
    for (auto& t : project->tracks) if (t.monitor && ! t.fx) return true;
    return false;
}

void AudioEngine::saveProject()
{
    if (project == nullptr) return;
    capturePluginStates();
    if (project->save()) Diag::log ("Progetto salvato: " + project->projectFile().getFullPathName());
    else Diag::error ("Salvataggio non riuscito: " + project->projectFile().getFullPathName());
}

File AudioEngine::backupFile() { return PluginHost::dataFolder().getChildFile ("Backup").getChildFile ("lavoro_non_salvato.pdaw"); }

bool AudioEngine::backupProject (bool readPlugins)
{
    if (project == nullptr) return false;
    if (readPlugins) capturePluginStates();
    return project->saveTo (backupFile(), true);
}

//==============================================================================
void AudioEngine::syncChains()
{
    if (project == nullptr) return;
    while (chains.size() < project->tracks.size()) chains.push_back (std::make_shared<Chain>());
    while (chains.size() > project->tracks.size()) chains.pop_back();
    for (size_t i = 0; i < project->tracks.size(); ++i)
        for (int s = 0; s < kSlots; ++s)
        {
            auto& ps = project->tracks[i].plugins[(size_t) s];
            if (ps.activeId().isEmpty() || ps.disabled || project->isOff (project->tracks[i]) || chains[i]->slot[(size_t) s] != nullptr) continue;
            String err;
            loadSlot ((int) i, s, err);   // se il plugin non c'e su questo computer lo slot resta segnato ma vuoto
        }
}

static void nameSpot (Chain& c, int track, int slot, const String& name)
{
    auto* buf = Diag::spotName (track * 4 + slot);
    String ("traccia " + String (track + 1) + ", slot " + String (slot + 1) + ": " + name).copyToUTF8 (buf, 95);
    c.spot[(size_t) slot] = buf;
}

bool AudioEngine::loadSlot (int track, int slot, String& error)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot >= kSlots) return false;
    if (project->isOff (project->tracks[(size_t) track])) return true;          // si carica quando la traccia si riattiva
    auto& ps = project->tracks[(size_t) track].plugins[(size_t) slot];
    auto inst = plugins.create (ps.activeId(), ps.activeState(), curRate, curBlock, error);
    if (inst == nullptr) { Diag::error ("Plugin non caricato: " + ps.activeName() + "  (" + error + ")"); return false; }
    inst->setPlayHead (&clock);
    std::unique_ptr<AudioProcessor> old;
    {
        const SpinLock::ScopedLockType sl (chains[(size_t) track]->lock);
        old = std::move (chains[(size_t) track]->slot[(size_t) slot]);
        chains[(size_t) track]->slot[(size_t) slot] = std::move (inst);
        chains[(size_t) track]->bypass[(size_t) slot] = ps.bypass;
        chains[(size_t) track]->mix[(size_t) slot] = ps.bypass ? 0.0f : 1.0f;
        nameSpot (*chains[(size_t) track], track, slot, chains[(size_t) track]->slot[(size_t) slot]->getName());
    }
    Diag::debug ("Plugin caricato: " + ps.activeName() + " (traccia " + String (track + 1) + ", slot " + String (slot + 1) + ")");
    return true;
}

void AudioEngine::refreshOff()
{
    if (project == nullptr) return;
    for (int i = 0; i < (int) project->tracks.size(); ++i)
        if (project->isOff (project->tracks[(size_t) i]))
            for (int s = 0; s < kSlots; ++s) { capturePluginState (i, s); unloadSlot (i, s); }
    syncChains();
    updateTrackFlags();
}

void AudioEngine::setTrackOff (int track, bool off)
{
    if (project == nullptr || track < 0 || track >= (int) project->tracks.size()) return;
    auto& t = project->tracks[(size_t) track];
    if (t.off == off) return;
    if (off)
    {
        for (int s = 0; s < kSlots; ++s) capturePluginState (track, s);
        t.off = true;
        t.setSolo (false);
        updateTrackFlags();
        for (int s = 0; s < kSlots; ++s) unloadSlot (track, s);
    }
    else
    {
        t.off = false;
        syncChains();
        updateTrackFlags();
    }
}

void AudioEngine::unloadSlot (int track, int slot)
{
    if (track < 0 || track >= (int) chains.size() || slot < 0 || slot >= kSlots) return;
    std::unique_ptr<AudioProcessor> old;
    const SpinLock::ScopedLockType sl (chains[(size_t) track]->lock);
    old = std::move (chains[(size_t) track]->slot[(size_t) slot]);
}

bool AudioEngine::setPlugin (int track, int slot, const PluginSlot& s, String& error)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot >= kSlots) return false;
    auto inst = plugins.create (s.activeId(), s.activeState(), curRate, curBlock, error);
    if (inst == nullptr) return false;
    inst->setPlayHead (&clock);
    std::unique_ptr<AudioProcessor> old;
    {
        const SpinLock::ScopedLockType sl (chains[(size_t) track]->lock);
        old = std::move (chains[(size_t) track]->slot[(size_t) slot]);
        chains[(size_t) track]->slot[(size_t) slot] = std::move (inst);
        chains[(size_t) track]->bypass[(size_t) slot] = false;
        chains[(size_t) track]->mix[(size_t) slot] = 1.0f;
        nameSpot (*chains[(size_t) track], track, slot, chains[(size_t) track]->slot[(size_t) slot]->getName());
    }
    Diag::log ("Plugin inserito: " + s.activeName() + " (traccia " + String (track + 1) + ", slot " + String (slot + 1) + ")");
    auto& ps = project->tracks[(size_t) track].plugins[(size_t) slot];
    ps = s;
    ps.bypass = false;
    ps.disabled = false;
    return true;
}

void AudioEngine::removePlugin (int track, int slot)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot >= kSlots) return;
    unloadSlot (track, slot);
    project->tracks[(size_t) track].plugins[(size_t) slot] = PluginSlot();
}

void AudioEngine::movePlugin (int track, int from, int to)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || from < 0 || from > 3 || to < 0 || to > 3 || from == to) return;
    auto& c = *chains[(size_t) track];
    {
        const SpinLock::ScopedLockType sl (c.lock);
        std::swap (c.slot[(size_t) from], c.slot[(size_t) to]);
        std::swap (c.mix[(size_t) from], c.mix[(size_t) to]);
        std::swap (c.spot[(size_t) from], c.spot[(size_t) to]);
        const bool b = c.bypass[(size_t) from];
        c.bypass[(size_t) from] = c.bypass[(size_t) to].load();
        c.bypass[(size_t) to] = b;
    }
    std::swap (project->tracks[(size_t) track].plugins[(size_t) from], project->tracks[(size_t) track].plugins[(size_t) to]);
}

void AudioEngine::setBypass (int track, int slot, bool b)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot >= kSlots) return;
    chains[(size_t) track]->bypass[(size_t) slot] = b;
    project->tracks[(size_t) track].plugins[(size_t) slot].bypass = b;
}

AudioProcessor* AudioEngine::getPlugin (int track, int slot)
{
    if (track < 0 || track >= (int) chains.size() || slot < 0 || slot >= kSlots) return nullptr;
    return chains[(size_t) track]->slot[(size_t) slot].get();
}

void AudioEngine::addTrackChain() { chains.push_back (std::make_shared<Chain>()); }

void AudioEngine::removeTrackChain (int index)
{
    if (index >= 0 && index < (int) chains.size()) chains.erase (chains.begin() + index);
}

void AudioEngine::moveTrackChain (int from, int to)
{
    if (from < 0 || to < 0 || from >= (int) chains.size() || to >= (int) chains.size() || from == to) return;
    auto c = chains[(size_t) from];
    chains.erase (chains.begin() + from);
    chains.insert (chains.begin() + to, c);
}

//==============================================================================
bool AudioEngine::loadMidiFile (const File& f, double sampleRate, MidiMessageSequence& out)
{
    FileInputStream in (f);
    if (! in.openedOk()) return false;
    MidiFile mf;
    if (! mf.readFrom (in)) return false;
    mf.convertTimestampTicksToSeconds();
    out.clear();
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (auto* e : *mf.getTrack (t))
        {
            if (e->message.isMetaEvent()) continue;
            auto m = e->message;
            m.setTimeStamp (std::round (m.getTimeStamp() * sampleRate));
            out.addEvent (m);
        }
    out.updateMatchedPairs();
    return true;
}

bool AudioEngine::saveMidiFile (const File& f, const std::vector<std::pair<int64, MidiMessage>>& ev,
                                double sampleRate, double bpm, int sigNum, int sigDen)
{
    constexpr int ppq = 960;
    MidiMessageSequence seq;
    seq.addEvent (MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / bpm)), 0);
    seq.addEvent (MidiMessage::timeSignatureMetaEvent (sigNum, sigDen), 0);
    const double ticksPerSample = bpm / 60.0 * ppq / sampleRate;
    int64 last = 0;
    for (auto& e : ev)
    {
        auto m = e.second;
        seq.addEvent (m, std::round ((double) e.first * ticksPerSample));
        last = jmax (last, e.first);
    }
    seq.updateMatchedPairs();
    // chiude le note rimaste aperte alla fine della registrazione
    for (int i = 0; i < seq.getNumEvents(); ++i)
    {
        auto* e = seq.getEventPointer (i);
        if (e->message.isNoteOn() && e->noteOffObject == nullptr)
            seq.addEvent (MidiMessage::noteOff (e->message.getChannel(), e->message.getNoteNumber()), std::round ((double) last * ticksPerSample));
    }
    seq.updateMatchedPairs();
    MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);
    mf.addTrack (seq);
    f.deleteFile();
    FileOutputStream os (f);
    return os.openedOk() && mf.writeTo (os, 1);
}

void AudioEngine::rebuild()
{
    std::vector<std::unique_ptr<TrackRt>> fresh;
    if (project != nullptr)
    {
        syncChains();
        for (size_t ti = 0; ti < project->tracks.size(); ++ti)
        {
            auto& t = project->tracks[ti];
            auto tr = std::make_unique<TrackRt>();
            tr->chain = chains[ti];
            for (auto& c : t.clips)
            {
                if (c.midi)
                {
                    auto mc = std::make_unique<MidiClipRt>();
                    if (! loadMidiFile (project->clipFile (c), project->sampleRate, mc->seq)) continue;
                    mc->start = c.start; mc->length = c.length; mc->offset = c.offset;
                    tr->midiClips.push_back (std::move (mc));
                    continue;
                }
                if (auto* r = formats.createReaderFor (project->folder.getChildFile (t.soundFile (c))))
                {
                    auto cr = std::make_unique<ClipRt>();
                    cr->start = c.start;
                    cr->offset = jlimit ((int64) 0, r->lengthInSamples, t.soundOffset (c));
                    cr->length = jmin (c.length, r->lengthInSamples - cr->offset);
                    cr->fadeIn = c.fadeIn; cr->fadeOut = c.fadeOut; cr->gain = Decibels::decibelsToGain (c.gainDb, -100.0f);
                    cr->channels = jlimit (1, 2, (int) r->numChannels);
                    cr->reader = std::make_unique<BufferingAudioReader> (r, readThread, (int) project->sampleRate * 3);
                    cr->reader->setReadTimeout (exporting ? 5000 : 0);
                    tr->clips.push_back (std::move (cr));
                }
            }
            fresh.push_back (std::move (tr));
        }
    }
    {
        const ScopedLock sl (lock);
        // la registrazione MIDI in corso non va persa
        for (size_t i = 0; i < fresh.size() && i < rt.size(); ++i)
        {
            fresh[i]->writer = std::move (rt[i]->writer);
            fresh[i]->writerFx = std::move (rt[i]->writerFx);
            fresh[i]->recorded = rt[i]->recorded;
            fresh[i]->recFile = rt[i]->recFile;
            fresh[i]->recFxFile = rt[i]->recFxFile;
            fresh[i]->midiRec = std::move (rt[i]->midiRec);
            fresh[i]->recordingMidi = rt[i]->recordingMidi;
        }
        std::swap (rt, fresh);
    }
    updateTrackFlags();
}

void AudioEngine::updateTrackFlags()
{
    if (project == nullptr) return;
    const ScopedLock sl (lock);
    // effetti condivisi: ognuno ha un buffer d'ingresso
    std::map<int, int> fxSlotOf;
    int nfx = 0;
    for (size_t i = 0; i < rt.size() && i < project->tracks.size(); ++i)
        if (project->tracks[i].fx && nfx < (int) fxIn.size()) fxSlotOf[project->tracks[i].fxId] = nfx++;
    // uscite controllate (Rehearsal Room)
    chanMode.fill (0);
    outGain.fill (0.0f);
    for (auto& o : project->outputs)
    {
        const float g = dbToGain (o.volDb);
        if (o.first >= 0 && o.first < maxOutChannels) { chanMode[(size_t) o.first] = o.stereo ? 1 : 3; outGain[(size_t) o.first] = g; }
        if (o.stereo && o.first + 1 < maxOutChannels) { chanMode[(size_t) o.first + 1] = 2; outGain[(size_t) o.first + 1] = g; }
    }
    rehMaster = dbToGain (project->masterDb);
    if (masterWideRate != project->sampleRate) { masterWide.prepare (project->sampleRate); masterWideRate = project->sampleRate; }
    masterWide.set (project->masterWide);
    for (size_t i = 0; i < rt.size() && i < project->tracks.size(); ++i)
    {
        auto& t = project->tracks[i];
        auto& r = *rt[i];
        r.midi = t.midi; r.stereo = t.stereo;
        r.mute = t.mute; r.arm = t.arm; r.solo = t.solo; r.monitor = t.monitor; r.toMaster = t.toMaster;
        r.input = t.input; r.output = t.output;
        r.off = project->isOff (t);
        if (! r.wideReady) { r.wide.prepare (project->sampleRate); r.wideReady = true; }
        r.wide.set (t.wide);
        r.gain = dbToGain (t.volumeDb); r.pan = t.pan;
        r.ret = std::pow (10.0f, jlimit (-12.0f, 12.0f, t.returnDb) / 20.0f);
        for (int c = 0; c < maxOutChannels; ++c)
            r.send[(size_t) c] = dbToGain (t.sendDb (c));
        for (auto& o : project->outputs)
            if (o.stereo && o.first >= 0 && o.first + 1 < maxOutChannels)
            {
                const float b = t.sendBal (o.first);
                if (b == 0.0f) continue;
                r.send[(size_t) o.first] = dbToGain (t.sendDb (o.first)) * Track::balGain (b, false);
                r.send[(size_t) o.first + 1] = dbToGain (t.sendDb (o.first + 1)) * Track::balGain (b, true);
            }
        r.midiCh = t.midiChannel;
        r.fxBus = t.fx;
        r.fxSlot = t.fx && fxSlotOf.count (t.fxId) > 0 ? fxSlotOf[t.fxId] : -1;
        std::vector<TrackRt::SendRt> sends;
        if (! t.fx)
            for (auto& m : t.sends)
                if (fxSlotOf.count (m.fxId) > 0 && m.db > -59.9f)
                {
                    float last = 0.0f;
                    for (auto& old : r.sends) if (old.fxSlot == fxSlotOf[m.fxId]) last = old.last;
                    sends.push_back ({ fxSlotOf[m.fxId], dbToGain (m.db), m.pre, last });
                }
        r.sends = std::move (sends);
        int dev = -1;
        if (t.midiDevice.isNotEmpty())
        {
            dev = -2;   // dispositivo scelto ma non collegato
            for (int k = 0; k < midiInInfo.size(); ++k) if (midiInInfo[k].identifier == t.midiDevice) dev = k;
        }
        r.midiDev = dev;
        int mo = -1;
        if (t.midiOutDevice.isNotEmpty())
            for (int k = 0; k < midiOutInfo.size(); ++k)
                if (midiOutInfo[k].identifier == t.midiOutDevice)
                {
                    if (midiOuts.find (t.midiOutDevice) == midiOuts.end())
                        if (auto dev = MidiOutput::openDevice (t.midiOutDevice))
                        {
                            dev->startBackgroundThread();
                            midiOuts[t.midiOutDevice] = std::move (dev);
                        }
                    if (midiOuts.find (t.midiOutDevice) != midiOuts.end()) mo = k;
                }
        r.midiOut = mo;
        if (r.chain != nullptr)
        {
            r.chain->eq.setDesign (EqDesign::make (t.eq, project->sampleRate));
            r.chain->eqPos = t.eq.position;
        }
    }
}

//==============================================================================
// la chiusura aspetta che il driver finisca: mai tenendo il blocco, che al driver serve per consegnare le note
void AudioEngine::closeMidi (std::vector<std::unique_ptr<MidiIn>>& gone)
{
    for (auto& m : gone) if (m->device) m->device->stop();
    gone.clear();
}

void AudioEngine::refreshMidiDevices()
{
    const auto avail = MidiInput::getAvailableDevices();
    std::vector<std::unique_ptr<MidiIn>> gone;
    {
        const ScopedLock ml (midiLock);
        for (int i = (int) midiIns.size(); --i >= 0;)
        {
            bool still = false;
            for (auto& a : avail) if (a.identifier == midiIns[(size_t) i]->info.identifier) still = true;
            if (still) continue;
            gone.push_back (std::move (midiIns[(size_t) i]));
            midiIns.erase (midiIns.begin() + i);
        }
    }
    closeMidi (gone);
    StringArray busy;
    for (auto& a : avail)
    {
        bool have = false;
        for (auto& m : midiIns) if (m->info.identifier == a.identifier) have = true;    // l'elenco cambia solo su questo thread
        if (have) continue;
        auto mi = std::make_unique<MidiIn>();
        mi->info = a;
        mi->collector.reset (curRate);
        mi->device = MidiInput::openDevice (a.identifier, this);
        if (mi->device == nullptr) { busy.add (a.name); continue; }                      // occupato da un altro programma
        auto* dev = mi->device.get();
        {
            const ScopedLock ml (midiLock);
            midiIns.push_back (std::move (mi));
        }
        dev->start();
        Diag::log ("MIDI aperto: " + a.name);
    }
    if (busy != midiBusy) for (auto& b : busy) Diag::log ("MIDI occupato da un altro programma: " + b);
    midiBusy = busy;
    midiInInfo.clearQuick();
    for (auto& m : midiIns) midiInInfo.add (m->info);
    midiOutInfo = MidiOutput::getAvailableDevices();
    updateTrackFlags();
}

// Come riavviare il programma, ma solo per il MIDI. La riapertura aspetta: il sistema chiude davvero le porte
// solo un attimo dopo, e riaprendo subito si riprenderebbe il collegamento vecchio, ormai muto.
void AudioEngine::reopenMidi()
{
    std::vector<std::unique_ptr<MidiIn>> gone;
    { const ScopedLock ml (midiLock); std::swap (gone, midiIns); }
    closeMidi (gone);
    for (auto& c : chains) c->allNotesOff = true;            // le note tenute non devono restare appese
    midiReopenAt = Time::getMillisecondCounter() + 600;
    midiTries = 4;                                           // certe periferiche sono pronte dopo qualche secondo
    Diag::log ("MIDI: periferiche cambiate, ricollego tutto");
}

void AudioEngine::midiTick()
{
    // plugin che danno numeri impossibili: resta scritto nel registro (una volta ogni tanto)
    if (project != nullptr && ++badTick >= 100)
    {
        badTick = 0;
        for (size_t i = 0; i < rt.size() && i < project->tracks.size(); ++i)
        {
            int b = rt[i]->badAudio.exchange (0);
            String who = b > 0 ? "EQ " : "";
            if (auto& c = rt[i]->chain; c != nullptr)
                for (size_t s = 0; s < kSlots; ++s)
                    if (const int k = c->bad[s].exchange (0); k > 0) { b += k; who << project->tracks[i].plugins[s].activeName() << " "; }
            if (b > 0) Diag::log ("Suono non valido azzerato: traccia " + project->tracks[i].name + ", " + who + "(" + String (b) + " blocchi)");
        }
    }
    const auto now = Time::getMillisecondCounter();
    if (midiTries > 0)
    {
        if ((int) (now - midiReopenAt) < 0) return;
        --midiTries;
        midiReopenAt = now + 1500;
        const int had = midiInInfo.size(), hadBusy = midiBusy.size();
        refreshMidiDevices();
        if (onMidiDevicesChanged && (midiTries == 3 || had != midiInInfo.size() || hadBusy != midiBusy.size())) onMidiDevicesChanged();
        return;
    }
    if (isRecording()) return;                               // mai interrompere una registrazione
    if (now - midiCheckAt > 1200)
    {
        midiCheckAt = now;
        const auto stamp = midiHardwareStamp();
        if (stamp != midiStamp) { midiStamp = stamp; reopenMidi(); return; }
    }
    // una tastiera occupata si puo liberare quando l'altro programma si chiude: si riprova da soli
    if (! midiBusy.isEmpty() && now - midiBusyAt > 3000)
    {
        midiBusyAt = now;
        const int before = midiBusy.size();
        refreshMidiDevices();
        if (midiBusy.size() != before && onMidiDevicesChanged) onMidiDevicesChanged();
    }
}

std::vector<AudioEngine::MidiInfo> AudioEngine::getMidiReport()
{
    std::vector<MidiInfo> v;
    {
        const ScopedLock ml (midiLock);
        for (auto& m : midiIns)
        {
            MidiInfo i;
            i.name = m->info.name; i.notes = m->notes; i.others = m->others; i.sync = m->sync;
            const auto& l = m->last;
            if (l.isNoteOn()) i.last = TR ("nota ") + String (l.getNoteNumber()) + " (" + MidiMessage::getMidiNoteName (l.getNoteNumber(), true, true, 3) + ")"
                                       + TR (", forza ") + String ((int) l.getVelocity()) + TR (", canale ") + String (l.getChannel());
            else if (l.isController()) i.last = TR ("comando ") + String (l.getControllerNumber()) + " = " + String (l.getControllerValue()) + TR (", canale ") + String (l.getChannel());
            v.push_back (i);
        }
    }
    for (auto& b : midiBusy) { MidiInfo i; i.name = b; i.open = false; v.push_back (i); }
    return v;
}

void AudioEngine::handleIncomingMidiMessage (MidiInput* src, const MidiMessage& m)
{
    const ScopedLock ml (midiLock);
    for (auto& mi : midiIns)
        if (mi->device.get() == src)
        {
            if (m.getRawDataSize() > 0 && m.getRawData()[0] >= 0xf8) { ++mi->sync; break; }      // sincronia e segnali di presenza: non sono note
            if (m.isNoteOn()) ++mi->notes; else if (! m.isNoteOff()) ++mi->others;
            if (m.isNoteOn() || m.isController()) mi->last = m;
            mi->collector.addMessageToQueue (m);
            break;
        }
}

MidiOutput* AudioEngine::midiOutput (int index)
{
    if (index < 0 || index >= midiOutInfo.size()) return nullptr;
    auto id = midiOutInfo[index].identifier;
    auto it = midiOuts.find (id);
    if (it != midiOuts.end()) return it->second.get();
    return nullptr;
}

int AudioEngine::getMidiActivity (int track) const
{
    // niente blocco: l'elenco cambia solo su questo stesso thread, e bloccare farebbe saltare l'audio
    return track >= 0 && track < (int) rt.size() ? rt[(size_t) track]->midiActivity.load() : 0;
}

bool AudioEngine::openSecondOutput (String& error)
{
    if (project == nullptr) return false;
    return second.open (project->listenDeviceType, project->listenDeviceName, project->sampleRate, error);
}

//==============================================================================
double AudioEngine::deviceRate() const
{
   #if PALCO_SHOTS
    if (auto* r = getenv ("PALCO_RATE")) return String (r).getDoubleValue();      // prove: scheda finta
   #endif
    if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getCurrentSampleRate();
    return 0.0;
}

int AudioEngine::deviceBlock() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getCurrentBufferSizeSamples();
    return 0;
}

bool AudioEngine::rateMatches() const
{
   #if PEPPEDAW_TEST
    return project != nullptr;
   #endif
    return project != nullptr && std::abs (deviceRate() - project->sampleRate) < 1.0;
}

void AudioEngine::applyProjectRate()
{
    if (project == nullptr) return;
    auto setup = deviceManager.getAudioDeviceSetup();
    if (std::abs (setup.sampleRate - project->sampleRate) < 1.0 && rateMatches()) return;
    setup.sampleRate = project->sampleRate;
    deviceManager.setAudioDeviceSetup (setup, true);
}

int AudioEngine::getXRuns() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        const int x = d->getXRunCount();
        return x < 0 ? -1 : jmax (0, x - xrunBase);
    }
    return -1;
}

void AudioEngine::resetXRuns()
{
    if (auto* d = deviceManager.getCurrentAudioDevice()) xrunBase = jmax (0, d->getXRunCount());
}

String AudioEngine::deviceDescription() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice())
        return d->getTypeName() + ": " + d->getName() + "   " + String (d->getCurrentSampleRate() / 1000.0, 1)
               + " kHz   buffer " + String (d->getCurrentBufferSizeSamples());
    return TR ("Nessuna scheda audio");
}

// per il registro: ingresso e uscita sono la stessa scheda o due diverse?
String AudioEngine::deviceDetails() const
{
    const auto s = deviceManager.getAudioDeviceSetup();
    String t = deviceDescription();
    if (auto* d = deviceManager.getCurrentAudioDevice())
        t << "   ingresso: " << (s.inputDeviceName.isEmpty() ? String ("nessuno") : s.inputDeviceName) << " (" << d->getActiveInputChannels().countNumberOfSetBits() << " canali)"
          << "   uscita: " << (s.outputDeviceName.isEmpty() ? String ("nessuna") : s.outputDeviceName) << " (" << d->getActiveOutputChannels().countNumberOfSetBits() << " canali)"
          << "   ritardo in/out: " << d->getInputLatencyInSamples() << "/" << d->getOutputLatencyInSamples();
    return t;
}

StringArray AudioEngine::getInputNames() const
{
    StringArray out;
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        auto names = d->getInputChannelNames();
        auto active = d->getActiveInputChannels();
        for (int i = 0; i < names.size(); ++i) if (active[i]) out.add (names[i]);
    }
   #if PALCO_SHOTS
    if (out.isEmpty()) for (int i = 0; i < 8; ++i) out.add ("Input " + String (i + 1));
   #endif
    return out;
}

StringArray AudioEngine::getOutputNames() const
{
    StringArray out;
    if (auto* d = deviceManager.getCurrentAudioDevice())
    {
        auto names = d->getOutputChannelNames();
        auto active = d->getActiveOutputChannels();
        for (int i = 0; i < names.size(); ++i) if (active[i]) out.add (names[i]);
    }
   #if PALCO_SHOTS
    if (out.isEmpty()) for (int i = 0; i < 6; ++i) out.add ("Output " + String (i + 1));
   #endif
    return out;
}

bool AudioEngine::getClip (int track) const
{
    // niente blocco: l'elenco cambia solo su questo stesso thread, e bloccare farebbe saltare l'audio
    return track >= 0 && track < (int) rt.size() && rt[(size_t) track]->clip.load();
}

void AudioEngine::resetClip (int track)
{
    // niente blocco: l'elenco cambia solo su questo stesso thread, e bloccare farebbe saltare l'audio
    if (track >= 0 && track < (int) rt.size()) rt[(size_t) track]->clip = false;
}

int AudioEngine::copyRecPeaks (int track, int from, std::vector<float>& dst) const
{
    // niente blocco: l'elenco cambia solo su questo stesso thread, e bloccare farebbe saltare l'audio
    if (track < 0 || track >= (int) rt.size()) return 0;
    auto& tr = *rt[(size_t) track];
    const int n = jmin (tr.recPeakCount.load(), (int) tr.recPeaks.size());
    for (int i = jmax (0, from); i < n; ++i) dst.push_back (tr.recPeaks[(size_t) i]);
    return n;
}

float AudioEngine::getInputLevel (int track) const
{
    // niente blocco: l'elenco cambia solo su questo stesso thread, e bloccare farebbe saltare l'audio
    return track >= 0 && track < (int) rt.size() ? rt[(size_t) track]->level.load() : 0.0f;
}

int AudioEngine::getSignalState (int track) const
{
    if (track < 0 || track >= (int) rt.size()) return 1;
    auto& t = *rt[(size_t) track];
    if (t.quietSec.load() < 2.0f && (t.hadSignal.load() || recording.load())) return t.hadSignal.load() ? 2 : 1;
    return t.hadSignal.load() ? 1 : 0;
}

float AudioEngine::getOutputLevel (int track) const
{
    // niente blocco: l'elenco cambia solo su questo stesso thread, e bloccare farebbe saltare l'audio
    return track >= 0 && track < (int) rt.size() ? rt[(size_t) track]->outLevel.load() : 0.0f;
}

int AudioEngine::countBeatsLeft() const
{
    if (project == nullptr) return 0;
    const auto spb = project->samplesPerBeat();
    return (int) std::ceil ((double) countRemaining.load() / spb);
}

void AudioEngine::setPosition (int64 p)
{
    if (isCounting() || recording.load()) return;
    position.store (jmax ((int64) 0, p));
    const ScopedLock sl (lock);
    for (auto& t : rt) if (t->chain) t->chain->allNotesOff = true;
}

void AudioEngine::fadeOutputs (bool down)
{
    fadeTarget = down ? 0.0f : 1.0f;
    if (down)
        for (int i = 0; i < 100 && fadeGain > 0.001f && deviceRate() > 0; ++i) Thread::sleep (2);
}

//==============================================================================
bool AudioEngine::play()
{
    if (project == nullptr || ! rateMatches()) return false;
    if (! playing.load()) startExam();
    playing = true;
    return true;
}

bool AudioEngine::record()
{
    if (project == nullptr || ! rateMatches() || recording || isCounting()) return false;
    WavAudioFormat wav;
    struct NewRec { int track; std::unique_ptr<AudioFormatWriter::ThreadedWriter> w, wfx; String file, fxFile; bool midi; std::vector<float> peaks; };
    std::vector<NewRec> recs;
    project->audioFolder().createDirectory();
    const int take = ++project->takeCounter;
    const bool bridge = project->mode == Mode::Bridge;

    auto makeWriter = [&] (const File& file, int chans) -> std::unique_ptr<AudioFormatWriter::ThreadedWriter> {
        file.deleteFile();
        std::unique_ptr<OutputStream> os (file.createOutputStream().release());
        if (os == nullptr) return {};
        auto* w = wav.createWriterFor (os.get(), project->sampleRate, (unsigned int) chans, project->bits, {}, 0);
        if (w == nullptr) return {};
        os.release();
        return std::make_unique<AudioFormatWriter::ThreadedWriter> (w, writeThread, 1 << 16);
    };

    for (size_t i = 0; i < project->tracks.size(); ++i)
    {
        auto& t = project->tracks[i];
        if (! t.arm || project->isOff (t)) continue;
        const auto base = File::createLegalFileName (t.name) + "_take" + String (take).paddedLeft ('0', 3);
        NewRec r;
        r.track = (int) i;
        r.midi = t.midi;
        if (t.midi)
        {
            r.file = "MIDI/" + base + ".mid";
            recs.push_back (std::move (r));
            continue;
        }
        if (t.input < 0) continue;
        const int chans = t.stereo ? 2 : 1;
        const bool clean = ! bridge || project->recMode != 1;
        const bool fx = bridge && project->recMode != 0;
        if (clean)
        {
            r.w = makeWriter (project->audioFolder().getChildFile (base + ".wav"), chans);
            if (r.w == nullptr) continue;
            r.file = "Audio/" + base + ".wav";
        }
        if (fx)
        {
            r.wfx = makeWriter (project->audioFolder().getChildFile (base + "_plugin.wav"), chans);
            if (r.wfx != nullptr) r.fxFile = "Audio/" + base + "_plugin.wav";
            if (! clean) { r.w = std::move (r.wfx); r.file = r.fxFile; r.fxFile = {}; }
        }
        if (r.w == nullptr) continue;
        // spazio per l'anteprima: fino a 3 ore di registrazione
        r.peaks.assign ((size_t) (project->sampleRate * 3 * 3600 / peakStep), 0.0f);
        recs.push_back (std::move (r));
    }
    if (recs.empty()) return false;
    Diag::log ("Registrazione avviata: " + String ((int) recs.size()) + " tracce");
    const auto countSamples = (int64) std::llround (project->countInBeats() * project->samplesPerBeat());
    {
        const ScopedLock sl (lock);
        for (auto& r : recs)
        {
            auto idx = (size_t) r.track;
            if (idx >= rt.size()) continue;
            auto& tr = *rt[idx];
            tr.recorded = 0;
            tr.recFile = r.file;
            tr.recFxFile = r.fxFile;
            if (r.midi)
            {
                tr.midiRec.clear();
                tr.midiRec.reserve (100000);
                tr.recordingMidi = true;
            }
            else
            {
                tr.writer = std::move (r.w);
                tr.writerFx = std::move (r.wfx);
                tr.recPeaks.swap (r.peaks);
                tr.recPeakCount = 0;
                tr.accPeak = 0.0f; tr.accN = 0;
            }
        }
        clickEnv = 0.0f;
        if (countSamples > 0)
        {
            countTotal = countSamples;
            countRemaining = countSamples;
            playing = false;
        }
        else startRecordingNow();
    }
    return true;
}

void AudioEngine::startRecordingNow()
{
    recordStart = position.load();
    for (auto& t : rt) { t->hadSignal = false; t->quietSec = 0.0f; }     // la spia riparte: conta quello che si registra ora
    recording = true;
    playing = true;
}

void AudioEngine::stop()
{
    struct Done { int track; std::unique_ptr<AudioFormatWriter::ThreadedWriter> w, wfx; int64 len; String file, fxFile;
                  bool midi; std::vector<std::pair<int64, MidiMessage>> ev; };
    std::vector<Done> done;
    int64 start = 0;
    {
        const ScopedLock sl (lock);
        const bool wasRec = recording.load() || countRemaining.load() > 0;
        recording = false;
        playing = false;
        countRemaining = 0;
        start = recordStart;
        for (size_t i = 0; i < rt.size(); ++i)
        {
            auto& tr = *rt[i];
            if (tr.chain) tr.chain->allNotesOff = true;
            if (tr.writer != nullptr)
                done.push_back ({ (int) i, std::move (tr.writer), std::move (tr.writerFx), tr.recorded, tr.recFile, tr.recFxFile, false, {} });
            else if (tr.recordingMidi)
            {
                tr.recordingMidi = false;
                done.push_back ({ (int) i, nullptr, nullptr, wasRec ? tr.recorded : 0, tr.recFile, {}, true, std::move (tr.midiRec) });
            }
        }
    }
    endExam ("play");
    if (done.empty() || project == nullptr) return;
    Diag::log ("Registrazione fermata");
    bool added = false;
    for (auto& d : done)
    {
        d.w.reset();   // svuota il buffer e chiude il file
        d.wfx.reset();
        if (d.track >= (int) project->tracks.size()) continue;
        if (d.midi)
        {
            if (d.len <= 0 || d.ev.empty()) continue;
            project->midiFolder().createDirectory();
            if (saveMidiFile (project->folder.getChildFile (d.file), d.ev, project->sampleRate, project->bpm, project->sigNum, project->sigDen))
            {
                Clip c; c.file = d.file; c.start = start; c.length = d.len; c.midi = true;
                project->tracks[(size_t) d.track].clips.push_back (c);
                added = true;
            }
            continue;
        }
        if (d.len > 0)
        {
            Clip c; c.file = d.file; c.fxFile = d.fxFile; c.start = start; c.length = d.len;
            project->tracks[(size_t) d.track].clips.push_back (c);
            added = true;
        }
        else
        {
            project->folder.getChildFile (d.file).deleteFile();
            if (d.fxFile.isNotEmpty()) project->folder.getChildFile (d.fxFile).deleteFile();
        }
    }
    if (added) { project->dirty = true; backupProject(); rebuild(); newRecordings = true; }
}

//==============================================================================
void AudioEngine::beginExport()
{
    exporting = true;
    while (inCallback.load()) Thread::sleep (1);
   #if ! PALCO_STUDIO_FREE
    // un suono NAM ancora in caricamento uscirebbe muto
    for (auto& c : chains) for (auto& p : c->slot) if (auto* a = dynamic_cast<OurAmp*> (p.get())) a->waitReady (8000); else if (auto* f = dynamic_cast<OurSf2*> (p.get())) f->waitReady (60000);
   #endif
    const ScopedLock sl (lock);
    for (auto& t : rt)
    {
        for (auto& c : t->clips) c->reader->setReadTimeout (5000);
        if (t->chain) t->chain->allNotesOff = true;
    }
    startExam();
}


void AudioEngine::setAudition (std::shared_ptr<Audition> a)
{
    const ScopedLock sl (lock);
    if (audition == nullptr) auditionPos = 0;
    std::swap (audition, a);        // quello vecchio si libera qui, fuori dal thread audio
}

// Esame del suono: parte con il play e con l'esportazione, il risultato va nel registro
void AudioEngine::startExam()
{
    for (auto& c : chains)
    {
        const SpinLock::ScopedLockType sl (c->lock);
        for (auto& x : c->exam) x = {};
    }
    mixExam = {};
    exportPeak = 0.0;
    examXruns = getXRuns();
    examOn = true;
}

void AudioEngine::endExam (const String& what)
{
    if (! examOn.exchange (false) || project == nullptr) return;
    StringArray lines;
    for (size_t t = 0; t < chains.size() && t < project->tracks.size(); ++t)
        for (int s = 0; s < kSlots; ++s)
        {
            PluginExam x;
            {
                const SpinLock::ScopedLockType sl (chains[t]->lock);
                if (chains[t]->slot[(size_t) s] == nullptr) continue;
                x = chains[t]->exam[(size_t) s];
            }
            if (x.blocks < 100) continue;       // spento o provato per un attimo
            lines.add ("   " + project->tracks[t].name + ", " + project->tracks[t].plugins[(size_t) s].activeName() + ": " + x.describe());
        }
    const bool exported = mixExam.blocks > 0;
    if (lines.isEmpty() && ! exported) return;
    Diag::log ("Esame del suono (" + what + "), blocco " + String (curBlock) + ", " + String (curRate, 0) + " Hz, progetto " + String (project->sampleRate, 0)
               + " Hz" + (exported ? String() : ", picchi della scheda durante il play: " + String (jmax (0, getXRuns() - examXruns))));
    for (auto& l : lines) Diag::log (l);
    if (exported) Diag::log ("   Mix finale: regolarita " + String (mixExam.worst(), 2) + ", livello massimo " + String (Decibels::gainToDecibels (exportPeak), 1) + " dB"
                             + (exportPeak > 1.0 ? "  <<< SUPERA LO ZERO: abbassare il master" : ""));
}

void AudioEngine::endExport()
{
    endExam ("esportazione");
    {
        const ScopedLock sl (lock);
        for (auto& t : rt)
        {
            for (auto& c : t->clips) c->reader->setReadTimeout (0);
            if (t->chain) t->chain->allNotesOff = true;
        }
    }
    exporting = false;
}

void AudioEngine::renderOffline (int64 pos, int n, AudioBuffer<float>& master)
{
    const ScopedLock sl (lock);
    trackMidi.clear();
    midiValid = false;
    // mai blocchi piu lunghi di quelli per cui i plugin sono stati preparati: come quando si suona
    const int step = jmax (16, curBlock);
    for (int done = 0; done < n; done += step)
    {
        const int len = jmin (step, n - done);
        trackMidi.clear();
        renderTracks (nullptr, 0, nullptr, 0, len, 0, pos + done, true, false, true, masterBuf, listenBuf);
        // Bridge: il mix esportato e quello del riascolto
        auto& from = project->mode == Mode::Bridge ? listenBuf : masterBuf;
        for (int c = 0; c < 2; ++c) master.copyFrom (c, done, from, c, 0, len);
        if (len == curBlock) mixExam.add (from.getReadPointer (0), len);
        exportPeak = jmax (exportPeak, (double) from.getMagnitude (0, len));
    }
}

void AudioEngine::renderTap (int64 pos, int n, Tap& t)
{
    const ScopedLock sl (lock);
    midiValid = false;
    const int step = jmax (16, curBlock);
    for (size_t i = 0; i < rt.size(); ++i) rt[i]->tapIndex = (int) i;
    tap = &t;
    for (int done = 0; done < n; done += step)
    {
        const int len = jmin (step, n - done);
        trackMidi.clear();
        tapAt = done;
        renderTracks (nullptr, 0, nullptr, 0, len, 0, pos + done, true, false, true, masterBuf, listenBuf);
    }
    tap = nullptr;
}

void AudioEngine::resetPlugins()
{
    for (auto& c : chains)
    {
        const SpinLock::ScopedLockType sl (c->lock);
        c->allNotesOff = true;
        c->eq.reset();
        for (auto& p : c->slot) if (p != nullptr) { const ScopedLock pl (p->getCallbackLock()); p->reset(); }
    }
}

void AudioEngine::audioDeviceAboutToStart (AudioIODevice* d)
{
    curRate = d->getCurrentSampleRate();
    curBlock = jmax (16, d->getCurrentBufferSizeSamples());
    xrunBase = jmax (0, d->getXRunCount());
    const int size = jmax (4096, curBlock * 2);
    for (auto* b : { &trackBuf, &masterBuf, &listenBuf, &clipBuf, &tmpBuf, &dryBuf }) b->setSize (2, size, false, false, true);
    clickBuf.setSize (1, size, false, false, true);
    fakeBuf.setSize (2, size, false, false, true);
    stats.last = 0;
    pluginBuf.setSize (128, size, false, false, true);
    for (auto& b : fxIn) b.setSize (2, size, false, false, true);
    trackMidi.ensureSize (4096);
    {
        const ScopedLock ml (midiLock);
        for (auto& m : midiIns) m->collector.reset (curRate);
    }
    for (auto& c : chains)
    {
        const SpinLock::ScopedLockType sl (c->lock);
        for (auto& p : c->slot)
            if (p != nullptr) { p->releaseResources(); p->setRateAndBufferSizeDetails (curRate, curBlock); p->prepareToPlay (curRate, curBlock); }
    }
}

// segnale finto simile a voce e strumenti: tono che scivola, rumore e pause
void AudioEngine::fillFake (int n)
{
    auto* a = fakeBuf.getWritePointer (0);
    auto* b = fakeBuf.getWritePointer (1);
    for (int i = 0; i < n; ++i)
    {
        if (++fakePos >= (int) (curRate * 4.0)) fakePos = 0;
        const float t = (float) fakePos / (float) (curRate * 4.0);
        const float env = t < 0.8f ? 1.0f - t : 0.0f;
        fakePhase += (float) ((120.0 + 900.0 * t) / curRate);
        if (fakePhase >= 1.0f) fakePhase -= 1.0f;
        fakeSeed = fakeSeed * 1664525u + 1013904223u;
        const float noise = (float) (int) fakeSeed * (1.0f / 2147483648.0f);
        const float tri = 4.0f * std::abs (fakePhase - 0.5f) - 1.0f;
        a[i] = env * (0.25f * tri + 0.06f * noise);
        b[i] = env * (0.2f * tri - 0.08f * noise);
    }
}

// clic del metronomo: accento sul primo battito, nei tempi composti (6/8, 9/8, 12/8) anche ogni 3
void AudioEngine::addClicks (float* dst, int n, int64 startSample)
{
    if (project == nullptr) return;
    const double spb = project->samplesPerBeat();
    const float vol = dbToGain (project->metroDb);
    const float decay = std::exp (-1.0f / (0.02f * (float) project->sampleRate));
    const bool compound = project->sigDen == 8 && project->sigNum % 3 == 0 && project->sigNum > 3;
    for (int i = 0; i < n; ++i)
    {
        const int64 s = startSample + i;
        const int64 beat = (int64) std::floor ((double) s / spb);
        const int64 prev = (int64) std::floor ((double) (s - 1) / spb);
        if (s == 0 || beat != prev)
        {
            const int inBar = (int) (beat % project->sigNum);
            clickFreq = inBar == 0 ? 1800.0f : (compound && inBar % 3 == 0 ? 1450.0f : 1100.0f);
            clickEnv = 1.0f;
            clickPhase = 0.0f;
        }
        if (clickEnv > 0.0005f)
        {
            dst[i] += std::sin (clickPhase) * clickEnv * vol * 0.7f;
            clickPhase += 2.0f * MathConstants<float>::pi * clickFreq / (float) project->sampleRate;
            clickEnv *= decay;
        }
    }
}

// riproduce un clip audio nel blocco [pos, pos+n) con dissolvenze
void AudioEngine::renderClip (ClipRt& c, int64 pos, int n, float* l, float* r)
{
    const int64 s = jmax (pos, c.start), e = jmin (pos + n, c.start + c.length);
    if (e <= s) return;
    const int len = (int) (e - s), off = (int) (s - pos);
    clipBuf.clear (0, len);
    c.reader->read (&clipBuf, 0, len, s - c.start + c.offset, true, c.channels > 1);
    float* cl = clipBuf.getWritePointer (0);
    float* cr = clipBuf.getWritePointer (1);
    if (c.channels == 1) FloatVectorOperations::copy (cr, cl, len);
    if (c.gain != 1.0f) { FloatVectorOperations::multiply (cl, c.gain, len); FloatVectorOperations::multiply (cr, c.gain, len); }

    // dissolvenze in entrata e in uscita (e brevissime ai bordi, contro i clic)
    const int64 fin = jmax ((int64) 32, c.fadeIn), fout = jmax ((int64) 32, c.fadeOut);
    const int64 t0 = s - c.start;
    if (t0 < fin || c.length - (t0 + len) < fout)
        for (int i = 0; i < len; ++i)
        {
            const int64 t = t0 + i;
            float g = 1.0f;
            if (t < fin) g = (float) t / (float) fin;
            if (c.length - t < fout) g = jmin (g, (float) (c.length - t) / (float) fout);
            cl[i] *= g; cr[i] *= g;
        }

    // loop: dissolvenza breve vicino ai punti di ritorno
    if (project->loopOn && project->loopEnd > project->loopStart && ! recording.load())
    {
        const int64 fade = (int64) (project->sampleRate * 0.008);
        for (int i = 0; i < len; ++i)
        {
            const int64 p = s + i;
            float g = 1.0f;
            if (p < project->loopStart + fade && p >= project->loopStart) g = (float) (p - project->loopStart) / (float) fade;
            if (p > project->loopEnd - fade && p < project->loopEnd) g = jmin (g, (float) (project->loopEnd - p) / (float) fade);
            cl[i] *= g; cr[i] *= g;
        }
    }
    FloatVectorOperations::add (l + off, cl, len);
    FloatVectorOperations::add (r + off, cr, len);
}

// numeri impossibili (NaN, infinito o oltre 120 dB): un plugin che sbaglia non deve ammutolire tutta l'uscita
static bool isBad (const float* x, int n)
{
    uint32 worst = 0;
    for (int i = 0; i < n; ++i)
    {
        uint32 b;
        std::memcpy (&b, x + i, 4);
        b &= 0x7fffffffu;
        worst = b > worst ? b : worst;
    }
    return worst >= 0x49742400u;      // 1000000.0f
}

// catena: INGRESSO -> (EQ) -> 1 -> 2 -> 3 -> 4 -> USCITA, l'EQ puo stare in qualsiasi punto
void AudioEngine::runChain (TrackRt& tr, int n, MidiBuffer& midi)
{
    if (tr.chain == nullptr) return;
    auto& ch = *tr.chain;
    const SpinLock::ScopedTryLockType cl (ch.lock);
    if (! cl.isLocked()) return;
    if (ch.allNotesOff.exchange (false))
        for (int c = 1; c <= 16; ++c) { midi.addEvent (MidiMessage::allNotesOff (c), 0); midi.addEvent (MidiMessage::allSoundOff (c), 0); }
   #if ! PALCO_STUDIO_FREE
    // i nostri plugin MIDI lavorano prima degli strumenti, in qualunque posto della catena li si metta
    if (tr.midi.load())
        for (int s = 0; s < kSlots; ++s)
            if (auto* p = ch.slot[(size_t) s].get(); p != nullptr && p->isMidiEffect())
                if (auto* m = dynamic_cast<OurMidi*> (p)) m->notes (midi, n, ch.bypass[(size_t) s].load());
   #endif
    const int eqPos = ch.eqPos.load();
    float* l = trackBuf.getWritePointer (0);
    float* r = trackBuf.getWritePointer (1);
    for (int s = 0; s <= kSlots; ++s)
    {
        if (eqPos == s && ! (tap != nullptr && tap->noEq[(size_t) tr.tapIndex]))
        {
            ch.eq.process (l, r, n);
            if (isBad (l, n) || isBad (r, n)) { FloatVectorOperations::clear (l, n); FloatVectorOperations::clear (r, n); ch.eq.reset(); ++tr.badAudio; }
        }
        if (s == kSlots) break;
        auto* p = ch.slot[(size_t) s].get();
        if (p == nullptr) continue;
        if (tap != nullptr && tap->noSlot[(size_t) tr.tapIndex][(size_t) s]) continue;
       #if ! PALCO_STUDIO_FREE
        if (p->isMidiEffect() && dynamic_cast<OurMidi*> (p) != nullptr) continue;
       #endif
        // bypass con dissolvenza di 10 ms: niente clic anche suonando
        float& mx = ch.mix[(size_t) s];
        const float target = ch.bypass[(size_t) s].load() ? 0.0f : 1.0f;
        if (mx == 0.0f && target == 0.0f) continue;
        const bool fading = mx != target;
        if (fading) { dryBuf.copyFrom (0, 0, l, n); dryBuf.copyFrom (1, 0, r, n); }
        const int need = jmax (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels());
        if (need > pluginBuf.getNumChannels()) continue;   // plugin con troppi canali: meglio muto che un crash
        const int chs = jmax (1, need);
        const bool monoPlug = jmax (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()) == 1;
        if (monoPlug)
        {
            // plugin mono: riceve la somma
            FloatVectorOperations::add (l, r, n);
            FloatVectorOperations::multiply (l, 0.5f, n);
        }
        pluginBuf.clear (0, n);
        pluginBuf.copyFrom (0, 0, l, n);
        if (chs > 1) pluginBuf.copyFrom (1, 0, r, n);
        AudioBuffer<float> view (pluginBuf.getArrayOfWritePointers(), chs, n);
        {
            const ScopedLock pl (p->getCallbackLock());
            Diag::audioSpot() = ch.spot[(size_t) s];
            const bool look = examOn.load (std::memory_order_relaxed) && n == curBlock;
            const bool timed = look || stats.on.load (std::memory_order_relaxed);
            if (look) ch.exam[(size_t) s].in.add (pluginBuf.getReadPointer (0), n);
            const int64 t0 = timed ? Time::getHighResolutionTicks() : 0;
            if (! p->isSuspended()) p->processBlock (view, midi);
            if (timed)
            {
                const int64 dt = Time::getHighResolutionTicks() - t0;
                ch.ticks[(size_t) s] += dt;
                if (look)
                {
                    ch.exam[(size_t) s].time (Time::highResolutionTicksToSeconds (dt) * 1000.0, 1000.0 * n / jmax (1.0, curRate));
                    ch.exam[(size_t) s].out.add (pluginBuf.getReadPointer (0), n);
                }
            }
            Diag::audioSpot() = nullptr;
        }
        if (isBad (pluginBuf.getReadPointer (0), n) || (chs > 1 && isBad (pluginBuf.getReadPointer (1), n)))
        {
            // silenzio per questo blocco e il plugin riparte da zero (al piu dieci volte al secondo)
            pluginBuf.clear (0, n);
            const int every = jmax (1, (int) (curRate * 0.1 / n));
            if (ch.bad[(size_t) s]++ % every == 0)
            {
                const ScopedLock pl (p->getCallbackLock());
                p->reset();
            }
        }
        FloatVectorOperations::copy (l, pluginBuf.getReadPointer (0), n);
        FloatVectorOperations::copy (r, pluginBuf.getReadPointer (chs > 1 ? 1 : 0), n);
        if (fading)
        {
            const float step = 1.0f / (0.01f * (float) curRate);
            const float* dl = dryBuf.getReadPointer (0);
            const float* dr = dryBuf.getReadPointer (1);
            for (int i = 0; i < n; ++i)
            {
                mx = target > mx ? jmin (target, mx + step) : jmax (target, mx - step);
                l[i] = dl[i] + (l[i] - dl[i]) * mx;
                r[i] = dr[i] + (r[i] - dr[i]) * mx;
            }
        }
    }
}

static void rampAdd (float* dst, const float* src, float g0, float g1, int n)
{
    if (std::abs (g1 - g0) < 1e-6f) { if (g1 != 0.0f) FloatVectorOperations::addWithMultiply (dst, src, g1, n); return; }
    const float step = (g1 - g0) / (float) n;
    float g = g0;
    for (int i = 0; i < n; ++i) { dst[i] += src[i] * g; g += step; }
}

void AudioEngine::updateClock (int64 pos, bool play, bool rec)
{
    const double quarter = project->sampleRate * 60.0 / jmax (1.0, project->bpm);     // campioni in un quarto
    const double ppq = (double) pos / quarter, bar = project->barSamples() / quarter;
    auto& c = clock.info;
    c.setTimeInSamples (pos);
    c.setTimeInSeconds ((double) pos / project->sampleRate);
    c.setBpm (project->bpm);
    c.setTimeSignature (AudioPlayHead::TimeSignature { project->sigNum, project->sigDen });
    c.setPpqPosition (ppq);
    if (bar > 0.0)
    {
        const double b = std::floor (ppq / bar);
        c.setPpqPositionOfLastBarStart (b * bar);
        c.setBarCount ((int64) b);
    }
    c.setIsPlaying (play);
    c.setIsRecording (play && rec);
}

void AudioEngine::renderTracks (const float* const* in, int numIn, float* const* out, int numOut, int n, int midiOffset,
                                int64 pos, bool play, bool rec, bool offline, AudioBuffer<float>& master, AudioBuffer<float>& listen)
{
    master.clear (0, n);
    listen.clear (0, n);
    updateClock (pos, play, rec);
    const Mode mode = project->mode;
    const bool bridge = mode == Mode::Bridge, rehearsal = mode == Mode::Rehearsal, studio = mode == Mode::Studio;
    const bool check = bridge && soundcheck.load() && play;
    bool anySolo = false;
    for (auto& t : rt) if (t->solo.load()) { anySolo = true; break; }
    std::array<float, maxOutChannels> chanPeak {};
    for (auto& b : fxIn) b.clear (0, n);
    bool monoReady = false;
    if (! offline)
        if (const auto q = previewReq.exchange (0))
        {
            // la nota di prima si chiude subito
            if (pvTrack >= 0 && pvTrack < (int) rt.size()) rt[(size_t) pvTrack]->previewOff = pvNote + 1;
            pvTrack = (int) (q >> 20) - 1; pvCh = (int) ((q >> 16) & 15); if (pvCh == 0) pvCh = 16;
            pvNote = (int) ((q >> 8) & 127); pvVel = (uint8) (q & 127);
            pvStart = pvLeft = (int) (curRate * 0.25);
        }

    // prima le tracce, poi gli effetti condivisi (che ricevono le mandate)
    for (int pass = 0; pass < 2; ++pass)
    for (auto& trp : rt)
    {
        auto& tr = *trp;
        if (tr.fxBus != (pass == 1)) continue;
        if (tr.off.load()) { tr.level = 0.0f; tr.outLevel = 0.0f; tr.firstBlock = true; continue; }
        if (tap != nullptr && ! tr.fxBus && ! (tap->from >= 0 ? tr.tapIndex == tap->from : tap->want[(size_t) tr.tapIndex])) continue;
        if (tap != nullptr && tr.fxBus && tap->from == -1) continue;
        monoReady = false;
        const bool isMidi = tr.midi.load();
        const int inp = tr.input.load();
        const float* srcL = (! offline && ! isMidi && in != nullptr && inp >= 0 && inp < numIn) ? in[inp] : nullptr;
        const float* srcR = srcL;
        if (srcL != nullptr && tr.stereo.load() && inp + 1 < numIn && in[inp + 1] != nullptr) srcR = in[inp + 1];

        float peak = 0.0f;
        if (srcL != nullptr)
        {
            auto rng = FloatVectorOperations::findMinAndMax (srcL, n);
            peak = jmax (std::abs (rng.getStart()), std::abs (rng.getEnd()));
            if (srcR != srcL)
            {
                auto r2 = FloatVectorOperations::findMinAndMax (srcR, n);
                peak = jmax (peak, std::abs (r2.getStart()), std::abs (r2.getEnd()));
            }
            if (peak >= 0.999f) tr.clip = true;
        }

        // MIDI in arrivo per questa traccia
        trackMidi.clear();
        if (isMidi && ! offline && midiValid)
        {
            const int dev = tr.midiDev.load(), wantCh = tr.midiCh.load();
            for (int d = 0; d < (int) midiIns.size(); ++d)
            {
                if (dev >= 0 && dev != d) continue;
                if (dev == -2) break;
                for (const auto meta : midiIns[(size_t) d]->block)
                {
                    if (meta.samplePosition < midiOffset || meta.samplePosition >= midiOffset + n) continue;
                    auto m = meta.getMessage();
                    if (wantCh > 0 && m.getChannel() != 0 && m.getChannel() != wantCh) continue;
                    trackMidi.addEvent (m, meta.samplePosition - midiOffset);
                    if (m.isNoteOn()) peak = jmax (peak, m.getFloatVelocity());
                    if (rec && tr.recordingMidi && tr.midiRec.size() < tr.midiRec.capacity())
                        tr.midiRec.emplace_back (pos - recordStart + meta.samplePosition - midiOffset, m);
                }
            }
            if (! trackMidi.isEmpty()) ++tr.midiActivity;
        }
        if (tr.previewOff > 0) { for (int c = 1; c <= 16; ++c) trackMidi.addEvent (MidiMessage::noteOff (c, tr.previewOff - 1), 0); tr.previewOff = 0; }
        if (isMidi && ! offline && &tr == rt[(size_t) jlimit (0, (int) rt.size() - 1, pvTrack)].get() && pvTrack >= 0)
        {
            if (pvLeft == pvStart) trackMidi.addEvent (MidiMessage::noteOn (pvCh, pvNote, pvVel), 0);
            pvLeft -= n;
            if (pvLeft <= 0) { trackMidi.addEvent (MidiMessage::noteOff (pvCh, pvNote), n - 1); pvTrack = -1; }
        }
        tr.level = jmax (peak, tr.level.load() * 0.85f);
        if (! offline)
        {
            if (peak > 0.002f) { tr.hadSignal = true; tr.quietSec = 0.0f; }      // -54 dB: sopra il fruscio di un ingresso vuoto
            else tr.quietSec = tr.quietSec.load() + (float) (n / jmax (1.0, curRate));
        }

        // registrazione pulita (prima dei plugin)
        if (rec && srcL != nullptr && tr.writer != nullptr && ! (bridge && project->recMode == 1))
        {
            const float* d[2] = { srcL, srcR };
            tr.writer->write (d, n);
        }
        // anteprima: un picco ogni peakStep campioni (spazio gia riservato, niente allocazioni qui)
        if (rec && srcL != nullptr && tr.writer != nullptr && ! tr.recPeaks.empty())
        {
            int i = 0;
            while (i < n)
            {
                const int take = jmin (n - i, peakStep - tr.accN);
                auto a = FloatVectorOperations::findMinAndMax (srcL + i, take);
                float pk = jmax (std::abs (a.getStart()), std::abs (a.getEnd()));
                if (srcR != srcL) { auto b = FloatVectorOperations::findMinAndMax (srcR + i, take); pk = jmax (pk, std::abs (b.getStart()), std::abs (b.getEnd())); }
                tr.accPeak = jmax (tr.accPeak, pk);
                tr.accN += take;
                i += take;
                if (tr.accN >= peakStep)
                {
                    const int c = tr.recPeakCount.load();
                    if (c < (int) tr.recPeaks.size()) { tr.recPeaks[(size_t) c] = tr.accPeak; tr.recPeakCount = c + 1; }
                    tr.accPeak = 0.0f; tr.accN = 0;
                }
            }
        }
        if (rec && (tr.writer != nullptr || tr.recordingMidi)) tr.recorded += n;

        // sorgenti della traccia
        trackBuf.clear (0, n);
        float* l = trackBuf.getWritePointer (0);
        float* r = trackBuf.getWritePointer (1);
        const bool soloed = tr.solo.load(), muted = tr.mute.load();
        const bool silencedBySolo = anySolo && ! soloed && ! tr.fxBus;   // gli effetti non si zittiscono col Solo

        bool liveIn = false, clipsIn = false;
        if (bridge)
        {
            if (check)
            {
                // soundcheck virtuale: le registrazioni entrano nei plugin al posto del microfono
                const bool playThis = ! (silencedBySolo && project->soundcheckOthers == 1);
                clipsIn = playThis;
                liveIn = ! playThis;
            }
            else liveIn = true;
        }
        else
        {
            liveIn = tr.monitor.load() && ! (play && project->silenceLiveOnPlay);
            clipsIn = play;
        }

        if (clipsIn)
        {
            for (auto& cp : tr.clips) renderClip (*cp, pos, n, l, r);
            for (auto& mc : tr.midiClips)
            {
                const int64 s = jmax (pos, mc->start), e = jmin (pos + n, mc->start + mc->length);
                if (e <= s) continue;
                const double from = (double) (s - mc->start + mc->offset), to = (double) (e - mc->start + mc->offset);
                for (int k = mc->seq.getNextIndexAtTime (from); k < mc->seq.getNumEvents(); ++k)
                {
                    auto* ev = mc->seq.getEventPointer (k);
                    if (ev->message.getTimeStamp() >= to) break;
                    trackMidi.addEvent (ev->message, (int) (mc->start - mc->offset + (int64) ev->message.getTimeStamp() - pos));
                }
                // fine del clip: chiude le note
                if (mc->start + mc->length > pos && mc->start + mc->length <= pos + n)
                    for (int c = 1; c <= 16; ++c) trackMidi.addEvent (MidiMessage::allNotesOff (c), (int) jmax ((int64) 0, mc->start + mc->length - pos - 1));
            }
        }
        if (tr.fxBus && tr.fxSlot >= 0 && tr.fxSlot < (int) fxIn.size())
        {
            FloatVectorOperations::add (l, fxIn[(size_t) tr.fxSlot].getReadPointer (0), n);
            FloatVectorOperations::add (r, fxIn[(size_t) tr.fxSlot].getReadPointer (1), n);
        }
        if (liveIn && srcL != nullptr)
        {
            FloatVectorOperations::add (l, srcL, n);
            FloatVectorOperations::add (r, srcR, n);
        }

        // Bridge: il riascolto delle registrazioni va all'ascolto, senza plugin
        if (bridge && play && ! check && ! muted && ! silencedBySolo)
        {
            const float g = tr.gain.load();
            const float ang = (tr.pan.load() + 1.0f) * MathConstants<float>::pi * 0.25f;
            const float gl = g * std::cos (ang) * MathConstants<float>::sqrt2, gr = g * std::sin (ang) * MathConstants<float>::sqrt2;
            tmpBuf.clear (0, n);
            for (auto& cp : tr.clips) renderClip (*cp, pos, n, tmpBuf.getWritePointer (0), tmpBuf.getWritePointer (1));
            listen.addFrom (0, 0, tmpBuf, 0, 0, n, gl);
            listen.addFrom (1, 0, tmpBuf, 1, 0, n, gr);
        }

        runChain (tr, n, trackMidi);
        if (studio && tr.wide.active() && ! (tap != nullptr && tap->noWide[(size_t) tr.tapIndex])) tr.wide.process (l, r, n);
        if (tap != nullptr)
        {
            if (tap->from == -1 || tr.fxBus) for (int ch = 0; ch < 2; ++ch) tap->out[(size_t) tr.tapIndex].copyFrom (ch, tapAt, trackBuf, ch, 0, n);
            else for (auto& sd : tr.sends)                       // mandata piena: quanta usarne lo decide l'app
                if (sd.fxSlot >= 0 && sd.fxSlot < (int) fxIn.size()) for (int ch = 0; ch < 2; ++ch) fxIn[(size_t) sd.fxSlot].addFrom (ch, 0, trackBuf, ch, 0, n, tap->from >= 0 ? 1.0f : tr.mute.load() ? 0.0f : sd.gain * (sd.pre ? 1.0f : tr.gain.load()));
            continue;
        }

        // uscita MIDI esterna
        if (isMidi && ! offline && ! trackMidi.isEmpty())
            if (auto* mo = midiOutput (tr.midiOut.load()))
                mo->sendBlockOfMessages (trackMidi, Time::getMillisecondCounterHiRes(), curRate);

        // registrazione con i plugin (Bridge)
        if (rec && bridge && project->recMode != 0)
        {
            auto* w = project->recMode == 1 ? tr.writer.get() : tr.writerFx.get();
            if (w != nullptr && srcL != nullptr)
            {
                const float* d[2] = { l, r };
                w->write (d, n);
            }
        }

        // mute e solo: nel Bridge valgono per il riascolto e il soundcheck, non per il dal vivo
        bool silent = muted || silencedBySolo;
        if (bridge && ! check) silent = false;
        if (bridge && check && silencedBySolo && project->soundcheckOthers == 1) silent = muted;
        if (silent)
        {
            tr.outLevel = tr.outLevel.load() * 0.85f;
            tr.lastL = tr.lastR = tr.lastRet = 0.0f;
            tr.lastSend.fill (0.0f);
            continue;
        }

        // mandate agli effetti condivisi (PRE = prima del volume della traccia)
        for (auto& sd : tr.sends)
        {
            if (sd.fxSlot < 0 || sd.fxSlot >= (int) fxIn.size()) continue;
            const float g1 = sd.gain * (sd.pre ? 1.0f : tr.gain.load()), g0 = tr.firstBlock ? g1 : sd.last;
            sd.last = g1;
            rampAdd (fxIn[(size_t) sd.fxSlot].getWritePointer (0), l, g0, g1, n);
            rampAdd (fxIn[(size_t) sd.fxSlot].getWritePointer (1), r, g0, g1, n);
        }

        if (bridge)
        {
            // ritorno al mixer: In N -> catena -> livello ritorno -> Out N
            const float g1 = tr.ret.load(), g0 = tr.firstBlock ? g1 : tr.lastRet;
            tr.lastRet = g1;
            const int o = tr.output.load();
            float pk = jmax (FloatVectorOperations::findMaximum (l, n), -FloatVectorOperations::findMinimum (l, n)) * g1;
            tr.outLevel = jmax (pk, tr.outLevel.load() * 0.85f);
            if (out != nullptr && o >= 0 && o < numOut && out[o] != nullptr)
            {
                if (tr.stereo.load() && o + 1 < numOut && out[o + 1] != nullptr)
                {
                    rampAdd (out[o], l, g0, g1, n);
                    rampAdd (out[o + 1], r, g0, g1, n);
                }
                else
                {
                    rampAdd (out[o], l, g0 * 0.5f, g1 * 0.5f, n);
                    rampAdd (out[o], r, g0 * 0.5f, g1 * 0.5f, n);
                }
                if (o < maxOutChannels) chanPeak[(size_t) o] = jmax (chanPeak[(size_t) o], pk);
            }
        }
        else if (rehearsal)
        {
            // volume della traccia, poi una manopola per ogni uscita controllata
            const float tg = tr.gain.load();
            float pk = jmax (trackBuf.getMagnitude (0, 0, n), trackBuf.getMagnitude (1, 0, n)) * tg;
            tr.outLevel = jmax (pk, tr.outLevel.load() * 0.85f);
            if (out == nullptr)
            {
                // esportazione del mix: la sala diventa un mix stereo
                master.addFrom (0, 0, trackBuf, 0, 0, n, tg);
                master.addFrom (1, 0, trackBuf, 1, 0, n, tg);
            }
            for (int c = 0; c < jmin (numOut, maxOutChannels) && out != nullptr; ++c)
            {
                const int cm = chanMode[(size_t) c];
                const float g1 = cm == 0 ? 0.0f : tr.send[(size_t) c].load() * tg, g0 = tr.firstBlock ? g1 : tr.lastSend[(size_t) c];
                tr.lastSend[(size_t) c] = g1;
                if ((g0 == 0.0f && g1 == 0.0f) || out[c] == nullptr) continue;
                const float* src = l;
                if (cm == 2) src = r;
                if (cm == 3)
                {
                    if (! monoReady)
                    {
                        tmpBuf.copyFrom (0, 0, l, n, 0.5f);
                        tmpBuf.addFrom (0, 0, r, n, 0.5f);
                        monoReady = true;
                    }
                    src = tmpBuf.getReadPointer (0);
                }
                rampAdd (out[c], src, g0, g1, n);
            }
        }
        else
        {
            // Studio: volume e pan, poi master o uscita diretta
            const float g = tr.gain.load();
            const float ang = (tr.pan.load() + 1.0f) * MathConstants<float>::pi * 0.25f;
            const float gl = g * std::cos (ang) * MathConstants<float>::sqrt2, gr = g * std::sin (ang) * MathConstants<float>::sqrt2;
            const float l0 = tr.firstBlock ? gl : tr.lastL, r0 = tr.firstBlock ? gr : tr.lastR;
            tr.lastL = gl; tr.lastR = gr;
            const int o = project->homeMode == Mode::Studio ? tr.output.load() : -1;   // provino: tutto al master
            const bool toMaster = o < 0 || tr.toMaster.load();
            if (toMaster)
            {
                rampAdd (master.getWritePointer (0), l, l0, gl, n);
                rampAdd (master.getWritePointer (1), r, r0, gr, n);
            }
            if (o >= 0 && out != nullptr && o < numOut && out[o] != nullptr)
            {
                // uscita diretta: mono, dopo plugin e volume
                rampAdd (out[o], l, l0 * 0.5f, gl * 0.5f, n);
                rampAdd (out[o], r, r0 * 0.5f, gr * 0.5f, n);
            }
            tr.outLevel = jmax (jmax (trackBuf.getMagnitude (0, 0, n) * gl, trackBuf.getMagnitude (1, 0, n) * gr), tr.outLevel.load() * 0.85f);
        }
        tr.firstBlock = false;
    }

    if (rehearsal && out != nullptr)
    {
        // volume di ogni uscita e master della sala
        for (int c = 0; c < jmin (numOut, maxOutChannels); ++c)
        {
            if (out[c] != nullptr && isBad (out[c], n)) FloatVectorOperations::clear (out[c], n);
            const float g1 = chanMode[(size_t) c] == 0 ? 0.0f : outGain[(size_t) c] * rehMaster;
            const float g0 = lastOutGain[(size_t) c];
            lastOutGain[(size_t) c] = g1;
            if (out[c] == nullptr) continue;
            if (std::abs (g1 - g0) < 1e-6f) FloatVectorOperations::multiply (out[c], g1, n);
            else { const float step = (g1 - g0) / (float) n; float g = g0; for (int i = 0; i < n; ++i) { out[c][i] *= g; g += step; } }
            chanPeak[(size_t) c] = jmax (std::abs (FloatVectorOperations::findMinimum (out[c], n)), FloatVectorOperations::findMaximum (out[c], n));
        }
    }
    if (rehearsal && out == nullptr) master.applyGain (0, n, rehMaster);

    if (studio)
    {
        const bool masterOn = project->homeMode != Mode::Studio || project->masterMode == 1 || (project->masterMode == 0 && play);
        master.applyGain (0, n, masterOn ? dbToGain (project->masterDb) : 0.0f);
        auto* ml = master.getWritePointer (0); auto* mr = master.getWritePointer (1);
        if (masterWide.active()) masterWide.process (ml, mr, n);
        // quanto si perderebbe ascoltando in mono (su circa un secondo)
        double st = 0.0, mo = 0.0;
        for (int i = 0; i < n; ++i) { const float a = ml[i], b = mr[i], m = 0.5f * (a + b); st += 0.5f * (a * a + b * b); mo += m * m; }
        const double keep = std::exp (-(double) n / project->sampleRate);
        sumStereo = sumStereo * keep + st; sumMono = sumMono * keep + mo;
        monoLoss = sumStereo > 1.0e-6 * project->sampleRate ? (float) (10.0 * std::log10 ((sumStereo + 1.0e-12) / (sumMono + 1.0e-12))) : 0.0f;
        if (project->listenMono && ! offline)
            for (int i = 0; i < n; ++i) ml[i] = mr[i] = 0.5f * (ml[i] + mr[i]);
    }
    else if (! (rehearsal && out == nullptr)) master.clear (0, n);
    listen.applyGain (0, n, dbToGain (project->listenDb));
    for (int c = 0; c < 2; ++c)
    {
        masterLevel[c] = jmax (master.getMagnitude (c, 0, n), masterLevel[c].load() * 0.85f);
        listenLevel[c] = jmax (listen.getMagnitude (c, 0, n), listenLevel[c].load() * 0.85f);
    }
    for (int c = 0; c < maxOutChannels; ++c) chanLevel[(size_t) c] = jmax (chanPeak[(size_t) c], chanLevel[(size_t) c].load() * 0.85f);
}

// misura quanto ci mette ogni blocco rispetto al tempo a disposizione (prova di tenuta)
void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int n, const AudioIODeviceCallbackContext& ctx)
{
    if (! stats.on.load (std::memory_order_relaxed)) { processDevice (in, numIn, out, numOut, n, ctx); return; }
    const int64 t0 = Time::getHighResolutionTicks();
    processDevice (in, numIn, out, numOut, n, ctx);
    const int64 t1 = Time::getHighResolutionTicks();
    const double freq = (double) Time::getHighResolutionTicksPerSecond();
    const double block = (double) n / jmax (1.0, curRate), used = (double) (t1 - t0) / freq;
    const float load = (float) (used / block);
    ++stats.blocks;
    stats.usedUs += (int64) (used * 1.0e6);
    stats.spanUs += (int64) (block * 1.0e6);
    if (load > stats.maxLoad.load()) stats.maxLoad = load;
    if (load > 1.0f) ++stats.over;
    if (stats.last != 0)
    {
        const double gap = (double) (t0 - stats.last) / freq;
        if (gap > block * 3.0 && gap > 0.004) ++stats.late;
    }
    stats.last = t0;
}

void AudioEngine::processDevice (const float* const* in, int numIn, float* const* out, int numOut,
                                 int n, const AudioIODeviceCallbackContext&)
{
    inCallback = true;
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);
    if (exporting.load() || project == nullptr || n > trackBuf.getNumSamples()) { inCallback = false; return; }

    // se in questo istante si sta spostando un fader si aspetta un attimo (al massimo un quinto del blocco)
    // invece di lasciare un buco di silenzio
    bool got = lock.tryEnter();
    if (! got)
    {
        const int64 limit = Time::getHighResolutionTicks() + (int64) (0.2 * n / jmax (1.0, curRate) * (double) Time::getHighResolutionTicksPerSecond());
        while (! (got = lock.tryEnter()) && Time::getHighResolutionTicks() < limit) {}
    }
    if (! got) { ++stats.skipped; inCallback = false; return; }
    struct Unlock { CriticalSection& c; ~Unlock() { c.exit(); } } unlock { lock };

    // prova di tenuta senza mixer: segnali finti su tutti gli ingressi, uscite mute
    const bool fake = fakeSignals.load();
    if (fake) fillFake (n);

    // MIDI arrivato durante il blocco, una volta sola per tutti i dispositivi
    const ScopedTryLock ml (midiLock);
    midiValid = ml.isLocked();
    if (midiValid)
        for (auto& m : midiIns) { m->block.clear(); m->collector.removeNextBlockOfMessages (m->block, n); }

    auto outPair = [&] (int first, const float* l, const float* r, int off, int len, float gain = 1.0f) {
        if (first < 0 || first >= numOut) return;
        if (out[first] != nullptr) FloatVectorOperations::addWithMultiply (out[first] + off, l, gain, len);
        if (first + 1 < numOut && out[first + 1] != nullptr) FloatVectorOperations::addWithMultiply (out[first + 1] + off, r, gain, len);
    };

    const Mode mode = project->mode;
    const int masterPair = mode == Mode::Studio ? project->studioPair() : project->masterOut;
    const bool masterToSecond = mode == Mode::Studio && project->homeMode == Mode::Bridge && project->listenOnOtherDevice && second.isOpen();

    // il blocco puo essere diviso: fine del conteggio, ritorno del loop
    int done = 0;
    while (done < n)
    {
        int len = jmin (n - done, jmax (16, curBlock));
        const bool counting = countRemaining.load() > 0;
        if (counting) len = (int) jmin ((int64) len, countRemaining.load());
        const bool play = playing.load();
        const bool rec = recording.load();
        int64 pos = position.load();
        const bool looping = play && ! rec && project->loopOn && project->loopEnd > project->loopStart + 64;
        if (looping)
        {
            if (pos >= project->loopEnd || pos < project->loopStart - (int64) project->sampleRate * 600) { pos = project->loopStart; position.store (pos); }
            if (pos < project->loopEnd) len = (int) jmin ((int64) len, project->loopEnd - pos);
        }

        const float* inSeg[256] {};
        float* outSeg[256];
        const int ni = fake ? 64 : jmin (numIn, 256), no = jmin (numOut, 256);
        for (int c = 0; c < ni; ++c) inSeg[c] = fake ? fakeBuf.getReadPointer (c & 1) + done : in[c] != nullptr ? in[c] + done : nullptr;
        for (int c = 0; c < no; ++c) outSeg[c] = out[c] != nullptr ? out[c] + done : nullptr;

        renderTracks (inSeg, ni, outSeg, no, len, done, pos, play, rec, false, masterBuf, listenBuf);

        if (masterToSecond) { if (! fake) second.push (masterBuf.getReadPointer (0), masterBuf.getReadPointer (1), len); }
        else if (mode == Mode::Studio)
        {
            outPair (masterPair, masterBuf.getReadPointer (0), masterBuf.getReadPointer (1), done, len);
            if (project->monitorOut >= 0 && project->monitorOut != masterPair)
                outPair (project->monitorOut, masterBuf.getReadPointer (0), masterBuf.getReadPointer (1), done, len);
        }
        if (mode == Mode::Bridge && play)
        {
            if (project->listenOnOtherDevice && second.isOpen())
                { if (! fake) second.push (listenBuf.getReadPointer (0), listenBuf.getReadPointer (1), len); }
            else
                outPair (project->listenOut, listenBuf.getReadPointer (0), listenBuf.getReadPointer (1), done, len);
        }

        // metronomo e conteggio
        const bool click = counting || (play && (rec ? project->metroRec : project->metroPlay));
        if (click)
        {
            clickBuf.clear (0, len);
            if (counting) addClicks (clickBuf.getWritePointer (0), len, countTotal - countRemaining.load());
            else          addClicks (clickBuf.getWritePointer (0), len, pos);
            const float* c0 = clickBuf.getReadPointer (0);
            const int metroPair = project->metroOut >= 0 ? project->metroOut
                                : mode == Mode::Studio ? masterPair : mode == Mode::Bridge ? project->listenOut : 0;
            if ((mode == Mode::Bridge || masterToSecond) && project->metroOut < 0 && project->listenOnOtherDevice && second.isOpen())
                { if (! fake) second.push (c0, c0, len); }
            else
                outPair (metroPair, c0, c0, done, len);
        }

        if (counting)
        {
            countRemaining -= len;
            if (countRemaining.load() <= 0) { countRemaining = 0; startRecordingNow(); }
        }
        else if (play)
        {
            int64 next = pos + len;
            if (looping && next >= project->loopEnd)
            {
                next = project->loopStart;
                for (auto& t : rt) if (t->chain) t->chain->allNotesOff = true;
            }
            position.store (next);
        }
        done += len;
    }

    if (audition != nullptr && ! playing.load() && ! recording.load() && countRemaining.load() <= 0)
    {
        auto& a = *audition;
        const int len = jmin (a.before.getNumSamples(), a.after.getNumSamples()), chs = jmin (a.before.getNumChannels(), a.after.getNumChannels());
        const int pair = jmax (0, masterPair);
        const float target = auditionAfter.load() ? 1.0f : 0.0f, step = 1.0f / (0.015f * (float) curRate), edge = 0.01f * (float) curRate;
        if (len > 0 && chs > 0)
            for (int i = 0; i < n; ++i)
            {
                if (auditionPos >= len) auditionPos = 0;
                auditionMix = target > auditionMix ? jmin (target, auditionMix + step) : jmax (target, auditionMix - step);
                const float g = jmin (1.0f, (float) auditionPos / edge, (float) (len - 1 - auditionPos) / edge);
                for (int c = 0; c < 2; ++c)
                {
                    if (pair + c >= numOut || out[pair + c] == nullptr) continue;
                    const int s = jmin (c, chs - 1);
                    const float x = a.before.getSample (s, auditionPos), y = a.after.getSample (s, auditionPos);
                    out[pair + c][i] += g * (x + (y - x) * auditionMix);
                }
                ++auditionPos;
            }
    }

    // ultima protezione, su ogni uscita e in ogni modalita
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr && isBad (out[c], n)) FloatVectorOperations::clear (out[c], n);

    if (fake)
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);

    // dissolvenza generale (cambio di modello)
    const float target = fadeTarget.load();
    if (fadeGain != target || target < 1.0f)
    {
        const float step = 1.0f / (0.02f * (float) curRate);
        for (int i = 0; i < n; ++i)
        {
            fadeGain = target > fadeGain ? jmin (target, fadeGain + step) : jmax (target, fadeGain - step);
            for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) out[c][i] *= fadeGain;
        }
    }
    inCallback = false;
}
