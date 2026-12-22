#include "PluginProcessor.h"
#include "Diag.h"
#include "PluginEditor.h"

namespace ids
{
    static const char* on = "on";
    static const char* livemode = "livemode";
    static const char* micmute = "micmute";
    static const char* preset = "preset";
    static const char* sens = "sens";
    static const char* confirm = "confirm";
    static const char* maxdepth = "maxdepth";
    static const char* numlive = "numlive";
    static const char* release = "release";
    static const char* learn = "learn";
    static const char* spectrum = "spectrum";
    static const char* callimit = "callimit";
    static const char* ceiling = "ceiling";
    static const char* testlevel = "testlevel";
    static const char* maxramp = "maxramp";
    static const char* testsignal = "testsignal";
}

struct PresetValues { float sens, confirm, maxdepth, numlive, release; };
static const PresetValues presets[3] = {
    { 35.0f, 250.0f,  -9.0f,  4.0f,  8.0f },   // Morbido
    { 50.0f, 120.0f, -12.0f,  6.0f, 15.0f },   // Normale
    { 70.0f,  60.0f, -18.0f, 10.0f, 30.0f } }; // Aggressivo

juce::AudioProcessorValueTreeState::ParameterLayout PafProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto dbAttr = AudioParameterFloatAttributes().withLabel ("dB");
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::on, 1 }, "Attivo", true));
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::livemode, 1 }, "Live (controllo inneschi)", true));
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::micmute, 1 }, "Microfono muto", false));
    p.push_back (std::make_unique<AudioParameterChoice>(ParameterID { ids::preset, 1 }, "Preset Live",
                     StringArray { "Morbido", "Normale", "Aggressivo", "Personalizzato" }, 1));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::sens, 1 }, "Sensibilita", NormalisableRange<float> (0, 100, 1), 50.0f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::confirm, 1 }, "Tempo di conferma", NormalisableRange<float> (20, 500, 1), 120.0f,
                     AudioParameterFloatAttributes().withLabel ("ms")));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::maxdepth, 1 }, "Profondita max", NormalisableRange<float> (-24, -3, 0.5f), -12.0f, dbAttr));
    p.push_back (std::make_unique<AudioParameterInt>   (ParameterID { ids::numlive, 1 }, "Filtri live", 1, 40, 6));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::release, 1 }, "Rilascio", NormalisableRange<float> (1, 61, 1), 15.0f,
                     AudioParameterFloatAttributes().withLabel ("s")
                         .withStringFromValueFunction ([] (float v, int) { return v >= 61 ? String ("Mai") : String ((int) v) + " s"; })));
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::learn, 1 }, "Memorizza inneschi durante il live", true));
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::spectrum, 1 }, "Grafico spettro", true));
    p.push_back (std::make_unique<AudioParameterInt>   (ParameterID { ids::callimit, 1 }, "Limite notch calibrazione", 2, 40, 10));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::ceiling, 1 }, "Limiter sicurezza", NormalisableRange<float> (-24, 0, 0.5f), -6.0f, dbAttr));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::testlevel, 1 }, "Livello segnale di test", NormalisableRange<float> (-50, -10, 0.5f), -30.0f, dbAttr));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::maxramp, 1 }, "Aumento gain max", NormalisableRange<float> (3, 24, 1), 12.0f, dbAttr));
    p.push_back (std::make_unique<AudioParameterChoice>(ParameterID { ids::testsignal, 1 }, "Segnale di test",
                     StringArray { "Sweep", "Rumore rosa", "Entrambi" }, 0));
    return { p.begin(), p.end() };
}

