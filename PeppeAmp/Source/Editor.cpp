#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include "Editor.h"
#include "Lang.h"
#include "Logo.h"

using namespace juce;

namespace pal
{
    static const Colour cream (0xfff0e4c8), gold (0xffc9a35c), hide (0xff1d2b3a), panel (0xffd9c7a0), ink (0xff2a2018), amber (0xffffa030);
}

PampLook::PampLook()
{
    setColour (PopupMenu::backgroundColourId, Colour (0xff20242c));
    setColour (PopupMenu::textColourId, pal::cream);
    setColour (PopupMenu::highlightedBackgroundColourId, pal::gold.darker (0.35f));
    setColour (TooltipWindow::backgroundColourId, Colour (0xff20242c));
    setColour (TooltipWindow::textColourId, pal::cream);
}

void PampLook::drawMenuBarBackground (Graphics& g, int w, int h, bool, MenuBarComponent&)
{
    g.fillAll (Colour (0xff20242c));
    g.setColour (Colours::white.withAlpha (0.12f));
    g.fillRect (0, h - 1, w, 1);
}

void PampLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto c = Rectangle<int> (x, y, w, h).toFloat().getCentre();
    const float R = (float) jmin (w, h) * 0.5f, r = R * 0.58f;
    const float a = a0 + pos * (a1 - a0);
    // scala 0-10
    for (int i = 0; i <= 10; ++i)
    {
        const float t = a0 + (float) i / 10.0f * (a1 - a0);
        const auto p1 = c.getPointOnCircumference (r + 5.0f, t), p2 = c.getPointOnCircumference (r + (i % 5 == 0 ? 11.0f : 8.0f), t);
        g.setColour (pal::ink.withAlpha (0.75f));
        g.drawLine ({ p1, p2 }, i % 5 == 0 ? 1.8f : 1.1f);
        if (i % 5 == 0)
        {
            const auto t2 = c.getPointOnCircumference (i == 5 ? R - 7.0f : R - 1.0f, t);
            g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (String (i), Rectangle<float> (20, 14).withCentre (t2), Justification::centred);
        }
    }
    g.setColour (Colours::black.withAlpha (0.35f));
    g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c.translated (0, 3.0f)));
    // gonna zigrinata
    Path skirt;
    const int teeth = 28;
    for (int i = 0; i < teeth * 2; ++i)
    {
        const auto p = c.getPointOnCircumference (r * (i % 2 ? 0.95f : 1.0f), a + MathConstants<float>::twoPi * (float) i / (float) (teeth * 2));
        if (i == 0) skirt.startNewSubPath (p); else skirt.lineTo (p);
    }
    skirt.closeSubPath();
    g.setGradientFill (ColourGradient (Colour (0xff3a3c42), c.x, c.y - r, Colour (0xff0d0e10), c.x, c.y + r, false));
    g.fillPath (skirt);
    // tappo di ottone
    const float q = r * 0.62f;
    g.setGradientFill (ColourGradient (Colour (0xfff1dca4), c.x - q, c.y - q, Colour (0xff8d6a2c), c.x + q, c.y + q, false));
    g.fillEllipse (Rectangle<float> (2 * q, 2 * q).withCentre (c));
    g.setColour (Colours::black.withAlpha (0.35f));
    g.drawEllipse (Rectangle<float> (2 * q, 2 * q).withCentre (c), 1.0f);
    // indice
    Path p;
    p.addRoundedRectangle (-1.7f, -r * 0.98f, 3.4f, r * 0.5f, 1.5f);
    g.setColour (pal::cream);
    g.fillPath (p, AffineTransform::rotation (a).translated (c));
    if (s.isMouseOverOrDragging()) { g.setColour (Colours::white.withAlpha (0.08f)); g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (c)); }
}

