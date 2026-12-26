#include "PluginChooser.h"
#include "OurPlugins.h"
#include "OurAmp.h"
#include "OurMidi.h"
#include "Lang.h"
#include <map>

using namespace juce;

static const char* catNames[] = { "Strumenti", "Ampli chitarra e basso", "EQ", "Dinamica", "Riverbero", "Delay", "Modulazione", "Distorsione", "Altro" };
static const char* viewNames[] = { "Preferiti", "Ultimi usati", "Tutti", "Categorie", "Produttori", "Nascosti" };

static String norm (const String& s) { return s.toLowerCase().retainCharacters ("abcdefghijklmnopqrstuvwxyz0123456789"); }

String PluginChooser::keyOf (const PluginDescription& d) { return norm (d.name) + "|" + norm (d.manufacturerName); }

void PluginChooser::addRecent (AudioEngine& engine, const PluginDescription& d)
{
    auto rec = StringArray::fromTokens (engine.settings().getValue ("plugin_recenti"), "\n", "");
    rec.removeString (keyOf (d));
    rec.insert (0, keyOf (d));
    while (rec.size() > 10) rec.remove (10);
    engine.settings().setValue ("plugin_recenti", rec.joinIntoString ("\n"));
}

void PluginChooser::show (AudioEngine& engine, bool instrumentsFirst, Component* centre,
                          std::function<void (const PluginDescription&)> onChosen, std::function<void()> onScan, const String& insteadOf)
{
    auto* pc = new PluginChooser (engine, instrumentsFirst, insteadOf);
    pc->bScan.setVisible (onScan != nullptr);
    pc->onChosen = std::move (onChosen);
    pc->onScan = std::move (onScan);
    DialogWindow::LaunchOptions o;
    o.content.setOwned (pc);
    o.dialogTitle = insteadOf.isEmpty() ? String (TR ("Scegli plugin")) : TR ("Scegli un sostituto per ") + insteadOf;
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.componentToCentreAround = centre;
    // aperta da una finestra che sta sempre davanti: deve stare davanti anche lei
    const auto* top = centre != nullptr ? centre->getTopLevelComponent() : nullptr;
    if (auto* dw = o.launchAsync(); dw != nullptr && top != nullptr && top->isAlwaysOnTop())
    {
        dw->setAlwaysOnTop (true);
        dw->toFront (true);
    }
}

