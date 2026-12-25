#include "Processor.h"
#ifdef PAMP_IN_DAW
 #include "../../PeppeDaw/Source/Project.h"
#elif ! defined (PAMP_TESTING)
 #include "Editor.h"
#endif
#include "Lang.h"
#include <juce_audio_formats/juce_audio_formats.h>

using namespace juce;

AudioProcessorValueTreeState::ParameterLayout PampProcessor::layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto knob = [&l] (const char* id, const char* name, float def, std::function<String (float)> text) {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID (id, 1), name, NormalisableRange<float> (0.0f, 10.0f, 0.01f), def,
                                                      AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    };
    auto db = [] (float v) { return (v > 0.04f ? "+" : "") + String (v, 1) + " dB"; };
    knob ("gate", "Gate", 0.0f, [] (float v) { return v < 0.05f ? String ("OFF") : String (-80.0f + 6.0f * v, 0) + " dB"; });
    knob ("gain", "Gain", 5.0f, [db] (float v) { return db ((v - 5.0f) * 4.0f); });
    knob ("bass", "Bass", 5.0f, [db] (float v) { return db ((v - 5.0f) * 2.4f); });
    knob ("middle", "Middle", 5.0f, [db] (float v) { return db ((v - 5.0f) * 2.4f); });
    knob ("treble", "Treble", 5.0f, [db] (float v) { return db ((v - 5.0f) * 2.4f); });
    knob ("volume", "Volume", 5.0f, [db] (float v) { return v < 0.02f ? String ("-inf") : db (40.0f * std::log10 (v / 5.0f)); });
    l.add (std::make_unique<AudioParameterBool> (ParameterID ("full", 1), "Full", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID ("cab", 1), "Cabinet", true));
    return l;
}

PampProcessor::PampProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::mono(), true).withOutput ("Output", AudioChannelSet::stereo(), true)),
      Thread ("PeppeAmp caricamento"), apvts (*this, nullptr, "PeppeAmp", layout()), conv (dsp::Convolution::Latency { 0 })
{
    auto p = [this] (const char* id) { return apvts.getRawParameterValue (id); };
    pGate = p ("gate"); pGain = p ("gain"); pBass = p ("bass"); pMid = p ("middle"); pTreble = p ("treble"); pVol = p ("volume"); pFull = p ("full"); pCab = p ("cab");
    startThread (Priority::low);
}

PampProcessor::~PampProcessor()
{
    cancelPendingUpdate();
    signalThreadShouldExit();
    notify();
    stopThread (10000);
}

#ifdef PAMP_IN_DAW
File PampProcessor::soundsFolder() { return dawDocumentsFolder().getChildFile ("Suoni NAM"); }
#else
File PampProcessor::soundsFolder() { return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("PeppeAmp"); }
#endif

bool PampProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto i = b.getMainInputChannelSet(), o = b.getMainOutputChannelSet();
    return (i == AudioChannelSet::mono() || i == AudioChannelSet::stereo()) && (o == AudioChannelSet::mono() || o == AudioChannelSet::stereo())
           && ! (i == AudioChannelSet::stereo() && o == AudioChannelSet::mono());
}