//==============================================================================
void AmpFace::Plate::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.5f);
    g.setColour (Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (r.translated (0, 1.5f), 6.0f);
    g.setGradientFill (ColourGradient (Colour (0xff23262d), 0, r.getY(), Colour (0xff14161a), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (pal::gold.withAlpha (isMouseOver() ? 1.0f : 0.75f));
    g.drawRoundedRectangle (r, 6.0f, 1.4f);
    auto in = getLocalBounds().reduced (12, 5);
    g.setColour (pal::gold);
    g.setFont (FontOptions (11.5f, Font::bold));
    g.drawText (title, in.removeFromTop (15), Justification::centredLeft);
    Path tri;
    const auto t = in.removeFromRight (18).toFloat().withSizeKeepingCentre (11.0f, 7.0f);
    tri.addTriangle (t.getTopLeft(), t.getTopRight(), { t.getCentreX(), t.getBottom() });
    g.fillPath (tri);
    g.setColour (warn ? Colour (0xffff7a5c) : empty ? pal::cream.withAlpha (0.65f) : pal::cream);
    g.setFont (FontOptions (17.0f, empty ? Font::plain : Font::bold));
    g.drawFittedText (text, in, Justification::centredLeft, 1, 0.65f);
}

void AmpFace::Lever::paintButton (Graphics& g, bool over, bool)
{
    const bool on = getToggleState();
    const auto r = getLocalBounds().toFloat();
    const auto c = r.getCentre();
    const float dim = isEnabled() ? 1.0f : 0.35f;
    g.setFont (FontOptions (13.0f, Font::bold));
    g.setColour (pal::ink.withAlpha ((on ? 1.0f : 0.45f) * dim));
    g.drawText (up, r.withHeight (18.0f), Justification::centred);
    g.setColour (pal::ink.withAlpha ((on ? 0.45f : 1.0f) * dim));
    g.drawText (down, r.withTop (r.getBottom() - 18.0f), Justification::centred);
    if (! isEnabled()) g.beginTransparencyLayer (0.4f);
    auto ring = Rectangle<float> (30, 30).withCentre (c);
    g.setGradientFill (ColourGradient (Colour (0xfff4f4f0), ring.getX(), ring.getY(), Colour (0xff7d7f82), ring.getRight(), ring.getBottom(), false));
    g.fillEllipse (ring);
    g.setColour (Colour (0xff17181b));
    g.fillEllipse (ring.reduced (7.0f));
    const float dy = on ? -15.0f : 15.0f;
    Path stick;
    stick.addLineSegment ({ c, c.translated (0, dy) }, 8.0f);
    g.setGradientFill (ColourGradient (Colour (0xffffffff), c.x - 5, c.y, Colour (0xff8f9296), c.x + 6, c.y, false));
    g.fillPath (stick);
    g.fillEllipse (Rectangle<float> (13, 13).withCentre (c.translated (0, dy)));
    if (over && isEnabled()) { g.setColour (Colours::white.withAlpha (0.2f)); g.fillEllipse (Rectangle<float> (13, 13).withCentre (c.translated (0, dy))); }
    if (! isEnabled()) g.endTransparencyLayer();
}

//==============================================================================
AmpFace::AmpFace (PampProcessor& p) : proc (p)
{
    const char* ids[] = { "gate", "gain", "bass", "middle", "treble", "volume" };
    const char* names[] = { "GATE", "GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME" };
    const String help[] = { L ("Chiude il suono quando non suoni. 0 = spento", "Mutes the sound when you are not playing. 0 = off"),
                            L ("Quanto forte la chitarra entra nell'ampli. 5 = come arriva", "How hard the guitar hits the amp. 5 = as it comes in"),
                            L ("Bassi. 5 = neutro", "Bass. 5 = flat"), L ("Medi. 5 = neutro", "Middle. 5 = flat"), L ("Alti. 5 = neutro", "Treble. 5 = flat"),
                            L ("Volume d'uscita: non cambia il suono", "Output level: does not change the tone") };
    for (int i = 0; i < 6; ++i)
    {
        auto& k = knobs[(size_t) i];
        k.name = names[i];
        k.s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        k.s.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
        k.s.setRotaryParameters (MathConstants<float>::pi * 1.2f, MathConstants<float>::pi * 2.8f, true);
        k.s.setPopupDisplayEnabled (true, false, this);
        k.s.setTooltip (help[i] + L (". Doppio clic: valore iniziale", ". Double click: reset"));
        addAndMakeVisible (k.s);
        k.att = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, ids[i], k.s);
        k.s.setDoubleClickReturnValue (true, i == 0 ? 0.0 : 5.0);
    }
    for (auto* pl : { &soundPlate, &cabPlate }) { pl->setRepaintsOnMouseActivity (true); pl->setMouseCursor (MouseCursor::PointingHandCursor); addAndMakeVisible (pl); }
    soundPlate.title = L ("SUONO", "TONE");
    cabPlate.title = L ("CASSA", "CABINET");
    soundPlate.setTooltip (L ("Scegli un file .nam. Puoi anche trascinarlo qui", "Choose a .nam file. You can also drop it here"));
    cabPlate.setTooltip (L ("Scegli una cassa (file .wav). Se il suono la comprende gi\xc3\xa0, non serve", "Choose a cabinet (.wav impulse). Not needed if the tone already includes one"));
    soundPlate.onClick = [this] { menu (false); };
    cabPlate.onClick = [this] { menu (true); };
    addAndMakeVisible (full);
    addAndMakeVisible (cab);
    cab.setTooltip (L ("Accende o spegne la cassa", "Turns the cabinet on or off"));
    fullAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "full", full);
    cabAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "cab", cab);
    setSize (W, H);
    timerCallback();
    startTimerHz (20);
}

