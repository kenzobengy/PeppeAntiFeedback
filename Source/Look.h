#pragma once
#include <juce_gui_extra/juce_gui_extra.h>

// Colori: scuro (di partenza) e chiaro. La scelta vale per tutte le finestre del plugin e si ricorda.
namespace col
{
    inline juce::Colour bg, panel, button, pane, text, dim, accent, orange, red, green, graph;
    inline bool light = false;
    void setTheme (bool lightTheme);
    void load();                    // legge la scelta salvata
    void save();
    inline juce::Colour line (float a) { return light ? juce::Colours::black.withAlpha (juce::jmin (1.0f, a * 1.25f)) : juce::Colours::white.withAlpha (a); }
    inline juce::Colour tint (juce::Colour c) { return panel.overlaidWith (c.withAlpha (light ? 0.20f : 0.24f)); }
    inline juce::Colour ink (juce::Colour c) { return light ? c.darker (0.45f) : c.interpolatedWith (juce::Colours::white, 0.38f); }
}

// proprieta dei pulsanti: "segmento" = scelta tra piu voci, "velo" = da acceso il colore resta leggero
class PafLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PafLookAndFeel();
    void applyColours();
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::Font (juce::FontOptions (juce::jlimit (12.0f, 15.5f, h * 0.42f), juce::Font::bold)); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (15.0f)); }
    juce::Font getPopupMenuFont() override { return juce::Font (juce::FontOptions (15.5f)); }
    juce::Font getAlertWindowTitleFont() override { return juce::Font (juce::FontOptions (17.0f, juce::Font::bold)); }
    juce::Font getAlertWindowMessageFont() override { return juce::Font (juce::FontOptions (15.0f)); }
    juce::Font getAlertWindowFont() override { return juce::Font (juce::FontOptions (14.0f)); }
    juce::Font getLabelFont (juce::Label&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 7; }
    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;

    // barra dei menu (solo programma aperto da solo)
    bool touch = false;
    juce::Font getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) override { return juce::Font (juce::FontOptions (touch ? 18.0f : 15.5f)); }
    int getMenuBarItemWidth (juce::MenuBarComponent& b, int i, const juce::String& t) override
    { return juce::GlyphArrangement::getStringWidthInt (getMenuBarFont (b, i, t), t) + (touch ? 36 : 24); }
    void drawMenuBarBackground (juce::Graphics& g, int w, int h, bool, juce::MenuBarComponent&) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight, int& idealWidth, int& idealHeight) override
    {
        LookAndFeel_V4::getIdealPopupMenuItemSize (text, isSeparator, standardMenuItemHeight, idealWidth, idealHeight);
        if (touch && ! isSeparator) idealHeight = juce::jmax (idealHeight, 38);
    }
private:
    juce::Typeface::Ptr plain, bold;
};

// uno solo per tutte le finestre del plugin aperte: cosi anche avvisi e menu hanno la stessa grafica
struct SharedLook
{
    SharedLook()  { juce::LookAndFeel::setDefaultLookAndFeel (&lnf); }
    ~SharedLook() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }
    PafLookAndFeel lnf;
};

// manopola a tacche accese (tonda) o barra a tacche (orizzontale): il valore non salta mai dove tocchi,
// Shift o due dita = regolazione fine, doppio clic = valore di partenza, clic sul numero = si scrive
class TickSlider : public juce::Slider
{
public:
    explicit TickSlider (bool round);
    void mouseDown (const juce::MouseEvent& e) override { setFine (e); Slider::mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { setFine (e); Slider::mouseDrag (e); }
    juce::String unit;
private:
    void setFine (const juce::MouseEvent& e);
};

// pulsante con icona a sinistra (acceso, microfono) e, se c'e, una seconda riga
class IconTextButton : public juce::TextButton
{
public:
    const char* svg = nullptr;
    juce::String second;
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

// numero grande con la sua spiegazione
class NumberCard : public juce::Component
{
public:
    void set (int v, juce::Colour c) { if (v != value || c != ink) { value = v; ink = c; repaint(); } }
    juce::String line1, line2;
    void paint (juce::Graphics&) override;
private:
    int value = -1;
    juce::Colour ink;
};

// pagina: disegna i riquadri sotto ai comandi
class CardPage : public juce::Component
{
public:
    std::vector<juce::Rectangle<int>> cards;
    juce::Rectangle<int> bar;             // avanzamento della calibrazione
    float progress = -1.0f;               // meno di zero = niente barra
    void setProgress (float p) { if (std::abs (p - progress) > 0.002f) { progress = p; repaint (bar); } }
    void paint (juce::Graphics&) override;
};
