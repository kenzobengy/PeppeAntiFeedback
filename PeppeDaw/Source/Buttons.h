#pragma once
#include "Style.h"
#include "Lang.h"

// Metronomo: un clic passa allo stato dopo. Spento, solo in REC (rosso), solo in PLAY (verde), in tutti e due (diviso)
class MetroButton : public juce::Button
{
public:
    MetroButton() : Button ("metronomo") { setTooltip (tip()); }
    std::function<void()> onState;
    bool rec = false, play = false;

    void set (bool inPlay, bool inRec)
    {
        play = inPlay; rec = inRec;
        setTooltip (tip());
        repaint();
    }
    void clicked() override
    {
        if (! play && ! rec) set (false, true);
        else if (rec && ! play) set (true, false);
        else if (play && ! rec) set (true, true);
        else set (false, false);
        if (onState) onState();
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const Colour redC (col::theme == 0 ? 0xffb8443b : 0xffcb3a2f), greenC (col::theme == 0 ? 0xff3b8a5b : 0xff26824f);
        const bool on = play || rec;
        Path box;
        box.addRoundedRectangle (r, ui::radius (r.getHeight()));
        g.setColour (! on ? col::button() : rec ? redC : greenC);
        g.fillPath (box);
        if (rec && play)
        {
            Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (box);
            Path t;
            t.addTriangle (r.getX(), r.getY(), r.getX(), r.getBottom(), r.getRight(), r.getBottom());
            g.setColour (greenC);
            g.fillPath (t);
        }
        if (over || down) { g.setColour ((col::isLight() && ! on ? Colours::black : Colours::white).withAlpha (down ? 0.16f : 0.07f)); g.fillPath (box); }
        const auto ink = on ? Colours::white : col::dim;
        auto area = r.reduced (3.0f, 2.0f);
        const auto label = area.removeFromBottom (11.0f);
        g.setColour (ink);
        g.setFont (FontOptions (9.5f, Font::bold));
        g.drawText (rec && play ? juce::String ("PLAY+REC") : rec ? juce::String ("REC") : play ? juce::String ("PLAY") : lang::offWord(), label, Justification::centred);
        static const Path icon = [] {
            Path p, l = Drawable::parseSVGPath ("M8.5 3H15.5L20 21H4Z M6 15H18 M12 15L18.5 5.5");
            PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (p, l, {}, 4.0f);
            p.addEllipse (14.8f, 7.0f, 3.2f, 3.2f);
            return p;
        }();
        const float k = jmin (area.getWidth(), area.getHeight()) / 24.0f;
        g.fillPath (icon, AffineTransform::scale (k).translated (area.getCentreX() - 12.0f * k, area.getCentreY() - 12.0f * k));
    }
private:
    juce::String tip() const
    {
        return juce::String (TR ("Metronomo: ")) + (rec && play ? TR ("suona in PLAY e in REC") : rec ? TR ("suona solo in REC") : play ? TR ("suona solo in PLAY") : lang::offWord()) + TR (". Un clic per cambiare.");
    }
};

// lente di ingrandimento con + o -
// icona semplice disegnata (24 x 24)
class IconButton : public juce::Button
{
public:
    explicit IconButton (const char* svg) : Button ("icona"), path (svg) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (col::button());
        if (over || down) g.setColour (col::button().overlaidWith (col::line (down ? 0.14f : 0.07f)));
        g.fillRoundedRectangle (r, ui::radius (r.getHeight()));
        Path p;
        PathStrokeType (1.9f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (p, Drawable::parseSVGPath (path), {}, 4.0f);
        const float k = jmin (r.getWidth(), r.getHeight()) * 0.56f / 24.0f;
        g.setColour (col::text);
        g.fillPath (p, AffineTransform::scale (k).translated (r.getCentreX() - 12.0f * k, r.getCentreY() - 12.0f * k));
    }
private:
    const char* path;
};

class LensButton : public juce::Button
{
public:
    explicit LensButton (bool plusSign) : Button ("zoom"), plus (plusSign) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace juce;
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (col::button());
        if (over || down) g.setColour (col::button().overlaidWith (col::line (down ? 0.14f : 0.07f)));
        g.fillRoundedRectangle (r, ui::radius (r.getHeight()));
        Path l = Drawable::parseSVGPath (plus ? "M3 10A7 7 0 1 0 17 10A7 7 0 1 0 3 10Z M15.2 15.2L21 21 M7 10H13 M10 7V13"
                                              : "M3 10A7 7 0 1 0 17 10A7 7 0 1 0 3 10Z M15.2 15.2L21 21 M7 10H13"), p;
        PathStrokeType (1.9f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (p, l, {}, 4.0f);
        const float k = jmin (r.getWidth(), r.getHeight()) * 0.56f / 24.0f;
        g.setColour (col::text);
        g.fillPath (p, AffineTransform::scale (k).translated (r.getCentreX() - 12.0f * k, r.getCentreY() - 12.0f * k));
    }
private:
    bool plus;
};
