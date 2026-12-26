#pragma once
#if ! PALCO_STUDIO_FREE
#include "OurPlugins.h"
#include "Notes.h"

// base comune: parametri salvati per nome, finestra nostra
class OurNoteBase : public juce::AudioPluginInstance
{
public:
    OurNoteBase() : AudioPluginInstance (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())) {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void releaseResources() override {}
    bool acceptsMidi() const override { return true; }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
protected:
    static juce::PluginDescription make (const char* name, const char* id, int uid, const char* cat, bool instrument);
    juce::AudioParameterFloat* add (const char* id, const char* name, float lo, float hi, float def, float step, float mid = 0);
};

// "Trasponi" e "Gate MIDI". Agiscono sulle note prima degli strumenti, in qualunque posto della catena stiano. La registrazione resta com'e
class OurMidi : public OurNoteBase
{
public:
    enum Kind { transpose, gate, numKinds };
    static constexpr const char* ids[] = { "palco.trasponi", "palco.gatemidi" };
    static juce::PluginDescription describe (Kind);
    explicit OurMidi (Kind);
    const Kind kind;
    juce::AudioParameterFloat *semis = nullptr, *thr = nullptr, *dbl = nullptr;

    void notes (juce::MidiBuffer&, int n, bool bypassed);                   // chiamata dal motore, prima della catena
    void fillInPluginDescription (juce::PluginDescription& d) const override { d = describe (kind); }
    const juce::String getName() const override { return describe (kind).name; }
    void prepareToPlay (double sr, int) override { rate = sr; filter.reset(); at = 0; }
    void reset() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ultime note, per la finestra del gate: forza e com'e finita
    static constexpr int kSeen = 32;
    std::array<std::atomic<int>, kSeen> seen {}; std::atomic<int> seenAt { 0 };
private:
    notes::Filter filter; double rate = 48000.0; juce::int64 at = 0; juce::MidiBuffer out;
};

// "Lettore SF2": uno strumento per traccia, un suono scelto dal file
class OurSf2 : public OurNoteBase, private juce::Thread
{
public:
    static constexpr const char* id = "palco.sf2";
    static juce::PluginDescription describe();
    static juce::File library() { return dawFolder().getChildFile ("Suoni SF2"); }
    OurSf2();
    ~OurSf2() override;
    juce::AudioParameterFloat *vol, *atk, *rel;

    void open (const juce::File&);                          // anche File() per togliere il suono. Copia e carica fuori dal filo grafico
    void choose (int bank, int program);
    bool waitReady (int ms) const;
    struct State { juce::File file; int bank = 0, program = 0; bool loading = false; juce::String problem; std::shared_ptr<notes::Font> font; };
    State state() const { const juce::ScopedLock g (info); return now; }
    notes::Setup setup() const;
    juce::MidiKeyboardState keys;                           // la tastiera disegnata nella finestra
    std::atomic<int> voices { 0 };

    void fillInPluginDescription (juce::PluginDescription& d) const override { d = describe(); }
    const juce::String getName() const override { return describe().name; }
    void prepareToPlay (double, int) override;
    void reset() override { silence = true; }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override { return 3.0; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
private:
    static juce::File dawFolder();
    void run() override;
    void remake();
    mutable juce::CriticalSection info, making; State now; bool ask = false;
    juce::SpinLock swap; std::unique_ptr<notes::Synth> synth; std::atomic<bool> silence { false };
    double rate = 48000.0; float gain = 1.0f;
};
#endif
