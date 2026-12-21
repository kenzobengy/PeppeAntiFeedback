#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include "Engine.h"
#include "Profile.h"

class PafProcessor : public juce::AudioProcessor,
                     private juce::AudioProcessorValueTreeState::Listener,
                     private juce::AsyncUpdater
{
public:
    bool diagStarted = false;   // registro di diagnostica (solo standalone)

public:
    PafProcessor();
    ~PafProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "PeppeAntiFeedback"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // profili (thread dei messaggi)
    juce::String getProfileName() const { return profileName; }
    bool hasProfile() const { return profileName.isNotEmpty(); }
    void newProfile (const juce::String& name);
    bool loadProfile (const juce::String& name);
    bool saveProfile();                       // salva con il nome attuale
    bool saveProfileAs (const juce::String& name);
    void setProfileNameOnly (const juce::String& name) { profileName = name; }
    void closeProfile();
    Profile makeProfile (const juce::String& name) const;

    // frequenze imparate dal Live
    void mergeLearnedIntoCurrent();
    bool saveLearnedAsNew (const juce::String& name);

    void applyPreset (int index);
    void ensureLimitFits (int n);

    juce::AudioProcessorValueTreeState apvts;
    Engine engine;

private:
    void parameterChanged (const juce::String& id, float v) override;
    void handleAsyncUpdate() override;
    void applyLiveToParams (const LiveParams& lp, int preset);

    juce::String profileName;
    std::atomic<bool> pendingPreset { false }, pendingCustom { false };
    bool applyingPreset = false;
    std::vector<float> mono;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PafProcessor)
};