void AmpFace::resized()
{
    soundPlate.setBounds (72, 232, 372, 46);
    cabPlate.setBounds (456, 232, 372, 46);
    const int y = 330, w = 98;
    for (int i = 0; i < 6; ++i) knobs[(size_t) i].s.setBounds (46 + i * 99, y, w, w);
    full.setBounds (648, 334, 64, 92);
    cab.setBounds (716, 334, 60, 92);
}

// parti ferme: disegnate una volta sola in un'immagine
void AmpFace::drawBack (Graphics& g)
{
    Random rnd (7);
    auto body = Rectangle<float> (12, 26, W - 24, H - 40);
    // maniglia e piedini
    g.setColour (Colour (0xff353b45));
    g.fillRoundedRectangle (W * 0.5f - 116, 7, 232, 13, 6.0f);
    g.setColour (pal::gold);
    for (float x : { W * 0.5f - 128.0f, W * 0.5f + 104.0f }) g.fillRoundedRectangle (x, 14, 24, 14, 3.0f);
    g.setColour (Colour (0xff0b0c0e));
    for (float x : { 60.0f, (float) W - 110.0f }) g.fillRoundedRectangle (x, H - 18, 50, 14, 4.0f);
    // rivestimento blu notte
    g.setGradientFill (ColourGradient (pal::hide.brighter (0.12f), 0, body.getY(), pal::hide.darker (0.45f), 0, body.getBottom(), false));
    g.fillRoundedRectangle (body, 20.0f);
    {
        Graphics::ScopedSaveState s (g);
        Path cl; cl.addRoundedRectangle (body, 20.0f);
        g.reduceClipRegion (cl);
        for (int i = 0; i < 9000; ++i)
        {
            const float x = body.getX() + rnd.nextFloat() * body.getWidth(), y = body.getY() + rnd.nextFloat() * body.getHeight();
            g.setColour ((rnd.nextBool() ? Colours::white : Colours::black).withAlpha (rnd.nextFloat() * 0.13f));
            g.fillEllipse (x, y, 1.0f + rnd.nextFloat() * 2.2f, 1.0f + rnd.nextFloat() * 1.2f);
        }
    }
    // tela
    auto grille = Rectangle<float> (40, 50, W - 80, 246);
    g.setColour (pal::cream);
    g.fillRoundedRectangle (grille.expanded (5.0f), 11.0f);
    g.setColour (Colour (0xff4a3820));
    g.fillRoundedRectangle (grille.expanded (1.5f), 9.0f);
    {
        Graphics::ScopedSaveState s (g);
        Path cl; cl.addRoundedRectangle (grille, 8.0f);
        g.reduceClipRegion (cl);
        g.setGradientFill (ColourGradient (Colour (0xff6a5636), W * 0.5f, 170, Colour (0xff3a2d1a), 40, 60, true));
        g.fillRect (grille);
        for (float y = grille.getY(); y < grille.getBottom(); y += 4.0f)
            for (float x = grille.getX(); x < grille.getRight(); x += 4.0f)
            {
                const bool k = ((int) ((x + y) / 4.0f)) % 2 == 0;
                g.setColour ((k ? Colour (0xffe2c88e) : Colour (0xff1c140a)).withAlpha (0.16f + rnd.nextFloat() * 0.10f));
                g.fillRect (x, y, k ? 3.4f : 2.0f, k ? 1.8f : 3.4f);
            }
        g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.55f), 0, grille.getY(), Colours::transparentBlack, 0, grille.getY() + 26, false));
        g.fillRect (grille.withHeight (26));
    }
    // marchio
    auto logo = Drawable::parseSVGPath (logoPath);
    const auto lb = Rectangle<float> (W * 0.5f - 200, 84, 400, 112);
    logo.applyTransform (logo.getTransformToScaleToFit (lb, true));
    g.setColour (Colours::black.withAlpha (0.6f));
    g.fillPath (logo, AffineTransform::translation (2.5f, 4.0f));
    g.setGradientFill (ColourGradient (Colour (0xfffff6dd), 0, lb.getY(), Colour (0xffd8b56a), 0, lb.getBottom(), false));
    g.fillPath (logo);
    g.setColour (Colour (0xff3a2a12).withAlpha (0.7f));
    g.strokePath (logo, PathStrokeType (0.8f));
    // pannello comandi
    auto pan = Rectangle<float> (40, 312, W - 80, 148);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (pan.translated (0, 2).expanded (2.0f), 9.0f);
    g.setGradientFill (ColourGradient (pal::panel.brighter (0.25f), 0, pan.getY(), pal::panel.darker (0.12f), 0, pan.getBottom(), false));
    g.fillRoundedRectangle (pan, 8.0f);
    for (int i = 0; i < 260; ++i)
    {
        g.setColour ((rnd.nextBool() ? Colours::white : Colours::black).withAlpha (0.035f));
        g.fillRect (pan.getX() + 6, pan.getY() + 4 + rnd.nextFloat() * (pan.getHeight() - 8), pan.getWidth() - 12, 0.8f);
    }
    g.setColour (pal::ink.withAlpha (0.35f));
    g.drawRoundedRectangle (pan.reduced (4.0f), 6.0f, 1.0f);
    for (auto pt : { pan.getTopLeft().translated (13, 13), pan.getTopRight().translated (-13, 13), pan.getBottomLeft().translated (13, -13), pan.getBottomRight().translated (-13, -13) })
    {
        g.setGradientFill (ColourGradient (Colours::white, pt.x - 4, pt.y - 4, Colour (0xff6a6a68), pt.x + 4, pt.y + 4, false));
        g.fillEllipse (Rectangle<float> (9, 9).withCentre (pt));
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawLine (pt.x - 3, pt.y + 1.5f, pt.x + 3, pt.y - 1.5f, 1.2f);
    }
    g.setColour (pal::ink);
    g.setFont (FontOptions (13.5f, Font::bold));
    for (int i = 0; i < 6; ++i) g.drawText (knobs[(size_t) i].name, 46 + i * 99, 430, 98, 18, Justification::centred);
    g.setFont (FontOptions (10.5f, Font::bold));
    g.drawText ("IN", 780, 432, 30, 13, Justification::centred);
    g.drawText ("OUT", 810, 432, 30, 13, Justification::centred);
    // angoli di ottone
    for (int k = 0; k < 4; ++k)
    {
        Path c;
        c.startNewSubPath (0, 0); c.lineTo (46, 0); c.quadraticTo (30, 14, 26, 26); c.quadraticTo (14, 30, 0, 46); c.closeSubPath();
        auto t = AffineTransform::scale (k % 2 ? -1.0f : 1.0f, k > 1 ? -1.0f : 1.0f).translated (k % 2 ? body.getRight() : body.getX(), k > 1 ? body.getBottom() : body.getY());
        Graphics::ScopedSaveState s (g);
        Path cl; cl.addRoundedRectangle (body, 20.0f);
        g.reduceClipRegion (cl);
        g.setGradientFill (ColourGradient (Colour (0xffe9cd8a), body.getX(), k > 1 ? body.getBottom() - 46 : body.getY(), Colour (0xff83622a), body.getX() + 40, k > 1 ? body.getBottom() : body.getY() + 46, false));
        g.fillPath (c, t);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.strokePath (c, PathStrokeType (1.0f), t);
    }
}

