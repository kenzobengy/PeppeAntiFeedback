#pragma once
#include <juce_core/juce_core.h>

// Rete Wi-Fi del computer (per il codice QR del telecomando). Da chiamare fuori dal thread dei messaggi:
// i comandi del sistema possono metterci qualche secondo.
namespace WifiInfo
{
    struct Network { juce::String name; bool sure = true; };    // sure = false: e la rete piu probabile, da confermare
    Network current();
    juce::String password (const juce::String& name);            // vuota se il sistema non la da

    // lettura dei testi del sistema (separata, cosi si puo provare)
    juce::String ssidFromSummary (const juce::String& ipconfigSummary);
    juce::String ssidFromProfiler (const juce::String& systemProfiler);
    juce::String firstPreferred (const juce::String& list);
    juce::String ssidFromNetsh (const juce::String& interfaces);
    juce::String keyFromProfile (const juce::String& xml);
}
