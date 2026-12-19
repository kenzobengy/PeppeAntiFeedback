#include "Exporter.h"
#include "AlsWriter.h"
extern "C" {
#include "../ThirdParty/shine/layer3.h"
}

using namespace juce;

//==============================================================================
// Ricampionamento a blocchi (sinc a finestra)
class StreamResampler
{
public:
    StreamResampler (double inRate, double outRate, int channels) : ratio (inRate / outRate), chans (channels)
    {
        interp.resize ((size_t) channels);
        fifo.resize ((size_t) channels);
    }
    bool isBypass() const { return std::abs (ratio - 1.0) < 1e-9; }

    // aggiunge campioni e restituisce quelli pronti in uscita
    void push (const float* const* data, int n, AudioBuffer<float>& outBuf, int& outN, bool flush = false)
    {
        for (int c = 0; c < chans; ++c) fifo[(size_t) c].insert (fifo[(size_t) c].end(), data[c], data[c] + n);
        if (flush) for (int c = 0; c < chans; ++c) fifo[(size_t) c].insert (fifo[(size_t) c].end(), 256, 0.0f);
        const int avail = (int) fifo[0].size();
        int want = (int) std::floor ((avail - 64) / ratio);
        if (want <= 0) { outN = 0; return; }
        outBuf.setSize (chans, want, false, false, true);
        int used = 0;
        for (int c = 0; c < chans; ++c)
            used = interp[(size_t) c].process (ratio, fifo[(size_t) c].data(), outBuf.getWritePointer (c), want);
        for (int c = 0; c < chans; ++c) fifo[(size_t) c].erase (fifo[(size_t) c].begin(), fifo[(size_t) c].begin() + jmin (used, (int) fifo[(size_t) c].size()));
        outN = want;
    }

private:
    double ratio;
    int chans;
    std::vector<WindowedSincInterpolator> interp;
    std::vector<std::vector<float>> fifo;
};

// Scrittura MP3 con l'encoder shine (incluso nella Daw)
class Mp3Writer
{
public:
    Mp3Writer (const File& f, int rate, int channels, int kbps) : chans (channels)
    {
        f.deleteFile();
        stream = f.createOutputStream();
        shine_config_t cfg;
        shine_set_config_mpeg_defaults (&cfg.mpeg);
        cfg.wave.channels = channels == 1 ? PCM_MONO : PCM_STEREO;
        cfg.wave.samplerate = rate;
        cfg.mpeg.mode = channels == 1 ? MONO : STEREO;
        cfg.mpeg.bitr = kbps;
        if (shine_check_config (rate, kbps) < 0) return;
        enc = shine_initialise (&cfg);
        if (enc != nullptr) perPass = shine_samples_per_pass (enc);
    }
    ~Mp3Writer()
    {
        if (enc == nullptr) return;
        if (! pending.empty())
        {
            pending.resize ((size_t) (perPass * chans), 0);
            encode();
        }
        int written = 0;
        auto* data = shine_flush (enc, &written);
        if (stream != nullptr && written > 0) stream->write (data, (size_t) written);
        shine_close (enc);
    }
    bool isOk() const { return enc != nullptr && stream != nullptr; }
    void write (const float* const* data, int n)
    {
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < chans; ++c)
            {
                pending.push_back ((int16_t) jlimit (-32768, 32767, (int) std::lrint (jlimit (-1.0f, 1.0f, data[c][i]) * 32767.0f)));
                if ((int) pending.size() == perPass * chans) encode();
            }
    }

private:
    void encode()
    {
        int written = 0;
        auto* data = shine_encode_buffer_interleaved (enc, pending.data(), &written);
        if (stream != nullptr && written > 0) stream->write (data, (size_t) written);
        pending.clear();
    }
    int chans;
    shine_t enc = nullptr;
    int perPass = 1152;
    std::vector<int16_t> pending;
    std::unique_ptr<FileOutputStream> stream;
};

static std::unique_ptr<AudioFormatWriter> makeWav (const File& f, double rate, int chans, int bits)
{
    f.deleteFile();
    auto os = f.createOutputStream();
    if (os == nullptr) return {};
    WavAudioFormat wav;
    std::unique_ptr<OutputStream> raw (os.release());
    auto* w = wav.createWriterFor (raw.get(), rate, (unsigned int) chans, bits, {}, 0);
    if (w != nullptr) raw.release();
    return std::unique_ptr<AudioFormatWriter> (w);
}

