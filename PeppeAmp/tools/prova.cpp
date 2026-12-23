// Prove del suono: prova <A2.nam> <A1.nam> <cartella temporanea>
#include "Processor.h"
#include <juce_audio_formats/juce_audio_formats.h>
using namespace juce;
static int errori = 0;
static void ok (bool b, const String& s) { printf ("%s  %s\n", b ? "ok    " : "ERRORE", s.toRawUTF8()); if (! b) ++errori; }
static float par (PampProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); return v; }
static void aspetta (PampProcessor& p) { for (int i = 0; i < 400 && (p.sound().loading || p.cab().loading); ++i) { MessageManager::getInstance()->runDispatchLoopUntil (10); } MessageManager::getInstance()->runDispatchLoopUntil (150); }
// fa passare un segnale e restituisce l'uscita
static std::vector<float> passa (PampProcessor& p, const std::vector<float>& in, int b, int ch = 1)
{
    std::vector<float> o; MidiBuffer m; AudioBuffer<float> a (2, b);
    for (size_t at = 0; at + (size_t) b <= in.size(); at += (size_t) b)
    { a.clear(); for (int c = 0; c < ch; ++c) a.copyFrom (c, 0, in.data() + at, b); p.processBlock (a, m); o.insert (o.end(), a.getReadPointer (0), a.getReadPointer (0) + b); }
    return o;
}
static std::vector<float> seno (double sr, double f, float amp, double sec) { std::vector<float> v ((size_t) (sr * sec)); for (size_t i = 0; i < v.size(); ++i) v[i] = amp * (float) std::sin (MathConstants<double>::twoPi * f * (double) i / sr); return v; }
static double rms (const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return 10.0 * std::log10 (s / (double) (b - a) + 1e-20); }
static double salto (const std::vector<float>& v) { double m = 0; for (size_t i = 1; i < v.size(); ++i) m = jmax (m, (double) std::abs (v[i] - v[i - 1])); return m; }