void AmpFace::paint (Graphics& g)
{
    const float sc = jlimit (0.5f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (back.isNull() || std::abs (sc - backScale) > 0.01f)
    {
        backScale = sc;
        back = Image (Image::RGB, roundToInt (W * sc), roundToInt (H * sc), true);
        Graphics b (back);
        b.fillAll (Colour (0xff101114));
        b.addTransform (AffineTransform::scale (sc));
        drawBack (b);
    }
    g.drawImageTransformed (back, AffineTransform::scale (1.0f / backScale));

    // valvole: bagliore che segue il volume
    const float a = 0.10f + 0.55f * (float) glowShown / 24.0f;
    for (float x : { 150.0f, 750.0f })
    {
        g.setGradientFill (ColourGradient (pal::amber.withAlpha (a), x, 150, pal::amber.withAlpha (0.0f), x + 92, 150, true));
        g.fillEllipse (x - 92, 58, 184, 172);
    }
    // spie
    auto led = [&g] (Rectangle<float> r, Colour c, float on) {
        g.setColour (Colour (0xff17181b));
        g.fillEllipse (r.expanded (2.5f));
        g.setColour (c.withMultipliedBrightness (0.25f + 0.75f * on));
        g.fillEllipse (r);
        g.setColour (Colours::white.withAlpha (0.15f + 0.4f * on));
        g.fillEllipse (r.reduced (r.getWidth() * 0.3f).translated (-1, -1));
    };
    auto meter = [&g, this] (float x, int v) {
        for (int i = 0; i < 8; ++i)
        {
            const bool on = i < v;
            const Colour c = i == 7 ? Colour (0xffff4a30) : i > 4 ? Colour (0xffffb030) : Colour (0xff55d060);
            g.setColour (on ? c : pal::ink.withAlpha (0.28f));
            g.fillRoundedRectangle (x, 414.0f - (float) i * 10.0f, 14.0f, 7.5f, 2.0f);
        }
    };
    meter (818, outShown);
    meter (788, inShown);
    // spia del gate, accanto alla sua manopola
    led ({ 62, 434.5f, 8, 8 }, Colour (0xff55d060), gateLed ? 1.0f : 0.0f);
}

void AmpFace::timerCallback()
{
    auto show = [] (Plate& p, const PampProcessor::Slot& s, const String& none) {
        const auto n = s.file.getFileNameWithoutExtension();
        if (s.file == File()) p.set (none, false, true);
        else if (s.loading) p.set (n + "...", false, true);
        else if (s.problem.isNotEmpty()) p.set (s.problem + ": " + n, true, false);
        else p.set (n, false, false);
    };
    show (soundPlate, proc.sound(), L ("Carica un file .nam", "Load a .nam file"));
    show (cabPlate, proc.cab(), L ("Nessuna cassa", "No cabinet"));
    const auto snd = proc.sound();
    const bool canSize = snd.file == File() || snd.loading || proc.soundHasSizes();
    if (full.isEnabled() != canSize || full.getTooltip().isEmpty())
    {
        full.setEnabled (canSize);
        full.setTooltip (canSize ? L ("LITE pesa meno sul computer, FULL \xc3\xa8 la versione intera", "LITE is easier on the computer, FULL is the complete version")
                                 : L ("Questo file ha una sola versione", "This file has a single version"));
    }
    cab.setEnabled (proc.cab().file != File());

    const float i = proc.inPeak.exchange (0.0f), o = proc.outPeak.exchange (0.0f);
    inLed = jmax (i, inLed * 0.82f);
    outLed = jmax (o, outLed * 0.82f);
    auto steps = [] (float v) { const float db = Decibels::gainToDecibels (v, -100.0f); return db >= -0.2f ? 8 : jlimit (0, 7, (int) std::ceil ((db + 48.0f) / 7.0f)); };
    const int a = steps (inLed), b = steps (outLed);
    glow += (jlimit (0.0f, 1.0f, outLed * 2.0f) - glow) * 0.35f;
    const int gl = roundToInt (glow * 24.0f);
    if (a != inShown) { inShown = a; repaint (784, 336, 24, 90); }
    if (b != outShown) { outShown = b; repaint (814, 336, 24, 90); }
    if (gl != glowShown) { glowShown = gl; repaint (56, 56, 188, 176); repaint (656, 56, 188, 176); }
    if (proc.gateOpen.load() != gateLed) { gateLed = ! gateLed; repaint (56, 428, 22, 22); }
}

void AmpFace::take (bool c, const File& f) { if (c) proc.setCab (f); else proc.setSound (f); }

// elenco dei file che stanno nella stessa cartella di quello in uso
void AmpFace::menu (bool c)
{
    const auto now = (c ? proc.cab() : proc.sound()).file;
    PopupMenu m;
    m.addItem (1, c ? L ("Apri una cassa...", "Open a cabinet...") : L ("Apri un suono...", "Open a tone..."));
    m.addItem (2, c ? L ("Togli la cassa", "Remove the cabinet") : L ("Togli il suono", "Remove the tone"), now != File());
    Array<File> list;
    auto dir = now != File() && now.getParentDirectory().isDirectory() ? now.getParentDirectory() : PampProcessor::soundsFolder();
    list = dir.findChildFiles (File::findFiles, false, c ? "*.wav;*.aif;*.aiff;*.flac" : "*.nam");
    list.sort();
    if (list.size() > 400) list.removeRange (400, list.size());
    if (! list.isEmpty())
    {
        m.addSectionHeader (dir.getFileName());
        for (int i = 0; i < list.size(); ++i) m.addItem (10 + i, list[i].getFileNameWithoutExtension(), true, list[i] == now);
    }
    Component::SafePointer<AmpFace> sp (this);
    m.setLookAndFeel (&getLookAndFeel());
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (c ? cabPlate : soundPlate).withMinimumWidth (300).withMaximumNumColumns (2), [sp, c, list] (int r) {
        if (sp == nullptr || r == 0) return;
        if (r == 1) sp->choose (c);
        else if (r == 2) sp->take (c, {});
        else sp->take (c, list[r - 10]);
    });
}

