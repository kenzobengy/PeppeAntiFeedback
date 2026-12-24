#include "EqPresets.h"
#include "PluginHost.h"

using namespace juce;

namespace
{
    EqBand low (float hz, int slope = 12)            { return { true, 0, hz, 0.0f, 0.707f, slope }; }     // taglia sotto
    EqBand high (float hz, int slope = 12)           { return { true, 2, hz, 0.0f, 0.707f, slope }; }     // taglia sopra
    EqBand bell (float hz, float db, float q = 1.0f) { return { true, 1, hz, db, q, 12 }; }
    EqBand shelfLow (float hz, float db)             { return { true, 3, hz, db, 0.707f, 12 }; }
    EqBand shelfHigh (float hz, float db)            { return { true, 4, hz, db, 0.707f, 12 }; }
}

const std::vector<eqpresets::Preset>& eqpresets::factory()
{
    static const std::vector<Preset> all {
        { "Generali", "Pi\xc3\xb9 bassi",            { shelfLow (110, 4) } },
        { "Generali", "Pi\xc3\xb9 alti",             { shelfHigh (7500, 4) } },
        { "Generali", "Meno rimbombo",               { low (40), bell (250, -4, 1.0f) } },
        { "Generali", "Pi\xc3\xb9 chiarezza",        { bell (300, -2.5f), bell (3000, 2.5f, 0.8f), shelfHigh (10000, 2) } },
        { "Generali", "Telefono",                    { low (400, 24), bell (1500, 4), high (3400, 24) } },
        { "Voce", "Voce maschile",                   { low (90), bell (250, -3, 1.2f), bell (3500, 3, 0.9f), shelfHigh (10000, 2) } },
        { "Voce", "Voce femminile",                  { low (130), bell (350, -2.5f, 1.2f), bell (4500, 2.5f, 0.9f), shelfHigh (11000, 2.5f) } },
        { "Voce", "Voce in evidenza",                { low (100), bell (300, -3, 1.1f), bell (2500, 4, 0.8f), shelfHigh (9000, 2) } },
        { "Voce", "Meno \"esse\"",                   { bell (6800, -5, 2.5f) } },
        { "Batteria", "Cassa",                       { low (30), bell (60, 4), bell (350, -5, 1.2f), bell (4000, 4, 1.2f) } },
        { "Batteria", "Rullante",                    { low (90), bell (200, 3, 1.2f), bell (500, -3, 1.5f), bell (5000, 4) } },
        { "Batteria", "Tom",                         { low (60), bell (110, 3), bell (400, -5, 1.2f), bell (5000, 3) } },
        { "Batteria", "Piatti",                      { low (300, 24), bell (3000, -2), shelfHigh (10000, 3) } },
        { "Batteria", "Panoramico",                  { low (120), bell (400, -3), shelfHigh (9000, 2.5f) } },
        { "Strumenti", "Basso",                      { low (35), bell (90, 3), bell (300, -3, 1.2f), bell (900, 2.5f), high (8000) } },
        { "Strumenti", "Chitarra elettrica ritmica", { low (90), bell (300, -2.5f), bell (2500, 2), high (9000) } },
        { "Strumenti", "Chitarra elettrica solista", { low (110), bell (900, 2.5f, 0.9f), bell (3000, 3), high (10000) } },
        { "Strumenti", "Chitarra acustica",          { low (90), bell (200, -3.5f, 1.2f), bell (5000, 2.5f), shelfHigh (11000, 2.5f) } },
        { "Strumenti", "Tastiera e piano",           { low (45), bell (300, -2.5f), bell (4000, 2), shelfHigh (10000, 1.5f) } },
    };
    return all;
}

eqpresets::Bands eqpresets::bandsOf (const std::vector<EqBand>& points)
{
    Bands b = EqSettings().bands;
    for (size_t i = 0; i < points.size() && i < b.size(); ++i) b[i] = points[i];
    return b;
}

bool eqpresets::same (const Bands& a, const Bands& b)
{
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].on != b[i].on || a[i].type != b[i].type || a[i].freq != b[i].freq || a[i].gainDb != b[i].gainDb || a[i].q != b[i].q || a[i].slope != b[i].slope) return false;
    return true;
}

File eqpresets::folder() { return PluginHost::dataFolder().getChildFile ("Preset EQ"); }

Array<File> eqpresets::mine()
{
    auto f = folder().findChildFiles (File::findFiles, false, "*.eqpreset");
    struct ByName { static int compareElements (const File& a, const File& b) { return a.getFileName().compareNatural (b.getFileName()); } } by;
    f.sort (by);
    return f;
}

bool eqpresets::save (const File& f, const Bands& bands)
{
    Array<var> list;
    for (auto& b : bands)
    {
        auto* o = new DynamicObject();
        o->setProperty ("acceso", b.on);
        o->setProperty ("tipo", b.type);
        o->setProperty ("hz", b.freq);
        o->setProperty ("db", b.gainDb);
        o->setProperty ("q", b.q);
        o->setProperty ("pendenza", b.slope);
        list.add (var (o));
    }
    auto* top = new DynamicObject();
    top->setProperty ("punti", list);
    f.getParentDirectory().createDirectory();
    return f.replaceWithText (JSON::toString (var (top)));
}

bool eqpresets::load (const File& f, Bands& bands)
{
    const auto v = JSON::parse (f.loadFileAsString());
    auto* list = v["punti"].getArray();
    if (list == nullptr) return false;
    Bands b = EqSettings().bands;
    for (int i = 0; i < jmin (5, list->size()); ++i)
    {
        auto& o = list->getReference (i);
        auto& d = b[(size_t) i];
        d.on = (bool) o["acceso"];
        d.type = jlimit (0, 4, (int) o["tipo"]);
        d.freq = jlimit (20.0f, 20000.0f, (float) (double) o["hz"]);
        d.gainDb = jlimit (-24.0f, 24.0f, (float) (double) o["db"]);
        d.q = jlimit (0.1f, 18.0f, (float) (double) o["q"]);
        d.slope = jlimit (1, 4, (int) o["pendenza"] / 12) * 12;
    }
    bands = b;
    return true;
}
