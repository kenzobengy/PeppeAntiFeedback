#include "Style.h"
#include "BinaryData.h"
#include <map>

using namespace juce;

// proprieta dei pulsanti: "piatto" = senza fondo, "pieno" = da acceso il colore resta pieno, "segmento" = scelta Timeline / Mixer

//==============================================================================
Path ui::icon (const char* svg, bool stroke, float weight)
{
    Path p = Drawable::parseSVGPath (svg);
    if (! stroke) return p;
    Path o;
    PathStrokeType (weight, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (o, p, {}, 4.0f);
    return o;
}

void ui::drawIcon (Graphics& g, const char* svg, bool stroke, Rectangle<float> area, float size, Colour c)
{
    // i disegni si preparano una volta sola
    static std::map<const char*, Path> cache;
    auto it = cache.find (svg);
    if (it == cache.end()) it = cache.emplace (svg, icon (svg, stroke)).first;
    const float k = size / 24.0f;
    g.setColour (c);
    g.fillPath (it->second, AffineTransform::scale (k).translated (area.getCentreX() - 12.0f * k, area.getCentreY() - 12.0f * k));
}

Typeface::Ptr DawLookAndFeel::getTypefaceForFont (const Font& f)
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

//==============================================================================
static bool isOn (const Button& b) { return b.getToggleState(); }

void DawLookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour& back, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float rad = ui::radius (r.getHeight());
    const bool l = b.isConnectedOnLeft(), rr = b.isConnectedOnRight(), t = b.isConnectedOnTop(), bt = b.isConnectedOnBottom();
    Path p;
    p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), rad, rad, ! (l || t), ! (rr || t), ! (l || bt), ! (rr || bt));
    const auto& pr = b.getProperties();
    const float dimmed = b.isEnabled() ? 1.0f : 0.45f;
    if (pr.contains ("segmento"))
    {
        if (isOn (b)) { g.setColour (col::theme == 2 ? col::accent : col::isLight() ? Colours::white : Colour (0xff353b43)); g.fillPath (p); }
        else if (over) { g.setColour (col::line (0.05f)); g.fillPath (p); }
        return;
    }
    if (isOn (b)) { g.setColour ((pr.contains ("pieno") ? back : ui::tint (back)).withMultipliedAlpha (dimmed)); g.fillPath (p); }
    else if (! pr.contains ("piatto")) { g.setColour (back.withMultipliedAlpha (dimmed)); g.fillPath (p); }
    if (b.isEnabled() && (over || down)) { g.setColour (col::line (down ? 0.14f : 0.06f)); g.fillPath (p); }
    if (col::theme == 2 && ! pr.contains ("piatto")) { g.setColour (col::line (0.25f)); g.strokePath (p, PathStrokeType (1.0f)); }
}

static Colour inkFor (const Button& b, Colour off)
{
    const auto& pr = b.getProperties();
    const auto on = b.findColour (TextButton::buttonOnColourId);
    if (! isOn (b))
    {
        if (pr.contains ("segmento")) return col::dim;
        if (pr.contains ("piatto")) return off;
        const auto back = col::panel.overlaidWith (b.findColour (TextButton::buttonColourId));
        return std::abs (back.getPerceivedBrightness() - off.getPerceivedBrightness()) < 0.35f ? back.contrasting (0.9f) : off;
    }
    if (pr.contains ("segmento")) return col::theme == 2 ? Colours::white : col::text;
    return pr.contains ("pieno") ? (on.getPerceivedBrightness() > 0.62f ? Colour (0xff12181a) : Colours::white) : ui::tintInk (on);
}

void DawLookAndFeel::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (inkFor (b, b.findColour (TextButton::textColourOffId)).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    const int y = jmin (4, b.proportionOfHeight (0.3f)), h = b.getHeight() - y * 2, w = b.getWidth() - 8;
    if (w > 0) g.drawFittedText (b.getButtonText(), 4, y, w, h, Justification::centred, 2);
}

void SymbolButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
    const auto c = inkFor (*this, ink.isTransparent() ? col::text : ink).withMultipliedAlpha (isEnabled() ? 1.0f : 0.4f);
    ui::drawIcon (g, svg, stroke, getLocalBounds().toFloat(), jmin (24.0f, (float) jmin (getWidth(), getHeight()) * 0.52f), c);
}

void ArmButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
    const float d = jmin (12.0f, (float) jmin (getWidth(), getHeight()) * 0.42f);
    g.setColour ((on ? (col::theme == 2 ? Colours::white : col::isLight() ? col::red : col::red.brighter (0.35f)) : col::dim).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
    g.fillEllipse (getLocalBounds().toFloat().withSizeKeepingCentre (d, d));
}

