#include "StressTest.h"
#include "Diag.h"
#include <algorithm>
#include <limits>

using namespace juce;

// Velocita vera del processore: lo stesso piccolo calcolo ogni 2 secondi. Se con il calore ci mette
// di piu, il computer sta rallentando. Pesa meno dello 0,2%.
class StressTest::SpeedProbe : public Thread
{
public:
    SpeedProbe() : Thread ("PalcoDaw velocita") {}
    ~SpeedProbe() override { stopThread (3000); }
    void run() override
    {
        while (! threadShouldExit())
        {
            double best = std::numeric_limits<double>::max();
            for (int k = 0; k < 5; ++k)
            {
                const auto t0 = Time::getHighResolutionTicks();
                volatile uint32 sink = 0;
                uint32 x = 2463534242u;
                for (int i = 0; i < 150000; ++i) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; }
                sink = x;
                ignoreUnused (sink);
                best = jmin (best, Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0));
            }
            ms = best * 1000.0;
            wait (2000);
        }
    }
    std::atomic<double> ms { 0.0 };
};

static double median (std::vector<double> v)
{
    if (v.empty()) return 0.0;
    std::nth_element (v.begin(), v.begin() + (long) (v.size() / 2), v.end());
    return v[v.size() / 2];
}

static String accents (const String& t) { return t.replace ("{e}", String::fromUTF8 ("\xc3\xa8")).replace ("{u}", String::fromUTF8 ("\xc3\xb9")).replace ("{i}", String::fromUTF8 ("\xc3\xac")); }
static String clock (int s) { return String (s / 60) + ":" + String (s % 60).paddedLeft ('0', 2); }
static String pc (float v) { return String (roundToInt (v)) + "%"; }

StressTest::StressTest (AudioEngine& e) : engine (e) {}
StressTest::~StressTest() { onChange = nullptr; stop(); }

File StressTest::folder() { return dawDocumentsFolder().getChildFile ("Prove di tenuta"); }

String StressTest::start (int minutes, bool fakeSignals)
{
    stop();
    auto* p = engine.getProject();
    auto* dev = engine.deviceManager.getCurrentAudioDevice();
    if (p == nullptr) return "Nessun progetto aperto.";
   #if ! PALCO_SHOTS
    if (dev == nullptr) return "Nessuna scheda audio attiva: sceglila in Audio.";
    if (! engine.rateMatches()) return accents ("La frequenza della scheda audio {e} diversa da quella del progetto.");
   #endif
    if (engine.isRecording() || engine.isCounting()) return "Prima ferma la registrazione.";
    if (fakeSignals && std::none_of (p->tracks.begin(), p->tracks.end(), [] (auto& t) { return ! t.midi && t.input >= 0; }))
        return "Nessuna traccia audio con un ingresso scelto: con i segnali finti non lavorerebbe niente.";

    fake = fakeSignals;
    // coi segnali finti la USB lavora lo stesso, se la scheda in uso e il mixer (o un'altra con molti ingressi)
    mixer = dev != nullptr && dev->getInputChannelNames().size() >= 8;
    plannedSeconds = minutes * 60;
    history.clear();
    pluginTicks.clear();
    speeds.clear();
    usedSum = spanSum = 0;
    measuredTicks = 0;
    minFree = -1;
    warmup = 5;
    first = now = SystemProbe::read();
    lastXruns = jmax (0, engine.getXRuns());

    setup.clear();
    setup << "PalcoDaw Lite " << DAW_VERSION_TEXT << "\n"
          << "Computer: " << SystemStats::getDeviceManufacturer() << " " << SystemStats::getDeviceDescription() << "\n"
          << "Processore: " << SystemStats::getCpuModel() << "  (" << SystemStats::getNumPhysicalCpus() << " core)\n"
          << "Memoria: " << SystemStats::getMemorySizeInMegabytes() << " MB   Sistema: " << SystemStats::getOperatingSystemName()
          << (SystemStats::isOperatingSystem64Bit() ? " 64 bit" : " 32 bit") << "\n"
          << "Scheda: " << engine.deviceDescription() << "\n";
    if (dev != nullptr)
    {
        const double rate = jmax (1.0, dev->getCurrentSampleRate());
        const int rt = dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples();
        setup << "Buffer: " << dev->getCurrentBufferSizeSamples() << " campioni   Ritardo andata e ritorno dichiarato: "
              << String (rt * 1000.0 / rate, 1) << " ms\n";
    }
    int audio = 0, plugs = 0;
    for (int i = 0; i < (int) p->tracks.size(); ++i)
    {
        if (! p->tracks[(size_t) i].midi) ++audio;
        for (int s = 0; s < kSlots; ++s) if (engine.getPlugin (i, s) != nullptr) ++plugs;
    }
    setup << "Progetto: " << (int) p->tracks.size() << " tracce (" << audio << " audio), " << plugs << " plugin   Segnali: "
          << (fake ? "finti, uscite mute" : "veri") << "\n";

    folder().createDirectory();
    lastFile = folder().getChildFile ("Prova " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".txt");
    csv = std::make_unique<FileOutputStream> (lastFile.withFileExtension ("csv"));
    if (csv->openedOk()) csv->writeText ("secondo;cpu media %;cpu punta %;blocchi persi;ritardi;calcolo ms;batteria %;corrente;memoria libera MB;scheda ferma\n", false, false, nullptr);
    else csv.reset();

    auto& st = engine.stats;
    st.usedUs = 0; st.spanUs = 0; st.blocks = 0; st.over = 0; st.skipped = 0; st.late = 0; st.maxLoad = 0.0f;
    for (int i = 0; i < (int) p->tracks.size(); ++i) for (int s = 0; s < kSlots; ++s) engine.takePluginTicks (i, s);
    engine.setFakeSignals (fake);
    st.on = true;
    awake = std::make_unique<KeepAwake>();
    speed = std::make_unique<SpeedProbe>();
    speed->startThread();
    running = true;
    lastTick = Time::getMillisecondCounterHiRes();
    startTimer (1000);
    Diag::log ("Prova di tenuta avviata (" + String (minutes) + " min, segnali " + (fake ? "finti)" : "veri)"));
    if (onChange) onChange();
    return {};
}

