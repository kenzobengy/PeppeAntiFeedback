#include "AudioEngine.h"
#include <cmath>

using namespace juce;

static PropertiesFile::Options propOptions()
{
    PropertiesFile::Options o;
    o.applicationName = "PeppeDaw";
    o.filenameSuffix = ".settings";
    o.folderName = "PeppeDaw";
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

static inline float dbToGain (float db) { return db <= -60.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

AudioEngine::AudioEngine()
{
    formats.registerBasicFormats();
    readThread.startThread();
    writeThread.startThread();
    props = std::make_unique<PropertiesFile> (propOptions());
    std::unique_ptr<XmlElement> saved (props->getXmlValue ("audio"));
    deviceManager.initialise (256, 256, saved.get(), true);
    deviceManager.addAudioCallback (this);
}

AudioEngine::~AudioEngine()
{
    stop();
    deviceManager.removeAudioCallback (this);
    saveDeviceState();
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
    }
    rebuild();
}

void AudioEngine::saveProject()
{
    if (project == nullptr) return;
    for (size_t i = 0; i < project->tracks.size() && i < chains.size(); ++i)
        for (int s = 0; s < 4; ++s)
            if (auto* p = chains[i]->slot[(size_t) s].get())
            {
                MemoryBlock mb;
                p->getStateInformation (mb);
                project->tracks[i].plugins[(size_t) s].state = mb.toBase64Encoding();
            }
    project->save();
}

//==============================================================================
void AudioEngine::syncChains()
{
    if (project == nullptr) return;
    while (chains.size() < project->tracks.size()) chains.push_back (std::make_shared<Chain>());
    while (chains.size() > project->tracks.size()) chains.pop_back();
    for (size_t i = 0; i < project->tracks.size(); ++i)
        for (int s = 0; s < 4; ++s)
        {
            auto& ps = project->tracks[i].plugins[(size_t) s];
            if (ps.id.isEmpty() || chains[i]->slot[(size_t) s] != nullptr) continue;
            String err;
            auto inst = plugins.create (ps, curRate, curBlock, err);
            if (inst == nullptr) continue;   // plugin non disponibile su questo computer: lo slot resta segnato ma vuoto
            const SpinLock::ScopedLockType sl (chains[i]->lock);
            chains[i]->slot[(size_t) s] = std::move (inst);
            chains[i]->bypass[(size_t) s] = ps.bypass;
        }
}

bool AudioEngine::setPlugin (int track, int slot, const PluginSlot& s, String& error)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot > 3) return false;
    auto inst = plugins.create (s, curRate, curBlock, error);
    if (inst == nullptr) return false;
    std::unique_ptr<AudioProcessor> old;
    {
        const SpinLock::ScopedLockType sl (chains[(size_t) track]->lock);
        old = std::move (chains[(size_t) track]->slot[(size_t) slot]);
        chains[(size_t) track]->slot[(size_t) slot] = std::move (inst);
        chains[(size_t) track]->bypass[(size_t) slot] = false;
    }
    auto& ps = project->tracks[(size_t) track].plugins[(size_t) slot];
    ps = s;
    ps.bypass = false;
    return true;
}

void AudioEngine::removePlugin (int track, int slot)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot > 3) return;
    std::unique_ptr<AudioProcessor> old;
    {
        const SpinLock::ScopedLockType sl (chains[(size_t) track]->lock);
        old = std::move (chains[(size_t) track]->slot[(size_t) slot]);
    }
    project->tracks[(size_t) track].plugins[(size_t) slot] = PluginSlot();
}

void AudioEngine::movePlugin (int track, int from, int to)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || from < 0 || from > 3 || to < 0 || to > 3 || from == to) return;
    auto& c = *chains[(size_t) track];
    {
        const SpinLock::ScopedLockType sl (c.lock);
        std::swap (c.slot[(size_t) from], c.slot[(size_t) to]);
        const bool b = c.bypass[(size_t) from];
        c.bypass[(size_t) from] = c.bypass[(size_t) to].load();
        c.bypass[(size_t) to] = b;
    }
    std::swap (project->tracks[(size_t) track].plugins[(size_t) from], project->tracks[(size_t) track].plugins[(size_t) to]);
}

void AudioEngine::setBypass (int track, int slot, bool b)
{
    if (project == nullptr || track < 0 || track >= (int) chains.size() || slot < 0 || slot > 3) return;
    chains[(size_t) track]->bypass[(size_t) slot] = b;
    project->tracks[(size_t) track].plugins[(size_t) slot].bypass = b;
}

AudioProcessor* AudioEngine::getPlugin (int track, int slot)
{
    if (track < 0 || track >= (int) chains.size() || slot < 0 || slot > 3) return nullptr;
    return chains[(size_t) track]->slot[(size_t) slot].get();
}