//==============================================================================
ExportWorker::ExportWorker (AudioEngine& e, Project& p, const ExportOptions& o) : opt (o), engine (e), project (p) {}

void ExportJob::threadComplete (bool userPressedCancel)
{
    if (userPressedCancel) { worker.ok = false; worker.result = "Esportazione annullata."; }
    if (onDone) onDone (worker.ok, worker.result, worker.opt.folder);
    MessageManager::callAsync ([this] { delete this; });
}

void ExportWorker::run (std::function<void (double, String)> progress, std::function<bool()> shouldStop)
{
    progressFn = std::move (progress);
    stopFn = std::move (shouldStop);
    opt.folder.createDirectory();
    double outRate = opt.rate > 0 ? opt.rate : project.sampleRate;
    if (opt.stems && ! exportStems (outRate)) ok = false;
    if (threadShouldExit()) { result = "Esportazione annullata."; return; }
    if (opt.als && opt.stems && ok)
        if (! writeAls (outRate)) ok = false;
    if (opt.mix && ok)
    {
        double mixRate = outRate;
        if (opt.mp3 && mixRate != 44100.0 && mixRate != 48000.0 && mixRate != 32000.0)
            mixRate = std::fmod (project.sampleRate, 44100.0) == 0.0 ? 44100.0 : 48000.0;
        if (! exportMix (mixRate)) ok = false;
    }
    if (threadShouldExit()) result = "Esportazione annullata.";
    else if (ok) result = "Esportazione completata in:\n" + opt.folder.getFullPathName();
    else if (result.isEmpty()) result = "Errore durante l'esportazione.";
}

bool ExportWorker::exportStems (double outRate)
{
    const int64 total = jmax ((int64) 1, opt.end - opt.start);
    int num = 1;
    for (size_t ti = 0; ti < project.tracks.size(); ++ti)
    {
        auto& t = project.tracks[ti];
        bool has = false;
        for (auto& c : t.clips) if (c.start < opt.end && c.start + c.length > opt.start) has = true;
        if (! has) continue;
        setStatusMessage ("Traccia: " + t.name);
        auto name = String (num++).paddedLeft ('0', 2) + " " + File::createLegalFileName (t.name) + ".wav";
        auto file = opt.folder.getChildFile (name);
        auto writer = makeWav (file, outRate, 1, opt.bits);
        if (writer == nullptr) { result = "Impossibile scrivere " + name; return false; }

        std::vector<std::unique_ptr<AudioFormatReader>> readers;
        for (auto& c : t.clips) readers.emplace_back (engine.formats.createReaderFor (project.clipFile (c)));

        StreamResampler rs (project.sampleRate, outRate, 1);
        AudioBuffer<float> buf (1, 4096), rsOut;
        const int64 target = (int64) std::llround ((double) (opt.end - opt.start) * outRate / project.sampleRate);
        int64 written = 0;
        for (int64 pos = opt.start; pos < opt.end; pos += 4096)
        {
            if (threadShouldExit()) return false;
            const int n = (int) jmin ((int64) 4096, opt.end - pos);
            buf.clear();
            for (size_t ci = 0; ci < t.clips.size(); ++ci)
            {
                auto& c = t.clips[ci];
                if (readers[ci] == nullptr) continue;
                const int64 s = jmax (pos, c.start), e = jmin (pos + n, c.start + c.length);
                if (e <= s) continue;
                AudioBuffer<float> tmp (1, (int) (e - s));
                readers[ci]->read (&tmp, 0, (int) (e - s), s - c.start, true, false);
                buf.addFrom (0, (int) (s - pos), tmp, 0, 0, (int) (e - s));
            }
            const bool last = pos + n >= opt.end;
            if (rs.isBypass()) writer->writeFromAudioSampleBuffer (buf, 0, n);
            else
            {
                const float* d[1] = { buf.getReadPointer (0) };
                int outN = 0;
                rs.push (d, n, rsOut, outN, last);
                outN = (int) jmin ((int64) outN, target - written);
                if (outN > 0) { writer->writeFromAudioSampleBuffer (rsOut, 0, outN); written += outN; }
            }
            setProgress ((double) (pos - opt.start) / (double) total * (opt.mix ? 0.5 : 1.0));
        }
        stemFiles.add (name);
        stemTracks.push_back ((int64) ti);
    }
    return true;
}

