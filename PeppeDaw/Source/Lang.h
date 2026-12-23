#pragma once
#include <juce_core/juce_core.h>

// Testi nella lingua scelta. L'italiano e scritto nel codice; l'inglese sta in LangEn.cpp.
// (il programma completo resta in italiano)
juce::String TR (const char* italian);

namespace lang
{
    void init (int choice);          // 0 = come il sistema, 1 = italiano, 2 = inglese
    bool english();
    inline juce::juce_wchar decimal() { return english() ? '.' : ','; }
    inline juce::String undoWord() { return english() ? "Undo" : "Annulla"; }      // "Annulla" nelle finestre vuol dire un'altra cosa
    inline juce::String offWord() { return english() ? "off" : "spento"; }
    juce::StringArray missing();     // solo per le prove: testi senza traduzione incontrati
}
