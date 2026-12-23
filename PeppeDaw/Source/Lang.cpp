#include "Lang.h"
#include "Edition.h"
#include <unordered_map>
#include <string>

using namespace juce;

#if PALCO_STUDIO_FREE
struct LangPair { const char* it; const char* en; };
extern const LangPair langEn[];
extern const int langEnCount;
#endif

static bool isEnglish = false;

bool lang::english() { return isEnglish; }

void lang::init (int choice)
{
   #if PALCO_STUDIO_FREE
    isEnglish = choice == 2 || (choice != 1 && ! SystemStats::getUserLanguage().startsWithIgnoreCase ("it"));
   #else
    ignoreUnused (choice);
   #endif
}

String TR (const char* italian)
{
   #if PALCO_STUDIO_FREE
    if (isEnglish)
    {
        static const auto table = [] {
            std::unordered_map<std::string, const char*> m;
            for (int i = 0; i < langEnCount; ++i) m.emplace (langEn[i].it, langEn[i].en);
            return m;
        }();
        const auto it = table.find (italian);
        if (it != table.end()) return String::fromUTF8 (it->second);
       #if PALCO_SHOTS
        fprintf (stderr, "SENZA INGLESE: %s\n", italian);
       #endif
    }
   #endif
    return String::fromUTF8 (italian);
}
