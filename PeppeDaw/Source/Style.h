#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Colori del programma: cambiano col tema scelto
namespace col
{
    inline juce::Colour bg, panel, lane, text, dim, accent, orange, red, violet, green, raised;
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
            { { 0xff15171a, 0xff1d2024, 0xff17191c, 0xffe7e9eb, 0xff959da6, 0xff5fa8dc, 0xffdba14b, 0xffe2574c, 0xffa08be0, 0xff5fbf83 } },
            { { 0xffb0b6bc, 0xffc9cdd1, 0xffbbc0c5, 0xff1d2226, 0xff3e464d, 0xff144f7c, 0xff7a4300, 0xff9c241b, 0xff5637a0, 0xff155835 } },
            { { 0xffffffff, 0xffe9ecef, 0xffffffff, 0xff000000, 0xff2f363d, 0xff00568a, 0xff9c4a00, 0xffb80000, 0xff5a1fb0, 0xff005f24 } }
        };
        const auto& s = sets[theme].v;
        raised = juce::Colours::white;
        bg = C (s[0]); panel = C (s[1]); lane = C (s[2]); text = C (s[3]); dim = C (s[4]);
        accent = C (s[5]); orange = C (s[6]); red = C (s[7]); violet = C (s[8]); green = C (s[9]);
        if (theme == 1) raised = C (0xffe2e5e7);         // chiaro: grigio medio, riposa anche dopo ore
    }
    // pannello che risalta un po' (pulsanti, riga scelta): piu chiaro sullo scuro, piu scuro sul chiaro
    inline juce::Colour lift (float amount)
    {
        return theme == 0 ? panel.brighter (amount) : panel.darker (amount * (theme == 2 ? 1.6f : 1.1f));
    }
    inline juce::Colour button() { return theme == 0 ? juce::Colour (0xff282c32) : theme == 1 ? panel.darker (0.075f) : lift (0.08f); }
    // linee e segni: bianchi sullo scuro, neri sul chiaro
    inline juce::Colour line (float alpha) { return isLight() ? juce::Colours::black.withAlpha (juce::jmin (1.0f, alpha * (theme == 2 ? 1.7f : 1.25f))) : juce::Colours::white.withAlpha (alpha); }
}

// disegni comuni della grafica
namespace ui
{
    inline float radius (float h) { return juce::jmin (8.0f, h * 0.25f); }
    // pulsante acceso: velo del suo colore (nel tema da sole il colore resta pieno, si legge meglio)
    inline juce::Colour tint (juce::Colour c) { return col::theme == 2 ? c : col::panel.overlaidWith (c.withAlpha (col::isLight() ? 0.20f : 0.24f)); }
    inline juce::Colour tintInk (juce::Colour c) { return col::theme == 2 ? juce::Colours::white : col::isLight() ? c.darker (0.45f) : c.interpolatedWith (juce::Colours::white, 0.35f); }
    juce::Path icon (const char* svg, bool stroke, float weight = 1.9f);            // su una griglia 24 x 24
    void drawIcon (juce::Graphics&, const char* svg, bool stroke, juce::Rectangle<float> area, float size, juce::Colour);
}

// pulsante con un disegno al posto della scritta (play, stop, rec...)
class SymbolButton : public juce::TextButton
{
public:
    SymbolButton (const char* path, bool strokePath) : svg (path), stroke (strokePath) {}
    juce::Colour ink { 0 };                     // colore del disegno da spento (trasparente = quello del testo)
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    const char* svg;
    bool stroke;
};

// R della traccia: pallino
class ArmButton : public juce::TextButton
{
public:
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// freccina: riduce o riapre una traccia
class FoldButton : public juce::TextButton
{
public:
    bool open = true;
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// Pulisci: aspirapolvere. Acceso = si sente la traccia pulita
class CleanButton : public juce::TextButton
{
public:
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// interruttore piccolo
class SwitchButton : public juce::TextButton
{
public:
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// "scritta forte   scritta leggera" sulla stessa riga, oppure su due righe se c'e spazio
class TwoPartLabel : public juce::Label
{
public:
    explicit TwoPartLabel (float bigFont, bool twoRows) : big (bigFont), stacked (twoRows) {}
    void paint (juce::Graphics&) override;
private:
    float big;
    bool stacked;
};

// CPU: testo e barretta
class CpuButton : public juce::TextButton
{
public:
    float load = 0.0f;
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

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
        setColour (TextButton::buttonColourId, col::button());
        setColour (TextButton::buttonOnColourId, col::accent);
        setColour (TextButton::textColourOffId, col::text);
        setColour (TextButton::textColourOnId, Colours::white);
        setColour (Label::textColourId, col::text);
        setColour (Slider::thumbColourId, col::accent);
        setColour (Slider::trackColourId, col::dim.withAlpha (0.85f));
        setColour (Slider::rotarySliderFillColourId, col::accent);
        setColour (Slider::rotarySliderOutlineColourId, col::line (0.13f));
        setColour (Slider::backgroundColourId, col::lift (0.15f));
        setColour (Slider::textBoxTextColourId, col::text);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (ToggleButton::textColourId, col::text);
        setColour (ListBox::backgroundColourId, col::panel);
        setColour (ComboBox::backgroundColourId, col::button());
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
        setColour (AlertWindow::outlineColourId, col::line (0.25f));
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
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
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
    { return juce::Font (juce::FontOptions (juce::jlimit (9.5f, 15.5f, (float) h * 0.45f), juce::Font::bold)); }

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox& b) override { return juce::Font (juce::FontOptions (juce::jmin (15.0f, (float) b.getHeight() * 0.56f))); }
    void positionComboBoxText (juce::ComboBox& b, juce::Label& l) override { l.setBounds (4, 1, b.getWidth() - 22, b.getHeight() - 2); l.setFont (getComboBoxFont (b)); }
    int getSliderThumbRadius (juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool down) override;
    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;
private:
    juce::Typeface::Ptr plain, bold;
};
