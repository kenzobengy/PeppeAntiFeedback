#pragma once
#if ! PALCO_STUDIO_FREE
#include "OurPlugins.h"
#include "../../PeppeAmp/Source/Processor.h"

// "Ampli NAM": legge i file .nam e le casse (IR). Dentro c'e lo stesso motore di Peppe Amp.
// I file scelti si copiano in Documenti/PalcoDawLite/Suoni NAM: il progetto li ritrova anche se sposti gli originali, e non finiscono nei progetti condivisi.
class OurAmp : public juce::AudioPluginInstance
{
public:
    static constexpr const char* id = "palco.ampli";
    static juce::PluginDescription describe();
    static juce::File library (bool cab) { auto f = PampProcessor::soundsFolder(); return cab ? f.getChildFile ("Casse") : f; }

    OurAmp();
    PampProcessor amp;
    juce::String preset;
    void take (bool cab, const juce::File&);               // copia nella raccolta e carica
    bool waitReady (int ms) const;                          // prima di esportare

    void fillInPluginDescription (juce::PluginDescription& d) const override { d = describe(); }
    const juce::String getName() const override { return describe().name; }
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { amp.reset(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { amp.processBlock (b, m); }
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    double getTailLengthSeconds() const override { return 0.2; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
};
#endif