void PampProcessor::prepareToPlay (double sr, int n)
{
    const ScopedLock b (build);                        // aspetta un eventuale caricamento in corso
    const bool rateChanged = std::abs (sr - rate) > 0.5;
    rate = sr;
    block = jmax (16, n);
    for (auto* v : { &mono, &wet, &dry }) v->assign ((size_t) block, 0.0f);
    {
        const SpinLock::ScopedLockType s (swap);
        if (hasIncoming) { model = std::move (incoming); hasIncoming = false; }
        if (model != nullptr) { model->prepare (rate, block); newLatency = model->latency(); }
        retired.reset();
        fade = 1.0f;
    }
    setLatencySamples (newLatency.load());
    conv.prepare ({ rate, (uint32) block, 1 });
    conv.reset();
    if (rateChanged && cab().file != File()) requestLoad (false, true);     // la cassa va riportata alla frequenza nuova
    gainNow.reset (rate, 0.03);
    volNow.reset (rate, 0.03);
    gainNow.setCurrentAndTargetValue (Decibels::decibelsToGain ((pGain->load() - 5.0f) * 4.0f));
    volNow.setCurrentAndTargetValue (0.0f);
    for (auto* f : { &low, &mid, &high, &dc }) f->z1 = f->z2 = 0.0f;
    // toglie la corrente continua che alcuni suoni lasciano (sotto i 12 Hz)
    dc.b0 = 1.0f; dc.b1 = -1.0f; dc.b2 = 0.0f; dc.a2 = 0.0f;
    dc.a1 = (float) -(1.0 - 2.0 * MathConstants<double>::pi * 12.0 / rate);
    std::fill (std::begin (toneNow), std::end (toneNow), -1.0f);
    gateEnv = 0.0f; gateGain = 1.0f; gateHold = 0;
}

void PampProcessor::Biquad::shelf (double sr, double f, double db, bool hi)
{
    const double A = std::pow (10.0, db / 40.0), w = 2.0 * MathConstants<double>::pi * jmin (f, sr * 0.45) / sr, c = std::cos (w), s = std::sin (w);
    const double al = s * 0.5 * std::sqrt (2.0), q = 2.0 * std::sqrt (A) * al, m = hi ? -1.0 : 1.0;
    set (A * ((A + 1) - m * (A - 1) * c + q), m * 2 * A * ((A - 1) - m * (A + 1) * c), A * ((A + 1) - m * (A - 1) * c - q),
         (A + 1) + m * (A - 1) * c + q, m * -2 * ((A - 1) + m * (A + 1) * c), (A + 1) + m * (A - 1) * c - q);
}

void PampProcessor::Biquad::peak (double sr, double f, double q, double db)
{
    const double A = std::pow (10.0, db / 40.0), w = 2.0 * MathConstants<double>::pi * f / sr, c = std::cos (w), al = std::sin (w) / (2.0 * q);
    set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
}

void PampProcessor::processBlock (AudioBuffer<float>& buf, MidiBuffer&)
{
    ScopedNoDenormals nd;
    const int total = buf.getNumSamples(), ins = getMainBusNumInputChannels(), outs = getMainBusNumOutputChannels();
    if (total == 0 || mono.empty()) return;
    float pi = 0.0f, po = 0.0f;
    for (int at = 0; at < total; at += block)
    {
        const int n = jmin (block, total - at);
        auto* d = mono.data();
        FloatVectorOperations::copy (d, buf.getReadPointer (0, at), n);
        if (ins > 1)                                    // traccia stereo: la chitarra e una sola, si somma in mono
        {
            FloatVectorOperations::add (d, buf.getReadPointer (1, at), n);
            FloatVectorOperations::multiply (d, 0.5f, n);
        }
        pi = jmax (pi, FloatVectorOperations::findMaximum (d, n), -FloatVectorOperations::findMinimum (d, n));
        processMono (d, n);
        po = jmax (po, FloatVectorOperations::findMaximum (d, n), -FloatVectorOperations::findMinimum (d, n));
        for (int c = 0; c < outs; ++c) FloatVectorOperations::copy (buf.getWritePointer (c, at), d, n);
    }
    for (int c = outs; c < buf.getNumChannels(); ++c) buf.clear (c, 0, total);
    if (pi > inPeak.load()) inPeak = pi;
    if (po > outPeak.load()) outPeak = po;
}

