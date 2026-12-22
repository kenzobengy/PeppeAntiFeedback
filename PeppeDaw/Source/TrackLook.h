#pragma once
#include "Style.h"
#include "Project.h"

// Colori e icone delle tracce: gli stessi per timeline, mixer e telecomando
namespace look
{
    // colori che si possono scegliere (0 = quello del tipo di traccia). Mancano apposta arancione (mandate e uscite),
    // viola (effetti) e rosso (master e clip)
    int numColours();
    juce::String colourName (int index);
    juce::Colour colour (int index);                    // adattato al tema
    juce::Colour trackColour (const Track& t);

    // icone: "" = proposta dal nome, "no" = nessuna, altrimenti il codice
    juce::StringArray iconKeys();
    juce::String iconName (const juce::String& key);
    juce::String suggestIcon (const Track& t);
    juce::String iconFor (const Track& t);              // quella da mostrare, "" = nessuna
    void drawIcon (juce::Graphics& g, const juce::String& key, juce::Rectangle<float> area, juce::Colour c);
    juce::Image iconImage (const juce::String& key, juce::Colour c, int size);
    // famiglia per le pagine: 0 voci, 1 batteria, 2 strumenti
    int family (const Track& t);

    // elenchi per la pagina del telecomando
    juce::String coloursForRemote();
    juce::String iconsForRemote();

    void addColourItems (juce::PopupMenu& m, int firstId, int ticked);
    void addIconItems (juce::PopupMenu& m, int firstId, const Track& t);
}

// iconcina accanto al nome (non prende i clic)
class TrackIcon : public juce::Component
{
public:
    TrackIcon() { setInterceptsMouseClicks (false, false); }
    void set (const Track& t)
    {
        const auto k = look::iconFor (t);
        const auto c = look::trackColour (t);
        if (k == key && c == colour) return;
        key = k; colour = c;
        repaint();
    }
    bool isEmpty() const { return key.isEmpty(); }
    void paint (juce::Graphics& g) override { look::drawIcon (g, key, getLocalBounds().toFloat(), colour); }
private:
    juce::String key;
    juce::Colour colour;
};
