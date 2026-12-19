#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Project.h"

// Motore audio: riproduzione delle registrazioni e registrazione delle tracce armate
class AudioEngine : public juce::AudioIODeviceCallback
{
public:
    AudioEngine();
    ~AudioEngine() override;

    juce::AudioDeviceManager deviceManager;
    juce::AudioFormatManager formats;

    void setProject (Project* p);       // nullptr = nessun progetto
    void rebuild();                     // dopo modifiche a tracce o registrazioni
    void updateTrackFlags();            // arm/mute/ingresso cambiati

    bool play();
    void stop();
    bool record();                      // false se non si puo registrare
    bool isPlaying() const   { return playing.load(); }
    bool isRecording() const { return recording.load(); }
    juce::int64 getPosition() const { return position.load(); }
    juce::int64 getRecordStart() const { return recordStart; }
    juce::PropertiesFile& settings() { return *props; }
    void setPosition (juce::int64 p)  { if (! playing.load()) position.store (juce::jmax ((juce::int64) 0, p)); }

    juce::StringArray getInputNames() const;
    float getInputLevel (int track) const;
    double deviceRate() const;
    bool rateMatches() const;
    void applyProjectRate();
    juce::String deviceDescription() const;
    void saveDeviceState();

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
        std::atomic<bool> mute { false }, arm { false };
        std::atomic<int> input { -1 };
        std::atomic<float> level { 0.0f };
        std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
        juce::int64 recorded = 0;
        juce::String recFile;
    };

    Project* project = nullptr;
    std::vector<std::unique_ptr<TrackRt>> rt;
    juce::CriticalSection lock;
    juce::TimeSliceThread readThread { "Peppe Daw lettura" }, writeThread { "Peppe Daw scrittura" };
    std::atomic<bool> playing { false }, recording { false };
    std::atomic<juce::int64> position { 0 };
    juce::int64 recordStart = 0;
    juce::AudioBuffer<float> tmp { 1, 4096 };
    std::unique_ptr<juce::PropertiesFile> props;
};