int main (int c, char** v)
{
    ScopedJuceInitialiser_GUI g;
    if (c < 4) return 2;
    const File a2 (v[1]), a1 (v[2]), tmp (v[3]);
    tmp.createDirectory();
    // cassa finta: un colpo con dentro un po' di coda
    auto ir = tmp.getChildFile ("cassa.wav");
    ir.deleteFile();
    { AudioBuffer<float> b (1, 4096); Random r (3); for (int i = 0; i < 4096; ++i) b.setSample (0, i, (i == 0 ? 0.8f : 0.0f) + 0.2f * (r.nextFloat() * 2 - 1) * std::exp (-(float) i / 300.0f));
      std::unique_ptr<AudioFormatWriter> w (WavAudioFormat().createWriterFor (ir.createOutputStream().release(), 48000, 1, 24, {}, 0)); w->writeFromAudioSampleBuffer (b, 0, 4096); }

    std::map<double, double> liv, livCab;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        PampProcessor p;
        p.setPlayConfigDetails (1, 2, sr, 128); p.prepareToPlay (sr, 128);
        const auto s = seno (sr, 220.0, 0.1f, 2.0);
        auto o = passa (p, s, 128);
        ok (std::abs (rms (o, (size_t) sr, o.size()) - rms (s, (size_t) sr, s.size())) < 0.1, "senza suono caricato passa pulito, " + String (sr));
        p.setSound (a2); aspetta (p);
        ok (p.sound().problem.isEmpty() && p.soundHasSizes(), "A2 caricato con Lite e Full " + p.sound().problem);
        passa (p, s, 128); aspetta (p);
        o = passa (p, s, 128);
        liv[sr] = rms (o, (size_t) sr, o.size());
        printf ("        livello %.2f dB, ritardo %d campioni, salto max %.4f\n", liv[sr], p.getLatencySamples(), salto (std::vector<float> (o.begin() + (long) sr, o.end())));
        ok (p.getLatencySamples() == 0 ? sr == 48000.0 : sr != 48000.0, "ritardo dichiarato solo fuori dai 48 kHz");
        // buchi: con la conversione nessun campione deve mancare
        for (int b : { 17, 64, 333 }) { PampProcessor q; q.setPlayConfigDetails (1, 2, sr, b); q.prepareToPlay (sr, b); q.setSound (a2); aspetta (q); passa (q, s, b); auto z = passa (q, s, b);
            double mx = 0; for (size_t i = (size_t) sr; i + (size_t) (sr / 220.0 * 2) < z.size(); i += 64) mx = jmax (mx, std::abs (rms (z, i, jmin (z.size(), i + (size_t) (sr / 220.0 * 2))) - rms (z, (size_t) sr, z.size())));
            ok (mx < 1.0, "blocchi da " + String (b) + ": livello costante (scarto " + String (mx, 2) + " dB)"); }
        p.setCab (ir); aspetta (p); passa (p, s, 128);
        Random rr (5); std::vector<float> n ((size_t) sr * 2); for (int k = 0; k < 60; ++k) { auto t = seno (sr, std::floor (100.0 * std::pow (40.0, k / 60.0)) + 0.5, 0.004f, 2.0); for (size_t i = 0; i < n.size(); ++i) n[i] += t[i]; } (void) rr;
        PampProcessor q; q.setPlayConfigDetails (1, 2, sr, 128); q.prepareToPlay (sr, 128); q.setCab (ir); aspetta (q); passa (q, n, 128); auto w = passa (q, n, 128);
        livCab[sr] = rms (w, (size_t) sr, w.size()) - rms (n, (size_t) sr, n.size());
        printf ("        cassa: %.2f dB rispetto a senza\n", livCab[sr]);
        ok (p.cab().problem.isEmpty(), "cassa caricata");
    }
    ok (std::abs (liv[44100] - liv[48000]) < 0.3 && std::abs (liv[96000] - liv[48000]) < 0.3, "stesso suono a 44.1, 48 e 96 kHz");
    ok (std::abs (livCab[44100] - livCab[48000]) < 1.0 && std::abs (livCab[96000] - livCab[48000]) < 1.5, "stessa cassa a 44.1, 48 e 96 kHz");

    PampProcessor p; const double sr = 48000; p.setPlayConfigDetails (1, 2, sr, 128); p.prepareToPlay (sr, 128);
    // toni
    for (auto [id, f] : { std::pair<const char*, double> { "bass", 60.0 }, { "middle", 600.0 }, { "treble", 9000.0 } })
    { auto s = seno (sr, f, 0.05f, 1.0); passa (p, s, 128); par (p, id, 10); passa (p, s, 128); auto o = passa (p, s, 128); const double up = rms (o, 24000, o.size()) - rms (s, 24000, s.size()); par (p, id, 0); passa (p, s, 128); o = passa (p, s, 128); const double dn = rms (o, 24000, o.size()) - rms (s, 24000, s.size()); par (p, id, 5); passa (p, s, 128);
      ok (up > 10 && up < 12.5 && dn < -10 && dn > -12.5, String (id) + ": da " + String (dn, 1) + " a +" + String (up, 1) + " dB"); }
    // volume
    { auto s = seno (sr, 440, 0.05f, 1.0); par (p, "volume", 10); passa (p, s, 128); auto o = passa (p, s, 128); ok (std::abs (rms (o, 0, o.size()) - rms (s, 0, s.size()) - 12.04) < 0.2, "volume 10 = +12 dB"); par (p, "volume", 0); passa (p, s, 128); o = passa (p, s, 128); ok (rms (o, 0, o.size()) < -150, "volume 0 = silenzio"); par (p, "volume", 5); passa (p, s, 128); }
    // gate
    { par (p, "gate", 5); std::vector<float> s; auto h = seno (sr, 330, 0.1f, 0.5), l = seno (sr, 330, 0.0005f, 0.8); s = h; s.insert (s.end(), l.begin(), l.end()); s.insert (s.end(), h.begin(), h.end()); auto o = passa (p, s, 128);
      ok (std::abs (rms (o, 10000, 24000) - rms (s, 10000, 24000)) < 0.2, "gate: la nota passa intera"); ok (rms (o, 24000 + 30000, 24000 + 38000) < -110, "gate: il soffio sparisce (" + String (rms (o, 54000, 62000), 0) + " dB)"); ok (rms (o, 24000 + 38400 + 1000, 24000 + 38400 + 6000) > rms (h, 1000, 6000) - 1.0, "gate: riapre subito"); par (p, "gate", 0); }
    // cambio Lite/Full mentre suona: niente colpi
    { p.setSound (a2); aspetta (p); auto s = seno (sr, 220, 0.1f, 0.2); passa (p, s, 128); aspetta (p); auto fermo = passa (p, s, 128); const double base = salto (fermo); double peggio = 0; std::vector<float> lite = fermo, fu;
      for (int k = 0; k < 6; ++k) { par (p, "full", k % 2 == 0 ? 1.0f : 0.0f); for (int i = 0; i < 6; ++i) { auto o = passa (p, s, 128); peggio = jmax (peggio, salto (o)); if (k == 0 && i == 5) fu = o; MessageManager::getInstance()->runDispatchLoopUntil (40); } }
      printf ("        salto fermo %.4f, cambiando %.4f\n", base, peggio); ok (peggio < base * 3 + 0.03, "Lite/Full mentre suona: nessun colpo");
      double d = 0; for (size_t i = 0; i < fu.size(); ++i) d = jmax (d, (double) std::abs (fu[i] - lite[i])); ok (d > 1e-4, "Full e davvero diverso da Lite"); }
    // stato salvato
    { p.setCab (ir); aspetta (p); par (p, "gain", 7.3f); par (p, "full", 1); MemoryBlock mb; p.getStateInformation (mb); PampProcessor q; q.setPlayConfigDetails (1, 2, sr, 128); q.setStateInformation (mb.getData(), (int) mb.getSize()); q.prepareToPlay (sr, 128); aspetta (q);
      ok (q.sound().file == a2 && q.cab().file == ir && q.sound().problem.isEmpty() && q.cab().problem.isEmpty() && std::abs (q.apvts.getRawParameterValue ("gain")->load() - 7.3f) < 0.02f && q.apvts.getRawParameterValue ("full")->load() > 0.5f, "il progetto ricorda suono, cassa e manopole");
      ok (! mb.toString().contains ("weights"), "nel progetto non finisce il contenuto del file");
      // file spostato nella cartella dei suoni, percorso di Windows
      auto x = AudioProcessor::getXmlFromBinary; (void) x;
      auto lib = PampProcessor::soundsFolder().getChildFile ("prove"); lib.createDirectory(); a2.copyFileTo (lib.getChildFile ("Spostato.nam"));
      auto t = q.apvts.copyState(); t.setProperty ("suono", "C:\\Users\\Peppe\\Suoni\\Spostato.nam", nullptr); MemoryBlock m2; if (auto e = t.createXml()) AudioProcessor::copyXmlToBinary (*e, m2);
      PampProcessor w; w.setPlayConfigDetails (1, 2, sr, 128); w.prepareToPlay (sr, 128); w.setStateInformation (m2.getData(), (int) m2.getSize()); aspetta (w);
      ok (w.sound().problem.isEmpty() && w.sound().file.getFileName() == "Spostato.nam", "percorso di un altro computer: ritrovato nella cartella dei suoni"); lib.deleteRecursively(); }
    // file sbagliati
    { auto bad = tmp.getChildFile ("rotto.nam"); bad.replaceWithText ("{ non e un suono"); p.setSound (bad); aspetta (p); ok (p.sound().problem.isNotEmpty(), "file rotto: avviso \"" + p.sound().problem + "\""); auto o = passa (p, seno (sr, 220, 0.1f, 0.3), 128); ok (std::isfinite (rms (o, 0, o.size())), "e il programma continua");
      p.setSound (tmp.getChildFile ("manca.nam")); aspetta (p); ok (p.sound().problem.isNotEmpty(), "file che manca: avviso \"" + p.sound().problem + "\""); p.setCab (bad); aspetta (p); ok (p.cab().problem.isNotEmpty(), "cassa rotta: avviso \"" + p.cab().problem + "\"");
      p.setSound (a1); aspetta (p); ok (p.sound().problem.isEmpty() && ! p.soundHasSizes(), "file A1 vecchio: si carica, una sola versione"); }
    // peso
    for (int full = 0; full < 2; ++full)
    { PampProcessor q; q.setPlayConfigDetails (1, 2, sr, 128); q.prepareToPlay (sr, 128); par (q, "full", (float) full); par (q, "gate", 3); q.setCab (ir); q.setSound (a2); aspetta (q); auto s = seno (sr, 220, 0.1f, 4.0); passa (q, s, 128); double best = 1e9; for (int k = 0; k < 3; ++k) { const double t = Time::getMillisecondCounterHiRes(); passa (q, s, 128); best = jmin (best, Time::getMillisecondCounterHiRes() - t); } printf ("        peso %s con gate e cassa: %.2f%% di un core\n", full ? "FULL" : "LITE", best / 40.0); }
    printf ("\nerrori: %d\n", errori);
    return errori;
}