void StressTest::stop()
{
    if (! running) return;
    running = false;
    stopTimer();
    engine.stats.on = false;
    engine.setFakeSignals (false);
    speed.reset();
    awake.reset();
    csv.reset();
    lastFile.replaceWithText (reportText());
    Diag::log ("Prova di tenuta finita: " + judge (summary()).title);
    if (onChange) onChange();
}

void StressTest::timerCallback()
{
    const double t = Time::getMillisecondCounterHiRes(), elapsed = t - lastTick;
    if (elapsed < 500.0) return;
    lastTick = t;
    auto& st = engine.stats;
    const double used = (double) st.usedUs.exchange (0), span = (double) st.spanUs.exchange (0);
    const int blocks = st.blocks.exchange (0), over = st.over.exchange (0), skipped = st.skipped.exchange (0), late = st.late.exchange (0);
    const float peak = st.maxLoad.exchange (0.0f);
    const int x = jmax (0, engine.getXRuns());
    const int newX = jmax (0, x - lastXruns);
    lastXruns = x;

    std::map<String, int64> ticks;
    if (auto* p = engine.getProject())
        for (int i = 0; i < (int) p->tracks.size(); ++i)
            for (int s = 0; s < kSlots; ++s)
                if (const auto k = engine.takePluginTicks (i, s))
                    ticks[p->tracks[(size_t) i].name + ": " + p->tracks[(size_t) i].plugins[(size_t) s].activeName()] += k;

    // i primi secondi non contano: i plugin si stanno scaldando
    if (warmup > 0) { --warmup; if (onChange) onChange(); return; }

    Second sec;
    sec.stopped = blocks == 0;
    sec.avg = span > 0 ? (float) (100.0 * used / span) : 0.0f;
    sec.peak = 100.0f * peak;
    sec.lost = skipped + jmax (newX, over);           // la scheda e noi vediamo spesso lo stesso picco: non si conta doppio
    sec.late = late;
    history.push_back (sec);
    usedSum += used;
    spanSum += span;
    measuredTicks += (int64) (elapsed / 1000.0 * (double) Time::getHighResolutionTicksPerSecond());
    for (auto& k : ticks) pluginTicks[k.first] += k.second;
    if (speed != nullptr && speed->ms.load() > 0.0) speeds.push_back (speed->ms.load());
    if (history.size() % 5 == 1) now = SystemProbe::read();
    if (now.freeMb >= 0) minFree = minFree < 0 ? now.freeMb : jmin (minFree, now.freeMb);
    if (csv != nullptr)
    {
        csv->writeText (String ((int) history.size()) + ";" + String (sec.avg, 1) + ";" + String (sec.peak, 1) + ";" + String (sec.lost) + ";" + String (sec.late)
                        + ";" + String (speeds.empty() ? 0.0 : speeds.back(), 3) + ";" + String (now.battery) + ";" + (now.plugged ? "si" : "no") + ";"
                        + String ((int64) now.freeMb) + ";" + (sec.stopped ? "si" : "no") + "\n", false, false, nullptr);
        if (history.size() % 5 == 0) csv->flush();     // se il computer si blocca i dati restano
    }
    if (plannedSeconds > 0 && (int) history.size() >= plannedSeconds) { stop(); return; }
    if (onChange) onChange();
}