void FoldButton::paintButton (Graphics& g, bool over, bool)
{
    ui::drawIcon (g, open ? "M6 9L12 15L18 9" : "M9 6L15 12L9 18", true, getLocalBounds().toFloat(), jmin (18.0f, (float) jmin (getWidth(), getHeight())), over ? col::text : col::dim);
}

void CleanButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
    const auto c = (on ? ui::tintInk (col::accent) : col::dim).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f);
    // spazzola, corpo inclinato e manico
    ui::drawIcon (g, "M2.5 20.5H14.5V18.8A2.8 2.8 0 0 0 11.7 16H5.3A2.8 2.8 0 0 0 2.500 18.8Z M9 16L11 12.2 M14.4 5.700L16 2.800H20.5 M10.2 10.8L13 5.600A2.300 2.300 0 0 1 17 7.800L14.2 13A2.300 2.300 0 0 1 10.2 10.8Z", true, getLocalBounds().toFloat(),
                  jmin (22.0f, (float) jmin (getWidth(), getHeight()) * 0.7f), c);
}

void SwitchButton::paintButton (Graphics& g, bool over, bool)
{
    auto r = getLocalBounds().toFloat().withSizeKeepingCentre (jmin (26.0f, (float) getWidth()), jmin (15.0f, (float) getHeight()));
    const bool on = getToggleState();
    g.setColour (on ? findColour (buttonOnColourId) : col::isLight() ? col::dim.withAlpha (0.45f) : col::line (over ? 0.22f : 0.16f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    const float d = r.getHeight() - 4.0f;
    g.setColour (Colours::white.withAlpha (on || col::isLight() ? 1.0f : 0.75f));
    g.fillEllipse (on ? r.getRight() - d - 2.0f : r.getX() + 2.0f, r.getY() + 2.0f, d, d);
}

void TwoPartLabel::paint (Graphics& g)
{
    const auto t = getText();
    const auto a = t.upToFirstOccurrenceOf ("   ", false, false), b = t.fromFirstOccurrenceOf ("   ", false, false).replace ("   (", ", ").trimCharactersAtEnd (")");
    auto r = getLocalBounds().toFloat();
    const auto c = findColour (textColourId);
    const float alpha = isEnabled() ? 1.0f : 0.5f;
    if (stacked && r.getHeight() >= 34.0f)
    {
        r = r.withSizeKeepingCentre (r.getWidth(), 38.0f);
        g.setColour (c.withMultipliedAlpha (alpha));
        g.setFont (FontOptions (big, Font::bold));
        g.drawText (a, r.removeFromTop (21.0f), Justification::centredLeft, true);
        g.setColour (col::dim);
        g.setFont (FontOptions (12.5f));
        g.drawText (b, r, Justification::centredLeft, true);
        return;
    }
    const float size = stacked ? 14.0f : big;
    const Font f (FontOptions (size, Font::bold));
    const float wa = GlyphArrangement::getStringWidth (f, a), gap = size * 0.7f, wb = b.isEmpty() ? 0.0f : GlyphArrangement::getStringWidth (Font (FontOptions (size)), b) + gap;
    const float k = jmin (1.0f, r.getWidth() / jmax (1.0f, wa + wb));
    if (! stacked) r.removeFromLeft (jmax (0.0f, (r.getWidth() - (wa + wb) * k) * 0.5f));
    g.setColour (c.withMultipliedAlpha (alpha));
    g.setFont (f.withHorizontalScale (k));
    g.drawText (a, r.removeFromLeft (wa * k + 1.0f), Justification::centredLeft, false);
    r.removeFromLeft (gap * k);
    g.setColour (col::dim);
    g.setFont (Font (FontOptions (size)).withHorizontalScale (k));
    g.drawText (b, r, Justification::centredLeft, false);
}

void CpuButton::paintButton (Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, Colours::transparentBlack, over, down);
    auto r = getLocalBounds().toFloat().reduced (6.0f, 0.0f).withSizeKeepingCentre ((float) getWidth() - 12.0f, jmin (28.0f, (float) getHeight()));
    const auto bar = r.removeFromBottom (5.0f).reduced (0.0f, 0.5f);
    g.setColour (col::text);
    g.setFont (FontOptions (13.0f, Font::bold));
    g.drawFittedText (getButtonText(), r.toNearestInt(), Justification::centred, 1, 0.7f);
    g.setColour (col::line (0.13f));
    g.fillRoundedRectangle (bar, 2.0f);
    g.setColour (load > 0.8f ? col::red : load > 0.6f ? col::orange : col::green);
    if (load > 0.005f) g.fillRoundedRectangle (bar.withWidth (jmax (4.0f, bar.getWidth() * jmin (1.0f, load))), 2.0f);
}

//==============================================================================
void DawLookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& b)
{
    const auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    const bool flat = b.getProperties().contains ("piatto");
    const bool over = b.isEnabled() && b.isMouseOver (true);
    if (! flat || over) { g.setColour (flat ? col::line (0.07f) : b.findColour (ComboBox::backgroundColourId)); g.fillRoundedRectangle (r, ui::radius (r.getHeight())); }
    if (! flat && over) { g.setColour (col::line (0.05f)); g.fillRoundedRectangle (r, ui::radius (r.getHeight())); }
    if (col::theme == 2) { g.setColour (col::line (0.25f)); g.drawRoundedRectangle (r, ui::radius (r.getHeight()), 1.0f); }
    Path p;
    const float x = (float) w - 13.0f, y = (float) h * 0.5f;
    p.startNewSubPath (x - 4.0f, y - 2.0f); p.lineTo (x, y + 2.0f); p.lineTo (x + 4.0f, y - 2.0f);
    g.setColour (col::dim.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (p, PathStrokeType (1.5f, PathStrokeType::curved, PathStrokeType::rounded));
}

int DawLookAndFeel::getSliderThumbRadius (Slider& s)
{
    if (s.isVertical()) return jlimit (10, 20, s.getHeight() / 9);
    return s.isHorizontal() ? 6 : 8;
}

void DawLookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos, Slider::SliderStyle style, Slider& s)
{
    if (style != Slider::LinearHorizontal && style != Slider::LinearVertical) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s); return; }
    const auto groove = col::theme == 0 ? Colour (0xff0f1113) : col::line (0.14f);
    if (style == Slider::LinearHorizontal)
    {
        const float cy = (float) y + (float) h * 0.5f, left = (float) x, right = (float) (x + w);
        g.setColour (col::line (0.14f));
        g.fillRoundedRectangle (left, cy - 2.0f, right - left, 4.0f, 2.0f);
        g.setColour (s.findColour (Slider::trackColourId));
        g.fillRoundedRectangle (left, cy - 2.0f, jmax (0.0f, pos - left), 4.0f, 2.0f);
        const Rectangle<float> t (pos - 5.0f, cy - 8.0f, 10.0f, 16.0f);
        g.setColour (col::isLight() ? Colours::white : Colour (0xffdfe3e6));
        g.fillRoundedRectangle (t, 4.0f);
        if (col::isLight()) { g.setColour (col::dim); g.drawRoundedRectangle (t.reduced (0.5f), 4.0f, 1.0f); }
        return;
    }
    const float cx = (float) x + (float) w * 0.5f;
    if (w >= 62 && h >= 90)
    {
        // tacche: solo quelle che servono per orientarsi
        g.setFont (FontOptions (10.0f));
        float lastY = -100.0f;
        for (double db : { 12.0, 6.0, 0.0, -6.0, -12.0, -20.0, -30.0, -45.0 })
        {
            if (db < s.getMinimum() || db > s.getMaximum()) continue;
            const float ty = s.getPositionOfValue (db);
            if (db != 0.0 && std::abs (ty - s.getPositionOfValue (0.0)) < 24.0f) continue;
            if (std::abs (ty - lastY) < 24.0f) continue;
            lastY = ty;
            g.setColour (col::dim.withAlpha (db == 0.0 ? 1.0f : 0.7f));
            g.drawText (String ((int) db), Rectangle<float> (cx - 42.0f, ty - 7.0f, 22.0f, 14.0f), Justification::centredRight);
        }
    }
    g.setColour (groove);
    g.fillRoundedRectangle (cx - 2.0f, (float) y - 4.0f, 4.0f, (float) h + 8.0f, 2.0f);
    const float ch = (float) getSliderThumbRadius (s) * 2.0f, cw = jmin (28.0f, (float) w - 2.0f);
    const auto cap = Rectangle<float> (cw, ch).withCentre ({ cx, pos });
    g.setColour (col::theme == 0 ? Colour (0xff444b53) : col::theme == 1 ? Colours::white : Colour (0xffd0d4d8));
    g.fillRoundedRectangle (cap, 6.0f);
    g.setColour (col::theme == 0 ? Colour (0xff646d77) : col::dim.withAlpha (0.8f));
    g.drawRoundedRectangle (cap.reduced (0.5f), 6.0f, 1.0f);
    g.setColour (col::isLight() ? col::text : Colours::white);
    g.fillRoundedRectangle (cap.withSizeKeepingCentre (cw - 10.0f, 2.0f), 1.0f);
}

void DawLookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float, float, float, Slider& s)
{
    const auto r = Rectangle<int> (x, y, w, h).toFloat().reduced (2.0f);
    const auto c = r.getCentre();
    const float radius = jmin (jmin (r.getWidth(), r.getHeight()) * 0.5f, 70.0f), lw = jlimit (3.0f, 8.0f, radius * 0.16f), arc = radius - lw * 0.5f;
    const float lim = MathConstants<float>::pi * 0.8f;
    const float prop = (float) s.valueToProportionOfLength (s.getValue());
    const bool centred = std::abs (s.getMinimum() + s.getMaximum()) < 1.0e-6;               // pan ed EQ: l'arco parte dal centro
    const float a = -lim + 2.0f * lim * prop, from = centred ? 0.0f : -lim;
    const float alpha = s.isEnabled() ? 1.0f : 0.4f;
    const PathStrokeType pen (lw, PathStrokeType::curved, PathStrokeType::rounded);
    Path track;
    track.addCentredArc (c.x, c.y, arc, arc, 0.0f, -lim, lim, true);
    g.setColour (col::line (col::isLight() ? 0.13f : 0.12f));
    g.strokePath (track, pen);
    if (std::abs (a - from) > 0.02f)
    {
        Path val;
        val.addCentredArc (c.x, c.y, arc, arc, 0.0f, jmin (from, a), jmax (from, a), true);
        g.setColour (s.findColour (Slider::rotarySliderFillColourId).withMultipliedAlpha (alpha));
        g.strokePath (val, pen);
    }
    const float k = radius - lw - 2.5f;
    g.setColour (col::theme == 0 ? Colour (0xff383e45) : Colours::white);
    g.fillEllipse (Rectangle<float> (k * 2.0f, k * 2.0f).withCentre (c));
    if (col::isLight()) { g.setColour (col::dim.withAlpha (0.6f)); g.drawEllipse (Rectangle<float> (k * 2.0f - 1.0f, k * 2.0f - 1.0f).withCentre (c), 1.0f); }
    g.setColour ((col::isLight() ? col::text : Colours::white).withMultipliedAlpha (alpha));
    g.drawLine (Line<float> (c.getPointOnCircumference (k * 0.35f, a), c.getPointOnCircumference (k * 0.9f, a)), jlimit (2.0f, 4.0f, radius * 0.1f));
}

