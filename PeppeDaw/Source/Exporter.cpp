#include "Exporter.h"
#include "Lang.h"
#include "AlsWriter.h"
#include "../ThirdParty/lame/lame.h"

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

// Scrittura MP3 con LAME (incluso nel programma)
class Mp3Writer
{
public:
    Mp3Writer (const File& f, int rate, int channels, int kbps, int vbr) : chans (channels)
    {
        f.deleteFile();
        stream = f.createOutputStream();
        enc = lame_init();
        if (enc == nullptr) return;
        lame_set_in_samplerate (enc, rate);
        lame_set_out_samplerate (enc, rate);
        lame_set_num_channels (enc, channels);
        lame_set_mode (enc, channels == 1 ? MONO : JOINT_STEREO);
        if (vbr >= 0) { lame_set_VBR (enc, vbr_mtrh); lame_set_VBR_quality (enc, (float) vbr); }
        else lame_set_brate (enc, kbps);
        lame_set_quality (enc, 2);
        lame_set_bWriteVbrTag (enc, 1);              // la durata giusta anche con i bit variabili
        lame_set_write_id3tag_automatic (enc, 0);
        if (lame_init_params (enc) < 0) { lame_close (enc); enc = nullptr; }
    }
    ~Mp3Writer()
    {
        if (enc == nullptr) return;
        out.resize (16384);
        const int n = lame_encode_flush (enc, out.data(), (int) out.size());
        if (stream != nullptr && n > 0) stream->write (out.data(), (size_t) n);
        if (stream != nullptr)
        {
            stream->flush();
            const auto tag = lame_get_lametag_frame (enc, out.data(), out.size());
            if (tag > 0 && tag <= out.size() && stream->setPosition (0)) stream->write (out.data(), tag);
        }
        lame_close (enc);
    }
    bool isOk() const { return enc != nullptr && stream != nullptr; }
    void write (const float* const* data, int n)
    {
        // sopra lo zero si taglia, come farebbe un WAV: il programma avvisa a fine esportazione
        for (int c = 0; c < 2; ++c)
        {
            buf[c].resize ((size_t) n);
            FloatVectorOperations::clip (buf[c].data(), data[jmin (c, chans - 1)], -1.0f, 1.0f, n);
        }
        out.resize ((size_t) (n * 5 / 4 + 7200));
        const int k = lame_encode_buffer_ieee_float (enc, buf[0].data(), buf[1].data(), n, out.data(), (int) out.size());
        if (stream != nullptr && k > 0) stream->write (out.data(), (size_t) k);
    }

private:
    int chans;
    lame_t enc = nullptr;
    std::vector<float> buf[2];
    std::vector<unsigned char> out;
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
    if (userPressedCancel) { worker.ok = false; worker.result = TR ("Esportazione annullata."); }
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
    if (opt.stems && ok && ! exportMidi()) ok = false;
    if (threadShouldExit()) { result = TR ("Esportazione annullata."); return; }
    if (opt.als && opt.stems && ok)
        if (! writeAls (outRate)) ok = false;
    if (opt.mix && ok)
    {
        double mixRate = outRate;
        if (opt.mp3 && mixRate != 44100.0 && mixRate != 48000.0 && mixRate != 32000.0)
            mixRate = std::fmod (project.sampleRate, 44100.0) == 0.0 ? 44100.0 : 48000.0;
        if (! exportMix (mixRate)) ok = false;
    }
    if (ok && opt.zip && ! threadShouldExit())
    {
        setStatusMessage (TR ("File ZIP..."));
        ZipFile::Builder b;
        for (auto& f : opt.folder.findChildFiles (File::findFiles, true))
            b.addFile (f, 6, opt.folder.getFileName() + "/" + f.getRelativePathFrom (opt.folder).replaceCharacter ('\\', '/'));
        auto z = opt.folder.getSiblingFile (opt.folder.getFileName() + ".zip");
        z.deleteFile();
        FileOutputStream os (z);
        if (! os.openedOk() || ! b.writeToStream (os, nullptr)) { ok = false; result = TR ("Impossibile creare il file ZIP."); }
    }
    if (threadShouldExit()) result = TR ("Esportazione annullata.");
    else if (ok) result = TR ("Esportazione completata in:\n") + (opt.stems || opt.name.isEmpty() ? opt.folder : opt.folder.getChildFile (opt.name + (opt.mp3 ? ".mp3" : ".wav"))).getFullPathName() + (opt.zip ? TR ("\n(e file ZIP accanto)") : "");
    else if (result.isEmpty()) result = TR ("Errore durante l'esportazione.");
    if (ok && opt.mix && opt.normalize && ! threadShouldExit())
    {
        result << TR ("\n\nNormalizzato: volume del mix ") << (normalizedBy >= 0 ? "+" : "") << String (normalizedBy, 1).replaceCharacter ('.', lang::decimal()) << " dB.";
        if (mixPeakDb > 6.0f)
            result << TR ("\n\nAttenzione: il mix superava lo zero di ") << String (roundToInt (mixPeakDb))
                   << TR (" dB, quindi \xc3\xa8 stato abbassato tutto e gli strumenti pi\xc3\xb9 bassi possono sentirsi poco. Controlla nel mixer quale traccia o effetto va in rosso.");
    }
    if (ok && opt.mix && ! opt.normalize && engine.lastExportPeak() > 1.01 && ! threadShouldExit())
        result << TR ("\n\nAttenzione: nei punti pi\xc3\xb9 forti il mix supera lo zero e distorce. Abbassa il Master di circa ")
               << String ((int) std::ceil (Decibels::gainToDecibels (engine.lastExportPeak()) + 0.5)) << TR (" dB ed esporta di nuovo.");
}