void AmpFace::choose (bool c)
{
    const auto now = (c ? proc.cab() : proc.sound()).file;
    const auto other = (c ? proc.sound() : proc.cab()).file;
    auto start = now != File() && now.getParentDirectory().isDirectory() ? now : other.getParentDirectory().isDirectory() && other != File() ? other.getParentDirectory()
                 : PampProcessor::soundsFolder().isDirectory() ? PampProcessor::soundsFolder() : File::getSpecialLocation (File::userDocumentsDirectory);
    chooser = std::make_unique<FileChooser> (c ? L ("Scegli una cassa (.wav)", "Choose a cabinet (.wav)") : L ("Scegli un suono (.nam)", "Choose a tone (.nam)"), start,
                                             c ? "*.wav;*.aif;*.aiff;*.flac" : "*.nam");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this, c] (const FileChooser& fc) {
        if (fc.getResult() != File()) take (c, fc.getResult());
    });
}

void AmpFace::toggleFull() { full.triggerClick(); }

bool AmpFace::isInterestedInFileDrag (const StringArray& f)
{
    for (auto& x : f) if (x.endsWithIgnoreCase (".nam") || x.endsWithIgnoreCase (".wav") || x.endsWithIgnoreCase (".aif") || x.endsWithIgnoreCase (".aiff") || x.endsWithIgnoreCase (".flac")) return true;
    return false;
}

