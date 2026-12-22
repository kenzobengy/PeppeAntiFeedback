#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Colori del programma: cambiano col tema scelto
namespace col
{
    inline juce::Colour bg, panel, lane, text, dim, accent, orange, red, violet, green;
    inline int theme = 0;                    // 0 scuro, 1 chiaro, 2 sole (contrasto massimo)
    inline bool touch = false;               // schermo tattile: voci dei menu alte, da dito
    inline bool isLight() { return theme > 0; }

    inline void setTheme (int t)
    {
        using C = juce::Colour;
        theme = juce::jlimit (0, 2, t);
        struct Set { juce::uint32 v[10]; };
        static const Set sets[3] = {
            //  sfondo      pannello    corsia      testo       grigio      blu         arancio     rosso       viola       verde
            { { 0xff15181d, 0xff1f242b, 0xff191d23, 0xffe8eaed, 0xff9aa3ad, 0xff2fa8e0, 0xffff9f1c, 0xffff4d4d, 0xffb07cff, 0xff3ccf6e } },
            { { 0xffd9dee4, 0xfff1f3f6, 0xffe4e8ed, 0xff1b2128, 0xff55606c, 0xff0a74ad, 0xffbf6200, 0xffcf2525, 0xff7437cc, 0xff177f3b } },
            { { 0xffffffff, 0xffe9ecef, 0xffffffff, 0xff000000, 0xff2f363d, 0xff00568a, 0xff9c4a00, 0xffb80000, 0xff5a1fb0, 0xff005f24 } }
        };
        const auto& s = sets[theme].v;
        bg = C (s[0]); panel = C (s[1]); lane = C (s[2]); text = C (s[3]); dim = C (s[4]);
        accent = C (s[5]); orange = C (s[6]); red = C (s[7]); violet = C (s[8]); green = C (s[9]);
    }
    // pannello che risalta un po' (pulsanti, riga scelta): piu chiaro sullo scuro, piu scuro sul chiaro
    inline juce::Colour lift (float amount)
    {
        return theme == 0 ? panel.brighter (amount) : panel.darker (amount * (theme == 2 ? 1.6f : 1.1f));
    }
    // linee e segni: bianchi sullo scuro, neri sul chiaro
    inline juce::Colour line (float alpha) { return isLight() ? juce::Colours::black.withAlpha (juce::jmin (1.0f, alpha * (theme == 2 ? 1.7f : 1.25f))) : juce::Colours::white.withAlpha (alpha); }
}

// finestra dentro lo schermo, con la barra del titolo sempre raggiungibile
inline void keepOnScreen (juce::Component& w)
{
    auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (w.getScreenBounds());
    if (d == nullptr) return;
    const auto area = d->userArea.withTrimmedTop (32);
    w.setTopLeftPosition (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w.getWidth()), w.getX()),
                          juce::jlimit (area.getY(), juce::jmax (area.getY(), area.getBottom() - w.getHeight()), w.getY()));
}