StressTest::Summary StressTest::summary() const
{
    Summary s;
    s.seconds = (int) history.size();
    s.fake = fake;
    s.mixer = mixer;
    std::vector<float> peaks;
    bool wasStopped = false;
    for (int i = 0; i < s.seconds; ++i)
    {
        auto& h = history[(size_t) i];
        s.lost += h.lost;
        s.late += h.late;
        if (h.lost > 0 && s.firstLost < 0) s.firstLost = i;
        if (h.stopped && ! wasStopped) ++s.stops;
        wasStopped = h.stopped;
        if (! h.stopped) peaks.push_back (h.peak);
        s.maxPeak = jmax (s.maxPeak, h.peak);
    }
    s.avg = spanSum > 0 ? (float) (100.0 * usedSum / spanSum) : 0.0f;
    if (! peaks.empty())
    {
        std::sort (peaks.begin(), peaks.end());
        s.typicalPeak = peaks[(size_t) ((double) (peaks.size() - 1) * 0.98)];
    }
    // confronto tra il primo e l'ultimo minuto, solo se la prova e abbastanza lunga
    if (speeds.size() >= 300)
    {
        const double a = median ({ speeds.begin(), speeds.begin() + 60 }), b = median ({ speeds.end() - 60, speeds.end() });
        if (a > 0 && b > a) s.slowdown = (float) (100.0 * (1.0 - a / b));
    }
    s.batteryStart = first.battery;
    s.batteryEnd = now.battery;
    s.plugged = first.plugged && now.plugged;
    s.minFreeMb = minFree;
    if (measuredTicks > 0)
        for (auto& p : pluginTicks)
        {
            const float share = (float) (100.0 * (double) p.second / (double) measuredTicks);
            if (share > s.topPluginShare) { s.topPluginShare = share; s.topPlugin = p.first; }
        }
    return s;
}


