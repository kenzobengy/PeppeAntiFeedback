#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <map>
#include "Style.h"
#include "AudioEngine.h"
#include "SystemProbe.h"

// finche ne esiste uno il computer non si addormenta e lo schermo resta acceso
struct KeepAwake
{
    KeepAwake()  { if (count()++ == 0) juce::Desktop::getInstance().setScreenSaverEnabled (false); }
    ~KeepAwake() { if (--count() == 0) juce::Desktop::getInstance().setScreenSaverEnabled (true); }
    static int& count() { static int n = 0; return n; }
};

// Prova di tenuta (Bridge Mixer): lascia lavorare il computer e dice se regge un live
class StressTest : private juce::Timer
{
public:
    explicit StressTest (AudioEngine&);
    ~StressTest() override;
    bool wrongRate() const { return engine.deviceRate() > 0.0 && ! engine.rateMatches(); }

    struct Second { float avg = 0, peak = 0; int lost = 0, late = 0; bool stopped = false; };
    struct Summary
    {
        int seconds = 0, lost = 0, late = 0, stops = 0, firstLost = -1;
        float avg = 0, typicalPeak = 0, maxPeak = 0;    // percento; typicalPeak = superato solo nel 2% dei secondi
        float slowdown = 0;                             // percento di velocita persa dall'inizio
        int batteryStart = -1, batteryEnd = -1;
        bool plugged = true, fake = false, mixer = false;      // mixer = scheda con almeno 8 ingressi
        long long minFreeMb = -1;
        juce::String topPlugin;
        float topPluginShare = 0;
    };
    struct Verdict { int level = 0; juce::String title; juce::StringArray reasons; };   // 0 verde, 1 giallo, 2 rosso, 3 non valida
    static Verdict judge (const Summary&);

    juce::String start (int minutes, bool fakeSignals);  // minuti 0 = finche non la fermi; testo = errore
    void stop();
    bool isRunning() const { return running; }
    Summary summary() const;
    juce::StringPairArray pluginLoads() const;            // nome -> percento, dal piu pesante
    static juce::File folder();

    std::vector<Second> history;
    int plannedSeconds = 0;
    juce::File lastFile;
    std::function<void()> onChange;

private:
    void timerCallback() override;
    juce::String reportText() const;
    class SpeedProbe;

    AudioEngine& engine;
    std::unique_ptr<SpeedProbe> speed;
    std::unique_ptr<KeepAwake> awake;
    std::unique_ptr<juce::FileOutputStream> csv;
    bool running = false, fake = false, mixer = false;
    double lastTick = 0;
    int lastXruns = 0, warmup = 0;
    double usedSum = 0, spanSum = 0;
    std::map<juce::String, juce::int64> pluginTicks;
    juce::int64 measuredTicks = 0;
    std::vector<double> speeds;
    SystemProbe first, now;
    long long minFree = -1;
    juce::String setup;
};

// finestra della prova
class StressPanel : public juce::Component, private juce::Timer
{
public:
    std::function<void()> onRateMismatch;      // scheda e progetto a frequenze diverse
    explicit StressPanel (StressTest&);
    ~StressPanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void timerCallback() override { sync(); }
    void sync();
    StressTest& test;
    juce::ComboBox length, source;
    juce::TextButton bGo { "Avvia la prova" }, bFolder { "Apri cartella" };
    juce::Label help, status, verdict, reasons, plugins;
    juce::Rectangle<int> graph;
};