class DawLookAndFeel : public juce::LookAndFeel_V4
{
public:
    DawLookAndFeel() { col::setTheme (0); applyTheme(); }
    void applyTheme()
    {
        using namespace juce;
        setColourScheme (col::isLight() ? getLightColourScheme() : getDarkColourScheme());
        setColour (ResizableWindow::backgroundColourId, col::bg);
        setColour (TextButton::buttonColourId, col::lift (0.08f));
        setColour (TextButton::buttonOnColourId, col::accent);
        setColour (TextButton::textColourOffId, col::text);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (Label::textColourId, col::text);
        setColour (Slider::thumbColourId, col::accent);
        setColour (Slider::trackColourId, col::accent.withAlpha (0.6f));
        setColour (Slider::backgroundColourId, col::lift (0.15f));
        setColour (Slider::textBoxTextColourId, col::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (ToggleButton::textColourId, col::text);
        setColour (ListBox::backgroundColourId, col::panel);
        setColour (ComboBox::backgroundColourId, col::lift (0.08f));
        setColour (ComboBox::textColourId, col::text);
        setColour (ComboBox::outlineColourId, Colours::transparentBlack);
        setColour (PopupMenu::backgroundColourId, col::panel);
        setColour (PopupMenu::textColourId, col::text);
        setColour (PopupMenu::headerTextColourId, col::text);
        setColour (PopupMenu::highlightedBackgroundColourId, col::accent);
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
        setColour (ComboBox::arrowColourId, col::text);
        setColour (ToggleButton::tickColourId, col::text);
        setColour (ToggleButton::tickDisabledColourId, col::dim);
        setColour (AlertWindow::outlineColourId, col::dim);
        setColour (TooltipWindow::backgroundColourId, col::panel);
        setColour (TooltipWindow::textColourId, col::text);
        setColour (TextEditor::highlightColourId, col::accent.withAlpha (0.4f));
        setColour (TextEditor::highlightedTextColourId, col::text);
        setColour (CaretComponent::caretColourId, col::text);
        setColour (ListBox::textColourId, col::text);
        setColour (ProgressBar::backgroundColourId, col::bg);
        setColour (ProgressBar::foregroundColourId, col::accent);
        setColour (BubbleComponent::backgroundColourId, col::panel);
        setColour (AlertWindow::backgroundColourId, col::panel);
        setColour (AlertWindow::textColourId, col::text);
        setColour (TextEditor::backgroundColourId, col::bg);
        setColour (TextEditor::textColourId, col::text);
        setColour (TextEditor::outlineColourId, col::lift (0.3f));
        setColour (ScrollBar::thumbColourId, col::dim.withAlpha (0.6f));
        setColour (DocumentWindow::textColourId, col::text);
    }
    // avvisi: icona piccola a lato, cosi non copre il testo
    void drawAlertBox (juce::Graphics& g, juce::AlertWindow& a, const juce::Rectangle<int>&, juce::TextLayout& text) override
    {
        using namespace juce;
        auto b = a.getLocalBounds();
        g.fillAll (a.findColour (AlertWindow::backgroundColourId));
        g.setColour (a.findColour (AlertWindow::outlineColourId));
        g.drawRect (b, 1);
        int left = 1;
        if (a.getAlertType() != MessageBoxIconType::NoIcon)
        {
            const bool warn = a.getAlertType() == MessageBoxIconType::WarningIcon;
            Rectangle<float> r (18.0f, 24.0f, 46.0f, 46.0f);
            g.setColour (warn ? col::orange : col::accent);
            if (warn) { Path t; t.addTriangle (r.getCentreX(), r.getY(), r.getRight(), r.getBottom(), r.getX(), r.getBottom()); g.fillPath (t.createPathWithRoundedCorners (5.0f)); }
            else g.fillEllipse (r);
            g.setColour (col::isLight() ? Colours::white : Colours::black);
            g.setFont (FontOptions (30.0f, Font::bold));
            g.drawText (warn ? "!" : a.getAlertType() == MessageBoxIconType::InfoIcon ? "i" : "?", warn ? r.withTrimmedTop (9.0f) : r, Justification::centred);
            left += 80;
        }
        g.setColour (a.findColour (AlertWindow::textColourId));
        text.draw (g, Rectangle<int> (left, 30, b.getWidth() - 2, b.getHeight() - getAlertWindowButtonHeight() - 20).toFloat());
    }
    // nei temi chiari il testo del pulsante segue lo sfondo vero, cosi si legge sempre
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        using namespace juce;
        if (! col::isLight()) { LookAndFeel_V4::drawButtonText (g, b, over, down); return; }
        const auto back = col::panel.overlaidWith (b.findColour (b.getToggleState() ? TextButton::buttonOnColourId : TextButton::buttonColourId));
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour ((back.getPerceivedBrightness() < 0.55f ? Colours::white : col::text).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        const int y = jmin (4, b.proportionOfHeight (0.3f)), h = b.getHeight() - y * 2, w = b.getWidth() - 8;
        if (w > 0) g.drawFittedText (b.getButtonText(), 4, y, w, h, Justification::centred, 2);
    }
    // menu: con lo schermo tattile le voci sono alte
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight, int& idealWidth, int& idealHeight) override
    {
        LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator, standardMenuItemHeight, idealWidth, idealHeight);
        if (col::touch && ! isSeparator) idealHeight = juce::jmax (idealHeight, 38);
    }
    juce::Font getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) override { return juce::Font (juce::FontOptions (col::touch ? 18.0f : 15.5f)); }
    int getMenuBarItemWidth (juce::MenuBarComponent& b, int i, const juce::String& t) override
    { return juce::GlyphArrangement::getStringWidthInt (getMenuBarFont (b, i, t), t) + (col::touch ? 36 : 24); }
    void drawMenuBarBackground (juce::Graphics& g, int w, int h, bool, juce::MenuBarComponent&) override
    {
        g.fillAll (col::panel);
        g.setColour (col::line (0.12f));
        g.fillRect (0, h - 1, w, 1);
    }
    juce::Font getTextButtonFont (juce::TextButton&, int h) override
    { return juce::Font (juce::FontOptions (juce::jmin (17.0f, (float) h * 0.45f), juce::Font::bold)); }
};