void PampProcessor::processMono (float* d, int n)
{
    // 1. gate: ascolta la chitarra pulita, agisce dopo l'ampli (cosi taglia anche il soffio che l'ampli alza)
    const float g = pGate->load();
    const float open = Decibels::decibelsToGain (-80.0f + 6.0f * g), close = open * 0.5f;
    const float rel = std::exp (-1.0f / (0.02f * (float) rate));
    const float up = 1.0f - std::exp (-1.0f / (0.001f * (float) rate)), dn = 1.0f - std::exp (-1.0f / (0.04f * (float) rate));
    const int hold = (int) (0.05 * rate);
    auto* gains = dry.data();
    if (g < 0.05f)
    {
        for (int i = 0; i < n; ++i) { gateGain += (1.0f - gateGain) * up; gains[i] = gateGain; }
        gateEnv = 0.0f; gateHold = hold;
        gateOpen = true;
    }
    else
    {
        for (int i = 0; i < n; ++i)
        {
            gateEnv = jmax (std::abs (d[i]), gateEnv * rel);
            if (gateEnv > open || (gateHold > 0 && gateEnv > close)) gateHold = hold;
            else if (gateHold > 0) --gateHold;
            gateGain += gateHold > 0 ? (1.0f - gateGain) * up : -gateGain * dn;
            gains[i] = gateGain;
        }
        gateOpen = gateHold > 0;
    }

    // 2. gain
    gainNow.setTargetValue (Decibels::decibelsToGain ((pGain->load() - 5.0f) * 4.0f));
    gainNow.applyGain (d, n);

    // 3. suono NAM, con dissolvenza di pochi millisecondi quando si cambia
    {
        const SpinLock::ScopedTryLockType s (swap);
        if (s.isLocked())
        {
            const float stepv = 1.0f / (0.012f * (float) rate);
            if (hasIncoming && fade <= 0.0f && retired == nullptr)
            {
                retired = std::move (model);
                model = std::move (incoming);
                hasIncoming = false;
                triggerAsyncUpdate();
            }
            if (model != nullptr) model->process (d, n);
            const bool out = hasIncoming;
            if (out || fade < 1.0f)
                for (int i = 0; i < n; ++i) { fade = jlimit (0.0f, 1.0f, fade + (out ? -stepv : stepv)); d[i] *= fade; }
        }
        else FloatVectorOperations::clear (d, n);
    }
    dc.run (d, n);
    FloatVectorOperations::multiply (d, gains, n);

    // 4. toni
    const float want[3] = { pBass->load(), pMid->load(), pTreble->load() };
    for (int at = 0; at < n; at += 32)
    {
        const int m = jmin (32, n - at);
        for (int t = 0; t < 3; ++t)
        {
            if (toneNow[t] == want[t]) continue;
            toneNow[t] = toneNow[t] < 0.0f || std::abs (want[t] - toneNow[t]) < 0.02f ? want[t] : toneNow[t] + (want[t] - toneNow[t]) * 0.08f;
            const double db = (toneNow[t] - 5.0) * 2.4;
            if (t == 0) low.shelf (rate, 140.0, db, false);
            if (t == 1) mid.peak (rate, 600.0, 0.7, db);
            if (t == 2) high.shelf (rate, 2600.0, db, true);
        }
        for (auto* f : { &low, &mid, &high }) f->run (d + at, m);
    }

    // 5. cassa
    const float cabWant = cabReady.load() && pCab->load() > 0.5f ? 1.0f : 0.0f;
    if (cabWant > 0.0f || cabMix > 0.0f)
    {
        FloatVectorOperations::copy (wet.data(), d, n);
        float* ch[] = { wet.data() };
        dsp::AudioBlock<float> ab (ch, 1, (size_t) n);
        conv.process (dsp::ProcessContextReplacing<float> (ab));
        const float stepv = 1.0f / (0.02f * (float) rate);
        for (int i = 0; i < n; ++i)
        {
            cabMix = jlimit (0.0f, 1.0f, cabMix + (cabWant > cabMix ? stepv : cabWant < cabMix ? -stepv : 0.0f));
            d[i] += cabMix * (wet[(size_t) i] - d[i]);
        }
    }

    // 6. volume
    const float v = pVol->load() / 5.0f;
    volNow.setTargetValue (v < 0.004f ? 0.0f : v * v);
    volNow.applyGain (d, n);
    for (int i = 0; i < n; ++i) if (! std::isfinite (d[i])) { FloatVectorOperations::clear (d, n); break; }
}