PluginChooser::PluginChooser (AudioEngine& e, bool instrumentsFirst, const String& insteadOf) : engine (e)
{
    auto& st = engine.settings();
    favorites = StringArray::fromTokens (st.getValue ("plugin_preferiti"), "\n", "");
    recents = StringArray::fromTokens (st.getValue ("plugin_recenti"), "\n", "");
    hidden = StringArray::fromTokens (st.getValue ("plugin_nascosti"), "\n", "");
    myCats = StringArray::fromTokens (st.getValue ("plugin_categorie_mie"), "\n", "");
    myCats.removeEmptyStrings();
    favorites.removeEmptyStrings(); recents.removeEmptyStrings(); hidden.removeEmptyStrings();
    if (auto* o = JSON::parse (st.getValue ("plugin_categorie")).getDynamicObject())
        for (auto& p : o->getProperties()) catOverride[p.name.toString()] = p.value.toString();

    search.setTextToShowWhenEmpty (TR ("Cerca (es. rev, comp, kontakt)..."), col::dim);
    search.setFont (FontOptions (17.0f));
    search.setJustification (Justification::centredLeft);
    search.onTextChange = [this] { refilter(); resized(); };
    addAndMakeVisible (search);
    forMidi = instrumentsFirst;
    for (auto* b : { &bOurs, &bTheirs })
    {
        b->setClickingTogglesState (true); b->setRadioGroupId (901); b->setColour (TextButton::buttonOnColourId, col::accent);
        b->onClick = [this, b] { if (b->getToggleState()) { search.clear(); setSection (b == &bOurs); } };
        addAndMakeVisible (*b);
    }
    for (int i = 0; i < 6; ++i)
    {
        views[i].setButtonText (TR (viewNames[i]));
        views[i].setRadioGroupId (900);
        views[i].setClickingTogglesState (true);
        views[i].setColour (TextButton::buttonOnColourId, col::accent);
        views[i].onClick = [this, i] { if (views[i].getToggleState()) { view = i; group = {}; refilter(); resized(); } };
        addAndMakeVisible (views[i]);
    }
    groups.setModel (&groupModel);
    groups.setRowHeight (34);
    addChildComponent (groups);
    list.setModel (this);
    list.setRowHeight (40);
    addAndMakeVisible (list);
    hint.setColour (Label::textColourId, col::dim);
    hint.setFont (FontOptions (13.0f));
    addAndMakeVisible (hint);
    bInsert.onClick = [this] { choose (list.getSelectedRow()); };
    bScan.onClick = [this] {
        auto fn = onScan;
        if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0);
        if (fn) fn();
    };
    bCancel.onClick = [this] { if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0); };
    bNewCat.onClick = [this] { newCategory ({}); };
    addChildComponent (bNewCat);
    for (auto* b : { &bInsert, &bScan, &bCancel }) addAndMakeVisible (*b);

    buildEntries();
    // tracce MIDI: si parte dagli strumenti; senza preferiti si parte da "Tutti"
    if (instrumentsFirst) { view = 3; group = catNames[0]; }
    else if (insteadOf.isNotEmpty())
    {
        // la categoria del plugin che manca (quella scelta da te, se c'e, altrimenti dal nome)
        PluginDescription d;
        d.name = insteadOf;
        String cat = categoryOf (d);
        for (auto& [k, c] : catOverride) if (k.startsWith (norm (insteadOf) + "|")) cat = c;
        bool any = false;
        for (auto& en : all) any = any || (en.category == cat && ! hidden.contains (en.key));
        view = 2;
        if (any && cat != catNames[8]) { view = 3; group = cat; }
    }
    else view = favorites.isEmpty() ? 2 : 0;
    views[view].setToggleState (true, dontSendNotification);
    // si riparte dalla sezione usata l'ultima volta; per sostituire un plugin mancante, da quelli del computer
    setSection (insteadOf.isEmpty() && st.getValue ("plugin_sezione", "palco") == "palco");
    setSize (860, 620);
}

String PluginChooser::categoryOf (const PluginDescription& d) const
{
    auto it = catOverride.find (keyOf (d));
    if (it != catOverride.end()) return it->second;
    if (d.isInstrument) return catNames[0];
    const auto c = (d.category + " " + d.name).toLowerCase();
    if (isAmp (d)) return catNames[1];
    if (c.contains ("reverb") || c.contains ("verb") || c.contains ("room") || c.contains ("hall")) return catNames[4];
    if (c.contains ("delay") || c.contains ("echo")) return catNames[5];
    if (c.contains ("dynamic") || c.contains ("comp") || c.contains ("limit") || c.contains ("gate") || c.contains ("expander")) return catNames[3];
    if (c.contains ("eq") || c.contains ("filter")) return catNames[2];
    if (c.contains ("modulation") || c.contains ("chorus") || c.contains ("flang") || c.contains ("phaser") || c.contains ("trem")) return catNames[6];
    if (c.contains ("distortion") || c.contains ("drive") || c.contains ("amp") || c.contains ("fuzz") || c.contains ("satur")) return catNames[7];
    return catNames[8];
}

// simulatori di amplificatore: i nomi piu diffusi, oppure la parola "amp" da sola
bool PluginChooser::isAmp (const PluginDescription& d)
{
    const auto n = d.name.toLowerCase(), all = n + " " + d.manufacturerName.toLowerCase();
    for (auto* k : { "guitar rig", "guitarrig", "amplitube", "neural amp", "neuralamp", "gateway", "peppeamp", "tonex", "th-u", "bias amp", "bias fx", "bias_", "helix native",
                     "neural dsp", "archetype", "amp room", "amproom", "ampire", "amplifier", "gtr amp", "pod farm", "revalver", "recabinet", "emissary", "nadir",
                     "darkglass", "ampeg", "svt", "bassrig", "bass rig", "s-gear", "lepou", "ignite amps", "cabinet", "genome", "nembrini" })
        if (all.contains (k)) return true;
    for (auto& w : StringArray::fromTokens (n, " .-_/()0123456789", "")) if (w == "nam" || w == "amp" || w == "amps" || w == "ampsim") return true;
    return false;
}

