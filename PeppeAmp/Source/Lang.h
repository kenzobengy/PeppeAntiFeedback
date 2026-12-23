#pragma once
#include <juce_core/juce_core.h>
// testi in italiano o in inglese, secondo la lingua del computer
inline bool italian() { static const bool it = juce::SystemStats::getUserLanguage().startsWithIgnoreCase ("it"); return it; }
inline juce::String L (const char* it, const char* en) { return juce::String::fromUTF8 (italian() ? it : en); }
