#pragma once
#include "Project.h"

// Preset dell'EQ avanzato: quelli del programma e quelli salvati dall'utente
namespace eqpresets
{
    using Bands = std::array<EqBand, 5>;
    struct Preset { const char* group; const char* name; std::vector<EqBand> points; };
    const std::vector<Preset>& factory();
    Bands bandsOf (const std::vector<EqBand>& points);
    bool same (const Bands& a, const Bands& b);

    juce::File folder();
    juce::Array<juce::File> mine();                             // in ordine alfabetico
    bool save (const juce::File& f, const Bands& b);
    bool load (const juce::File& f, Bands& b);
}
