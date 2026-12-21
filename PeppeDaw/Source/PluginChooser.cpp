#include "PluginChooser.h"
#include <map>

using namespace juce;

static const char* catNames[] = { "Strumenti", "EQ", "Dinamica", "Riverbero", "Delay", "Modulazione", "Distorsione", "Altro" };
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
                          std::function<void (const PluginDescription&)> onChosen, std::function<void()> onScan)
{
    auto* pc = new PluginChooser (engine, instrumentsFirst);
    pc->onChosen = std::move (onChosen);
    pc->onScan = std::move (onScan);
    DialogWindow::LaunchOptions o;
    o.content.setOwned (pc);
    o.dialogTitle = "Scegli plugin";
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.componentToCentreAround = centre;
    o.launchAsync();
}

PluginChooser::PluginChooser (AudioEngine& e, bool instrumentsFirst) : engine (e)
{
    auto& st = engine.settings();
    favorites = StringArray::fromTokens (st.getValue ("plugin_preferiti"), "\n", "");
    recents = StringArray::fromTokens (st.getValue ("plugin_recenti"), "\n", "");
    hidden = StringArray::fromTokens (st.getValue ("plugin_nascosti"), "\n", "");
    favorites.removeEmptyStrings(); recents.removeEmptyStrings(); hidden.removeEmptyStrings();
    if (auto* o = JSON::parse (st.getValue ("plugin_categorie")).getDynamicObject())
        for (auto& p : o->getProperties()) catOverride[p.name.toString()] = p.value.toString();

    search.setTextToShowWhenEmpty ("Cerca (es. rev, comp, kontakt)...", col::dim);
    search.setFont (FontOptions (17.0f));
    search.onTextChange = [this] { refilter(); };
    addAndMakeVisible (search);
    for (int i = 0; i < 6; ++i)
    {
        views[i].setButtonText (viewNames[i]);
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
    hint.setText (String::fromUTF8 ("Doppio clic per inserire. Stellina = preferito. Tasto destro o tocco lungo: categoria, nascondi."), dontSendNotification);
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
    for (auto* b : { &bInsert, &bScan, &bCancel }) addAndMakeVisible (*b);

    buildEntries();
    // tracce MIDI: si parte dagli strumenti; senza preferiti si parte da "Tutti"
    if (instrumentsFirst) { view = 3; group = catNames[0]; }
    else view = favorites.isEmpty() ? 2 : 0;
    views[view].setToggleState (true, dontSendNotification);
    refilter();
    setSize (860, 620);
}

String PluginChooser::categoryOf (const PluginDescription& d) const
{
    auto it = catOverride.find (keyOf (d));
    if (it != catOverride.end()) return it->second;
    if (d.isInstrument) return catNames[0];
    const auto c = (d.category + " " + d.name).toLowerCase();
    if (c.contains ("reverb") || c.contains ("verb") || c.contains ("room") || c.contains ("hall")) return catNames[3];
    if (c.contains ("delay") || c.contains ("echo")) return catNames[4];
    if (c.contains ("dynamic") || c.contains ("comp") || c.contains ("limit") || c.contains ("gate") || c.contains ("expander")) return catNames[2];
    if (c.contains ("eq") || c.contains ("filter")) return catNames[1];
    if (c.contains ("modulation") || c.contains ("chorus") || c.contains ("flang") || c.contains ("phaser") || c.contains ("trem")) return catNames[5];
    if (c.contains ("distortion") || c.contains ("drive") || c.contains ("amp") || c.contains ("fuzz") || c.contains ("satur")) return catNames[6];
    return catNames[7];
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
    for (auto& [k, d] : best) all.push_back ({ d, k, categoryOf (d) });
    std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return a.desc.name.compareIgnoreCase (b.desc.name) < 0; });
}

