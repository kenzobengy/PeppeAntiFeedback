#include "TrackLook.h"
#include "Lang.h"
#include <map>

using namespace juce;

namespace
{
    struct Col { const char* name; uint32 dark, light; };
    const Col cols[] = {
        { "Colore normale", 0, 0 },
        { "Blu",        0xff6f9fe0, 0xff2f62cc },
        { "Ciano",      0xff5cc8d0, 0xff0e828c },
        { "Verde",      0xff7cc47f, 0xff2b8a3c },
        { "Lime",       0xffbccb66, 0xff68800f },
        { "Giallo",     0xffe6cf6a, 0xff927600 },
        { "Rosa",       0xffe08bb4, 0xffbb3a7c },
        { "Marrone",    0xffb98a63, 0xff7c4d28 },
        { "Bianco",     0xffc9ced3, 0xff4a525b },
        { "Grigio",     0xff8d99a6, 0xff7d8893 }
    };

    // disegni su una griglia 24 x 24: parte piena e parte a tratto (stesso formato delle pagine web)
    struct Icon { const char* key; const char* name; const char* fill; const char* line; };
    const Icon icons[] = {
        { "voce", "Voce",
          "M7.6 2.8a4.8 4.8 0 1 0 0.01 0Z M12.7 10.2L20.6 19.2L19 20.8L10 12.9Z", "M3.6 9.6L9.4 3.8" },
        { "coro", "Coro",
          "M12 3.2a3.1 3.1 0 1 0 0.01 0Z M5 6.8a2.4 2.4 0 1 0 0.01 0Z M19 6.8a2.4 2.4 0 1 0 0.01 0Z M6.8 20.5C6.8 14 8.6 11.2 12 11.2S17.2 14 17.2 20.5Z M1.6 20.5C1.6 15.4 2.8 13 5 13C5.8 13 6.4 13.2 6.9 13.7C5.7 15.4 5.2 17.6 5.2 20.5Z M22.4 20.5C22.4 15.4 21.2 13 19 13C18.2 13 17.6 13.2 17.1 13.7C18.3 15.4 18.8 17.6 18.8 20.5Z", "" },
        { "chitarra", "Chitarra elettrica",
          "M10.6 9.6C9 9.2 7.8 9.4 7.2 10.6C6.8 11.6 6 12.2 4.8 12.6C2.4 13.4 1.4 15.6 2.6 18C3.6 20.2 6 21.8 8.4 21.4C10.6 21 11.2 19.6 11.6 18C11.9 16.8 12.6 16.2 13.8 16C15.4 15.8 16 14.4 15.4 13.2L13.2 13.4L10.8 11Z M19.2 2.2L22.2 4.4L20.6 6.4L18 5Z", "M12 12.2L19.4 4.6" },
        { "acustica", "Chitarra acustica",
          "M8.4 9.4C6.8 9.8 6.6 11.2 6 12.2C5.4 13.2 3.6 13.2 2.6 15C1.2 17.6 2.4 20.4 5 21.4C7.4 22.2 9.8 21 10.8 19C11.4 17.8 11.6 17.4 12.8 17C14.6 16.4 15.2 14.6 14.4 12.8C13.4 10.4 10.8 8.8 8.4 9.4Z M9.8 12.1a2 2 0 1 1 -0.01 0Z M19 1.8L22.2 5L20.4 6.8L17.2 3.6Z", "M12.4 11.6L19 5" },
        { "basso", "Basso",
          "M8.8 12.4C7.4 12.2 6.6 12.8 6 13.8C5.4 14.8 4.4 15 3.4 15.6C1.8 16.6 1.6 18.4 2.8 20C4 21.6 6 22.2 7.6 21.4C8.8 20.8 9 19.8 9.6 18.8C10.2 17.8 11 17.6 11.4 16.6C11.8 15.8 11.4 15 10.8 14.4Z M19.8 1.4L22.6 4.2L20.8 6L18 3.2Z", "M9.6 14.4L19.8 4.2 M16.6 3.6L18 5 M20.4 7.4L19 6 M14.8 5.4L16.2 6.8 M18.6 9.2L17.2 7.8" },
        { "tastiera", "Pianoforte e tastiere",
          "M6 6.5H8.6V13H6Z M10.7 6.5H13.3V13H10.7Z M15.4 6.5H18V13H15.4Z", "M2.5 6H21.5V18.5H2.5Z M7.3 13V18.5 M12 13V18.5 M16.7 13V18.5" },
        { "synth", "Sintetizzatore",
          "M5.6 6a1.5 1.5 0 1 0 0.01 0Z M10 6a1.5 1.5 0 1 0 0.01 0Z M6.6 12.5H8.6V16H6.6Z M11 12.5H13V16H11Z M15.4 12.5H17.4V16H15.4Z", "M2.5 4H21.5V20H2.5Z M2.5 12H21.5 M13.8 9L15.4 6L17 9L18.6 6" },
        { "batteria", "Batteria completa",
          "M12 11.4a2 2 0 1 0 0.01 0Z M6.6 5.4H11V9H6.6Z M13 5.4H17.4V9H13Z", "M12 9.2a5.2 5.2 0 1 0 0.01 0Z M1.6 4.6L6 3.4 M3.8 4V19.6 M18 3.4L22.4 4.6 M20.2 4V19.6 M8.2 18.6L6.6 21.4 M15.8 18.6L17.4 21.4" },
        { "cassa", "Cassa",
          "M12 9.4a2.6 2.6 0 1 0 0.01 0Z", "M12 3a9 9 0 1 0 0.01 0Z M12 5.8a6.2 6.2 0 1 0 0.01 0Z M5.4 18.4L3.4 21.6 M18.6 18.4L20.6 21.6" },
        { "rullante", "Rullante",
          "M3 12.5C5 14.4 8 15.2 12 15.2S19 14.4 21 12.5V17.5C19 19.6 16 20.6 12 20.6S5 19.6 3 17.5Z", "M12 8.6C7 8.6 3 9.9 3 11.6S7 14.6 12 14.6S21 13.3 21 11.6S17 8.6 12 8.6Z M4.5 2.5L12.6 10.4 M19.5 2.5L13.8 9.6" },
        { "tom", "Tom e timpano",
          "M4 7.4C6 8.8 8.6 9.4 12 9.4S18 8.8 20 7.4V15.4C18 17.4 15.4 18.2 12 18.2S6 17.4 4 15.4Z", "M12 3C7.4 3 4 4.2 4 5.8S7.4 8.6 12 8.6S20 7.4 20 5.8S16.6 3 12 3Z M5.6 16.6V21.6 M18.4 16.6V21.6 M12 18.2V21.6" },
        { "piatti", "Piatti",
          "M1.8 10.6C5 7.4 9 5.4 12 5.2C15 5.4 19 7.4 22.2 10.6C18 9.8 15 9.6 12 9.6S6 9.8 1.8 10.6Z", "M12 2.6V21 M12 16.4L7 21.6 M12 16.4L17 21.6" },
        { "percussioni", "Percussioni",
          "M2.4 7.6C4 8.8 9 8.8 10.8 7.6L9.8 19.6C8.4 20.8 4.8 20.8 3.4 19.6Z M13.2 9.6C15 10.8 20 10.8 21.6 9.6L20.6 19.6C19.2 20.8 15.6 20.8 14.2 19.6Z", "M6.6 3.6C4.2 3.6 2.4 4.4 2.4 5.4S4.2 7.2 6.6 7.2S10.8 6.4 10.8 5.4S9 3.6 6.6 3.6Z M17.4 5.6C15 5.6 13.2 6.4 13.2 7.4S15 9.2 17.4 9.2S21.6 8.4 21.6 7.4S19.8 5.6 17.4 5.6Z M10.4 13H13.6" },
        { "fiati", "Fiati",
          "M22.4 4.6V16.4C20.6 13.4 18.4 11.8 15.6 11.5V9.5C18.4 9.2 20.6 7.6 22.4 4.6Z M1.6 9H3.4V12H1.6Z", "M3 10.5H16 M6.4 10.5V15C6.4 16.6 7.2 17.4 8.8 17.4H12.4C14 17.4 14.8 16.6 14.8 15V10.5 M8.4 10.5V7 M10.6 10.5V7 M12.8 10.5V7" },
        { "archi", "Archi",
          "M8 9.8C6 10.2 5.4 11.6 6.2 13.2C5.2 13 3.4 13.8 2.8 15.6C2 18 3.4 20.4 5.8 21C8.2 21.6 10 20.2 10.6 18.4C11 17.4 11 16.8 10.8 16.2C12.4 17 14 16.2 14.2 14.4C14.4 12 10.6 9.2 8 9.8Z M18.6 2.4L20.8 4.6L19.2 5.8L17.6 4.2Z", "M8.6 15.4L19 4.4 M12.6 21.6L22.2 9.4" },
        { "computer", "Computer e basi",
          "M1.4 17.4H22.6L20.6 20.4H3.4Z M10 7.6L15 10.4L10 13.2Z", "M4 4.4H20V16H4Z" }
    };

