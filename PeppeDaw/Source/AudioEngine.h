#pragma once
#include "PluginExam.h"
#include "Wide.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Project.h"
#include "PluginHost.h"
#include "Eq.h"

static constexpr int maxOutChannels = 64;

// Catena di una traccia: EQ interno + 4 plugin (sopravvive alle ricostruzioni delle tracce)
struct Chain
{
    std::array<std::unique_ptr<juce::AudioProcessor>, kSlots> slot;
    std::array<std::atomic<bool>, kSlots> bypass {};
    std::array<std::atomic<int>, kSlots> bad {};                 // blocchi rovinati da questo plugin (azzerati)
    std::array<float, kSlots> mix = [] { std::array<float, kSlots> a; a.fill (1.0f); return a; }();   // dissolvenza del bypass (solo thread audio)
    TrackEq eq;
    std::atomic<int> eqPos { 0 };
    std::atomic<bool> allNotesOff { false };
    juce::SpinLock lock;
    std::array<std::atomic<juce::int64>, kSlots> ticks {};       // tempo speso da ogni plugin (prova di tenuta)
    std::array<PluginExam, kSlots> exam;                         // esame durante play ed esportazione (vedi PluginExam.h)
    std::array<const char*, kSlots> spot {};   // nome per la diagnostica
};

// Seconda scheda per il riascolto silenzioso (es. la scheda interna del computer)
class SecondOutput : public juce::AudioIODeviceCallback
{
public:
    SecondOutput();
    ~SecondOutput() override;
    bool open (const juce::String& type, const juce::String& name, double rate, juce::String& error);
    void close();
    bool isOpen() const { return opened.load(); }
    void push (const float* l, const float* r, int n);
    juce::AudioDeviceManager manager;

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}

private:
    static constexpr int fifoSize = 1 << 17;
    juce::AbstractFifo fifo { fifoSize };
    juce::AudioBuffer<float> data { 2, fifoSize };
    std::atomic<bool> opened { false };
    double rate = 48000.0;
};

// Motore audio: riproduzione, registrazione, mixer, plugin, MIDI, metronomo
class AudioEngine : public juce::AudioIODeviceCallback, private juce::MidiInputCallback
{
public:
    AudioEngine();
    ~AudioEngine() override;

    juce::AudioDeviceManager deviceManager;
    juce::AudioFormatManager formats;
    PluginHost plugins;
    SecondOutput second;

    void setProject (Project* p);       // nullptr = nessun progetto
    Project* getProject() const { return project; }
    void rebuild();                     // dopo modifiche a tracce o registrazioni
    void updateTrackFlags();            // arm/mute/solo/ingressi/uscite/volumi/EQ/matrice cambiati
    void saveProject();                 // salva anche lo stato dei plugin
    bool backupProject (bool readPlugins = true);               // backup silenzioso (non tocca il progetto salvato)
    static juce::File backupFile();
    bool takeNewRecordings() { return newRecordings.exchange (false); }
    void capturePluginStates();         // copia nel progetto lo stato dei plugin
    void capturePluginState (int track, int slot);
    bool liveInUse() const;             // si sta suonando dal vivo attraverso il programma

    // catena plugin
    void syncChains();
    bool setPlugin (int track, int slot, const PluginSlot& s, juce::String& error);
    bool loadSlot (int track, int slot, juce::String& error);   // carica il plugin dello slot gia nel progetto
    void unloadSlot (int track, int slot);                      // toglie l'istanza ma lascia lo slot nel progetto
    void removePlugin (int track, int slot);
    void movePlugin (int track, int from, int to);
    void setBypass (int track, int slot, bool b);
    void refreshOff();                                          // dopo il passaggio tra Studio e prove
    void setTrackOff (int track, bool off);                     // disattivata: non suona e i plugin escono dalla memoria
    float getMonoLoss() const { return monoLoss.load(); }       // dB che il master perde se lo ascolti in mono
    juce::AudioProcessor* getPlugin (int track, int slot);
    void addTrackChain();
    void removeTrackChain (int index);
    void moveTrackChain (int from, int to);

    bool play();
    void stop();
    bool record();                      // false se non si puo registrare
    bool isPlaying() const   { return playing.load(); }
    bool isRecording() const { return recording.load(); }
    bool isCounting() const  { return countRemaining.load() > 0; }
    int countBeatsLeft() const;
    juce::int64 getPosition() const { return position.load(); }