void PluginChooser::refilter()
{
    shown.clear();
    const auto q = search.getText().trim().toLowerCase();
    // elenco di sinistra (categorie o produttori)
    if (view == 3 || view == 4)
    {
        StringArray items;
        if (view == 3) for (auto* c : catNames) items.add (c);
        else
        {
            for (auto& e : all) if (! hidden.contains (e.key)) items.addIfNotAlreadyThere (e.desc.manufacturerName.isEmpty() ? "(sconosciuto)" : e.desc.manufacturerName);
            items.sortNatural();
        }
        groupModel.items = items;
        groups.updateContent();
        if (group.isEmpty() && items.size() > 0) group = items[0];
        groups.selectRow (items.indexOf (group), true, true);
    }
    for (auto& e : all)
    {
        const bool isHidden = hidden.contains (e.key);
        if (view == 5 ? ! isHidden : isHidden) continue;
        if (q.isNotEmpty() && ! (e.desc.name + " " + e.desc.manufacturerName + " " + e.category).toLowerCase().contains (q)) continue;
        if (view == 0 && ! favorites.contains (e.key)) continue;
        if (view == 1 && ! recents.contains (e.key)) continue;
        if (view == 3 && e.category != group) continue;
        if (view == 4 && (e.desc.manufacturerName.isEmpty() ? String ("(sconosciuto)") : e.desc.manufacturerName) != group) continue;
        shown.push_back (e);
    }
    if (view == 1)
        std::sort (shown.begin(), shown.end(), [this] (auto& a, auto& b) { return recents.indexOf (a.key) < recents.indexOf (b.key); });
    list.updateContent();
    list.repaint();
    if (! shown.empty()) list.selectRow (0);
}

void PluginChooser::paintListBoxItem (int row, Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) shown.size()) return;
    auto& e = shown[(size_t) row];
    if (selected) g.fillAll (col::accent.withAlpha (0.45f));
    const bool fav = favorites.contains (e.key);
    g.setColour (fav ? col::orange : col::dim.withAlpha (0.5f));
    g.setFont (FontOptions (22.0f));
    g.drawText (fav ? String::fromUTF8 ("\xe2\x98\x85") : String::fromUTF8 ("\xe2\x98\x86"), 6, 0, 30, h, Justification::centred);
    g.setColour (col::text);
    g.setFont (FontOptions (16.0f, Font::bold));
    g.drawText (e.desc.name, 42, 0, w / 2, h, Justification::centredLeft, true);
    g.setColour (col::dim);
    g.setFont (FontOptions (13.0f));
    g.drawText (e.desc.manufacturerName + "   " + e.category + "   " + e.desc.pluginFormatName, w / 2, 0, w / 2 - 10, h, Justification::centredRight, true);
}

void PluginChooser::listBoxItemClicked (int row, const MouseEvent& e)
{
    if (row < 0 || row >= (int) shown.size()) return;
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
    if (row < 0 || row >= (int) shown.size()) return;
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
    for (int i = 0; i < 8; ++i) cats.addItem (100 + i, catNames[i], true, e.category == catNames[i]);
    m.addSubMenu ("Sposta in categoria", cats);
    m.addItem (1, favorites.contains (e.key) ? "Togli dai preferiti" : "Aggiungi ai preferiti");
    m.addItem (2, hidden.contains (e.key) ? "Mostra di nuovo" : "Nascondi questo plugin");
    m.showMenuAsync (PopupMenu::Options(), [this, e] (int r) {
        if (r == 1) { if (favorites.contains (e.key)) favorites.removeString (e.key); else favorites.add (e.key); }
        else if (r == 2) { if (hidden.contains (e.key)) hidden.removeString (e.key); else hidden.add (e.key); }
        else if (r >= 100) catOverride[e.key] = catNames[r - 100];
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
    auto vr = r.removeFromTop (36);
    const int vw = vr.getWidth() / 6;
    for (auto& b : views) b.setBounds (vr.removeFromLeft (vw).reduced (2, 0));
    r.removeFromTop (8);
    auto bottom = r.removeFromBottom (44);
    bCancel.setBounds (bottom.removeFromRight (120).reduced (2));
    bInsert.setBounds (bottom.removeFromRight (140).reduced (2));
    bScan.setBounds (bottom.removeFromLeft (220).reduced (2));
    hint.setBounds (r.removeFromBottom (22));
    const bool side = view == 3 || view == 4;
    groups.setVisible (side);
    if (side) groups.setBounds (r.removeFromLeft (200).reduced (0, 2));
    list.setBounds (r.reduced (side ? 6 : 0, 2));
}
