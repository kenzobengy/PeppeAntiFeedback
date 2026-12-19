#pragma once
#include <juce_core/juce_core.h>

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

ResourceSuggestion runResourceCheck();