    // prova prima/dopo di "Pulisci": un pezzo che gira a ripetizione, a trasporto fermo
    struct Audition { juce::AudioBuffer<float> before, after; };
    void setAudition (std::shared_ptr<Audition>);
    std::atomic<bool> auditionAfter { true };
    double lastExportPeak() const { return exportPeak; }
    juce::int64 getRecordStart() const { return recordStart; }
    void setPosition (juce::int64 p);
    juce::PropertiesFile& settings() { return *props; }

    // Bridge Mixer: soundcheck virtuale
    void setSoundcheck (bool on) { soundcheck = on; }
    bool isSoundcheck() const    { return soundcheck.load(); }

    // dissolvenza generale (cambio di modello con plugin diversi)
    void fadeOutputs (bool down);
    bool isFadedOut() const { return fadeTarget.load() < 0.5f && fadeGain < 0.001f; }

    juce::StringArray getInputNames() const;
    juce::StringArray getOutputNames() const;
    float getInputLevel (int track) const;
    // registrazione: 0 = non arriva niente (e non e mai arrivato), 1 = e arrivato ma ora c'e silenzio, 2 = arriva
    int getSignalState (int track) const;
    bool getClip (int track) const;
    void resetClip (int track);
    static constexpr int peakStep = 512;
    // copia i picchi registrati dalla posizione 'from'; restituisce quanti ce ne sono in tutto
    int copyRecPeaks (int track, int from, std::vector<float>& dst) const;
    float getOutputLevel (int track) const;
    float getChannelLevel (int ch) const { return ch >= 0 && ch < maxOutChannels ? chanLevel[(size_t) ch].load() : 0.0f; }
    float getMasterLevel (int ch) const { return masterLevel[ch & 1].load(); }
    float getListenLevel (int ch) const { return listenLevel[ch & 1].load(); }
    int getMidiActivity (int track) const;
    double deviceRate() const;
    int deviceBlock() const;
    bool rateMatches() const;
    void applyProjectRate();
    juce::String deviceDescription() const;
    juce::String deviceDetails() const;
    double getCpuLoad() const { return deviceManager.getCpuUsage(); }
    int getXRuns() const;               // picchi (audio arrivato in ritardo) dall'ultimo azzeramento, -1 = non disponibile
    void resetXRuns();
    void saveDeviceState();

    // MIDI
    // nota di prova per l'editor: suona per un attimo nello strumento della traccia
    void previewNote (int track, int channel, int pitch, int velocity)
    {
        previewReq = ((juce::uint32) (track + 1) << 20) | ((juce::uint32) (channel & 15) << 16) | ((juce::uint32) pitch << 8) | (juce::uint32) juce::jlimit (1, 127, velocity);
    }
    void refreshMidiDevices();
    void reopenMidi();                                         // chiude tutto e riapre dopo un attimo
    void midiTick();                                           // chiamata di continuo dalla finestra del progetto
    std::function<void()> onMidiDevicesChanged;               // tastiera accesa, spenta, collegata o liberata
    struct MidiInfo { juce::String name, last; int notes = 0, others = 0, sync = 0; bool open = true; };
    std::vector<MidiInfo> getMidiReport();
    juce::Array<juce::MidiDeviceInfo> getMidiInputs() const   { return midiInInfo; }
    juce::StringArray getBusyMidiInputs() const               { return midiBusy; }
    juce::Array<juce::MidiDeviceInfo> getMidiOutputs() const  { return juce::MidiOutput::getAvailableDevices(); }

    // riascolto su un'altra scheda (Bridge)
    bool openSecondOutput (juce::String& error);
    void closeSecondOutput() { second.close(); }

    // esportazione: il callback audio si ferma e il mix viene calcolato a parte
    void beginExport();
    void endExport();
    void renderOffline (juce::int64 pos, int n, juce::AudioBuffer<float>& master);

    // tracce gia passate dai plugin, prima di volume e pan (Esporta per Android)
    struct Tap
    {
        int from = -1;                                          // -1: le tracce; 0 in su: i ritorni degli effetti con solo quella traccia, mandata piena; -2: con tutte quelle richieste, mandate di adesso
        std::vector<bool> want, noEq, noWide;                           // per traccia: serve, senza il suo EQ (lo rifa l'app)
        std::vector<std::array<bool, kSlots>> noSlot;                // plugin da lasciare fuori
        std::vector<juce::AudioBuffer<float>> out;              // risultato, un buffer per traccia
    };
    void renderTap (juce::int64 pos, int n, Tap& t);
    void resetPlugins();                                        // code di riverberi ed eco a zero, tra un passaggio e l'altro