//==============================================================================
void PampProcessor::setSound (const File& f)
{
    { const ScopedLock l (info); soundInfo = { f, {}, f != File() }; }
    requestLoad (true, false);
}

void PampProcessor::setCab (const File& f)
{
    { const ScopedLock l (info); cabInfo = { f, {}, f != File() }; }
    requestLoad (false, true);
}

void PampProcessor::requestLoad (bool s, bool c)
{
    if (s) wantSound = true;
    if (c) wantCab = true;
    notify();
}

// file spostato, o progetto portato su un altro computer: si cerca lo stesso nome nella cartella dei suoni
File PampProcessor::findAgain (const File& f)
{
    if (f.existsAsFile()) return f;
    // il percorso puo venire da un altro sistema: conta solo il nome
    const auto name = f.getFullPathName().replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    if (name.isEmpty()) return {};
    for (const auto& e : RangedDirectoryIterator (soundsFolder(), true, "*", File::findFiles))
        if (e.getFile().getFileName().equalsIgnoreCase (name)) return e.getFile();
    return {};
}

static bool readCab (const File& f, double rate, AudioBuffer<float>& out, String& error)
{
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples < 8) { error = L ("File non leggibile", "Cannot read this file"); return false; }
    if (r->lengthInSamples > (int64) (r->sampleRate * 10.0)) { error = L ("Non \xc3\xa8 una cassa: il file dura troppo", "Not a cabinet: the file is too long"); return false; }
    const int len = (int) r->lengthInSamples;
    AudioBuffer<float> in (jmax (1, (int) r->numChannels), len);
    r->read (&in, 0, len, 0, true, true);
    // il silenzio iniziale sarebbe solo ritardo
    const float top = in.getMagnitude (0, 0, len);
    if (top <= 0.0f || ! std::isfinite (top)) { error = L ("Il file \xc3\xa8 vuoto", "The file is empty"); return false; }
    int first = 0;
    while (first < len && std::abs (in.getSample (0, first)) < top * 0.003f) ++first;
    first = jmax (0, first - 8);
    const int use = jmin (len - first, (int) (r->sampleRate * 0.17));
    std::vector<float> src (in.getReadPointer (0) + first, in.getReadPointer (0) + first + use);
    if (std::abs (r->sampleRate - rate) > 1.0)
    {
        StreamResampler rs;
        src.resize ((size_t) use + 256, 0.0f);
        rs.prepare (r->sampleRate, rate, (int) src.size());
        std::vector<float> o ((size_t) rs.maxOut ((int) src.size()) + 8);
        o.resize ((size_t) rs.process (src.data(), (int) src.size(), o.data()));
        src = std::move (o);
    }
    const int n = (int) src.size(), tail = jmin (n / 8, (int) (rate * 0.01));
    for (int i = 0; i < tail; ++i) src[(size_t) (n - 1 - i)] *= (float) i / (float) tail;

    // stesso volume con e senza cassa: media della risposta fra 100 e 4000 Hz
    const int order = 15, size = 1 << order;
    dsp::FFT fft (order);
    std::vector<float> spec ((size_t) size * 2, 0.0f);
    std::copy (src.begin(), src.begin() + jmin (n, size), spec.begin());
    fft.performFrequencyOnlyForwardTransform (spec.data());
    double sum = 0.0; int count = 0;
    for (double hz = 100.0; hz < 4000.0; hz *= 1.02) { const float m = spec[(size_t) (hz * size / rate)]; sum += (double) m * m; ++count; }
    const float g = sum > 0.0 ? (float) (1.0 / std::sqrt (sum / count)) : 1.0f;
    out.setSize (1, n);
    for (int i = 0; i < n; ++i) out.setSample (0, i, src[(size_t) i] * g);
    return true;
}