StringArray PluginChooser::categories() const
{
    StringArray r;
    for (auto* c : catNames) r.add (c);
    for (auto& c : myCats) r.insert (r.size() - 1, c);        // le tue prima di "Altro"
    return r;
}

void PluginChooser::newCategory (const String& forKey)
{
    auto* aw = new AlertWindow (TR ("Nuova categoria"), TR ("Nome della categoria:"), MessageBoxIconType::NoIcon, this);
    aw->addTextEditor ("n", "");
    aw->addButton (TR ("Crea"), 1, KeyPress (KeyPress::returnKey));
    aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
    aw->enterModalState (true, ModalCallbackFunction::create ([sp = SafePointer<PluginChooser> (this), aw, forKey] (int r) {
        const auto n = aw->getTextEditorContents ("n").replaceCharacters ("\r\n", "  ").trim();
        if (r != 1 || n.isEmpty() || sp == nullptr) return;
        String use = n;
        bool exists = false;
        for (auto& c : sp->categories()) if (c.equalsIgnoreCase (n)) { use = c; exists = true; }
        if (! exists) sp->myCats.add (n);
        if (forKey.isNotEmpty()) sp->catOverride[forKey] = use;
        else sp->group = use;
        sp->saveSettings();
        sp->buildEntries();
        sp->refilter();
    }), true);
}

// tasto destro su una categoria creata da te
void PluginChooser::groupMenu (const String& name)
{
    PopupMenu m;
    m.addSectionHeader (name);
    const bool mine = myCats.contains (name);
    m.addItem (1, mine ? TR ("Rinomina...") : TR ("Rinomina... (solo le tue categorie)"), mine);
    m.addItem (2, TR ("Elimina (i plugin tornano nella categoria di partenza)"), mine);
    m.addSeparator();
    m.addItem (3, TR ("Nuova categoria..."));
    m.showMenuAsync (PopupMenu::Options(), [sp = SafePointer<PluginChooser> (this), name] (int r) {
        if (sp == nullptr || r == 0) return;
        if (r == 3) { sp->newCategory ({}); return; }
        auto change = [sp, name] (const String& to) {
            if (sp == nullptr) return;
            auto& o = sp->catOverride;
            if (to.isEmpty()) { sp->myCats.removeString (name); for (auto it = o.begin(); it != o.end();) it = it->second == name ? o.erase (it) : std::next (it); }
            else { sp->myCats.set (sp->myCats.indexOf (name), to); for (auto& [k, v] : o) if (v == name) v = to; }
            sp->group = to;
            sp->saveSettings();
            sp->buildEntries();
            sp->refilter();
        };
        if (r == 2) { change ({}); return; }
        auto* aw = new AlertWindow (TR ("Categoria"), TR ("Nuovo nome:"), MessageBoxIconType::NoIcon, sp.getComponent());
        aw->addTextEditor ("n", name);
        aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        aw->addButton (TR ("Annulla"), 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([sp, aw, change] (int res) {
            const auto n = aw->getTextEditorContents ("n").trim();
            if (res == 1 && n.isNotEmpty() && sp != nullptr && ! sp->categories().contains (n, true)) change (n);
        }), true);
    });
}

