#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Buttons.h"
#include "Project.h"

class AudioEngine;

// Editor delle note di una clip MIDI: tastiera a sinistra, note su griglia, dinamica in basso.
// Ogni modifica scrive un file .mid nuovo e lo assegna alla clip: cosi "Annulla" del progetto vale anche qui.
class MidiEditor : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    struct Note { juce::int64 start = 0, len = 0; int pitch = 60, vel = 100, ch = 1; bool sel = false; };

    struct Host
    {
        std::function<void()> beforeEdit;      // salva lo stato per Annulla
        std::function<void()> afterEdit;       // il motore ricarica le clip
        std::function<void()> closed;          // la clip non c'e piu
    };

    MidiEditor (AudioEngine&, Project&, int track, int clip, Host);
    ~MidiEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    int trackIndex() const { return track; }
    int clipIndex() const  { return clip; }
    void quantize();
    void selectAll();
    int lastVel() const;

    // file scritti dall'editor: quelli che nessun progetto usa piu si tolgono alla riapertura
    static void removeUnusedFiles (const Project&);
    static bool writeNotes (AudioEngine&, Project&, Clip&, const std::vector<Note>&, const std::vector<std::pair<juce::int64, juce::MidiMessage>>& others);
    static juce::String noteName (int pitch);

private:
    class Canvas;
    class Keys;
    class Velocity;
    class Bars;

    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    Clip* current();
    void load();
    void commit();
    void deleteSelected();
    void selectionChanged();
    void zoom (double f);
    void updateBars();
    double step() const;                                  // passo della griglia in campioni
    juce::int64 toGrid (juce::int64 fileTime, bool floor) const;
    juce::int64 originInProject() { auto* c = current(); return c ? c->start - c->offset : 0; }
    float xFor (juce::int64 t) { auto* c = current(); return (float) ((double) (t - (c ? c->offset : 0)) / project.sampleRate * pxPerSec - scrollX); }
    juce::int64 timeFor (float x) { auto* c = current(); return (juce::int64) ((x + scrollX) / pxPerSec * project.sampleRate) + (c ? c->offset : 0); }
    float yFor (int pitch) const { return (float) ((127 - pitch) * rowH) - (float) scrollY; }
    int pitchFor (float y) const { return juce::jlimit (0, 127, 127 - (int) std::floor ((y + (float) scrollY) / (float) rowH)); }
    void drawTimeGrid (juce::Graphics&, int w, int h, bool numbers);

    AudioEngine& engine;
    Project& project;
    int track, clip;
    juce::String file;
    Host host;
    std::vector<Note> notes;
    std::vector<std::pair<juce::int64, juce::MidiMessage>> others;   // pedale, pitch bend... restano come sono

    double pxPerSec = 120.0, scrollX = 0.0, scrollY = 0.0;
    int rowH = 16;
    juce::int64 lastPos = -1;

    juce::TextButton bPencil, bSnap, bQuant, bAll, bDel;
    juce::ComboBox gridBox;
    juce::Slider velSl { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label lVel, info;
    LensButton bOut { false }, bIn { true };
    juce::ScrollBar hBar { false }, vBar { true };
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<Keys> keys;
    std::unique_ptr<Velocity> velocity;
    std::unique_ptr<Bars> bars;
    bool scrolled = false;
};