void AudioEngine::addTrackChain() { chains.push_back (std::make_shared<Chain>()); }

void AudioEngine::removeTrackChain (int index)
{
    if (index >= 0 && index < (int) chains.size()) chains.erase (chains.begin() + index);
}

//==============================================================================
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
                if (auto* r = formats.createReaderFor (project->clipFile (c)))
                {
                    auto cr = std::make_unique<ClipRt>();
                    cr->start = c.start;
                    cr->length = jmin (c.length, r->lengthInSamples);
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
        std::swap (rt, fresh);
    }
    updateTrackFlags();
}

void AudioEngine::updateTrackFlags()
{
    if (project == nullptr) return;
    const ScopedLock sl (lock);
    for (size_t i = 0; i < rt.size() && i < project->tracks.size(); ++i)
    {
        auto& t = project->tracks[i];
        rt[i]->mute = t.mute; rt[i]->arm = t.arm; rt[i]->solo = t.solo; rt[i]->monitor = t.monitor;
        rt[i]->input = t.input; rt[i]->output = t.output;
        rt[i]->gain = dbToGain (t.volumeDb); rt[i]->pan = t.pan;
    }
}

double AudioEngine::deviceRate() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice()) return d->getCurrentSampleRate();
    return 0.0;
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

String AudioEngine::deviceDescription() const
{
    if (auto* d = deviceManager.getCurrentAudioDevice())
        return d->getTypeName() + ": " + d->getName() + "   " + String (d->getCurrentSampleRate() / 1000.0, 1)
               + " kHz   buffer " + String (d->getCurrentBufferSizeSamples());
    return "Nessuna scheda audio";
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
    return out;
}

float AudioEngine::getInputLevel (int track) const
{
    const ScopedLock sl (lock);
    return track >= 0 && track < (int) rt.size() ? rt[(size_t) track]->level.load() : 0.0f;
}

float AudioEngine::getOutputLevel (int track) const
{
    const ScopedLock sl (lock);
    return track >= 0 && track < (int) rt.size() ? rt[(size_t) track]->outLevel.load() : 0.0f;
}

int AudioEngine::countBeatsLeft() const
{
    if (project == nullptr) return 0;
    const auto spb = project->samplesPerBeat();
    return (int) std::ceil ((double) countRemaining.load() / spb);
}

//==============================================================================
bool AudioEngine::play()
{
    if (project == nullptr || ! rateMatches()) return false;
    playing = true;
    return true;
}