void PluginChooser::buildEntries()
{
    all.clear();
    std::map<String, PluginDescription> best;
    for (auto& d : engine.plugins.known.getTypes())
    {
        const auto k = keyOf (d);
        auto it = best.find (k);
        // stesso plugin in piu formati: si tiene il VST3
        if (it == best.end() || (d.pluginFormatName == "VST3" && it->second.pluginFormatName != "VST3")) best[k] = d;
    }
    for (auto& [k, d] : best) all.push_back ({ d, k, categoryOf (d), isOurs (d) });
    for (int i = 0; i < OurPlugin::numKinds; ++i) { const auto d = OurPlugin::describe ((OurPlugin::Kind) i); all.push_back ({ d, keyOf (d), categoryOf (d), true }); }
   #if ! PALCO_STUDIO_FREE
    { const auto d = OurAmp::describe(); all.push_back ({ d, keyOf (d), categoryOf (d), true }); }
    // note e strumento: solo sulle tracce MIDI, altrove non avrebbero niente da suonare
    if (forMidi)
    {
        { const auto d = OurSf2::describe(); all.push_back ({ d, keyOf (d), catNames[0], true }); }
        for (int i = 0; i < OurMidi::numKinds; ++i) { const auto d = OurMidi::describe ((OurMidi::Kind) i); all.push_back ({ d, keyOf (d), "MIDI", true }); }
    }
   #endif
    std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.desc.name.compareIgnoreCase (b.desc.name) < 0; });
    int mine = 0, theirs = 0;
    for (auto& e : all) { if (e.ours) ++mine; else if (! hidden.contains (e.key)) ++theirs; }
    bOurs.setButtonText ("PalcoDaw  (" + String (mine) + ")");
    bTheirs.setButtonText (TR ("Plugin del computer") + "  (" + String (theirs) + ")");
}

// i nostri: quelli interni, piu Peppe AntiFeedback e Peppe Amp quando sono installati
bool PluginChooser::isOurs (const PluginDescription& d)
{
    const auto n = norm (d.name);
    return OurPlugin::isOurs (d) || (norm (d.manufacturerName) == "giuseppemadonia" && (n == "peppeantifeedback" || n == "peppeamp"));
}

void PluginChooser::setSection (bool o)
{
    ours = o;
    bOurs.setToggleState (o, dontSendNotification); bTheirs.setToggleState (! o, dontSendNotification);
    engine.settings().setValue ("plugin_sezione", o ? "palco" : "computer");
    refilter();
    resized();
}

int PluginChooser::firstRow() const { for (int i = 0; i < (int) shown.size(); ++i) if (shown[(size_t) i].key.isNotEmpty()) return i; return -1; }

void PluginChooser::refilter()
{
    shown.clear();
    const auto q = search.getText().trim().toLowerCase();
    hint.setText (ours ? TR ("Doppio clic per inserire.")
                       : TR ("Doppio clic per inserire. Stellina = preferito. Tasto destro o tocco lungo: categoria, nascondi."), dontSendNotification);
    auto title = [this] (const String& t) { Entry e; e.desc.name = t; shown.push_back (e); };
    auto fits = [&q] (const Entry& e) { return q.isEmpty() || (e.desc.name + " " + e.desc.manufacturerName + " " + e.category + " " + TR (e.category.toRawUTF8())).toLowerCase().contains (q); };
    // cercando si guarda dappertutto, sempre con le due sezioni separate
    if (q.isNotEmpty())
    {
        for (int k = 0; k < 2; ++k)
        {
            const bool mine = k == 0; bool first = true;                       // i nostri per primi: sono pochi e resterebbero in fondo
            for (auto& e : all) if (e.ours == mine && fits (e) && ! hidden.contains (e.key)) { if (first) title (mine ? String ("PalcoDaw") : String (TR ("Plugin del computer"))); first = false; shown.push_back (e); }
        }
        list.updateContent(); list.repaint();
        if (const int r = firstRow(); r >= 0) list.selectRow (r);
        return;
    }
    if (ours)
    {
        const std::pair<const char*, const char*> parts[] = { { "Strumenti", "Strumenti" }, { "MIDI", "MIDI" }, { "Effetti", "" } };
        for (auto& [name, cat] : parts)
        {
            bool first = true;
            for (auto& e : all)
            {
                const bool special = e.desc.isInstrument || e.category == "MIDI";
                if (! e.ours || (cat[0] == 0 ? special : ! (String (cat) == "MIDI" ? e.category == "MIDI" : e.desc.isInstrument))) continue;
                if (first) title (TR (name)); first = false; shown.push_back (e);
            }
        }
        list.updateContent(); list.repaint();
        if (const int r = firstRow(); r >= 0) list.selectRow (r);
        return;
    }
    // elenco di sinistra (categorie o produttori)
    if (view == 3 || view == 4)
    {
        StringArray items;
        if (view == 3) items = categories();
        else
        {
            for (auto& e : all) if (! e.ours && ! hidden.contains (e.key)) items.addIfNotAlreadyThere (e.desc.manufacturerName.isEmpty() ? TR ("(sconosciuto)") : e.desc.manufacturerName);
            items.sortNatural();
        }
        groupModel.items = items;
        groups.updateContent();
        if (group.isEmpty() && items.size() > 0) group = items[0];
        groups.selectRow (items.indexOf (group), true, true);
    }
    for (auto& e : all)
    {
        if (e.ours) continue;
        const bool isHidden = hidden.contains (e.key);
        if (view == 5 ? ! isHidden : isHidden) continue;
        if (view == 0 && ! favorites.contains (e.key)) continue;
        if (view == 1 && ! recents.contains (e.key)) continue;
        if (view == 3 && e.category != group) continue;
        if (view == 4 && (e.desc.manufacturerName.isEmpty() ? String (TR ("(sconosciuto)")) : e.desc.manufacturerName) != group) continue;
        shown.push_back (e);
    }
    if (view == 1)
        std::sort (shown.begin(), shown.end(), [this] (auto& a, auto& b) { return recents.indexOf (a.key) < recents.indexOf (b.key); });
    list.updateContent();
    list.repaint();
    if (! shown.empty()) list.selectRow (0);
}

