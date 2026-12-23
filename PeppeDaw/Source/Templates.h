#pragma once
#include "AudioEngine.h"

// Modelli richiamabili (Bridge Mixer e Rehearsal Room): plugin, EQ, volumi, ingressi e pagine
struct Templates
{
    enum class What { All, Volumes, PluginsEq };

    static juce::File folder() { return dawDocumentsFolder().getChildFile ("Modelli"); }
    static juce::Array<juce::File> list (Mode mode);
    static bool save (AudioEngine& engine, Project& p, const juce::String& name, juce::String& error);
    // richiama un modello; ritorna false con il motivo se non riesce
    static bool apply (AudioEngine& engine, Project& p, const juce::File& f, What what, juce::String& report);
};

// Preset di un singolo plugin: valgono in ogni traccia, progetto e modalita
struct PluginPresets
{
    static juce::PluginDescription describe (juce::AudioProcessor& p);
    static juce::File folder (const juce::String& plugin);
    static juce::Array<juce::File> list (const juce::String& plugin);
    static bool save (juce::AudioProcessor& p, const juce::String& name, juce::String& error);
    static bool load (juce::AudioProcessor& p, const juce::File& f, juce::String& error);
};