bool ExportWorker::exportStems (double outRate)
{
    const int64 total = jmax ((int64) 1, opt.end - opt.start);
    int num = 1;
    for (size_t ti = 0; ti < project.tracks.size(); ++ti)
    {
        auto& t = project.tracks[ti];
        if (t.midi || project.isOff (t)) continue;
        bool has = false;
        for (auto& c : t.clips) if (c.start < opt.end && c.end() > opt.start) has = true;
        if (! has) continue;
        setStatusMessage (TR ("Traccia: ") + t.name);
        const int chans = t.stereo ? 2 : 1;
        auto name = (opt.name.isNotEmpty() ? opt.name + " - " : String()) + String (num++).paddedLeft ('0', 2) + " " + File::createLegalFileName (t.name) + ".wav";
        auto file = opt.folder.getChildFile (name);
        auto writer = makeWav (file, outRate, chans, opt.bits);
        if (writer == nullptr) { result = TR ("Impossibile scrivere ") + name; return false; }

        std::vector<std::unique_ptr<AudioFormatReader>> readers;
        for (auto& c : t.clips)
        {
            auto f = opt.useFx && c.fxFile.isNotEmpty() ? c.fxFile : t.soundFile (c);
            readers.emplace_back (engine.formats.createReaderFor (project.folder.getChildFile (f)));
        }

        StreamResampler rs (project.sampleRate, outRate, chans);
        AudioBuffer<float> buf (chans, 4096), tmp (2, 4096), rsOut;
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
                const int64 s = jmax (pos, c.start), e = jmin (pos + n, c.end());
                if (e <= s) continue;
                const int len = (int) (e - s);
                tmp.clear();
                readers[ci]->read (&tmp, 0, len, s - c.start + (opt.useFx && c.fxFile.isNotEmpty() ? c.offset : t.soundOffset (c)), true, readers[ci]->numChannels > 1);
                if (readers[ci]->numChannels == 1) tmp.copyFrom (1, 0, tmp, 0, 0, len);
                if (c.gainDb != 0.0f) tmp.applyGain (0, len, Decibels::decibelsToGain (c.gainDb, -100.0f));
                // dissolvenze della registrazione
                for (int i = 0; i < len; ++i)
                {
                    const int64 tt = s - c.start + i;
                    float g = 1.0f;
                    if (c.fadeIn > 0 && tt < c.fadeIn) g = (float) tt / (float) c.fadeIn;
                    if (c.fadeOut > 0 && c.length - tt < c.fadeOut) g = jmin (g, (float) (c.length - tt) / (float) c.fadeOut);
                    if (g < 1.0f) { tmp.setSample (0, i, tmp.getSample (0, i) * g); tmp.setSample (1, i, tmp.getSample (1, i) * g); }
                }
                for (int ch = 0; ch < chans; ++ch) buf.addFrom (ch, (int) (s - pos), tmp, ch, 0, len);
            }
            const bool last = pos + n >= opt.end;
            if (rs.isBypass()) writer->writeFromAudioSampleBuffer (buf, 0, n);
            else
            {
                const float* d[2] = { buf.getReadPointer (0), buf.getReadPointer (chans - 1) };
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

// tracce MIDI: un file .mid per traccia, allineato all'inizio dell'intervallo
bool ExportWorker::exportMidi()
{
    int num = stemFiles.size() + 1;
    for (size_t ti = 0; ti < project.tracks.size(); ++ti)
    {
        auto& t = project.tracks[ti];
        if (! t.midi || project.isOff (t)) continue;
        std::vector<std::pair<int64, MidiMessage>> ev;
        for (auto& c : t.clips)
        {
            if (! c.midi || c.end() <= opt.start || c.start >= opt.end) continue;
            MidiMessageSequence seq;
            if (! AudioEngine::loadMidiFile (project.clipFile (c), project.sampleRate, seq)) continue;
            for (auto* e : seq)
            {
                const int64 at = c.start - c.offset + (int64) e->message.getTimeStamp();
                if (at < jmax (opt.start, c.start) || at >= jmin (opt.end, c.end())) continue;
                ev.push_back ({ at - opt.start, e->message });
            }
        }
        if (ev.empty()) continue;
        std::stable_sort (ev.begin(), ev.end(), [] (auto& a, auto& b) { return a.first < b.first; });
        auto name = String (num++).paddedLeft ('0', 2) + " " + File::createLegalFileName (t.name) + ".mid";
        if (! AudioEngine::saveMidiFile (opt.folder.getChildFile (name), ev, project.sampleRate, project.bpm, project.sigNum, project.sigDen))
        {
            result = TR ("Impossibile scrivere ") + name;
            return false;
        }
        midiTracks.push_back ((int) ti);
        midiFiles.add (name);
    }
    return true;
}

bool ExportWorker::exportMix (double outRate)
{
    setStatusMessage (TR ("Mix completo..."));
    const int chans = opt.mixMono ? 1 : 2;
    const auto base = opt.name.isNotEmpty() ? opt.name + (opt.stems ? " - Mix" : "")
                                            : File::createLegalFileName (project.name) + " - Mix" + (opt.mixMono ? " mono" : " stereo");
    std::unique_ptr<AudioFormatWriter> wav;
    std::unique_ptr<Mp3Writer> mp3;
    // con Normalizza il mix si calcola una volta sola in un file di passaggio, poi si scrive col volume giusto
    std::unique_ptr<TemporaryFile> tempFile;
    std::unique_ptr<FileOutputStream> temp;
    if (opt.normalize)
    {
        tempFile = std::make_unique<TemporaryFile> (opt.folder.getChildFile (base + ".tmp"));
        temp = tempFile->getFile().createOutputStream();
        if (temp == nullptr) { result = TR ("Impossibile creare il file del mix."); return false; }
    }
    if (opt.mp3)
    {
        mp3 = std::make_unique<Mp3Writer> (opt.folder.getChildFile (base + ".mp3"), (int) outRate, chans, opt.mp3Kbps, opt.mp3Vbr);
        if (! mp3->isOk()) { result = TR ("Impossibile creare il file MP3."); return false; }
    }
    else
    {
        wav = makeWav (opt.folder.getChildFile (base + ".wav"), outRate, chans, opt.bits);
        if (wav == nullptr) { result = TR ("Impossibile creare il file del mix."); return false; }
    }

    auto writeOut = [&] (const float* const* data, int n)
    {
        if (mp3) { mp3->write (data, n); return true; }
        AudioBuffer<float> view (const_cast<float* const*> (data), chans, n);
        return wav->writeFromAudioSampleBuffer (view, 0, n);
    };
    engine.beginExport();
    float peak = 0.0f;
    const double share = opt.stems ? 0.5 : 1.0, renderShare = opt.normalize ? 0.9 : 1.0;
    bool diskFull = false;
    const int64 total = jmax ((int64) 1, opt.end - opt.start);
    StreamResampler rs (project.sampleRate, outRate, chans);
    AudioBuffer<float> master (2, 1024), mono (1, 1024), rsOut;
    bool okRun = true;
    const int64 target = (int64) std::llround ((double) (opt.end - opt.start) * outRate / project.sampleRate);
    int64 written = 0;
    std::vector<int> blocks;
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
            if (temp != nullptr)
            {
                for (int c = 0; c < chans && ! diskFull; ++c)
                {
                    const auto mm = FloatVectorOperations::findMinAndMax (outData[c], outN);
                    peak = jmax (peak, mm.getEnd(), -mm.getStart());
                    diskFull = ! temp->write (outData[c], sizeof (float) * (size_t) outN);
                }
                blocks.push_back (outN);
            }
            else diskFull = ! writeOut (outData, outN);
            if (diskFull) { result = TR ("Il disco \xc3\xa8 pieno o non si riesce a scrivere: esportazione non completata."); okRun = false; break; }
        }
        setProgress (1.0 - share + (double) (pos - opt.start) / (double) total * share * renderShare);
    }
    engine.endExport();
    if (temp != nullptr && okRun)
    {
        temp->flush();
        temp.reset();
        const float gain = peak > 1.0e-5f ? Decibels::decibelsToGain (-1.0f) / peak : 1.0f;
        normalizedBy = Decibels::gainToDecibels (gain, -200.0f);
        mixPeakDb = Decibels::gainToDecibels (peak, -200.0f);
        FileInputStream in (tempFile->getFile());
        AudioBuffer<float> b;
        for (size_t k = 0; k < blocks.size() && okRun; ++k)
        {
            if (threadShouldExit()) { okRun = false; break; }
            const int n = blocks[k];
            b.setSize (chans, n, false, false, true);
            for (int c = 0; c < chans; ++c) okRun = okRun && in.read (b.getWritePointer (c), (int) sizeof (float) * n) == (int) sizeof (float) * n;
            b.applyGain (gain);
            okRun = okRun && writeOut (b.getArrayOfReadPointers(), n);
            if (! okRun) result = TR ("Il disco \xc3\xa8 pieno o non si riesce a scrivere: esportazione non completata.");
            if (k % 64 == 0) setProgress (1.0 - share * (1.0 - renderShare) * (1.0 - (double) k / (double) blocks.size()));
        }
    }
    temp.reset();
    if (! okRun)       // annullato: niente file tagliati a meta
    {
        mp3.reset();
        wav.reset();
        opt.folder.getChildFile (base + (opt.mp3 ? ".mp3" : ".wav")).deleteFile();
    }
    return okRun;
}

