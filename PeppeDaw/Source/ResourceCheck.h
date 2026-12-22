#pragma once
#include <juce_data_structures/juce_data_structures.h>

// Controllo veloce del computer per proporre un progetto adatto
struct ResourceSuggestion
{
    int cores = 1;
    int ramMB = 0;
    double benchScore = 0.0;   // tracce "teoriche" elaborabili in tempo reale
    int tracks = 8;
    double sampleRate = 48000.0;
    int bits = 24;
    juce::String description;
};

ResourceSuggestion runResourceCheck (double cardRate = 0.0);     // cardRate: frequenza della scheda accesa (0 = non nota)

// meno ridisegni al secondo sui computer lenti (si puo cambiare dal menu Finestre)
bool lightGraphics (juce::PropertiesFile&);
bool slowComputer();
