#include "Look.h"
#include "BinaryData.h"

using namespace juce;

namespace col
{
    static File place()
    {
        auto d = File::getSpecialLocation (File::userApplicationDataDirectory);
       #if JUCE_MAC
        d = d.getChildFile ("Application Support");
       #endif
        return d.getChildFile ("PeppeAntiFeedback").getChildFile ("aspetto.txt");
    }
    void setTheme (bool l)
    {
        light = l;
        auto c = [] (uint32 dark, uint32 bright) { return Colour (light ? bright : dark); };
        bg     = c (0xff15171a, 0xffe3e6e9);
        panel  = c (0xff1d2024, 0xfff8f9fa);
        button = c (0xff282c32, 0xffe3e7ea);
        pane   = c (0xff353b43, 0xffffffff);
        text   = c (0xffe7e9eb, 0xff1d2226);
        dim    = c (0xff959da6, 0xff5b646d);
        accent = c (0xff5fa8dc, 0xff2676b0);
        orange = c (0xffdba14b, 0xffb0660a);
        red    = c (0xffe2574c, 0xffcb3a2f);
        green  = c (0xff5fbf83, 0xff26824f);
        graph  = c (0xff0f1113, 0xfff4f6f8);
    }
    void load() { setTheme (place().loadFileAsString().trim() == "chiaro"); }
    void save() { place().getParentDirectory().createDirectory(); place().replaceWithText (light ? "chiaro" : "scuro"); }
}

static float corner (float h) { return jmin (9.0f, h * 0.25f); }

PafLookAndFeel::PafLookAndFeel() { col::load(); applyColours(); }

void PafLookAndFeel::applyColours()
{
    setColourScheme (col::light ? getLightColourScheme() : getDarkColourScheme());
    setColour (ResizableWindow::backgroundColourId, col::bg);
    setColour (DocumentWindow::textColourId, col::text);
    setColour (TextButton::buttonColourId, col::button);
    setColour (TextButton::buttonOnColourId, col::accent);
    setColour (TextButton::textColourOffId, col::text);
    setColour (TextButton::textColourOnId, col::text);
    setColour (Label::textColourId, col::text);
    setColour (Slider::textBoxTextColourId, col::text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::textBoxHighlightColourId, col::accent.withAlpha (0.4f));
    setColour (ToggleButton::textColourId, col::text);
    setColour (ComboBox::backgroundColourId, col::button);
    setColour (ComboBox::textColourId, col::text);
    setColour (ComboBox::outlineColourId, Colours::transparentBlack);
    setColour (ListBox::backgroundColourId, Colours::transparentBlack);
    setColour (AlertWindow::backgroundColourId, col::panel);
    setColour (AlertWindow::textColourId, col::text);
    setColour (AlertWindow::outlineColourId, col::line (0.2f));
    setColour (PopupMenu::backgroundColourId, col::panel);
    setColour (PopupMenu::textColourId, col::text);
    setColour (PopupMenu::highlightedBackgroundColourId, col::accent.withAlpha (0.28f));
    setColour (PopupMenu::highlightedTextColourId, col::text);
    setColour (TextEditor::backgroundColourId, col::bg);
    setColour (TextEditor::textColourId, col::text);
    setColour (TextEditor::highlightColourId, col::accent.withAlpha (0.4f));
    setColour (TextEditor::highlightedTextColourId, col::text);
    setColour (CaretComponent::caretColourId, col::text);
    setColour (ScrollBar::thumbColourId, col::dim.withAlpha (0.6f));
    setColour (ProgressBar::backgroundColourId, col::line (0.13f));
    setColour (ProgressBar::foregroundColourId, col::accent);
}