bool ExportWorker::writeAls (double outRate)
{
    setStatusMessage (TR ("Progetto Ableton..."));
    std::vector<AlsWriter::TrackInfo> tracks;
    const int64 len = opt.end - opt.start;
    for (int i = 0; i < stemFiles.size(); ++i)
        {
        AlsWriter::TrackInfo ti;
        ti.name = project.tracks[(size_t) stemTracks[(size_t) i]].name;
        ti.file = stemFiles[i];
        ti.lengthSamples = (int64) std::llround ((double) len * outRate / project.sampleRate);
        ti.volumeDb = project.tracks[(size_t) stemTracks[(size_t) i]].volumeDb;
        ti.pan = project.tracks[(size_t) stemTracks[(size_t) i]].pan;
        tracks.push_back (ti);
    }
    for (int i = 0; i < midiFiles.size(); ++i)
    {
        AlsWriter::TrackInfo ti;
        auto& t = project.tracks[(size_t) midiTracks[(size_t) i]];
        ti.name = t.name; ti.midi = true; ti.lengthSamples = (int64) std::llround ((double) len * outRate / project.sampleRate);
        ti.volumeDb = t.volumeDb; ti.pan = t.pan;
        MidiMessageSequence seq;
        if (AudioEngine::loadMidiFile (opt.folder.getChildFile (midiFiles[i]), project.sampleRate, seq))
        {
            const double beatsPerSample = project.bpm / 60.0 / project.sampleRate;
            for (auto* e : seq)
                if (e->message.isNoteOn())
                {
                    const double st = e->message.getTimeStamp();
                    const double en = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : st + project.sampleRate * 0.1;
                    ti.notes.push_back ({ st * beatsPerSample, (en - st) * beatsPerSample, e->message.getNoteNumber(), (int) e->message.getVelocity() });
                }
        }
        tracks.push_back (ti);
    }
    auto f = opt.folder.getChildFile ((opt.name.isNotEmpty() ? opt.name : File::createLegalFileName (project.name)) + ".als");
    if (! AlsWriter::write (f, tracks, outRate, project.bpm, project.sigNum, project.sigDen, result, opt.live10)) return false;
    return true;
}