void DawLookAndFeel::drawTickBox (Graphics& g, Component& c, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool)
{
    const float d = jmin (18.0f, w, h) ;
    const auto r = Rectangle<float> (d, d).withCentre ({ x + w * 0.5f, y + h * 0.5f }).reduced (0.5f);
    const float alpha = enabled ? 1.0f : 0.4f;
    ignoreUnused (c);
    if (ticked)
    {
        g.setColour (col::accent.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, 5.0f);
        Path p;
        p.startNewSubPath (r.getX() + d * 0.24f, r.getY() + d * 0.5f); p.lineTo (r.getX() + d * 0.42f, r.getY() + d * 0.68f); p.lineTo (r.getX() + d * 0.74f, r.getY() + d * 0.3f);
        g.setColour (Colours::white);
        g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        return;
    }
    g.setColour (col::isLight() ? Colours::white : col::line (0.06f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour ((over ? col::text : col::dim).withMultipliedAlpha (alpha * 0.8f));
    g.drawRoundedRectangle (r, 5.0f, 1.2f);
}

void DawLookAndFeel::fillTextEditorBackground (Graphics& g, int w, int h, TextEditor& t)
{
    if (t.isOpaque()) g.fillAll (col::panel);
    g.setColour (t.findColour (TextEditor::backgroundColourId));
    g.fillRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), ui::radius ((float) h));
}

void DawLookAndFeel::drawTextEditorOutline (Graphics& g, int w, int h, TextEditor& t)
{
    const bool focus = t.hasKeyboardFocus (true) && ! t.isReadOnly();
    g.setColour (focus ? col::accent : col::line (col::isLight() ? 0.2f : 0.1f));
    g.drawRoundedRectangle (Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.75f), ui::radius ((float) h), focus ? 1.5f : 1.0f);
}
