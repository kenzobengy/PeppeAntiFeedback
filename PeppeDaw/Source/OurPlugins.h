#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <mutex>
#include "OurFx.h"

// I nostri effetti nella catena: si scelgono, si spostano e si salvano come gli altri plugin
class OurPlugin : public juce::AudioPluginInstance
{
public:
    enum Kind { dyn, rev, echo, hum, wide, numKinds };
    static constexpr const char* formatName = "PalcoDaw";
    static juce::PluginDescription describe (Kind);
    static bool isOurs (const juce::PluginDescription& d) { return d.pluginFormatName == formatName; }

    explicit OurPlugin (Kind);
    const Kind kind;

    struct Spec { const char* id; const char* name; float min, max, def; float mid; const char* unit; };     // mid > 0: valore a meta corsa
    static const std::vector<Spec>& specs (Kind);
    static juce::StringArray presets (Kind);
    float get (const char* id) const;
    void put (const char* id, float v);
    juce::AudioParameterFloat* param (const char* id) const;
    void usePreset (const juce::String& name);
    juce::String preset;                                    // ultimo richiamato (solo da mostrare)
    bool presetTouched() const;

    // "Adatta al segnale" e "Ascolta il ronzio": mentre suona, ascolta per qualche secondo
    void listen (double seconds);
    float listening() const;                                // 0..1 avanzamento, 1 = finito o fermo
    juce::String finishListening();                         // dal thread grafico, a ascolto finito: cosa ha trovato
    std::atomic<bool> throwNow { false }, onlyHum { false };
    std::atomic<float> reduction { 0.0f };
    std::atomic<bool> gateOpen { true };
    std::atomic<double> bpm { 120.0 };
    float echoMs() const;
    ourfx::HumProfile humProfile() const { const std::lock_guard<std::mutex> g (humLock); return profile; }

    void fillInPluginDescription (juce::PluginDescription& d) const override { d = describe (kind); }
    const juce::String getName() const override { return describe (kind).name; }
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    double getTailLengthSeconds() const override { return kind == rev || kind == echo ? 8.0 : 0.0; }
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
    juce::var toVar() const;                                // valori per l'app Android

private:
    std::vector<juce::AudioParameterFloat*> ps;
    ourfx::Dynamics dynamics; ourfx::Reverb reverb; ourfx::Echo delay; ourfx::HumRemover remover; ourfx::Wide widener;
    mutable std::mutex humLock; ourfx::HumProfile profile;
    std::vector<float> heard; std::atomic<int> heardAt { 0 }, heardWant { 0 };
    double rate = 48000.0;
};

// elenco dei nostri effetti, visto dal programma come un formato di plugin qualsiasi
class OurFormat : public juce::AudioPluginFormat
{
public:
    juce::String getName() const override { return OurPlugin::formatName; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType (const juce::String& s) override { return s.startsWith ("palco."); }
    juce::String getNameOfPluginFromIdentifier (const juce::String& s) override { return s; }
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription& d) override { return kindOf (d) >= 0; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    static int kindOf (const juce::PluginDescription&);
private:
    void createPluginInstance (const juce::PluginDescription&, double, int, PluginCreationCallback) override;
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }
};