//==============================================================================
ExportPanel::ExportPanel (AudioEngine& e, Project& p, int64 s, int64 en) : engine (e), project (p), selS (s), selE (en)
{
    auto label = [this] (Label& l, const String& t) { l.setText (t, dontSendNotification); l.setFont (FontOptions (16.0f)); addAndMakeVisible (l); };
    label (lRange, TR ("Intervallo"));
    label (lFrom, TR ("Dal marker"));
    label (lTo, TR ("al marker"));
    label (lRate, TR ("Frequenza"));
    label (lBits, "Bit (WAV)");
    label (lMix, "Mix");
    label (lFormat, TR ("Formato mix"));
    label (lKbps, TR ("Qualit\xc3\xa0 MP3"));
    label (lVersion, TR ("Versione tracce"));
    for (auto& t : project.tracks) for (auto& c : t.clips) if (c.fxFile.isNotEmpty()) hasFx = true;
    versionBox.addItem (TR ("Pulite (senza plugin)"), 1);
    versionBox.addItem (TR ("Con i plugin"), 2);
    versionBox.setSelectedId (1, dontSendNotification);
    liveBox.addItem (TR ("Ableton 12"), 1);
    liveBox.addItem (TR ("Ableton 10 e successivi"), 2);
    liveBox.setSelectedId (engine.settings().getIntValue ("esporta_ableton", 1) == 2 ? 2 : 1, dontSendNotification);
    liveBox.setTooltip (TR ("Ableton 10 e successivi: dentro il progetto ci sono le tracce audio; le MIDI restano file .mid nella stessa cartella, da trascinare dentro."));
    liveBox.onChange = [this] { engine.settings().setValue ("esporta_ableton", liveBox.getSelectedId()); };
    addAndMakeVisible (liveBox);
    versionBox.setEnabled (hasFx);
    if (! hasFx) versionBox.setTooltip (TR ("Ci sono solo le registrazioni pulite"));
    note.setColour (Label::textColourId, col::dim);
    note.setFont (FontOptions (13.0f));
    note.setText (TR ("Le tracce separate sono le registrazioni (WAV), allineate all'inizio dell'intervallo; "
                                    "le tracce MIDI escono come file .mid e, per Ableton 12, anche dentro il progetto. "
                                    "Il mix passa da plugin, EQ, volumi e pan, senza metronomo. "
                                    "Dopo aver premuto Esporta scegli dove salvare e con che nome. "
                                    "Nel progetto Ableton i REC sono spenti e le tracce audio non hanno ingressi."), dontSendNotification);
    note.setJustificationType (Justification::topLeft);
    addAndMakeVisible (note);

    rangeBox.addItem (TR ("Tutto il progetto"), 1);
    if (selE > selS) rangeBox.addItem (TR ("Selezione sulla timeline"), 2);
    if (project.markers.size() >= 2) rangeBox.addItem (TR ("Tra due marker"), 3);
    rangeBox.setSelectedId (selE > selS ? 2 : 1, dontSendNotification);
    for (int i = 0; i < (int) project.markers.size(); ++i)
    {
        fromBox.addItem (project.markers[(size_t) i].name, i + 1);
        toBox.addItem (project.markers[(size_t) i].name, i + 1);
    }
    fromBox.setSelectedId (1, dontSendNotification);
    toBox.setSelectedId (jmin (2, (int) project.markers.size()), dontSendNotification);

    rateBox.addItem (TR ("Come il progetto (") + String (project.sampleRate / 1000.0, 1) + " kHz)", 1);
    rateBox.addItem (TR ("44,1 kHz"), 2);
    rateBox.addItem ("48 kHz", 3);
    rateBox.addItem (TR ("88,2 kHz"), 4);
    rateBox.addItem ("96 kHz", 5);
    rateBox.setTooltip (TR ("Vale per il mix e per le tracce separate. L'MP3 arriva al massimo a 48 kHz: sopra, esce da solo a 44,1 o 48."));
    rateBox.setSelectedId (1, dontSendNotification);
    bitsBox.addItemList ({ "16 bit", "24 bit", "32 bit float" }, 1);
    bitsBox.setSelectedItemIndex (project.bits == 16 ? 0 : project.bits == 32 ? 2 : 1, dontSendNotification);
    mixBox.addItemList ({ "Stereo", "Mono" }, 1);
    mixBox.setSelectedItemIndex (0, dontSendNotification);
    formatBox.addItemList ({ "WAV", "MP3" }, 1);
    formatBox.setSelectedItemIndex (0, dontSendNotification);
    kbpsBox.addItemList ({ "128 kbps", "192 kbps", "320 kbps", TR ("Bit variabili, leggero"), TR ("Bit variabili, alta qualit\xc3\xa0") }, 1);
    kbpsBox.setSelectedItemIndex (2, dontSendNotification);

    tStems.setToggleState (true, dontSendNotification);
    tAls.setToggleState (true, dontSendNotification);
    tMix.setToggleState (true, dontSendNotification);
    for (auto* c : { (Component*) &rangeBox, (Component*) &fromBox, (Component*) &toBox, (Component*) &rateBox, (Component*) &bitsBox,
                     (Component*) &mixBox, (Component*) &formatBox, (Component*) &kbpsBox, (Component*) &tStems, (Component*) &tAls,
                     (Component*) &tMix, (Component*) &tNorm, (Component*) &presetBox, (Component*) &tZip, (Component*) &versionBox, (Component*) &bExport, (Component*) &bClose })
        addAndMakeVisible (c);

    // preimpostazioni: riempiono la finestra, poi si puo cambiare tutto a mano
    label (lPreset, TR ("Preimpostazione"));
    presetBox.addItem (TR ("Personalizzata"), 1);
    presetBox.addItem (TR ("Social: MP3 128 kbps, leggero da inviare"), 2);
    presetBox.addItem (TR ("Qualit\xc3\xa0 alta: MP3 320 kbps"), 3);
    presetBox.addItem (TR ("Per NAM: WAV mono, 48 kHz, 24 bit"), 4);
    presetBox.setSelectedId (1, dontSendNotification);
    presetBox.onChange = [this] { applyPreset (presetBox.getSelectedId()); };
    tNorm.setTooltip (TR ("Porta il punto pi\xc3\xb9 forte del mix a -1 dB: abbassa se supera lo zero, alza se \xc3\xa8 basso. L'equilibrio del mix non cambia. Le tracce separate restano come sono."));
    auto own = [this] { if (! settingPreset) presetBox.setSelectedId (1, dontSendNotification); updateEnabled(); };
    for (auto* cb : { &formatBox, &mixBox, &kbpsBox, &rateBox, &bitsBox }) cb->onChange = own;
    for (auto* tb : { &tStems, &tMix, &tNorm }) tb->onClick = own;
    rangeBox.onChange = [this] { updateEnabled(); };
    tAls.onClick = [this] { updateEnabled(); };
    bExport.onClick = [this] { doExport(); };
    bClose.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };
    updateEnabled();
    setSize (720, 610);
}