    const Icon* find (const String& key)
    {
        for (auto& i : icons) if (key == i.key) return &i;
        return nullptr;
    }

    bool hasAny (const String& s, std::initializer_list<const char*> words)
    {
        for (auto* w : words) if (s.contains (w)) return true;
        return false;
    }
}

int look::numColours() { return numElementsInArray (cols); }
String look::colourName (int i) { return TR (cols[jlimit (0, numColours() - 1, i)].name); }

Colour look::colour (int i)
{
    if (i <= 0 || i >= numColours()) return col::accent;
    return Colour (col::isLight() ? cols[i].light : cols[i].dark);
}

Colour look::trackColour (const Track& t)
{
    if (t.fx) return col::violet;
    if (t.colour > 0 && t.colour < numColours()) return colour (t.colour);
    return t.midi ? col::green : col::accent;
}

StringArray look::iconKeys() { StringArray r; for (auto& i : icons) r.add (i.key); return r; }
String look::iconName (const String& key) { auto* i = find (key); return i != nullptr ? TR (i->name) : String(); }

String look::suggestIcon (const Track& t)
{
    const auto s = t.name.toLowerCase();
    // parole corte: solo se stanno da sole ("oh", "bd", "pc"...)
    auto words = StringArray::fromTokens (s, " .-_/()[]0123456789", "");
    auto word = [&] (std::initializer_list<const char*> l) { for (auto* w : l) if (words.contains (w)) return true; return false; };

    if (hasAny (s, { "cori", "coro", "choir", "backing v", "controcant" }) || word ({ "bv" })) return "coro";
    if (hasAny (s, { "playback", "backing", "computer", "laptop", "sequenz", "metronom", "click" }) || word ({ "pc", "mac", "base", "basi", "seq", "ipad", "tablet" })) return "computer";
    if (hasAny (s, { "cassa", "kick", "grancassa", "bass drum" }) || word ({ "bd" })) return "cassa";
    if (hasAny (s, { "rullant", "snare" }) || word ({ "sn", "sd" })) return "rullante";
    if (hasAny (s, { "timpan", "floor" }) || word ({ "tom", "toms" })) return "tom";
    if (hasAny (s, { "panoramic", "overhead", "piatt", "cymbal", "charl", "hi-hat", "hihat", "hi hat", "crash" }) || word ({ "oh", "hh", "hat", "ride", "pan" })) return "piatti";
    if (hasAny (s, { "batter", "drum" })) return "batteria";
    if (hasAny (s, { "percuss", "conga", "bongo", "cajon", "shaker", "tambur", "djemb", "cembalo" }) || word ({ "perc" })) return "percussioni";
    if (hasAny (s, { "bass" })) return "basso";
    if (hasAny (s, { "acustic", "acoustic", "classica", "ukulele", "mandolin" }) || word ({ "ac" })) return "acustica";
    if (hasAny (s, { "chitarr", "guitar", "elettric" }) || word ({ "gtr", "chit", "gt" })) return "chitarra";
    if (hasAny (s, { "synth", "sintet", "moog" }) || word ({ "pad", "arp" })) return "synth";
    if (hasAny (s, { "piano", "tastier", "keyboard", "organ", "hammond", "rhodes", "wurli" }) || word ({ "keys", "key", "tast" })) return "tastiera";
    if (hasAny (s, { "tromb", "trump", "flaut", "flute", "clarin", "fiati", "brass", "corno", "horn", "oboe", "armonica" }) || word ({ "sax", "tp", "tbn" }) || s.contains ("sax")) return "fiati";
    if (hasAny (s, { "violin", "viola", "cello", "archi", "string" })) return "archi";
    if (hasAny (s, { "voce", "voci", "vocal", "voice", "cantant", "microfon" }) || word ({ "vox", "voc", "vx", "lead", "mic" })) return "voce";
    return {};
}