bool ExportWorker::exportMix (double outRate)
{
    setStatusMessage ("Mix completo...");
    const int chans = opt.mixMono ? 1 : 2;
    const auto base = File::createLegalFileName (project.name) + " - Mix" + (opt.mixMono ? " mono" : " stereo");
    std::unique_ptr<AudioFormatWriter> wav;
    std::unique_ptr<Mp3Writer> mp3;
    if (opt.mp3)
    {
        mp3 = std::make_unique<Mp3Writer> (opt.folder.getChildFile (base + ".mp3"), (int) outRate, chans, opt.mp3Kbps);
        if (! mp3->isOk()) { result = "Impossibile creare il file MP3."; return false; }
    }
    else
    {
        wav = makeWav (opt.folder.getChildFile (base + ".wav"), outRate, chans, opt.bits);
        if (wav == nullptr) { result = "Impossibile creare il file del mix."; return false; }
    }

    engine.beginExport();
    const int64 total = jmax ((int64) 1, opt.end - opt.start);
    StreamResampler rs (project.sampleRate, outRate, chans);
    AudioBuffer<float> master (2, 1024), mono (1, 1024), rsOut;
    bool okRun = true;
    const int64 target = (int64) std::llround ((double) (opt.end - opt.start) * outRate / project.sampleRate);
    int64 written = 0;
    for (int64 pos = opt.start; pos < opt.end; pos += 1024)
    {
        if (threadShouldExit()) { okRun = false; break; }
        const int n = (int) jmin ((int64) 1024, opt.end - pos);
        engine.renderOffline (pos, n, master);
        AudioBuffer<float>* src = &master;
        if (chans == 1)
        {
            mono.copyFrom (0, 0, master, 0, 0, n);
            mono.addFrom (0, 0, master, 1, 0, n);
            mono.applyGain (0, 0, n, 0.5f);
            src = &mono;
        }
        const bool last = pos + n >= opt.end;
        const float* d[2] = { src->getReadPointer (0), src->getReadPointer (jmin (1, chans - 1)) };
        const float* const* outData = d;
        int outN = n;
        if (! rs.isBypass())
        {
            rs.push (d, n, rsOut, outN, last);
            outData = rsOut.getArrayOfReadPointers();
        }
        outN = (int) jmin ((int64) outN, target - written);
        if (outN > 0)
        {
            written += outN;
            if (mp3) mp3->write (outData, outN);
            else
            {
                AudioBuffer<float> view (const_cast<float* const*> (outData), chans, outN);
                wav->writeFromAudioSampleBuffer (view, 0, outN);
            }
        }
        setProgress ((opt.stems ? 0.5 : 0.0) + (double) (pos - opt.start) / (double) total * (opt.stems ? 0.5 : 1.0));
    }
    engine.endExport();
    return okRun;
}

bool ExportWorker::writeAls (double outRate)
{
    setStatusMessage ("Progetto Ableton...");
    std::vector<AlsWriter::TrackInfo> tracks;
    const int64 len = opt.end - opt.start;
    for (int i = 0; i < stemFiles.size(); ++i)
        tracks.push_back ({ project.tracks[(size_t) stemTracks[(size_t) i]].name, stemFiles[i],
                            (int64) std::llround ((double) len * outRate / project.sampleRate),
                            project.tracks[(size_t) stemTracks[(size_t) i]].volumeDb,
                            project.tracks[(size_t) stemTracks[(size_t) i]].pan });
    auto f = opt.folder.getChildFile (File::createLegalFileName (project.name) + ".als");
    if (! AlsWriter::write (f, tracks, outRate, project.bpm, project.sigNum, project.sigDen))
    {
        result = "Impossibile scrivere il progetto Ableton.";
        return false;
    }
    return true;
}