StressTest::Verdict StressTest::judge (const Summary& s)
{
    Verdict v;
    if (s.seconds < 30) { v.level = 3; v.title = "PROVA TROPPO CORTA"; v.reasons.add ("Servono almeno 30 secondi, meglio 30 minuti."); return v; }
    auto say = [&v] (int level, const String& why) { v.level = jmax (v.level, level); v.reasons.add (accents (why)); };

    if (s.stops > 0) say (2, "La scheda audio si {e} fermata " + (s.stops == 1 ? String ("una volta") : String (s.stops) + " volte") + ": controlla cavo, porta USB e alimentazione.");
    if (s.lost > 0)
        say (s.lost >= 3 ? 2 : 1, (s.lost == 1 ? String ("L'audio {e} saltato una volta") : "L'audio {e} saltato " + String (s.lost) + " volte") + ", la prima al minuto " + clock (s.firstLost) + ".");
    else if (s.late > 0)          // alcune schede non dicono quando saltano: un blocco in forte ritardo e quasi sempre un salto
        say (s.late >= 10 ? 2 : 1, (s.late == 1 ? String ("La scheda ha chiesto l'audio in forte ritardo una volta") : "La scheda ha chiesto l'audio in forte ritardo " + String (s.late) + " volte")
                                   + ": potrebbe essersi sentito un piccolo salto.");
    if (s.typicalPeak > 85.0f) say (2, "Le punte di CPU arrivano al " + pc (s.typicalPeak) + ": non resta margine.");
    else if (s.typicalPeak > 60.0f) say (1, "Le punte di CPU arrivano al " + pc (s.typicalPeak) + ": sta sotto, ma con poco margine.");
    if (s.slowdown > 20.0f) say (1, "Scaldandosi il computer rallenta del " + pc (s.slowdown) + ": fallo respirare e fai una prova da 60 minuti.");
    if (s.batteryStart >= 0 && s.batteryEnd >= 0 && s.batteryEnd < s.batteryStart - 1)
    {
        const double perHour = (s.batteryStart - s.batteryEnd) * 3600.0 / s.seconds;
        const auto left = String (jmax (0.0, s.batteryEnd / perHour), 1).replaceCharacter ('.', ',') + " ore";
        if (s.plugged) say (1, "La batteria scende anche sotto carica: cos{i} dura ancora circa " + left + ".");
        else say (s.batteryEnd / perHour < 3.0 ? 1 : 0, "A batteria dura ancora circa " + left + ".");
    }
    if (s.minFreeMb >= 0 && s.minFreeMb < 300) say (1, "Memoria quasi finita (" + String ((int64) s.minFreeMb) + " MB liberi): chiudi gli altri programmi.");
    if (v.level > 0 && s.topPluginShare > 3.0f && (s.lost > 0 || s.typicalPeak > 60.0f))
        v.reasons.add (accents ("Il plugin pi{u} pesante {e} ") + s.topPlugin + " (" + pc (s.topPluginShare) + "). Prova ad alleggerire quello o ad alzare il buffer.");
    if (v.level == 0)
    {
        v.reasons.insert (0, accents ("L'audio non {e} mai saltato e le punte di CPU si fermano al ") + pc (s.typicalPeak) + ".");
        if (s.seconds < 25 * 60) { v.level = 1; v.reasons.add ("Finora bene, ma il calore si fa sentire dopo 15-20 minuti: per fidarti rifai la prova da almeno 30."); }
    }
    if (s.fake && ! s.mixer) v.reasons.add ("Prova con segnali finti: ripetila col mixer collegato, che aggiunge il lavoro della USB.");
    v.title = v.level == 0 ? "VERDE: ha retto bene" : v.level == 1 ? "GIALLO: attenzione" : accents ("ROSSO: non usarlo dal vivo cos{i}");
    return v;
}

StringPairArray StressTest::pluginLoads() const
{
    std::vector<std::pair<String, double>> l;
    for (auto& p : pluginTicks) l.push_back ({ p.first, measuredTicks > 0 ? 100.0 * (double) p.second / (double) measuredTicks : 0.0 });
    std::sort (l.begin(), l.end(), [] (auto& a, auto& b) { return a.second > b.second; });
    StringPairArray r;
    for (auto& p : l) r.set (p.first, String (p.second, 1).replaceCharacter ('.', ',') + "%");
    return r;
}

String StressTest::reportText() const
{
    const auto s = summary();
    const auto v = judge (s);
    String t;
    t << "PROVA DI TENUTA  -  " << v.title << "\n\n";
    for (auto& r : v.reasons) t << "- " << r << "\n";
    t << "\n" << setup << "\nDurata: " << clock (s.seconds) << (plannedSeconds > s.seconds ? "  (fermata prima della fine)" : "") << "\n"
      << "CPU audio: media " << String (s.avg, 1) << "%   punte abituali " << String (s.typicalPeak, 1) << "%   punta massima " << String (s.maxPeak, 1) << "%\n"
      << "Audio saltato: " << s.lost << "   blocchi arrivati in ritardo: " << s.late << "   scheda ferma: " << s.stops << "\n"
      << "Rallentamento da calore: " << (speeds.size() >= 300 ? pc (s.slowdown) : String ("prova troppo corta per dirlo")) << "\n";
    if (s.batteryStart >= 0) t << "Batteria: " << s.batteryStart << "% -> " << s.batteryEnd << "%" << (s.plugged ? "  in carica" : "  non sempre in carica") << "\n";
    if (s.minFreeMb >= 0) t << "Memoria libera minima: " << String ((int64) s.minFreeMb) << " MB\n";
    t << "\nPlugin (tempo di processore usato):\n";
    const auto l = pluginLoads();
    for (auto& k : l.getAllKeys()) t << "  " << l[k] << "  " << k << "\n";
    if (l.size() == 0) t << "  nessuno\n";
    return t;
}

