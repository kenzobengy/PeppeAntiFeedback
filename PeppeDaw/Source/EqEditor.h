#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "Style.h"
#include "Eq.h"

// Finestra dell'EQ interno: versione grafica (fino a 5 punti) o a manopole (Bassi, Medi, Alti)
class EqEditor : public juce::Component
{
public:
    EqEditor (EqSettings& settings, double sampleRate, std::function<void()> onChange);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshFromModel() { const bool g = low.isVisible(); syncFields(); if (g != low.isVisible()) resized(); repaint(); }   // valori cambiati dal telecomando
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragBand = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void changed (bool refreshFields = true);
    void syncFields();
    float xForFreq (float f) const;
    float freqForX (float x) const;
    float yForDb (float db) const;
    float dbForY (float y) const;
    juce::Point<float> pointFor (int band) const;
    int bandAt (juce::Point<float> p) const;

    EqSettings& eq;
    double sr;
    std::function<void()> notify;
    juce::Rectangle<int> graph;
    int dragBand = -1, selBand = -1, dragHandle = 0;    // dragHandle: -1 sinistra, +1 destra
    juce::Point<float> handleFor (int band, int side) const;

    juce::ToggleButton enabled { "EQ acceso" };
    juce::TextButton bGraphic { "GRAFICO" }, bKnobs { "MANOPOLE" };
    juce::ComboBox position;
    juce::Label lPos, help;

    struct BandRow
    {
        juce::ToggleButton on;
        juce::ComboBox type, slope;
        juce::TextEditor freq, gain, q;
    };
    std::array<BandRow, 5> rows;
    juce::Label hOn, hType, hFreq, hGain, hQ, hSlope;

    juce::Slider low, mid, high;
    juce::TextEditor lowEd, midEd, highEd, midFreqEd;
    juce::Label lLow, lMid, lHigh, lMidFreq;
};