//==============================================================================
ExportPanel::ExportPanel (AudioEngine& e, Project& p, int64 s, int64 en) : engine (e), project (p), selS (s), selE (en)
{
    auto label = [this] (Label& l, const String& t) { l.setText (t, dontSendNotification); l.setFont (FontOptions (16.0f)); addAndMakeVisible (l); };
    label (lRange, "Intervallo");
    label (lFrom, "Dal marker");
    label (lTo, "al marker");
    label (lFolder, "Cartella");
    label (lRate, "Frequenza");
    label (lBits, "Bit (WAV)");
    label (lMix, "Mix");
    label (lFormat, "Formato mix");
    label (lKbps, String::fromUTF8 ("Qualit\xc3\xa0 MP3"));
    addAndMakeVisible (folderPath);
    folderPath.setColour (Label::textColourId, col::dim);
    note.setColour (Label::textColourId, col::dim);
    note.setFont (FontOptions (13.0f));
    note.setText (String::fromUTF8 ("Le tracce separate sono le registrazioni originali (senza plugin), allineate dall'inizio dell'intervallo. "
                                    "Il mix passa da plugin, volumi e pan, senza metronomo."), dontSendNotification);
    note.setJustificationType (Justification::topLeft);
    addAndMakeVisible (note);

    rangeBox.addItem ("Tutto il progetto", 1);
    if (selE > selS) rangeBox.addItem ("Selezione sulla timeline", 2);
    if (project.markers.size() >= 2) rangeBox.addItem ("Tra due marker", 3);
    rangeBox.setSelectedId (selE > selS ? 2 : 1, dontSendNotification);
    for (int i = 0; i < (int) project.markers.size(); ++i)
    {
        fromBox.addItem (project.markers[(size_t) i].name, i + 1);
        toBox.addItem (project.markers[(size_t) i].name, i + 1);
    }
    fromBox.setSelectedId (1, dontSendNotification);
    toBox.setSelectedId (jmin (2, (int) project.markers.size()), dontSendNotification);

    rateBox.addItem ("Come il progetto (" + String (project.sampleRate / 1000.0, 1) + " kHz)", 1);
    rateBox.addItem ("44,1 kHz", 2);
    rateBox.addItem ("48 kHz", 3);
    rateBox.setSelectedId (1, dontSendNotification);
    bitsBox.addItemList ({ "16 bit", "24 bit", "32 bit float" }, 1);
    bitsBox.setSelectedItemIndex (project.bits == 16 ? 0 : project.bits == 32 ? 2 : 1, dontSendNotification);
    mixBox.addItemList ({ "Stereo", "Mono" }, 1);
    mixBox.setSelectedItemIndex (0, dontSendNotification);
    formatBox.addItemList ({ "WAV", "MP3" }, 1);
    formatBox.setSelectedItemIndex (0, dontSendNotification);
    kbpsBox.addItemList ({ "128 kbps", "192 kbps", "320 kbps" }, 1);
    kbpsBox.setSelectedItemIndex (2, dontSendNotification);

    tStems.setToggleState (true, dontSendNotification);
    tAls.setToggleState (true, dontSendNotification);
    tMix.setToggleState (true, dontSendNotification);
    for (auto* c : { (Component*) &rangeBox, (Component*) &fromBox, (Component*) &toBox, (Component*) &rateBox, (Component*) &bitsBox,
                     (Component*) &mixBox, (Component*) &formatBox, (Component*) &kbpsBox, (Component*) &tStems, (Component*) &tAls,
                     (Component*) &tMix, (Component*) &bFolder, (Component*) &bExport, (Component*) &bClose })
        addAndMakeVisible (c);

    folder = project.folder.getChildFile ("Export").getChildFile (Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M"));
    folderPath.setText (folder.getFullPathName(), dontSendNotification);

    for (auto* cb : { &rangeBox, &formatBox }) cb->onChange = [this] { updateEnabled(); };
    for (auto* tb : { &tStems, &tMix }) tb->onClick = [this] { updateEnabled(); };
    bFolder.onClick = [this] {
        chooser = std::make_unique<FileChooser> ("Cartella di esportazione", folder.getParentDirectory());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc) {
            auto f = fc.getResult();
            if (f.isDirectory()) { folder = f; folderPath.setText (f.getFullPathName(), dontSendNotification); }
        });
    };
    bExport.onClick = [this] { doExport(); };
    bClose.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };
    updateEnabled();
    setSize (720, 600);
}

