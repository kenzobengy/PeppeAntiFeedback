#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace col
{
    static const juce::Colour bg       (0xff15181d);
    static const juce::Colour panel    (0xff1f242b);
    static const juce::Colour lane     (0xff191d23);
    static const juce::Colour text     (0xffe8eaed);
    static const juce::Colour dim      (0xff9aa3ad);
    static const juce::Colour accent   (0xff2fa8e0);
    static const juce::Colour orange   (0xffff9f1c);
    static const juce::Colour red      (0xffff4d4d);
    static const juce::Colour violet   (0xffb07cff);
    static const juce::Colour green    (0xff3ccf6e);
}

class DawLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DawLookAndFeel()
    {
        using namespace juce;
        setColour (ResizableWindow::backgroundColourId, col::bg);
        setColour (TextButton::buttonColourId, col::panel.brighter (0.08f));
        setColour (TextButton::buttonOnColourId, col::accent);
        setColour (TextButton::textColourOffId, col::text);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (Label::textColourId, col::text);
        setColour (Slider::thumbColourId, col::accent);
        setColour (Slider::trackColourId, col::accent.withAlpha (0.6f));
        setColour (Slider::backgroundColourId, col::panel.brighter (0.15f));
        setColour (Slider::textBoxTextColourId, col::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (ToggleButton::textColourId, col::text);
        setColour (ListBox::backgroundColourId, col::panel);
        setColour (ComboBox::backgroundColourId, col::panel.brighter (0.08f));
        setColour (ComboBox::textColourId, col::text);
        setColour (ComboBox::outlineColourId, Colours::transparentBlack);
        setColour (PopupMenu::backgroundColourId, col::panel);
        setColour (AlertWindow::backgroundColourId, col::panel);
        setColour (AlertWindow::textColourId, col::text);
        setColour (TextEditor::backgroundColourId, col::bg);
        setColour (TextEditor::textColourId, col::text);
        setColour (TextEditor::outlineColourId, col::panel.brighter (0.3f));
        setColour (ScrollBar::thumbColourId, col::dim.withAlpha (0.6f));
        setColour (DocumentWindow::textColourId, col::text);
    }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    { return juce::Font (juce::FontOptions (juce::jmin (17.0f, (float) h * 0.45f), juce::Font::bold)); }
};