String look::iconFor (const Track& t)
{
    if (t.icon == "no") return {};
    if (t.icon.isNotEmpty() && find (t.icon) != nullptr) return t.icon;
    return suggestIcon (t);
}

void look::drawIcon (Graphics& g, const String& key, Rectangle<float> area, Colour c)
{
    auto* i = find (key);
    if (i == nullptr || area.isEmpty()) return;
    const float s = jmin (area.getWidth(), area.getHeight()) / 24.0f;
    const auto tr = AffineTransform::scale (s).translated (area.getCentreX() - 12.0f * s, area.getCentreY() - 12.0f * s);
    // i percorsi si leggono una volta sola
    struct P { Path fill, line; };
    static std::map<String, P> cache;
    auto it = cache.find (key);
    if (it == cache.end())
    {
        P p { Drawable::parseSVGPath (i->fill), {} };
        p.fill.setUsingNonZeroWinding (false);
        PathStrokeType (1.7f, PathStrokeType::curved, PathStrokeType::rounded).createStrokedPath (p.line, Drawable::parseSVGPath (i->line), {}, 4.0f);
        it = cache.emplace (key, p).first;
    }
    g.setColour (c);
    g.fillPath (it->second.fill, tr);
    g.fillPath (it->second.line, tr);
}

Image look::iconImage (const String& key, Colour c, int size)
{
    Image im (Image::ARGB, size, size, true);
    Graphics g (im);
    drawIcon (g, key, im.getBounds().toFloat(), c);
    return im;
}