void AmpFace::filesDropped (const StringArray& f, int, int)
{
    bool s = false, c = false;
    for (auto& x : f)
    {
        if (x.endsWithIgnoreCase (".nam")) { if (! s) take (false, File (x)); s = true; }
        else if (isInterestedInFileDrag ({ x })) { if (! c) take (true, File (x)); c = true; }
    }
}

//==============================================================================
PampEditor::PampEditor (PampProcessor& p) : AudioProcessorEditor (p), proc (p), face (p)
{
    setLookAndFeel (&look);
    addAndMakeVisible (face);
    standalone = PluginHostType::getPluginLoadedAs() == AudioProcessor::wrapperType_Standalone;
    if (standalone)
    {
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (this);
       #else
        bar = std::make_unique<MenuBarComponent> (this);
        addAndMakeVisible (*bar);
       #endif
        inputOn.setButtonText (L ("Accendi", "Turn on"));
        inputOn.onClick = [] { if (auto* h = StandalonePluginHolder::getInstance()) h->getMuteInputValue().setValue (false); };
        startTimerHz (4);
    }
    setResizable (true, true);
    setResizeLimits (540, 300 + barHeight(), 1800, 1000 + barHeight());
    int w = AmpFace::W;
    if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) w = jlimit (540, w, (int) (d->userArea.getWidth() * 0.92f));
    setSize (w, w * AmpFace::H / AmpFace::W + barHeight());
}

PampEditor::~PampEditor()
{
    stopTimer();
   #if JUCE_MAC
    if (standalone) MenuBarModel::setMacMainMenu (nullptr);
   #endif
    bar.reset();
    setLookAndFeel (nullptr);
}

int PampEditor::barHeight() const { return bar == nullptr ? 0 : 28; }

void PampEditor::resized()
{
    auto r = getLocalBounds();
    if (bar != nullptr) bar->setBounds (r.removeFromTop (barHeight()));
    const float s = jmin ((float) r.getWidth() / AmpFace::W, (float) r.getHeight() / AmpFace::H);
    face.setTransform (AffineTransform::scale (s).translated ((float) r.getX() + ((float) r.getWidth() - s * AmpFace::W) * 0.5f, (float) r.getY() + ((float) r.getHeight() - s * AmpFace::H) * 0.5f));
}

