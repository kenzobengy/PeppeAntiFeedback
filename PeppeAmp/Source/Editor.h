#pragma once
#include "Processor.h"

// Colori e manopole di Peppe Amp
class PampLook : public juce::LookAndFeel_V4
{
public:
    PampLook();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawMenuBarBackground (juce::Graphics&, int w, int h, bool, juce::MenuBarComponent&) override;
};

// Testata disegnata a misura fissa (900 x 500) e poi scalata alla finestra
class AmpFace : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit AmpFace (PampProcessor&);
    ~AmpFace() override { stopTimer(); }
    static constexpr int W = 900, H = 500;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void choose (bool cab);
    void toggleFull();

private:
    void timerCallback() override;
    void menu (bool cab);
    void take (bool cab, const juce::File&);
    void drawBack (juce::Graphics&);

    // targhetta col nome del file: un clic apre l'elenco
    struct Plate : public juce::Component, public juce::SettableTooltipClient
    {
        juce::String title, text; bool warn = false, empty = true;
        std::function<void()> onClick;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent& e) override { if (onClick && contains (e.getPosition())) onClick(); }
        void set (const juce::String& t, bool w, bool e) { if (t != text || w != warn || e != empty) { text = t; warn = w; empty = e; repaint(); } }
    };
    // levetta a due posizioni
    struct Lever : public juce::Button
    {
        Lever (const juce::String& a, const juce::String& b) : juce::Button (a), up (a), down (b) { setClickingTogglesState (true); }
        juce::String up, down;
        void paintButton (juce::Graphics&, bool, bool) override;
    };
    struct Knob { juce::Slider s; const char* name; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att; };

    PampProcessor& proc;
    std::array<Knob, 6> knobs;
    Plate soundPlate, cabPlate;
    Lever full { "FULL", "LITE" }, cab { "CAB", "OFF" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> fullAtt, cabAtt;
    juce::Image back;
    float backScale = 0.0f;
    float glow = 0.0f, inLed = 0.0f, outLed = 0.0f;
    int glowShown = -1, inShown = -1, outShown = -1;
    int clipTicks = 0;
    bool gateLed = true;
    std::unique_ptr<juce::FileChooser> chooser;
};

class PampEditor : public juce::AudioProcessorEditor, public juce::MenuBarModel, private juce::Timer
{
public:
    explicit PampEditor (PampProcessor&);
    ~PampEditor() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff101114)); }
    void resized() override;

private:
    void timerCallback() override;
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int, const juce::String&) override;
    void menuItemSelected (int, int) override {}
    int barHeight() const;
    PampProcessor& proc;
    PampLook look;
    AmpFace face;
    std::unique_ptr<juce::MenuBarComponent> bar;
    juce::TooltipWindow tips { this, 600 };
    juce::TextButton inputOn;
    bool standalone = false;
};