void ExportPanel::updateEnabled()
{
    const bool markers = rangeBox.getSelectedId() == 3;
    fromBox.setEnabled (markers); toBox.setEnabled (markers);
    tAls.setEnabled (tStems.getToggleState());
    const bool mix = tMix.getToggleState();
    mixBox.setEnabled (mix); formatBox.setEnabled (mix);
    kbpsBox.setEnabled (mix && formatBox.getSelectedItemIndex() == 1);
}

void ExportPanel::doExport()
{
    ExportOptions o;
    const int r = rangeBox.getSelectedId();
    if (r == 2) { o.start = selS; o.end = selE; }
    else if (r == 3)
    {
        auto a = project.markers[(size_t) jlimit (0, (int) project.markers.size() - 1, fromBox.getSelectedId() - 1)].pos;
        auto b = project.markers[(size_t) jlimit (0, (int) project.markers.size() - 1, toBox.getSelectedId() - 1)].pos;
        o.start = jmin (a, b); o.end = jmax (a, b);
    }
    else { o.start = 0; o.end = project.endSample(); }
    if (o.end <= o.start)
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Esporta", String::fromUTF8 ("L'intervallo scelto \xc3\xa8 vuoto: non c'\xc3\xa8 niente da esportare."));
        return;
    }
    o.folder = folder;
    o.stems = tStems.getToggleState();
    o.als = o.stems && tAls.getToggleState();
    o.mix = tMix.getToggleState();
    o.mixMono = mixBox.getSelectedItemIndex() == 1;
    o.mp3 = formatBox.getSelectedItemIndex() == 1;
    o.mp3Kbps = kbpsBox.getSelectedItemIndex() == 0 ? 128 : kbpsBox.getSelectedItemIndex() == 1 ? 192 : 320;
    o.rate = rateBox.getSelectedId() == 2 ? 44100.0 : rateBox.getSelectedId() == 3 ? 48000.0 : 0.0;
    o.bits = bitsBox.getSelectedItemIndex() == 0 ? 16 : bitsBox.getSelectedItemIndex() == 2 ? 32 : 24;
    if (! o.stems && ! o.mix) return;

    engine.stop();
    engine.saveProject();
    auto* job = new ExportJob (engine, project, o);
    job->onDone = [] (bool ok, String msg, File f) {
        AlertWindow::showMessageBoxAsync (ok ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon, "Esporta", msg);
        if (ok) f.revealToUser();
    };
    job->launchThread();
    folder = project.folder.getChildFile ("Export").getChildFile (Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"));
    folderPath.setText (folder.getFullPathName(), dontSendNotification);
}

void ExportPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto row = [&] (Label& l, Component& c) {
        auto rr = r.removeFromTop (36);
        l.setBounds (rr.removeFromLeft (150));
        c.setBounds (rr.reduced (0, 3));
        r.removeFromTop (4);
    };
    row (lRange, rangeBox);
    {
        auto rr = r.removeFromTop (36);
        lFrom.setBounds (rr.removeFromLeft (150));
        auto half = rr.getWidth() / 2;
        fromBox.setBounds (rr.removeFromLeft (half - 60).reduced (0, 3));
        lTo.setBounds (rr.removeFromLeft (90));
        toBox.setBounds (rr.reduced (0, 3));
        r.removeFromTop (4);
    }
    {
        auto rr = r.removeFromTop (36);
        lFolder.setBounds (rr.removeFromLeft (150));
        bFolder.setBounds (rr.removeFromRight (180).reduced (0, 3));
        folderPath.setBounds (rr);
        r.removeFromTop (8);
    }
    tStems.setBounds (r.removeFromTop (30));
    tAls.setBounds (r.removeFromTop (30).withTrimmedLeft (24));
    tMix.setBounds (r.removeFromTop (30));
    r.removeFromTop (6);
    row (lMix, mixBox);
    row (lFormat, formatBox);
    row (lKbps, kbpsBox);
    row (lRate, rateBox);
    row (lBits, bitsBox);
    auto b = r.removeFromBottom (50);
    bExport.setBounds (b.removeFromRight (180).reduced (4));
    bClose.setBounds (b.removeFromRight (140).reduced (4));
    note.setBounds (r);
}