void ExportPanel::applyPreset (int id)
{
    if (id < 2) return;
    const ScopedValueSetter<bool> s (settingPreset, true);
    tStems.setToggleState (false, dontSendNotification);
    tMix.setToggleState (true, dontSendNotification);
    mixBox.setSelectedItemIndex (id == 4 ? 1 : 0, dontSendNotification);
    formatBox.setSelectedItemIndex (id == 4 ? 0 : 1, dontSendNotification);
    if (id == 2) kbpsBox.setSelectedItemIndex (0, dontSendNotification);
    if (id == 3) kbpsBox.setSelectedItemIndex (2, dontSendNotification);
    rateBox.setSelectedId (id == 4 ? 3 : 1, dontSendNotification);
    if (id == 4)
    {
        bitsBox.setSelectedItemIndex (1, dontSendNotification);
        tNorm.setToggleState (false, dontSendNotification);          // per il NAM il livello non si tocca
    }
    updateEnabled();
}

void ExportPanel::updateEnabled()
{
    const bool markers = rangeBox.getSelectedId() == 3;
    fromBox.setEnabled (markers); toBox.setEnabled (markers);
    tAls.setEnabled (tStems.getToggleState());
    liveBox.setEnabled (tStems.getToggleState() && tAls.getToggleState());
    const bool mix = tMix.getToggleState();
    mixBox.setEnabled (mix); formatBox.setEnabled (mix);
    kbpsBox.setEnabled (mix && formatBox.getSelectedItemIndex() == 1);
    tNorm.setEnabled (mix);
    bitsBox.setEnabled (tStems.getToggleState() || formatBox.getSelectedItemIndex() == 0);
    versionBox.setEnabled (hasFx && tStems.getToggleState());
    tZip.setEnabled (tStems.getToggleState());
}

