#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Project.h"
#include "PluginHost.h"

// Catena di 4 plugin di una traccia (sopravvive alle ricostruzioni delle tracce)
struct Chain
{
    std::array<std::unique_ptr<juce::AudioProcessor>, 4> slot;
    std::array<std::atomic<bool>, 4> bypass {};
    juce::SpinLock lock;
};

// Motore audio: riproduzione, registrazione, mixer, plugin, metronomo
class AudioEngine : public juce::AudioIODeviceCallback
{
public:
    AudioEngine();
    ~AudioEngine() override;

    juce::AudioDeviceManager deviceManager;
    juce::AudioFormatManager formats;
    PluginHost plugins;

    void setProject (Project* p);       // nullptr = nessun progetto
    void rebuild();                     // dopo modifiche a tracce o registrazioni
    void updateTrackFlags();            // arm/mute/solo/ingressi/uscite/volumi cambiati
    void saveProject();                 // salva anche lo stato dei plugin

    // catena plugin
    void syncChains();
    bool setPlugin (int track, int slot, const PluginSlot& s, juce::String& error);
    void removePlugin (int track, int slot);
    void movePlugin (int track, int from, int to);
    void setBypass (int track, int slot, bool b);
    juce::AudioProcessor* getPlugin (int track, int slot);
    void addTrackChain();
    void removeTrackChain (int index);

    bool play();
    void stop();
    bool record();                      // false se non si puo registrare
    bool isPlaying() const   { return playing.load(); }
    bool isRecording() const { return recording.load(); }
    bool isCounting() const  { return countRemaining.load() > 0; }
    int countBeatsLeft() const;
    juce::int64 getPosition() const { return position.load(); }
    juce::int64 getRecordStart() const { return recordStart; }
    void setPosition (juce::int64 p)  { if (! playing.load() && ! isCounting()) position.store (juce::jmax ((juce::int64) 0, p)); }
    juce::PropertiesFile& settings() { return *props; }

    juce::StringArray getInputNames() const;
    juce::StringArray getOutputNames() const;
    float getInputLevel (int track) const;
    float getOutputLevel (int track) const;
    float getMasterLevel (int ch) const { return masterLevel[ch & 1].load(); }
    double deviceRate() const;
    bool rateMatches() const;
    void applyProjectRate();
    juce::String deviceDescription() const;
    void saveDeviceState();

    // esportazione: il callback audio si ferma e il mix viene calcolato a parte
    void beginExport();
    void endExport();
    void renderOffline (juce::int64 pos, int n, juce::AudioBuffer<float>& master);

    // AudioIODeviceCallback
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

private:
    struct ClipRt
    {
        juce::int64 start = 0, length = 0;
        std::unique_ptr<juce::BufferingAudioReader> reader;
    };
    struct TrackRt
    {
        std::vector<std::unique_ptr<ClipRt>> clips;
        std::shared_ptr<Chain> chain;
        std::atomic<bool> mute { false }, arm { false }, solo { false }, monitor { false };
        std::atomic<int> input { -1 }, output { -1 };
        std::atomic<float> gain { 1.0f }, pan { 0.0f };
        std::atomic<float> level { 0.0f }, outLevel { 0.0f };
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        juce::int64 recorded = 0;
        juce::String recFile;
    };

    void renderTracks (const float* const* in, int numIn, float* const* out, int numOut, int n,
                       juce::int64 pos, bool play, bool rec, bool offline, juce::AudioBuffer<float>& master);
    void addClicks (float* dst, int n, juce::int64 startSample, bool fromZero);
    void startRecordingNow();

    Project* project = nullptr;
    std::vector<std::unique_ptr<TrackRt>> rt;
    std::vector<std::shared_ptr<Chain>> chains;
    juce::CriticalSection lock;
    juce::TimeSliceThread readThread { "Peppe Daw lettura" }, writeThread { "Peppe Daw scrittura" };
    std::atomic<bool> playing { false }, recording { false }, exporting { false }, inCallback { false };
    std::atomic<juce::int64> position { 0 }, countRemaining { 0 };
    juce::int64 countTotal = 0;
    juce::int64 recordStart = 0;
    juce::AudioBuffer<float> trackBuf { 2, 4096 }, masterBuf { 2, 4096 }, clickBuf { 1, 4096 };
    juce::MidiBuffer midi;
    std::atomic<float> masterLevel[2] {};
    double curRate = 48000.0;
    int curBlock = 512;
    float clickPhase = 0.0f, clickEnv = 0.0f, clickFreq = 1200.0f;
    std::unique_ptr<juce::PropertiesFile> props;
};