    // prova di tenuta: contatori scritti dal thread audio e letti (e azzerati) dalla finestra
    struct Stats
    {
        std::atomic<bool> on { false };
        std::atomic<juce::int64> usedUs { 0 }, spanUs { 0 };
        std::atomic<int> blocks { 0 }, over { 0 }, skipped { 0 }, late { 0 };
        std::atomic<float> maxLoad { 0.0f };
        juce::int64 last = 0;
    };
    Stats stats;
    void setFakeSignals (bool b) { fakeSignals = b; }
    juce::int64 takePluginTicks (int track, int slot)
    {
        return track < (int) chains.size() ? chains[(size_t) track]->ticks[(size_t) slot].exchange (0) : 0;
    }

    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

    // tempi di un clip MIDI letto da file (campioni dall'inizio del file)
    static bool loadMidiFile (const juce::File& f, double sampleRate, juce::MidiMessageSequence& out);
    static bool saveMidiFile (const juce::File& f, const std::vector<std::pair<juce::int64, juce::MidiMessage>>& ev,
                              double sampleRate, double bpm, int sigNum, int sigDen);

private:
    void processDevice (const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&);
    void fillFake (int n);
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

    struct ClipRt
    {
        juce::int64 start = 0, length = 0, offset = 0, fadeIn = 0, fadeOut = 0; float gain = 1.0f;
        int channels = 1;
        std::unique_ptr<juce::BufferingAudioReader> reader;
    };
    struct MidiClipRt
    {
        juce::int64 start = 0, length = 0, offset = 0;
        juce::MidiMessageSequence seq;   // tempi in campioni dall'inizio del file
    };
    struct TrackRt
    {
        std::vector<std::unique_ptr<ClipRt>> clips;
        std::vector<std::unique_ptr<MidiClipRt>> midiClips;
        std::shared_ptr<Chain> chain;
        std::atomic<bool> midi { false }, stereo { false }, mute { false }, arm { false }, solo { false }, monitor { false }, toMaster { false };
        std::atomic<int> input { -1 }, output { -1 }, midiDev { -1 }, midiCh { 0 }, midiOut { -1 };
        std::atomic<float> gain { 1.0f }, pan { 0.0f }, ret { 1.0f };
        std::array<std::atomic<float>, maxOutChannels> send {};
        std::atomic<float> level { 0.0f }, outLevel { 0.0f };
        std::atomic<bool> clip { false };        // ingresso arrivato a 0 dB (resta acceso finche lo spegni)
        // anteprima della registrazione: un picco ogni 'peakStep' campioni
        std::vector<float> recPeaks;
        std::atomic<int> recPeakCount { 0 };
        float accPeak = 0.0f;
        int accN = 0;
        std::atomic<int> midiActivity { 0 };
        std::atomic<bool> hadSignal { false };   // e arrivato qualcosa (da quando si registra)
        std::atomic<float> quietSec { 0.0f };    // da quanto non arriva niente
        std::atomic<int> badAudio { 0 };         // blocchi con numeri impossibili, azzerati
        int previewOff = 0;                      // nota di prova da chiudere (nota + 1)
        float lastL = 0.0f, lastR = 0.0f, lastRet = 0.0f;
        std::array<float, maxOutChannels> lastSend {};
        bool firstBlock = true;
        std::atomic<bool> off { false };
        WideProcessor wide;
        bool wideReady = false;
        bool fxBus = false;                      // effetto condiviso
        int fxSlot = -1;                         // indice del suo buffer d'ingresso
        int tapIndex = 0;
        struct SendRt { int fxSlot; float gain; bool pre; float last; };
        std::vector<SendRt> sends;               // aggiornate sotto lock
        // registrazione
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer, writerFx;
        juce::int64 recorded = 0;
        juce::String recFile, recFxFile;
        std::vector<std::pair<juce::int64, juce::MidiMessage>> midiRec;
        bool recordingMidi = false;
    };
    struct MidiIn
    {
        juce::MidiDeviceInfo info;
        std::unique_ptr<juce::MidiInput> device;
        juce::MidiMessageCollector collector;
        juce::MidiBuffer block;
        int notes = 0, others = 0, sync = 0;          // per il controllo MIDI (sotto midiLock)
        juce::MidiMessage last { 0xf8 };
    };
    void closeMidi (std::vector<std::unique_ptr<MidiIn>>&);
    juce::MidiDeviceListConnection midiWatch;
    std::uint64_t midiStamp = 0;
    juce::uint32 midiCheckAt = 0, midiBusyAt = 0, midiReopenAt = 0;
    int midiTries = 0;
    int badTick = 0;

