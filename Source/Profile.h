#pragma once
#include <juce_core/juce_core.h>
#include "Engine.h"

struct Profile
{
    juce::String name;
    std::vector<NotchInfo> notches;
    // impostazioni Live salvate nel profilo
    int preset = 1;
    LiveParams live;

    juce::var toVar() const;
    static Profile fromVar (const juce::var& v);
    juce::String toJson() const;
    static bool fromJson (const juce::String& json, Profile& out);
};

// Gestione dei file profilo (.paf) nella cartella Documenti/PeppeAntiFeedback/Profili
class ProfileManager
{
public:
    static juce::File folder();
    static juce::StringArray list();
    static juce::File fileFor (const juce::String& name);
    static bool save (const Profile& p);
    static bool load (const juce::String& name, Profile& out);
    static bool rename (const juce::String& oldName, const juce::String& newName);
    static bool remove (const juce::String& name);
    static bool exportTo (const juce::String& name, const juce::File& dest);
    static bool importFrom (const juce::File& src, juce::String& importedName);
    static juce::String sanitize (const juce::String& name);
    static juce::String uniqueName (const juce::String& base);
};