static String niceName (const String& n) { return n == "PeppeAmp" ? String ("Peppe Amp") : n == "PeppeAntiFeedback" ? String ("Peppe AntiFeedback") : n; }

void PluginChooser::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) shown.size()) return;
    auto& e = shown[(size_t) row];
    if (e.key.isEmpty())
    {
        g.setColour (col::accent); g.setFont (FontOptions (14.0f, Font::bold)); g.drawText (e.desc.name, 12, 6, w - 24, h - 8, Justification::bottomLeft, true);
        g.setColour (col::line (0.14f)); g.fillRect (12, h - 1, w - 24, 1);
        return;
    }
    if (selected) g.fillAll (col::accent.withAlpha (0.45f));
    const bool fav = favorites.contains (e.key);
    if (! e.ours)
    {
    g.setColour (fav ? col::orange : col::dim.withAlpha (0.5f));
    g.setFont (FontOptions (22.0f));
    g.drawText (fav ? String::fromUTF8 ("\xe2\x98\x85") : String::fromUTF8 ("\xe2\x98\x86"), 6, 0, 30, h, Justification::centred);
    }
    g.setColour (col::text);
    g.setFont (FontOptions (16.0f, Font::bold));
    g.drawText (e.ours ? TR (niceName (e.desc.name).toRawUTF8()) : e.desc.name, e.ours ? 20 : 42, 0, w / 2, h, Justification::centredLeft, true);
    g.setColour (col::dim);
    g.setFont (FontOptions (13.0f));
    if (e.ours) { g.drawText (OurPlugin::isOurs (e.desc) ? TR (e.category.toRawUTF8()) : (norm (e.desc.name) == "peppeantifeedback" ? String ("Anti-Larsen") : TR (e.category.toRawUTF8())) + "   " + e.desc.pluginFormatName, w / 2, 0, w / 2 - 16, h, Justification::centredRight, true); return; }
    g.drawText (e.desc.manufacturerName + "   " + TR (e.category.toRawUTF8()) + "   " + e.desc.pluginFormatName, w / 2, 0, w / 2 - 10, h, Justification::centredRight, true);
}

void PluginChooser::listBoxItemClicked (int row, const MouseEvent& e)
{
    if (row < 0 || row >= (int) shown.size() || shown[(size_t) row].key.isEmpty() || shown[(size_t) row].ours) return;
    if (e.mods.isPopupMenu() || e.getLengthOfMousePress() > 600) { entryMenu (row); return; }
    if (e.x < 40)
    {
        // stellina: preferito si/no
        auto k = shown[(size_t) row].key;
        if (favorites.contains (k)) favorites.removeString (k); else favorites.add (k);
        saveSettings();
        list.repaintRow (row);
    }
}