PafProcessor::PafProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Ingresso", juce::AudioChannelSet::mono(), true)
                        .withOutput ("Uscita",   juce::AudioChannelSet::mono(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    for (auto* id : { ids::preset, ids::sens, ids::confirm, ids::maxdepth, ids::numlive, ids::release })
        apvts.addParameterListener (id, this);
    // diagnostica solo nella versione standalone (dentro Ableton gli errori li gestisce Ableton)
    if (juce::PluginHostType::getPluginLoadedAs() == AudioProcessor::wrapperType_Standalone && ! diagStarted)
    {
        diagStarted = true;
        Diag::init (juce::String ("PeppeAntiFeedback ") + PAF_VERSION_TEXT + " standalone",
                    juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PeppeAntiFeedback"));
    }
}

PafProcessor::~PafProcessor()
{
    if (diagStarted) Diag::shutdown();
    cancelPendingUpdate();
    for (auto* id : { ids::preset, ids::sens, ids::confirm, ids::maxdepth, ids::numlive, ids::release })
        apvts.removeParameterListener (id, this);
}

bool PafProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void PafProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    if (diagStarted) Diag::log ("Audio: " + juce::String (sampleRate / 1000.0, 1) + " kHz, blocco " + juce::String (samplesPerBlock));
    engine.prepare (sampleRate);
    mono.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
}

void PafProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    const int ch = getTotalNumInputChannels();
    if (n == 0 || ch == 0) return;

    LiveParams lp;
    lp.enabled     = apvts.getRawParameterValue (ids::on)->load() > 0.5f;
    lp.liveDetect  = apvts.getRawParameterValue (ids::livemode)->load() > 0.5f;
    lp.sensitivity = apvts.getRawParameterValue (ids::sens)->load();
    lp.confirmMs   = apvts.getRawParameterValue (ids::confirm)->load();
    lp.maxDepthDb  = apvts.getRawParameterValue (ids::maxdepth)->load();
    lp.numLive     = (int) apvts.getRawParameterValue (ids::numlive)->load();
    lp.releaseSec  = apvts.getRawParameterValue (ids::release)->load();
    lp.learn       = apvts.getRawParameterValue (ids::learn)->load() > 0.5f;
    engine.setLiveParams (lp);

    CalParams cp;
    cp.notchLimit  = (int) apvts.getRawParameterValue (ids::callimit)->load();
    cp.ceilingDb   = apvts.getRawParameterValue (ids::ceiling)->load();
    cp.testLevelDb = apvts.getRawParameterValue (ids::testlevel)->load();
    cp.maxRampDb   = apvts.getRawParameterValue (ids::maxramp)->load();
    cp.testSignal  = (int) apvts.getRawParameterValue (ids::testsignal)->load();
    engine.setCalParams (cp);
    engine.setOffline (isNonRealtime());
    engine.setSpectrumEnabled (apvts.getRawParameterValue (ids::spectrum)->load() > 0.5f);

    const bool micMuted = apvts.getRawParameterValue (ids::micmute)->load() > 0.5f;
    if (micMuted) buffer.clear();   // microfono muto: niente entra e niente esce

    if (ch == 1)
    {
        engine.process (buffer.getWritePointer (0), n);
    }
    else
    {
        // canale mono: somma L+R, elabora, copia su entrambi
        if ((int) mono.size() < n) mono.resize ((size_t) n);
        auto* l = buffer.getReadPointer (0); auto* r = buffer.getReadPointer (1);
        for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (l[i] + r[i]);
        engine.process (mono.data(), n);
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            buffer.copyFrom (c, 0, mono.data(), n);
    }
    if (micMuted) buffer.clear();
}

void PafProcessor::parameterChanged (const juce::String& id, float)
{
    if (applyingPreset) return;
    if (id == ids::preset) pendingPreset = true;
    else pendingCustom = true;
    triggerAsyncUpdate();
}

void PafProcessor::handleAsyncUpdate()
{
    const int cur = (int) apvts.getRawParameterValue (ids::preset)->load();
    if (pendingPreset.exchange (false) && cur < 3) applyPreset (cur);
    if (pendingCustom.exchange (false) && cur != 3)
    {
        applyingPreset = true;
        if (auto* p = apvts.getParameter (ids::preset)) p->setValueNotifyingHost (p->convertTo0to1 (3.0f));
        applyingPreset = false;
    }
}