int look::family (const Track& t)
{
    const auto k = iconFor (t);
    if (k == "voce" || k == "coro") return 0;
    if (k == "batteria" || k == "cassa" || k == "rullante" || k == "tom" || k == "piatti" || k == "percussioni") return 1;
    return 2;
}

String look::coloursForRemote()
{
    auto hex = [] (uint32 c) { return "\"#" + String::toHexString ((int) (c & 0xffffff)).paddedLeft ('0', 6) + "\""; };
    String s = "[";
    for (int i = 0; i < numColours(); ++i) s << (i ? "," : "") << "[" << hex (cols[i].dark) << "," << hex (cols[i].light) << "]";
    return s + "]";
}

String look::iconsForRemote()
{
    String s = "{";
    bool first = true;
    for (auto& i : icons) { s << (first ? "" : ",") << i.key << ":[\"" << i.fill << "\",\"" << i.line << "\"]"; first = false; }
    return s + "}";
}

static std::unique_ptr<Drawable> picture (const Image& im)
{
    auto d = std::make_unique<DrawableImage>();
    d->setImage (im);
    return d;
}

void look::addColourItems (PopupMenu& m, int firstId, int ticked)
{
    for (int i = 0; i < numColours(); ++i)
    {
        Image im (Image::ARGB, 32, 32, true);
        if (i > 0)
        {
            Graphics g (im);
            g.setColour (colour (i));
            g.fillEllipse (3, 3, 26, 26);
        }
        PopupMenu::Item it (colourName (i));
        it.itemID = firstId + i;
        // la spunta coprirebbe il pallino: la scelta attuale si legge accanto al nome
        if (i == ticked) it.text << TR ("   (adesso)");
        if (i > 0) it.image = picture (im);
        m.addItem (std::move (it));
    }
}