Typeface::Ptr PafLookAndFeel::getTypefaceForFont (const Font& f)
{
    const auto n = f.getTypefaceName();
    if (n != Font::getDefaultSansSerifFontName() && n != Font::getSystemUIFontName()) return LookAndFeel_V4::getTypefaceForFont (f);
    if (plain == nullptr)
    {
        plain = Typeface::createSystemTypefaceFor (BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize);
        bold = Typeface::createSystemTypefaceFor (BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
    }
    auto t = f.isBold() ? bold : plain;
    return t != nullptr ? t : LookAndFeel_V4::getTypefaceForFont (f);
}

void PafLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour& back, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float rad = corner (r.getHeight()), a = b.isEnabled() ? 1.0f : 0.45f;
    const bool on = b.getToggleState();
    if (b.getProperties().contains ("segmento"))
    {
        if (on) { g.setColour (col::pane); g.fillRoundedRectangle (r, rad); if (col::light) { g.setColour (col::line (0.12f)); g.drawRoundedRectangle (r, rad, 1.0f); } }
        else if (over) { g.setColour (col::line (0.05f)); g.fillRoundedRectangle (r, rad); }
        return;
    }
    g.setColour ((on && b.getProperties().contains ("velo") ? col::tint (back) : back).withMultipliedAlpha (a));
    g.fillRoundedRectangle (r, rad);
    if (b.isEnabled() && (over || down)) { g.setColour (col::line (down ? 0.14f : 0.06f)); g.fillRoundedRectangle (r, rad); }
}

static Colour inkFor (const Button& b)
{
    const bool on = b.getToggleState();
    if (b.getProperties().contains ("segmento")) return on ? col::text : col::dim;
    const auto back = b.findColour (on ? TextButton::buttonOnColourId : TextButton::buttonColourId);
    if (on && b.getProperties().contains ("velo")) return col::ink (back);
    if (back == col::button) return col::text;
    return back.getPerceivedBrightness() > 0.6f ? Colour (0xff10201a) : Colours::white;
}

void PafLookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (inkFor (b).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 3), Justification::centred, 1, 0.75f);
}

void PafLookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    const bool on = b.getToggleState(), sw = b.getProperties().contains ("interruttore");
    auto r = b.getLocalBounds().toFloat();
    if (sw)
    {
        auto s = r.removeFromLeft (34.0f).withSizeKeepingCentre (34.0f, 20.0f);
        g.setColour (on ? col::accent : col::light ? col::dim.withAlpha (0.45f) : col::line (over ? 0.22f : 0.16f));
        g.fillRoundedRectangle (s, 10.0f);
        g.setColour (Colours::white.withAlpha (on || col::light ? 1.0f : 0.75f));
        g.fillEllipse (on ? s.getRight() - 17.0f : s.getX() + 3.0f, s.getY() + 3.0f, 14.0f, 14.0f);
    }
    else
    {
        auto s = r.removeFromLeft (22.0f).withSizeKeepingCentre (20.0f, 20.0f);
        if (on)
        {
            g.setColour (col::accent);
            g.fillRoundedRectangle (s, 6.0f);
            Path p;
            p.startNewSubPath (s.getX() + 5.0f, s.getY() + 10.5f); p.lineTo (s.getX() + 8.7f, s.getY() + 14.0f); p.lineTo (s.getX() + 15.0f, s.getY() + 6.2f);
            g.setColour (Colours::white);
            g.strokePath (p, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        else
        {
            g.setColour (col::line (0.06f)); g.fillRoundedRectangle (s, 6.0f);
            g.setColour (over ? col::text : col::dim); g.drawRoundedRectangle (s.reduced (0.6f), 6.0f, 1.2f);
        }
    }
    r.removeFromLeft (9.0f);
    g.setColour (col::text);
    g.setFont (FontOptions (14.5f));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), Justification::centredLeft, 1, 0.8f);
}

void PafLookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& b)
{
    const auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (col::button); g.fillRoundedRectangle (r, corner (r.getHeight()));
    if (b.isMouseOver (true)) { g.setColour (col::line (0.05f)); g.fillRoundedRectangle (r, corner (r.getHeight())); }
    Path p;
    const float x = (float) w - 16.0f, y = (float) h * 0.5f;
    p.startNewSubPath (x - 4.0f, y - 2.0f); p.lineTo (x, y + 2.0f); p.lineTo (x + 4.0f, y - 2.0f);
    g.setColour (col::dim);
    g.strokePath (p, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
}

// posto del valore di partenza (doppio clic), da 0 a 1
static double defaultPlace (Slider& s) { return s.isDoubleClickReturnEnabled() ? s.valueToProportionOfLength (jlimit (s.getMinimum(), s.getMaximum(), s.getDoubleClickReturnValue())) : -1.0; }

static String unitOf (Slider& s)
{
    auto* t = dynamic_cast<TickSlider*> (&s);
    if (t == nullptr || t->unit.isEmpty()) return {};
    return s.getTextFromValue (s.getValue()).containsAnyOf ("abcdefghijklmnopqrstuvwxyz") ? String() : t->unit;      // "Mai", "15 s"
}

void PafLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float, float, float, Slider& s)
{
    const auto r = Rectangle<int> (x, y, w, h).toFloat();
    // l'arco e aperto in basso: il centro sta un po' sotto la meta
    const float R = jmin (r.getWidth() * 0.5f, r.getHeight() / 1.78f, 98.0f), k = R / 72.0f;
    const Point<float> c (r.getCentreX(), r.getY() + R);
    constexpr int N = 31;
    constexpr float L = 2.35f;
    const float alpha = s.isEnabled() ? 1.0f : 0.4f;
    const int on = roundToInt (s.valueToProportionOfLength (s.getValue()) * (N - 1));
    const double dp = defaultPlace (s);
    const int def = dp < 0.0 ? -1 : roundToInt (dp * (N - 1));
    for (int i = 0; i < N; ++i)
    {
        const float a = -L + 2.0f * L * (float) i / (float) (N - 1);
        const bool here = i == on;
        g.setColour (here ? (col::light ? col::text : Colours::white).withMultipliedAlpha (alpha)
                     : i < on ? col::accent.withMultipliedAlpha ((0.45f + 0.55f * (float) i / (float) jmax (1, on)) * alpha) : col::line (0.13f));
        const auto p1 = c.getPointOnCircumference ((here ? 48.0f : 52.0f) * k, a), p2 = c.getPointOnCircumference ((here ? 66.0f : 62.0f) * k, a);
        Path t; t.startNewSubPath (p1); t.lineTo (p2);
        g.strokePath (t, PathStrokeType ((here ? 6.0f : 5.0f) * k, PathStrokeType::curved, PathStrokeType::rounded));
        if (i == def && ! here) { g.setColour (col::dim); g.fillEllipse (Rectangle<float> (4.4f * k, 4.4f * k).withCentre (c.getPointOnCircumference (70.0f * k, a))); }
    }
    g.setColour (col::light ? Colours::white : Colour (0xff2b3037));
    const auto disc = Rectangle<float> (82.0f * k, 82.0f * k).withCentre (c);
    g.fillEllipse (disc);
    if (col::light) { g.setColour (col::line (0.18f)); g.drawEllipse (disc.reduced (0.5f), 1.0f); }
    const auto u = unitOf (s);
    if (u.isNotEmpty())
    {
        g.setColour (col::dim.withMultipliedAlpha (alpha));
        g.setFont (FontOptions (12.5f * jmax (0.85f, k)));
        g.drawText (u, disc.withTrimmedTop (disc.getHeight() * 0.62f).withTrimmedBottom (disc.getHeight() * 0.14f), Justification::centred);
    }
}

void PafLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float, float, float, Slider::SliderStyle style, Slider& s)
{
    if (style != Slider::LinearHorizontal) return;
    const int N = jlimit (16, 44, w / 14);
    const float step = (float) w / (float) N, cy = (float) y + (float) h * 0.5f, alpha = s.isEnabled() ? 1.0f : 0.4f;
    const int on = roundToInt (s.valueToProportionOfLength (s.getValue()) * (N - 1));
    const double dp = defaultPlace (s);
    const int def = dp < 0.0 ? -1 : roundToInt (dp * (N - 1));
    for (int i = 0; i < N; ++i)
    {
        const bool here = i == on;
        const float th = jmin ((float) h, here ? 24.0f : 14.0f);
        const Rectangle<float> t ((float) x + (float) i * step + step * 0.17f, cy - th * 0.5f, step * 0.66f, th);
        g.setColour (here ? (col::light ? col::text : Colours::white).withMultipliedAlpha (alpha)
                     : i < on ? col::accent.withMultipliedAlpha ((0.45f + 0.55f * (float) i / (float) jmax (1, on)) * alpha) : col::line (0.10f));
        g.fillRoundedRectangle (t, 3.0f);
        if (i == def && ! here) { g.setColour (col::dim); g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre ({ t.getCentreX(), jmin ((float) (y + h) - 2.0f, cy + 11.0f) })); }
    }
    const auto u = unitOf (s);
    if (u.isNotEmpty())
    {
        g.setColour (col::dim.withMultipliedAlpha (alpha));
        g.setFont (FontOptions (13.0f));
        g.drawText (u, s.getWidth() - 26, 0, 26, s.getHeight(), Justification::centredLeft);
    }
}

Label* PafLookAndFeel::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setBorderSize ({});
    l->setMinimumHorizontalScale (0.7f);
    if (! s.isRotary()) l->setJustificationType (Justification::centredRight);
    return l;
}

Font PafLookAndFeel::getLabelFont (Label& l)
{
    // il numero della manopola cresce con lei, quello delle barre resta fermo
    if (auto* s = dynamic_cast<Slider*> (l.getParentComponent()))
        return Font (FontOptions (s->isRotary() ? jlimit (14.0f, 34.0f, (float) l.getHeight() * 0.86f) : 16.0f, Font::bold));
    return l.getFont();
}

Slider::SliderLayout PafLookAndFeel::getSliderLayout (Slider& s)
{
    Slider::SliderLayout l;
    auto r = s.getLocalBounds();
    if (s.getSliderStyle() == Slider::LinearHorizontal)
    {
        r.removeFromRight (28);
        l.textBoxBounds = r.removeFromRight (56);
        r.removeFromRight (8);
        l.sliderBounds = r;
        return l;
    }
    const float R = jmin ((float) r.getWidth() * 0.5f, (float) r.getHeight() / 1.78f, 98.0f), k = R / 72.0f;
    l.sliderBounds = r;
    const int bw = roundToInt (66.0f * k), bh = roundToInt (30.0f * k);
    // il numero cresce con la manopola
    l.textBoxBounds = { r.getCentreX() - bw / 2, roundToInt ((float) r.getY() + R - (unitOf (s).isNotEmpty() ? 21.0f : 15.0f) * k), bw, bh };
    return l;
}

void PafLookAndFeel::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& t)
{
    g.setColour (t.findColour (TextEditor::backgroundColourId));
    g.fillRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), corner ((float) h));
}

void PafLookAndFeel::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& t)
{
    g.setColour (t.hasKeyboardFocus (true) && ! t.isReadOnly() ? col::accent : col::line (0.12f));
    g.drawRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.75f), corner ((float) h), 1.2f);
}

void PafLookAndFeel::drawMenuBarBackground (Graphics& g, int w, int h, bool, MenuBarComponent&)
{
    g.fillAll (col::panel);
    g.setColour (col::line (0.10f));
    g.fillRect (0, h - 1, w, 1);
}

//==============================================================================
TickSlider::TickSlider (bool round) : Slider (round ? RotaryHorizontalVerticalDrag : LinearHorizontal, round ? TextBoxBelow : TextBoxRight)
{
    setSliderSnapsToMousePosition (false);
    setVelocityBasedMode (false);
    setScrollWheelEnabled (false);             // scorrendo con due dita non si cambia niente per sbaglio
}