bool ExportPanel::readOptions (ExportOptions& o)
{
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
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Esporta"), TR ("L'intervallo scelto \xc3\xa8 vuoto: non c'\xc3\xa8 niente da esportare."));
        return false;
    }
    o.stems = tStems.getToggleState();
    o.zip = o.stems && tZip.getToggleState();
    o.useFx = hasFx && versionBox.getSelectedId() == 2;
    o.als = o.stems && tAls.getToggleState();
    o.live10 = liveBox.getSelectedId() == 2;
    o.mix = tMix.getToggleState();
    o.mixMono = mixBox.getSelectedItemIndex() == 1;
    o.mp3 = formatBox.getSelectedItemIndex() == 1;
    o.mp3Kbps = kbpsBox.getSelectedItemIndex() == 0 ? 128 : kbpsBox.getSelectedItemIndex() == 1 ? 192 : 320;
    o.mp3Vbr = kbpsBox.getSelectedItemIndex() == 3 ? 5 : kbpsBox.getSelectedItemIndex() == 4 ? 2 : -1;
    o.normalize = o.mix && tNorm.getToggleState();
    const double rates[] = { 0.0, 44100.0, 48000.0, 88200.0, 96000.0 };
    o.rate = rates[jlimit (0, 4, rateBox.getSelectedId() - 1)];
    o.bits = bitsBox.getSelectedItemIndex() == 0 ? 16 : bitsBox.getSelectedItemIndex() == 2 ? 32 : 24;
    return o.stems || o.mix;
}

