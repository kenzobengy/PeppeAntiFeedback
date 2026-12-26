#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "Project.h"

// Il mix fatto sul telefono o tablet torna in PalcoDaw: volumi, pan, mandate, EQ, effetti, tagli, dissolvenze, marker e audio importato.
// Si lavora sempre su una copia: le registrazioni e i plugin del computer sono quelli veri del progetto.
struct MixReturn
{
    juce::File file;                                        // .palcomix
    juce::var data;
    bool open (const juce::File&, juce::String& error);
    juce::String title() const { return data["titolo"].toString(); }
    juce::String projectName() const { return data["progetto"].toString(); }
    bool fits (const Project&, juce::StringArray& different) const;          // le tracce ci sono tutte? "different" = hanno cambiato nome
    bool apply (Project&, juce::StringArray& notes, juce::String& error) const;  // cio che non si puo riportare finisce in "notes"
};