void TickSlider::setFine (const MouseEvent& e)
{
    const bool fine = e.mods.isShiftDown() || Desktop::getInstance().getNumDraggingMouseSources() > 1;
    if (isRotary()) setMouseDragSensitivity (fine ? 2400 : 260);
    else setVelocityBasedMode (fine), setVelocityModeParameters (0.25, 1, 0.0, false);
}

void IconTextButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
    const auto c = inkFor (*this).withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f);
    g.setColour (c);
    auto r = getLocalBounds().toFloat().reduced (12.0f, 4.0f);
    const Font big (FontOptions (second.isEmpty() ? 15.0f : 18.0f, Font::bold));
    if (svg != nullptr)
    {
        const float tw = GlyphArrangement::getStringWidth (big, getButtonText());
        const float all = 20.0f + 8.0f + tw;
        if (all < r.getWidth()) r = r.withSizeKeepingCentre (all, r.getHeight());
        Path p = Drawable::parseSVGPath (svg), o;
        PathStrokeType (2.1f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (o, p, {}, 3.0f);
        auto i = r.removeFromLeft (20.0f).withSizeKeepingCentre (20.0f, 20.0f);
        g.fillPath (o, AffineTransform::scale (20.0f / 24.0f).translated (i.getX(), i.getY()));
        r.removeFromLeft (8.0f);
    }
    else
    {
        auto d = r.removeFromLeft (13.0f).withSizeKeepingCentre (12.0f, 12.0f);
        g.setColour (on ? findColour (buttonOnColourId) : col::dim);
        g.fillEllipse (d);
        r.removeFromLeft (11.0f);
        g.setColour (c);
    }
    g.setFont (big);
    if (second.isEmpty()) { g.drawFittedText (getButtonText(), r.toNearestInt(), Justification::centredLeft, 1, 0.8f); return; }
    r = r.withSizeKeepingCentre (r.getWidth(), 40.0f);
    g.drawFittedText (getButtonText(), r.removeFromTop (22.0f).toNearestInt(), Justification::centredLeft, 1, 0.8f);
    g.setFont (FontOptions (12.5f));
    g.setColour (c.withMultipliedAlpha (0.85f));
    g.drawFittedText (second, r.toNearestInt(), Justification::centredLeft, 1, 0.75f);
}

void NumberCard::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (col::panel);
    g.fillRoundedRectangle (r, 11.0f);
    r.reduce (14.0f, 6.0f);
    const Font f (FontOptions (31.0f, Font::bold));
    const String t (jmax (0, value));
    g.setColour (ink);
    g.setFont (f);
    g.drawText (t, r.removeFromLeft (GlyphArrangement::getStringWidth (f, t) + 3.0f), Justification::centredLeft, false);
    r.removeFromLeft (9.0f);
    g.setColour (col::dim);
    g.setFont (FontOptions (13.0f));
    r = r.withSizeKeepingCentre (r.getWidth(), 34.0f);
    g.drawFittedText (line1, r.removeFromTop (17.0f).toNearestInt(), Justification::centredLeft, 1, 0.8f);
    g.drawFittedText (line2, r.toNearestInt(), Justification::centredLeft, 1, 0.8f);
}

void CardPage::paint (Graphics& g)
{
    g.setColour (col::panel);
    for (auto& c : cards) g.fillRoundedRectangle (c.toFloat(), 11.0f);
    if (progress >= 0.0f && ! bar.isEmpty())
    {
        const auto b = bar.toFloat();
        g.setColour (col::line (0.13f));
        g.fillRoundedRectangle (b, b.getHeight() * 0.5f);
        g.setColour (col::accent);
        g.fillRoundedRectangle (b.withWidth (jmax (b.getHeight(), b.getWidth() * jmin (1.0f, progress))), b.getHeight() * 0.5f);
    }
}