// prima si preme Esporta, poi si sceglie dove e con che nome
void ExportPanel::doExport()
{
    ExportOptions o;
    if (! readOptions (o)) return;
    const String ext = o.stems ? "" : o.mp3 ? ".mp3" : ".wav";
    File where (engine.settings().getValue ("esporta_cartella"));
    if (! where.isDirectory())
    {
        where = dawDocumentsFolder().getChildFile (TR ("Esportazioni"));
        where.createDirectory();
    }
    const auto base = File::createLegalFileName (project.name) + (! o.stems ? "" : o.als ? " - Ableton" : String (TR (" - Tracce")));
    auto first = where.getChildFile (base + ext);
    for (int k = 2; first.exists(); ++k) first = where.getChildFile (base + " (" + String (k) + ")" + ext);
    chooser = std::make_unique<FileChooser> (o.stems ? TR ("Dove creare la cartella delle tracce") : TR ("Dove salvare il file"), first, o.stems ? String() : "*" + ext);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles
                          | (o.stems ? 0 : (int) FileBrowserComponent::warnAboutOverwriting), [this, o, ext] (const FileChooser& fc) mutable {
        auto f = fc.getResult();
        if (f == File()) return;
        if (o.stems)
        {
            // una cartella nuova con dentro tutto: non si mescola mai a quello che c'e gia
            auto d = f;
            for (int k = 2; d.exists(); ++k) d = f.getSiblingFile (f.getFileName() + " (" + String (k) + ")");
            o.folder = d;
            o.name = f.getFileName();
        }
        else
        {
            if (! f.getFileName().endsWithIgnoreCase (ext)) f = f.getSiblingFile (f.getFileName() + ext);
            o.folder = f.getParentDirectory();
            o.name = f.getFileName().dropLastCharacters (ext.length());
        }
        engine.settings().setValue ("esporta_cartella", f.getParentDirectory().getFullPathName());
        start (o);
    });
}