//==============================================================================
StressPanel::StressPanel (StressTest& t) : test (t)
{
    length.addItem ("10 minuti", 10);
    length.addItem ("30 minuti (consigliata)", 30);
    length.addItem ("60 minuti", 60);
    length.addItem (String::fromUTF8 ("Finch\xc3\xa9 non la fermo"), 1);
    length.setSelectedId (30, dontSendNotification);
    source.addItem ("Con i segnali veri (non cambia niente)", 1);
    source.addItem ("Con segnali finti (senza microfoni, uscite mute)", 2);
    source.setSelectedId (1, dontSendNotification);
    bGo.onClick = [this] {
        if (test.isRunning()) { test.stop(); return; }
        if (test.wrongRate() && onRateMismatch) { onRateMismatch(); return; }
        const int len = length.getSelectedId() == 1 ? 0 : length.getSelectedId();
        auto go = [this, len] (bool fake) {
            const auto err = test.start (len, fake);
            if (err.isNotEmpty()) AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Prova di tenuta", err, "OK", this);
        };
        if (source.getSelectedId() == 1) { go (false); return; }
        auto* aw = new AlertWindow ("Segnali finti", String::fromUTF8 ("Durante la prova i microfoni non passano e tutte le uscite sono mute.\nNon farla durante un live."), MessageBoxIconType::WarningIcon, this);
        aw->addButton ("Avvia", 1);
        aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
        Component::SafePointer<StressPanel> sp (this);       // fuori dalla cattura: MSVC non accetta "this" nelle lambda annidate
        aw->enterModalState (true, ModalCallbackFunction::create ([sp, go] (int r) { if (r == 1 && sp != nullptr) go (true); }), true);
    };
    bFolder.onClick = [] { StressTest::folder().createDirectory(); StressTest::folder().startAsProcess(); };
    help.setText (String::fromUTF8 ("Accendi i plugin e i canali che useresti dal vivo, poi avvia. PalcoDaw si pu\xc3\xb2 usare normalmente durante la prova."), dontSendNotification);
    help.setColour (Label::textColourId, col::dim);
    status.setFont (FontOptions (16.0f, Font::bold));
    verdict.setFont (FontOptions (21.0f, Font::bold));
    reasons.setJustificationType (Justification::topLeft);
    plugins.setJustificationType (Justification::topLeft);
    plugins.setColour (Label::textColourId, col::dim);
    for (auto* c : { (Component*) &length, (Component*) &source, (Component*) &bGo, (Component*) &bFolder, (Component*) &help, (Component*) &status,
                     (Component*) &verdict, (Component*) &reasons, (Component*) &plugins }) addAndMakeVisible (*c);
    test.onChange = [this] { sync(); repaint(); };
    setSize (720, 600);
    sync();
}

StressPanel::~StressPanel() { test.onChange = nullptr; }