bool AudioEngine::record()
{
    if (project == nullptr || ! rateMatches() || recording || isCounting()) return false;
    WavAudioFormat wav;
    std::vector<std::pair<int, std::unique_ptr<AudioFormatWriter::ThreadedWriter>>> writers;
    std::vector<String> files;
    project->audioFolder().createDirectory();
    const int take = ++project->takeCounter;
    for (size_t i = 0; i < project->tracks.size(); ++i)
    {
        auto& t = project->tracks[i];
        if (! t.arm || t.input < 0) continue;
        auto name = File::createLegalFileName (t.name) + "_take" + String (take).paddedLeft ('0', 3) + ".wav";
        auto file = project->audioFolder().getChildFile (name);
        file.deleteFile();
        std::unique_ptr<OutputStream> os (file.createOutputStream().release());
        if (os == nullptr) continue;
        auto* w = wav.createWriterFor (os.get(), project->sampleRate, 1, project->bits, {}, 0);
        if (w == nullptr) continue;
        os.release();
        writers.push_back ({ (int) i, std::make_unique<AudioFormatWriter::ThreadedWriter> (w, writeThread, 1 << 16) });
        files.push_back ("Audio/" + name);
    }
    if (writers.empty()) return false;
    const auto countSamples = (int64) std::llround (project->countInBeats() * project->samplesPerBeat());
    {
        const ScopedLock sl (lock);
        for (size_t k = 0; k < writers.size(); ++k)
        {
            auto idx = (size_t) writers[k].first;
            if (idx >= rt.size()) continue;
            rt[idx]->writer = std::move (writers[k].second);
            rt[idx]->recorded = 0;
            rt[idx]->recFile = files[k];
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
    recording = true;
    playing = true;
}

void AudioEngine::stop()
{
    std::vector<std::tuple<int, std::unique_ptr<AudioFormatWriter::ThreadedWriter>, int64, String>> done;
    int64 start = 0;
    {
        const ScopedLock sl (lock);
        recording = false;
        playing = false;
        countRemaining = 0;
        start = recordStart;
        for (size_t i = 0; i < rt.size(); ++i)
            if (rt[i]->writer != nullptr)
                done.emplace_back ((int) i, std::move (rt[i]->writer), rt[i]->recorded, rt[i]->recFile);
    }
    if (done.empty() || project == nullptr) return;
    bool added = false;
    for (auto& d : done)
    {
        std::get<1> (d).reset();   // svuota il buffer e chiude il file
        const int idx = std::get<0> (d);
        if (std::get<2> (d) > 0 && idx < (int) project->tracks.size())
        {
            project->tracks[(size_t) idx].clips.push_back ({ std::get<3> (d), start, std::get<2> (d) });
            added = true;
        }
        else project->folder.getChildFile (std::get<3> (d)).deleteFile();
    }
    if (added) { saveProject(); rebuild(); }
}

//==============================================================================
void AudioEngine::beginExport()
{
    exporting = true;
    while (inCallback.load()) Thread::sleep (1);
    const ScopedLock sl (lock);
    for (auto& t : rt) for (auto& c : t->clips) c->reader->setReadTimeout (5000);
}

void AudioEngine::endExport()
{
    {
        const ScopedLock sl (lock);
        for (auto& t : rt) for (auto& c : t->clips) c->reader->setReadTimeout (0);
    }
    exporting = false;
}

void AudioEngine::renderOffline (int64 pos, int n, AudioBuffer<float>& master)
{
    const ScopedLock sl (lock);
    renderTracks (nullptr, 0, nullptr, 0, n, pos, true, false, true, master);
}

void AudioEngine::audioDeviceAboutToStart (AudioIODevice* d)
{
    curRate = d->getCurrentSampleRate();
    curBlock = jmax (16, d->getCurrentBufferSizeSamples());
    const int size = jmax (4096, curBlock * 2);
    trackBuf.setSize (2, size, false, false, true);
    masterBuf.setSize (2, size, false, false, true);
    clickBuf.setSize (1, size, false, false, true);
    for (auto& c : chains)
    {
        const SpinLock::ScopedLockType sl (c->lock);
        for (auto& p : c->slot)
            if (p != nullptr) { p->releaseResources(); p->setRateAndBufferSizeDetails (curRate, curBlock); p->prepareToPlay (curRate, curBlock); }
    }
}

// clic del metronomo: accento sul primo battito, nei tempi composti (6/8, 9/8, 12/8) anche ogni 3
void AudioEngine::addClicks (float* dst, int n, int64 startSample, bool)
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

void AudioEngine::renderTracks (const float* const* in, int numIn, float* const* out, int numOut, int n,
                                int64 pos, bool play, bool rec, bool offline, AudioBuffer<float>& master)
{
    master.clear (0, n);
    bool anySolo = false;
    for (auto& t : rt) if (t->solo.load()) { anySolo = true; break; }

    for (auto& trp : rt)
    {
        auto& tr = *trp;
        const int inp = tr.input.load();
        const float* src = (! offline && in != nullptr && inp >= 0 && inp < numIn) ? in[inp] : nullptr;

        float peak = 0.0f;
        if (src != nullptr) peak = jmax (std::abs (FloatVectorOperations::findMaximum (src, n)),
                                         std::abs (FloatVectorOperations::findMinimum (src, n)));
        tr.level = jmax (peak, tr.level.load() * 0.85f);

        if (rec && tr.writer != nullptr && src != nullptr)
        {
            tr.writer->write (&src, n);
            tr.recorded += n;
        }

        trackBuf.clear (0, n);
        float* l = trackBuf.getWritePointer (0);
        if (play)
            for (auto& cp : tr.clips)
            {
                auto& c = *cp;
                const int64 s = jmax (pos, c.start), e = jmin (pos + n, c.start + c.length);
                if (e <= s) continue;
                const int len = (int) (e - s), off = (int) (s - pos);
                c.reader->read (&clickBuf, 0, len, s - c.start, true, false);
                FloatVectorOperations::add (l + off, clickBuf.getReadPointer (0), len);
            }
        if (src != nullptr && tr.monitor.load()) FloatVectorOperations::add (l, src, n);
        FloatVectorOperations::copy (trackBuf.getWritePointer (1), l, n);

        // catena plugin: INGRESSO -> 1 -> 2 -> 3 -> 4 -> USCITA
        if (tr.chain != nullptr)
        {
            const SpinLock::ScopedTryLockType cl (tr.chain->lock);
            if (cl.isLocked())
                for (size_t s = 0; s < 4; ++s)
                {
                    auto* p = tr.chain->slot[s].get();
                    if (p == nullptr || tr.chain->bypass[s].load()) continue;
                    const int chs = jlimit (1, 2, jmax (p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()));
                    AudioBuffer<float> view (trackBuf.getArrayOfWritePointers(), chs, n);
                    {
                        const ScopedLock pl (p->getCallbackLock());
                        if (! p->isSuspended()) p->processBlock (view, midi);
                    }
                    midi.clear();
                    if (chs == 1) FloatVectorOperations::copy (trackBuf.getWritePointer (1), trackBuf.getReadPointer (0), n);
                }
        }

        if (tr.mute.load() || (anySolo && ! tr.solo.load())) { tr.outLevel = tr.outLevel.load() * 0.85f; continue; }

        const float g = tr.gain.load();
        const float ang = (tr.pan.load() + 1.0f) * MathConstants<float>::pi * 0.25f;
        const float gl = g * std::cos (ang) * MathConstants<float>::sqrt2, gr = g * std::sin (ang) * MathConstants<float>::sqrt2;
        FloatVectorOperations::multiply (trackBuf.getWritePointer (0), gl, n);
        FloatVectorOperations::multiply (trackBuf.getWritePointer (1), gr, n);
        tr.outLevel = jmax (trackBuf.getMagnitude (0, 0, n), trackBuf.getMagnitude (1, 0, n), tr.outLevel.load() * 0.85f);

        const int o = tr.output.load();
        if (o < 0)
        {
            master.addFrom (0, 0, trackBuf, 0, 0, n);
            master.addFrom (1, 0, trackBuf, 1, 0, n);
        }
        else if (out != nullptr && o < numOut && out[o] != nullptr)
        {
            // uscita diretta (es. ritorno al mixer): mono, dopo plugin e volume
            FloatVectorOperations::addWithMultiply (out[o], trackBuf.getReadPointer (0), 0.5f, n);
            FloatVectorOperations::addWithMultiply (out[o], trackBuf.getReadPointer (1), 0.5f, n);
        }
    }

    master.applyGain (0, n, project != nullptr ? dbToGain (project->masterDb) : 1.0f);
    for (int c = 0; c < 2; ++c) masterLevel[c] = jmax (master.getMagnitude (c, 0, n), masterLevel[c].load() * 0.85f);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int n, const AudioIODeviceCallbackContext&)
{
    inCallback = true;
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);
    if (exporting.load() || project == nullptr || n > trackBuf.getNumSamples()) { inCallback = false; return; }

    const ScopedTryLock sl (lock);
    if (! sl.isLocked()) { inCallback = false; return; }

    auto outPair = [&] (int first, const float* l, const float* r, int off, int len, float gain = 1.0f) {
        if (first < 0 || first >= numOut) return;
        if (out[first] != nullptr) FloatVectorOperations::addWithMultiply (out[first] + off, l, gain, len);
        if (first + 1 < numOut && out[first + 1] != nullptr) FloatVectorOperations::addWithMultiply (out[first + 1] + off, r, gain, len);
    };

    // il blocco puo essere diviso in due: fine del conteggio e inizio della registrazione
    int done = 0;
    while (done < n)
    {
        int len = n - done;
        const bool counting = countRemaining.load() > 0;
        if (counting) len = (int) jmin ((int64) len, countRemaining.load());

        const float* inSeg[256];
        float* outSeg[256];
        const int ni = jmin (numIn, 256), no = jmin (numOut, 256);
        for (int c = 0; c < ni; ++c) inSeg[c] = in[c] != nullptr ? in[c] + done : nullptr;
        for (int c = 0; c < no; ++c) outSeg[c] = out[c] != nullptr ? out[c] + done : nullptr;

        const bool play = playing.load();
        const bool rec = recording.load();
        const int64 pos = position.load();
        renderTracks (inSeg, ni, outSeg, no, len, pos, play, rec, false, masterBuf);

        outPair (project->masterOut, masterBuf.getReadPointer (0), masterBuf.getReadPointer (1), done, len);
        if (project->monitorOut >= 0 && project->monitorOut != project->masterOut)
            outPair (project->monitorOut, masterBuf.getReadPointer (0), masterBuf.getReadPointer (1), done, len);

        // metronomo e conteggio
        const bool click = counting || (play && (rec ? project->metroRec : project->metroPlay));
        if (click)
        {
            clickBuf.clear (0, len);
            if (counting) addClicks (clickBuf.getWritePointer (0), len, countTotal - countRemaining.load(), true);
            else          addClicks (clickBuf.getWritePointer (0), len, pos, false);
            const float* c0 = clickBuf.getReadPointer (0);
            outPair (project->metroOut >= 0 ? project->metroOut : project->masterOut, c0, c0, done, len);
        }

        if (counting)
        {
            countRemaining -= len;
            if (countRemaining.load() <= 0) { countRemaining = 0; startRecordingNow(); }
        }
        else if (play) position.store (pos + len);
        done += len;
    }
    inCallback = false;
}
