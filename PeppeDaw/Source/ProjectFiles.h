#pragma once
#include "AudioEngine.h"

// Salva con nome, Raccogli tutto (anche per chiavetta USB), ZIP
struct ProjectFiles
{
    // copia il progetto e tutte le registrazioni usate in parent/newName; outPdaw = nuovo file del progetto
    static bool copyTo (AudioEngine& engine, Project& p, const juce::File& parent, const juce::String& newName,
                        juce::File& outPdaw, juce::String& error);
    static bool zipFolder (const juce::File& folder, const juce::File& zip, juce::String& error);
    static juce::String pluginList (const Project& p);
    static juce::File uniqueFolder (const juce::File& parent, const juce::String& base);
};