void PampProcessor::run()
{
    while (! threadShouldExit())
    {
        std::unique_ptr<AmpModel> old;
        { const SpinLock::ScopedLockType s (swap); old = std::move (retired); }
        old.reset();

        const bool full = pFull->load() > 0.5f;
        if (wantSound.exchange (false) || (full != loadedFull.load() && soundHasSizes()))
        {
            const ScopedLock b (build);
            File f;
            { const ScopedLock l (info); f = soundInfo.file; }
            String err;
            std::unique_ptr<AmpModel> m;
            File found;
            if (f != File())
            {
                found = findAgain (f);
                if (found == File()) err = L ("File non trovato", "File not found");
                else
                {
                    m = AmpModel::load (found, full, rate, block, err);
                    if (m == nullptr) err = err == "nan" ? L ("Il file \xc3\xa8 rovinato", "The file is damaged") : L ("File .nam non valido", "Not a valid .nam file");
                }
            }
            loadedFull = full;
            bool still;
            { const ScopedLock l (info); still = soundInfo.file == f; if (still) { soundInfo.loading = false; soundInfo.problem = err; if (found != File()) soundInfo.file = found; } }
            // se il file nuovo non va, resta il suono di prima solo quando si cambia Lite/Full; altrimenti si passa puliti
            if (still)
            {
                sizes = m != nullptr && m->hasSizes();
                std::unique_ptr<AmpModel> never;
                const SpinLock::ScopedLockType s (swap);
                never = std::move (incoming);
                incoming = std::move (m);
                hasIncoming = true;
            }
        }
        if (wantCab.exchange (false))
        {
            const ScopedLock b (build);
            File f;
            { const ScopedLock l (info); f = cabInfo.file; }
            String err;
            File found;
            AudioBuffer<float> ir;
            bool ok = false;
            if (f != File())
            {
                found = findAgain (f);
                if (found == File()) err = L ("File non trovato", "File not found");
                else ok = readCab (found, rate, ir, err);
            }
            bool still;
            { const ScopedLock l (info); still = cabInfo.file == f; if (still) { cabInfo.loading = false; cabInfo.problem = err; if (found != File()) cabInfo.file = found; } }
            if (still)
            {
                if (ok) conv.loadImpulseResponse (std::move (ir), rate, dsp::Convolution::Stereo::no, dsp::Convolution::Trim::no, dsp::Convolution::Normalise::no);
                cabReady = ok;
            }
        }
        wait (60);
    }
}

void PampProcessor::handleAsyncUpdate()
{
    int l = 0;
    { const SpinLock::ScopedLockType s (swap); if (model != nullptr) l = model->latency(); }
    if (l != getLatencySamples()) setLatencySamples (l);
}

//==============================================================================
void PampProcessor::getStateInformation (MemoryBlock& mb)
{
    auto t = apvts.copyState();
    t.setProperty ("suono", sound().file.getFullPathName(), nullptr);
    t.setProperty ("cassa", cab().file.getFullPathName(), nullptr);
    t.setProperty ("versione", PAMP_VERSION_NUM, nullptr);
    if (auto x = t.createXml()) copyXmlToBinary (*x, mb);
}

// un percorso di un altro sistema (C:\... sul Mac) non e valido per File: si tiene solo il nome
static File toFile (const String& s)
{
    if (s.isEmpty()) return {};
    if (File::isAbsolutePath (s)) return File (s);
    return PampProcessor::soundsFolder().getChildFile (s.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
}

void PampProcessor::setStateInformation (const void* data, int size)
{
    auto x = getXmlFromBinary (data, size);
    if (x == nullptr || ! x->hasTagName (apvts.state.getType())) return;
    auto t = ValueTree::fromXml (*x);
    const auto s = toFile (t["suono"].toString()), c = toFile (t["cassa"].toString());
    apvts.replaceState (t);
    if (s != sound().file || sound().problem.isNotEmpty()) setSound (s);
    if (c != cab().file || cab().problem.isNotEmpty()) setCab (c);
}

#if defined (PAMP_TESTING) || defined (PAMP_IN_DAW)
AudioProcessorEditor* PampProcessor::createEditor() { return nullptr; }
#else
AudioProcessorEditor* PampProcessor::createEditor() { return new PampEditor (*this); }
#endif
#ifndef PAMP_IN_DAW
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PampProcessor(); }
#endif