// la scheda audio sta nel menu Audio: il pulsante "Options" di serie non serve
// e l'avviso di JUCE sull'ingresso spento diventa un pulsante che lo accende
static void fixNotice (Component& c, TextButton& mine)
{
    for (auto* k : c.getChildren())
    {
        if (auto* l = dynamic_cast<Label*> (k))
            if (l->getText().startsWith ("Audio input is muted"))
                l->setText (L ("Ingresso spento per evitare l'innesco: abbassa il volume, poi accendilo", "Input is off to avoid feedback: turn the volume down, then switch it on"), dontSendNotification);
        if (auto* b = dynamic_cast<TextButton*> (k))
            if (b->getButtonText() == "Settings...")
            {
                b->setVisible (false);
                if (mine.getParentComponent() != &c) c.addAndMakeVisible (mine);
                mine.setBounds (b->getBounds());
            }
        fixNotice (*k, mine);
    }
}

void PampEditor::timerCallback()
{
    if (auto* w = getTopLevelComponent()) fixNotice (*w, inputOn);
    if (auto* w = getTopLevelComponent())
        for (auto* c : w->getChildren())
            if (auto* b = dynamic_cast<TextButton*> (c))
                if (b->getButtonText() == "Options" && b->isVisible()) b->setVisible (false);
}

StringArray PampEditor::getMenuBarNames() { return { "File", "Audio", L ("Aiuto", "Help") }; }

PopupMenu PampEditor::getMenuForIndex (int index, const String&)
{
    PopupMenu m;
    Component::SafePointer<PampEditor> sp (this);
    int next = 1;
    auto add = [&] (const String& t, std::function<void (PampEditor&)> f, bool on = true, bool tick = false) {
        PopupMenu::Item i (t);
        i.itemID = next++;
        i.isEnabled = on;
        i.isTicked = tick;
        i.action = [sp, f] { if (sp != nullptr) f (*sp.getComponent()); };
        m.addItem (std::move (i));
    };
    auto* h = StandalonePluginHolder::getInstance();
    if (index == 0)
    {
        add (L ("Apri un suono (.nam)...", "Open a tone (.nam)..."), [] (PampEditor& e) { e.face.choose (false); });
        add (L ("Apri una cassa (.wav)...", "Open a cabinet (.wav)..."), [] (PampEditor& e) { e.face.choose (true); });
        add (L ("Cartella dei suoni", "Tones folder"), [] (PampEditor&) { PampProcessor::soundsFolder().createDirectory(); PampProcessor::soundsFolder().startAsProcess(); });
        m.addSeparator();
        add (L ("Esci", "Quit"), [] (PampEditor&) { if (auto* a = JUCEApplicationBase::getInstance()) a->systemRequestedQuit(); });
    }
    else if (index == 1)
    {
        add (L ("Scheda audio...", "Audio device..."), [] (PampEditor&) { if (auto* o = StandalonePluginHolder::getInstance()) o->showAudioSettingsDialog(); }, h != nullptr);
        const bool muted = h != nullptr && (bool) h->getMuteInputValue().getValue();
        add (L ("Ingresso chitarra acceso", "Guitar input on"), [] (PampEditor&) { if (auto* o = StandalonePluginHolder::getInstance()) { auto v = o->getMuteInputValue(); v.setValue (! (bool) v.getValue()); } }, h != nullptr, ! muted);
    }
    else
    {
        add (L ("Informazioni", "About"), [] (PampEditor& e) {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::NoIcon, "Peppe Amp V" + String (PAMP_VERSION_NUM),
                String::fromUTF8 ("\xc2\xa9 2026 Giuseppe Madonia\n\n") + L ("Compatibile con i file .nam. Usa NeuralAmpModelerCore di Steven Atkinson (licenza MIT), Eigen (MPL 2.0) e nlohmann/json (MIT).",
                                                                             "Compatible with .nam files. Uses NeuralAmpModelerCore by Steven Atkinson (MIT licence), Eigen (MPL 2.0) and nlohmann/json (MIT).")
                + "\nVST is a trademark of Steinberg Media Technologies GmbH.", "OK", &e);
        });
    }
    return m;
}