static void setParam (juce::AudioProcessorValueTreeState& a, const char* id, float v)
{
    if (auto* p = a.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void PafProcessor::applyPreset (int index)
{
    if (index < 0 || index > 2) return;
    applyingPreset = true;
    const auto& pv = presets[index];
    setParam (apvts, ids::preset, (float) index);
    setParam (apvts, ids::sens, pv.sens);
    setParam (apvts, ids::confirm, pv.confirm);
    setParam (apvts, ids::maxdepth, pv.maxdepth);
    setParam (apvts, ids::numlive, pv.numlive);
    setParam (apvts, ids::release, pv.release);
    applyingPreset = false;
}

void PafProcessor::applyLiveToParams (const LiveParams& lp, int preset)
{
    applyingPreset = true;
    setParam (apvts, ids::preset, (float) juce::jlimit (0, 3, preset));
    setParam (apvts, ids::sens, lp.sensitivity);
    setParam (apvts, ids::confirm, lp.confirmMs);
    setParam (apvts, ids::maxdepth, lp.maxDepthDb);
    setParam (apvts, ids::numlive, (float) lp.numLive);
    setParam (apvts, ids::release, lp.releaseSec);
    setParam (apvts, ids::livemode, lp.liveDetect ? 1.0f : 0.0f);
    applyingPreset = false;
}

void PafProcessor::ensureLimitFits (int n)
{
    // un profilo con piu notch del limite alza il limite, cosi nessun notch viene tolto
    if (auto* p = apvts.getParameter (ids::callimit))
        if ((int) apvts.getRawParameterValue (ids::callimit)->load() < n)
            p->setValueNotifyingHost (p->convertTo0to1 ((float) juce::jmin (40, n)));
}

Profile PafProcessor::makeProfile (const juce::String& name) const
{
    Profile p;
    p.name = name;
    p.notches = engine.getFixedNotches();
    p.preset = (int) apvts.getRawParameterValue (ids::preset)->load();
    p.live.sensitivity = apvts.getRawParameterValue (ids::sens)->load();
    p.live.confirmMs   = apvts.getRawParameterValue (ids::confirm)->load();
    p.live.maxDepthDb  = apvts.getRawParameterValue (ids::maxdepth)->load();
    p.live.numLive     = (int) apvts.getRawParameterValue (ids::numlive)->load();
    p.live.releaseSec  = apvts.getRawParameterValue (ids::release)->load();
    p.live.liveDetect  = apvts.getRawParameterValue (ids::livemode)->load() > 0.5f;
    return p;
}

void PafProcessor::newProfile (const juce::String& name)
{
    if (diagStarted) Diag::log ("Nuovo profilo: " + name);
    engine.setFixedNotches ({});
    profileName = ProfileManager::sanitize (name);
    ProfileManager::save (makeProfile (profileName));
}

bool PafProcessor::loadProfile (const juce::String& name)
{
    Profile p;
    if (! ProfileManager::load (name, p)) return false;
    ensureLimitFits ((int) p.notches.size());
    engine.setFixedNotches (p.notches);
    applyLiveToParams (p.live, p.preset);
    profileName = p.name;
    return true;
}

bool PafProcessor::saveProfile()
{
    if (profileName.isEmpty()) return false;
    return ProfileManager::save (makeProfile (profileName));
}

bool PafProcessor::saveProfileAs (const juce::String& name)
{
    profileName = ProfileManager::sanitize (name);
    return saveProfile();
}

void PafProcessor::closeProfile()
{
    engine.setFixedNotches ({});
    profileName.clear();
}

void PafProcessor::mergeLearnedIntoCurrent()
{
    auto fixed = engine.getFixedNotches();
    const float semi = std::pow (2.0f, 1.0f / 12.0f);
    for (auto& l : engine.getLearnedRecurrent())
    {
        bool near = false;
        for (auto& f : fixed)
        {
            float r = f.freq > l.freq ? f.freq / l.freq : l.freq / f.freq;
            if (r < semi) { near = true; f.count += l.count; f.depthDb = std::min (f.depthDb, juce::jlimit (-18.0f, -3.0f, l.depthDb)); break; }
        }
        if (! near && (int) fixed.size() < Engine::maxFixed)
            fixed.push_back ({ l.freq, juce::jlimit (-18.0f, -3.0f, l.depthDb), 14.4f, NotchSource::Live, l.count, juce::jlimit (-18.0f, -3.0f, l.depthDb), 0.0f });
    }
    engine.setFixedNotches (fixed);
    engine.clearLearned();
    if (hasProfile()) saveProfile();
}

bool PafProcessor::saveLearnedAsNew (const juce::String& name)
{
    profileName = ProfileManager::uniqueName (name);
    mergeLearnedIntoCurrent();
    return saveProfile();
}

void PafProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    xml->setAttribute ("profileName", profileName);
    xml->setAttribute ("profileJson", makeProfile (profileName).toJson());
    copyXmlToBinary (*xml, dest);
}

void PafProcessor::setStateInformation (const void* data, int size)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, size));
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    applyingPreset = true;
    apvts.replaceState (juce::ValueTree::fromXml (*xml));
    applyingPreset = false;
    profileName = xml->getStringAttribute ("profileName");
    Profile p;
    if (Profile::fromJson (xml->getStringAttribute ("profileJson"), p))
    {
        ensureLimitFits ((int) p.notches.size());
        engine.setFixedNotches (p.notches);
    }
}

juce::AudioProcessorEditor* PafProcessor::createEditor() { return new PafEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PafProcessor(); }
