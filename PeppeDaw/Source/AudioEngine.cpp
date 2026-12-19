#include "AudioEngine.h"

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
    project = p;
    position.store (0);
    rebuild();
    if (project != nullptr) applyProjectRate();
}

void AudioEngine::rebuild()
{
    std::vector<std::unique_ptr<TrackRt>> fresh;
    if (project != nullptr)
    {
        for (auto& t : project->tracks)
        {
            auto tr = std::make_unique<TrackRt>();
            tr->mute = t.mute; tr->arm = t.arm; tr->input = t.input;
            for (auto& c : t.clips)
            {
                if (auto* r = formats.createReaderFor (project->clipFile (c)))
                {
                    auto cr = std::make_unique<ClipRt>();
                    cr->start = c.start;
                    cr->length = jmin (c.length, r->lengthInSamples);
                    cr->reader = std::make_unique<BufferingAudioReader> (r, readThread, (int) project->sampleRate * 3);
                    cr->reader->setReadTimeout (0);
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
    // "fresh" ora contiene le strutture vecchie e viene distrutto fuori dal lock
}

void AudioEngine::updateTrackFlags()
{
    if (project == nullptr) return;
    const ScopedLock sl (lock);
    for (size_t i = 0; i < rt.size() && i < project->tracks.size(); ++i)
    {
        rt[i]->mute = project->tracks[i].mute;
        rt[i]->arm = project->tracks[i].arm;
        rt[i]->input = project->tracks[i].input;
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
        for (int i = 0; i < names.size(); ++i)
            if (active[i]) out.add (names[i]);
    }
    return out;
}

float AudioEngine::getInputLevel (int track) const
{
    const ScopedLock sl (lock);
    return track >= 0 && track < (int) rt.size() ? rt[(size_t) track]->level.load() : 0.0f;
}

bool AudioEngine::play()
{
    if (project == nullptr || ! rateMatches()) return false;
    playing = true;
    return true;
}

bool AudioEngine::record()
{
    if (project == nullptr || ! rateMatches() || recording) return false;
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
        recordStart = position.load();
        recording = true;
        playing = true;
    }
    return true;
}

void AudioEngine::stop()
{
    const bool wasRecording = recording.load();
    std::vector<std::tuple<int, std::unique_ptr<AudioFormatWriter::ThreadedWriter>, int64, String>> done;
    {
        const ScopedLock sl (lock);
        recording = false;
        playing = false;
        for (size_t i = 0; i < rt.size(); ++i)
            if (rt[i]->writer != nullptr)
                done.emplace_back ((int) i, std::move (rt[i]->writer), rt[i]->recorded, rt[i]->recFile);
    }
    if (! wasRecording || project == nullptr) return;
    for (auto& d : done)
    {
        std::get<1> (d).reset();   // svuota il buffer e chiude il file
        const int idx = std::get<0> (d);
        if (std::get<2> (d) > 0 && idx < (int) project->tracks.size())
            project->tracks[(size_t) idx].clips.push_back ({ std::get<3> (d), recordStart, std::get<2> (d) });
        else
            project->folder.getChildFile (std::get<3> (d)).deleteFile();
    }
    project->save();
    rebuild();
}

void AudioEngine::audioDeviceAboutToStart (AudioIODevice* d)
{
    tmp.setSize (1, jmax (4096, d->getCurrentBufferSizeSamples() * 2), false, false, true);
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int n, const AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) FloatVectorOperations::clear (out[c], n);

    const ScopedTryLock sl (lock);
    if (! sl.isLocked()) return;

    const bool play = playing.load();
    const bool rec = recording.load();
    const int64 pos = position.load();

    for (auto& trp : rt)
    {
        auto& tr = *trp;
        const int inp = tr.input.load();
        const float* src = (inp >= 0 && inp < numIn) ? in[inp] : nullptr;

        // livello d'ingresso per il meter
        float peak = 0.0f;
        if (src != nullptr) peak = FloatVectorOperations::findMaximum (src, n) - FloatVectorOperations::findMinimum (src, n);
        tr.level = jmax (peak * 0.5f, tr.level.load() * 0.85f);

        if (rec && tr.writer != nullptr && src != nullptr)
        {
            tr.writer->write (&src, n);
            tr.recorded += n;
        }

        if (! play || tr.mute.load() || n > tmp.getNumSamples()) continue;
        for (auto& cp : tr.clips)
        {
            auto& c = *cp;
            const int64 s = jmax (pos, c.start), e = jmin (pos + n, c.start + c.length);
            if (e <= s) continue;
            const int len = (int) (e - s), off = (int) (s - pos);
            c.reader->read (&tmp, 0, len, s - c.start, true, false);
            for (int ch = 0; ch < jmin (2, numOut); ++ch)
                if (out[ch] != nullptr) FloatVectorOperations::add (out[ch] + off, tmp.getReadPointer (0), len);
        }
    }

    if (play) position.store (pos + n);
}