void StressPanel::sync()
{
    const bool run = test.isRunning();
    bGo.setButtonText (run ? "Ferma e mostra il risultato" : "Avvia la prova");
    bGo.setColour (TextButton::buttonColourId, run ? col::red.darker (0.3f) : col::green.darker (0.35f));
    length.setEnabled (! run);
    source.setEnabled (! run);
    const auto s = test.summary();
    if (s.seconds == 0) { status.setText (run ? "Si scalda, qualche secondo..." : "", dontSendNotification); verdict.setText ({}, dontSendNotification); reasons.setText ({}, dontSendNotification); plugins.setText ({}, dontSendNotification); return; }
    status.setText (clock (s.seconds) + (test.plannedSeconds > 0 ? " di " + clock (test.plannedSeconds) : String()) + "     CPU media " + pc (s.avg) + "     punte " + pc (s.typicalPeak)
                    + "     audio saltato " + String (s.lost) + (s.late > 0 ? "     ritardi " + String (s.late) : String()), dontSendNotification);
    const auto v = StressTest::judge (s);
    const Colour c[] = { col::green, col::orange, col::red, col::dim };
    verdict.setText (run ? (s.lost > 0 || s.late > 0 || s.stops > 0 ? "In corso: problemi trovati" : "In corso: finora nessun salto") : v.title, dontSendNotification);
    verdict.setColour (Label::textColourId, run ? (s.lost > 0 || s.late > 0 || s.stops > 0 ? col::orange : col::green) : c[v.level]);
    reasons.setText (run ? String() : v.reasons.joinIntoString ("\n"), dontSendNotification);
    const auto l = test.pluginLoads();
    String t = accents ("Plugin che pesano di pi{u}:");
    for (int i = 0; i < jmin (5, l.size()); ++i) t << "\n" << l.getAllValues()[i] << "   " << l.getAllKeys()[i];
    plugins.setText (l.size() > 0 ? t : String(), dontSendNotification);
}

void StressPanel::paint (Graphics& g)
{
    g.fillAll (col::panel);
    g.setColour (col::bg);
    g.fillRoundedRectangle (graph.toFloat(), 6.0f);
    const auto r = graph.reduced (6);
    auto yFor = [&] (float v) { return (float) r.getBottom() - jlimit (0.0f, 120.0f, v) / 120.0f * (float) r.getHeight(); };
    g.setFont (FontOptions (11.0f));
    for (int p : { 50, 100 })
    {
        g.setColour (p == 100 ? col::red.withAlpha (0.6f) : col::dim.withAlpha (0.25f));
        g.fillRect ((float) r.getX(), yFor ((float) p), (float) r.getWidth(), 1.0f);
        g.setColour (col::dim);
        g.drawText (p == 100 ? "100% = salta" : "50%", r.getX() + 2, (int) yFor ((float) p) - 14, 90, 13, Justification::left);
    }
    const auto& h = test.history;
    if (h.empty()) return;
    // ogni colonna mostra il valore peggiore dei secondi che copre
    const double total = jmax (60.0, (double) jmax (h.size(), (size_t) (test.plannedSeconds > 0 ? test.plannedSeconds : 0)));
    for (int x = 0; x < r.getWidth(); ++x)
    {
        const int a = (int) (x * total / r.getWidth()), b = jmax (a + 1, (int) ((x + 1) * total / r.getWidth()));
        if (a >= (int) h.size()) break;
        float pk = 0, av = 0;
        bool bad = false;
        for (int i = a; i < jmin (b, (int) h.size()); ++i) { pk = jmax (pk, h[(size_t) i].peak); av = jmax (av, h[(size_t) i].avg); bad = bad || h[(size_t) i].lost > 0 || h[(size_t) i].late > 0 || h[(size_t) i].stopped; }
        const float X = (float) (r.getX() + x);
        g.setColour (bad ? col::red : pk > 85 ? col::orange : col::accent.withAlpha (0.45f));
        if (bad) g.fillRect (X - 1.0f, (float) r.getY(), 3.0f, (float) r.getHeight());
        else g.fillRect (X, yFor (pk), 1.0f, (float) r.getBottom() - yFor (pk));
        g.setColour (col::accent);
        g.fillRect (X, yFor (av), 1.0f, (float) r.getBottom() - yFor (av));
    }
}

void StressPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto a = r.removeFromTop (34);
    length.setBounds (a.removeFromLeft (220));
    a.removeFromLeft (8);
    source.setBounds (a);
    r.removeFromTop (6);
    help.setBounds (r.removeFromTop (36));
    r.removeFromTop (4);
    auto b = r.removeFromTop (44);
    bFolder.setBounds (b.removeFromRight (140));
    b.removeFromRight (8);
    bGo.setBounds (b);
    r.removeFromTop (8);
    status.setBounds (r.removeFromTop (26));
    graph = r.removeFromTop (150);
    r.removeFromTop (6);
    verdict.setBounds (r.removeFromTop (30));
    plugins.setBounds (r.removeFromBottom (100));
    reasons.setBounds (r);
}