void ExportPanel::start (ExportOptions o)
{
    engine.stop();
    auto* job = new ExportJob (engine, project, o);
    const auto made = o.stems ? o.folder : o.folder.getChildFile (o.name + (o.mp3 ? ".mp3" : ".wav"));
    job->onDone = [made] (bool ok, String msg, File) {
        auto* aw = new AlertWindow (TR ("Esporta"), msg, ok ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon);
        if (ok) aw->addButton (TR ("Mostra il file"), 1, KeyPress (KeyPress::returnKey));
        aw->addButton (ok ? TR ("Chiudi") : "OK", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([made] (int r) { if (r == 1) made.revealToUser(); }), true);
    };
    job->launchThread();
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
    row (lPreset, presetBox);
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
    tStems.setBounds (r.removeFromTop (30));
    {
        auto rr = r.removeFromTop (34).withTrimmedLeft (24);
        tAls.setBounds (rr.removeFromLeft (230));
        liveBox.setBounds (rr.reduced (0, 3));
    }
    {
        auto rr = r.removeFromTop (34).withTrimmedLeft (24);
        lVersion.setBounds (rr.removeFromLeft (126));
        versionBox.setBounds (rr.reduced (0, 3));
    }
    tMix.setBounds (r.removeFromTop (30));
    r.removeFromTop (4);
    row (lMix, mixBox);
    row (lFormat, formatBox);
    row (lKbps, kbpsBox);
    row (lRate, rateBox);
    row (lBits, bitsBox);
    r.removeFromTop (4);
    tNorm.setBounds (r.removeFromTop (30));
    tZip.setBounds (r.removeFromTop (30));
    auto b = r.removeFromBottom (50);
    bExport.setBounds (b.removeFromRight (180).reduced (4));
    bClose.setBounds (b.removeFromRight (140).reduced (4));
    note.setBounds (r);
}