    void renderTracks (const float* const* in, int numIn, float* const* out, int numOut, int n, int midiOffset,
                       juce::int64 pos, bool play, bool rec, bool offline, juce::AudioBuffer<float>& master,
                       juce::AudioBuffer<float>& listen);
    void renderClip (ClipRt& c, juce::int64 pos, int n, float* l, float* r);
    void runChain (TrackRt& tr, int n, juce::MidiBuffer& midi);
    void addClicks (float* dst, int n, juce::int64 startSample);
    void startRecordingNow();
    juce::MidiOutput* midiOutput (int index);

    Project* project = nullptr;
    std::vector<std::unique_ptr<TrackRt>> rt;
    std::vector<std::shared_ptr<Chain>> chains;
    juce::CriticalSection lock;

    // l'orologio che i plugin leggono a ogni blocco: posizione, tempo, battuta, play e rec.
    // Senza, vedono sempre "tempo 0, posizione 0" e quelli che si agganciano al tempo possono scattare a ogni blocco
    struct Clock : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { return info; }
        PositionInfo info;
    } clock;
    WideProcessor masterWide;
    double masterWideRate = 0.0;
    std::atomic<float> monoLoss { 0.0f };
    double sumStereo = 0.0, sumMono = 0.0;
    PluginExam::Side mixExam;
    std::shared_ptr<Audition> audition;
    int auditionPos = 0;
    float auditionMix = 1.0f;
    std::atomic<bool> examOn { false };
    double exportPeak = 0.0;
    Tap* tap = nullptr;                                         // solo durante Esporta per Android
    int tapAt = 0;
    int examXruns = 0;
    void startExam();
    void endExam (const juce::String& what);
    void updateClock (juce::int64 pos, bool play, bool rec);
    juce::TimeSliceThread readThread { "PalcoDaw lettura" }, writeThread { "PalcoDaw scrittura" };
    std::atomic<bool> playing { false }, recording { false }, exporting { false }, inCallback { false }, soundcheck { false };
    std::atomic<juce::int64> position { 0 }, countRemaining { 0 };
    std::atomic<float> fadeTarget { 1.0f };
    std::atomic<bool> newRecordings { false };
    float fadeGain = 1.0f;
    juce::int64 countTotal = 0;
    juce::int64 recordStart = 0;
    juce::AudioBuffer<float> trackBuf { 2, 4096 }, masterBuf { 2, 4096 }, listenBuf { 2, 4096 }, clickBuf { 1, 4096 },
                             clipBuf { 2, 4096 }, tmpBuf { 2, 4096 }, dryBuf { 2, 4096 }, pluginBuf { 32, 4096 };
    std::atomic<bool> fakeSignals { false };
    juce::AudioBuffer<float> fakeBuf { 2, 4096 };
    int fakePos = 0;
    float fakePhase = 0.0f;
    juce::uint32 fakeSeed = 1;
    int xrunBase = 0;
    bool midiValid = false;
    std::atomic<juce::uint32> previewReq { 0 };
    int pvTrack = -1, pvNote = 0, pvCh = 1, pvLeft = 0, pvStart = 1; juce::uint8 pvVel = 100;      // solo thread audio
    std::vector<juce::AudioBuffer<float>> fxIn;               // ingressi degli effetti condivisi
    std::array<int, maxOutChannels> chanMode {};               // 0 non usata, 1 sinistra, 2 destra, 3 mono
    std::array<float, maxOutChannels> outGain {}, lastOutGain {};
    float rehMaster = 1.0f, lastRehMaster = 1.0f;
    juce::MidiBuffer trackMidi;
    std::atomic<float> masterLevel[2] {}, listenLevel[2] {};
    std::array<std::atomic<float>, maxOutChannels> chanLevel {};
    double curRate = 48000.0;
    int curBlock = 512;
    float clickPhase = 0.0f, clickEnv = 0.0f, clickFreq = 1200.0f;
    std::unique_ptr<juce::PropertiesFile> props;

    std::vector<std::unique_ptr<MidiIn>> midiIns;
    juce::Array<juce::MidiDeviceInfo> midiInInfo;
    juce::StringArray midiBusy;                       // tastiere che un altro programma tiene occupate
    juce::CriticalSection midiLock;
    std::map<juce::String, std::unique_ptr<juce::MidiOutput>> midiOuts;
    juce::Array<juce::MidiDeviceInfo> midiOutInfo;
};