void look::addIconItems (PopupMenu& m, int firstId, const Track& t)
{
    const auto sug = suggestIcon (t);
    m.addItem (firstId, TR ("Automatica, dal nome") + (sug.isNotEmpty() ? " (" + iconName (sug) + ")" : String()), true, t.icon.isEmpty());
    m.addItem (firstId + 1, TR ("Nessuna"), true, t.icon == "no");
    m.addSeparator();
    int k = 2;
    for (auto& i : icons)
    {
        PopupMenu::Item it (TR (i.name) + (t.icon == i.key ? TR ("   (adesso)") : ""));
        it.itemID = firstId + k++;
        it.image = picture (iconImage (i.key, col::text, 40));
        m.addItem (std::move (it));
    }
}

//==============================================================================
void SpeakerButton::paintButton (Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
    const float h = jmin (18.0f, (float) jmin (getWidth(), getHeight()) - 8.0f);
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (h * 1.15f, h);
    g.setColour (on ? ui::tintInk (findColour (buttonOnColourId)) : col::dim);
    const float x = r.getX(), y = r.getY();
    Path p;
    p.startNewSubPath (x, y + h * 0.33f);
    p.lineTo (x + h * 0.24f, y + h * 0.33f);
    p.lineTo (x + h * 0.55f, y + h * 0.06f);
    p.lineTo (x + h * 0.55f, y + h * 0.94f);
    p.lineTo (x + h * 0.24f, y + h * 0.67f);
    p.lineTo (x, y + h * 0.67f);
    p.closeSubPath();
    const PathStrokeType pen (jmax (1.4f, h * 0.09f), PathStrokeType::curved, PathStrokeType::rounded);
    g.strokePath (p, pen);
    if (on)
    {
        Path w;
        for (float k : { 0.22f, 0.42f }) w.addCentredArc (x + h * 0.6f, y + h * 0.5f, h * k, h * k, 0.0f, 0.75f, 2.39f, true);
        g.strokePath (w, pen);
    }
    else
    {
        Path cross;
        cross.startNewSubPath (x + h * 0.72f, y + h * 0.32f); cross.lineTo (x + h * 1.1f, y + h * 0.68f);
        cross.startNewSubPath (x + h * 1.1f, y + h * 0.32f);  cross.lineTo (x + h * 0.72f, y + h * 0.68f);
        g.strokePath (cross, pen);
    }
}

void RecLed::set (int s)
{
    const bool on = s != Empty || Time::getMillisecondCounter() / 400 % 2 == 0;
    if (s != state)
        setTooltip (s == Empty ? TR ("R \xc3\xa8 acceso ma non arriva nessun segnale: la traccia verrebbe vuota")
                  : s == Quiet ? TR ("Il segnale \xc3\xa8 arrivato, in questo momento c'\xc3\xa8 silenzio")
                  : s == Signal ? TR ("Arriva il segnale da registrare") : TR ("R spento: questa traccia non si registra"));
    if (s == state && on == lit) return;
    state = s; lit = on;
    repaint();
}

void RecLed::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (10.0f, 10.0f);
    const auto c = state == Signal ? col::red : state == Quiet ? col::red.withAlpha (0.35f)
                 : state == Empty && lit ? Colour (0xffffa31a) : Colours::transparentBlack;
    if ((state == Signal || (state == Empty && lit))) { g.setColour (c.withAlpha (0.3f)); g.fillEllipse (r.expanded (2.5f)); }
    g.setColour (c);
    g.fillEllipse (r);
    if (state == Off) return;
    g.setColour (col::dim.withAlpha (0.4f));
    g.drawEllipse (r, 1.0f);
}