void PluginChooser::listBoxItemDoubleClicked (int row, const MouseEvent&) { choose (row); }

void PluginChooser::choose (int row)
{
    if (row < 0 || row >= (int) shown.size() || shown[(size_t) row].key.isEmpty()) return;
    auto d = shown[(size_t) row].desc;
    addRecent (engine, d);
    auto fn = onChosen;
    if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0);
    if (fn) fn (d);
}

void PluginChooser::entryMenu (int row)
{
    auto e = shown[(size_t) row];
    PopupMenu m, cats;
    m.addSectionHeader (e.desc.name);
    const auto names = categories();
    for (int i = 0; i < names.size(); ++i) cats.addItem (100 + i, TR (names[i].toRawUTF8()), true, e.category == names[i]);
    cats.addSeparator();
    cats.addItem (3, TR ("Nuova categoria..."));
    m.addSubMenu (TR ("Sposta in categoria"), cats);
    m.addItem (1, favorites.contains (e.key) ? TR ("Togli dai preferiti") : TR ("Aggiungi ai preferiti"));
    m.addItem (2, hidden.contains (e.key) ? TR ("Mostra di nuovo") : TR ("Nascondi questo plugin"));
    m.showMenuAsync (PopupMenu::Options(), [this, e, names] (int r) {
        if (r == 3) { newCategory (e.key); return; }
        if (r == 1) { if (favorites.contains (e.key)) favorites.removeString (e.key); else favorites.add (e.key); }
        else if (r == 2) { if (hidden.contains (e.key)) hidden.removeString (e.key); else hidden.add (e.key); }
        else if (r >= 100) catOverride[e.key] = names[r - 100];
        else return;
        saveSettings();
        buildEntries();
        refilter();
    });
}

void PluginChooser::saveSettings()
{
    auto& st = engine.settings();
    st.setValue ("plugin_preferiti", favorites.joinIntoString ("\n"));
    st.setValue ("plugin_nascosti", hidden.joinIntoString ("\n"));
    st.setValue ("plugin_categorie_mie", myCats.joinIntoString ("\n"));
    auto* o = new DynamicObject();
    for (auto& [k, v] : catOverride) o->setProperty (k, v);
    st.setValue ("plugin_categorie", JSON::toString (var (o), true));
    st.saveIfNeeded();
}

void PluginChooser::resized()
{
    auto r = getLocalBounds().reduced (12);
    search.setBounds (r.removeFromTop (38));
    r.removeFromTop (8);
    auto sr = r.removeFromTop (44);
    bOurs.setBounds (sr.removeFromLeft (sr.getWidth() / 2).reduced (2, 0)); bTheirs.setBounds (sr.reduced (2, 0));
    r.removeFromTop (8);
    const bool plain = ours || search.getText().trim().isNotEmpty();
    for (auto& b : views) b.setVisible (! plain);
    if (! plain)
    {
        auto vr = r.removeFromTop (36);
        const int vw = vr.getWidth() / 6;
        for (auto& b : views) b.setBounds (vr.removeFromLeft (vw).reduced (2, 0));
        r.removeFromTop (8);
    }
    auto bottom = r.removeFromBottom (44);
    bCancel.setBounds (bottom.removeFromRight (120).reduced (2));
    bInsert.setBounds (bottom.removeFromRight (140).reduced (2));
    bScan.setBounds (bottom.removeFromLeft (220).reduced (2));
    hint.setBounds (r.removeFromBottom (22));
    const bool side = ! plain && (view == 3 || view == 4);
    groups.setVisible (side);
    bNewCat.setVisible (side && view == 3);
    if (side)
    {
        auto g = r.removeFromLeft (210);
        if (view == 3) bNewCat.setBounds (g.removeFromBottom (36).reduced (0, 3));
        groups.setBounds (g.reduced (0, 2));
    }
    list.setBounds (r.reduced (side ? 6 : 0, 2));
}
