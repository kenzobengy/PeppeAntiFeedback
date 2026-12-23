#include "PluginFix.h"
#include "Lang.h"

using namespace juce;

static String platformName() { const auto p = PluginSlot::thisPlatform(); return p == "mac" ? "Mac" : p == "linux" ? "Linux" : "Windows"; }
static String otherPlatformName() { return PluginSlot::thisPlatform() == "mac" ? "Windows" : PluginSlot::thisPlatform() == "linux" ? TR ("Windows o Mac") : "Mac"; }

bool PluginFixPanel::anyProblem (AudioEngine& e, const Project& p, bool includeDisabled)
{
    for (size_t t = 0; t < p.tracks.size(); ++t)
        for (int s = 0; s < 4; ++s)
        {
            auto& ps = p.tracks[t].plugins[(size_t) s];
            if (ps.activeId().isEmpty() || (ps.disabled && ! includeDisabled)) continue;
            if (e.getPlugin ((int) t, s) == nullptr) return true;
        }
    return false;
}

PluginFixPanel::PluginFixPanel (AudioEngine& e, Project& p, std::function<void()> onChange) : engine (e), project (p), notify (std::move (onChange))
{
    title.setText (TR ("Plugin da sistemare"), dontSendNotification);
    title.setFont (FontOptions (19.0f, Font::bold));
    addAndMakeVisible (title);
    warning.setText (TR ("Alcuni plugin non si possono caricare su questo computer. Puoi provare un'altra versione "
                                       "(per esempio il VST3 al posto dell'AU del Mac) a tuo rischio: le impostazioni vengono riprese "
                                       "per nome, ma potrebbero non passare tutte. Dopo la prova decidi tu: tenerla, sostituire per sempre "
                                       "o tornare indietro. Lo stato originale resta salvato."), dontSendNotification);
    warning.setColour (Label::textColourId, col::orange);
    warning.setJustificationType (Justification::topLeft);
    addAndMakeVisible (warning);
    viewport.setViewedComponent (&holder, false);
    addAndMakeVisible (viewport);

    for (size_t t = 0; t < p.tracks.size(); ++t)
        for (int s = 0; s < 4; ++s)
        {
            auto& ps = p.tracks[t].plugins[(size_t) s];
            if (ps.activeId().isEmpty() || engine.getPlugin ((int) t, s) != nullptr) continue;
            auto it = std::make_unique<Item>();
            it->track = (int) t;
            it->slot = s;
            it->hasOther = engine.plugins.findOtherFormat (ps.id, it->other);
            if (! it->hasOther && ps.usesAlt()) it->hasOther = engine.plugins.findOtherFormat (ps.alt.id, it->other);
            const auto fmt = PluginHost::formatOf (ps.activeId());
            String why = fmt == "AudioUnit" && PluginSlot::thisPlatform() != "mac" ? TR ("solo Mac (AU)") : TR ("non installato qui");
            if (ps.disabled) why = TR ("lasciato disattivato");
            it->label = std::make_unique<Label>();
            it->label->setText (p.tracks[t].name + "  -  slot " + String (s + 1) + ":  " + ps.activeName() + "  (" + fmt + ", " + why + ")",
                                dontSendNotification);
            it->label->setFont (FontOptions (15.0f, Font::bold));
            it->action = std::make_unique<ComboBox>();
            if (it->hasOther) it->action->addItem (TR ("Prova la versione ") + it->other.pluginFormatName + TR (" installata (a tuo rischio)"), 1);
            it->action->addItem (TR ("Lascia disattivato (l'audio passa senza effetto)"), 2);
            it->action->addItem (TR ("Scegli un altro plugin come sostituto..."), 3);
            it->action->addItem (TR ("Lascia cos\xc3\xac"), 4);
            it->action->setSelectedId (it->hasOther ? 1 : (ps.disabled ? 4 : 2), dontSendNotification);
            auto* raw = it.get();
            it->action->onChange = [this, raw] {
                if (raw->action->getSelectedId() != 3) return;
                PopupMenu m;
                auto types = engine.plugins.known.getTypes();
                std::sort (types.begin(), types.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
                for (int i = 0; i < types.size(); ++i) m.addItem (i + 1, types[i].name + "  (" + types[i].manufacturerName + ", " + types[i].pluginFormatName + ")");
                if (types.isEmpty()) m.addItem (-1, TR ("Nessun plugin: cerca prima i plugin installati"), false);
                m.showMenuAsync (PopupMenu::Options().withTargetComponent (raw->action.get()), [raw, types] (int r) {
                    if (r <= 0 || r > types.size()) { raw->action->setSelectedId (raw->hasOther ? 1 : 2, dontSendNotification); return; }
                    raw->chosen = types[r - 1];
                    raw->hasChosen = true;
                    raw->action->changeItemText (3, TR ("Sostituto: ") + raw->chosen.name + " (" + raw->chosen.pluginFormatName + ")");
                    raw->action->setSelectedId (3, dontSendNotification);
                });
            };
            it->resultLabel = std::make_unique<Label>();
            it->resultLabel->setColour (Label::textColourId, col::dim);
            it->decision = std::make_unique<ComboBox>();
            it->decision->addItem (TR ("Tieni questa versione su ") + platformName() + TR (" (l'originale resta per il ") + otherPlatformName() + ")", 1);
            it->decision->addItem (TR ("Sostituisci per sempre l'originale"), 2);
            it->decision->addItem (TR ("Torna all'originale (slot disattivato, l'audio passa)"), 3);
            it->decision->setSelectedId (1, dontSendNotification);
            holder.addAndMakeVisible (*it->label);
            holder.addAndMakeVisible (*it->action);
            holder.addChildComponent (*it->resultLabel);
            holder.addChildComponent (*it->decision);
            items.push_back (std::move (it));
        }

    for (auto* b : { &bTry, &bConfirm, &bClose }) addAndMakeVisible (*b);
    bConfirm.setVisible (false);
    bTry.onClick = [this] { tryAll(); };
    bConfirm.onClick = [this] { confirm(); };
    bClose.onClick = [this] { close(); };
    setSize (860, jlimit (320, 700, 220 + (int) items.size() * 78));
}

void PluginFixPanel::tryAll()
{
    engine.stop();
    for (auto& it : items)
    {
        auto& ps = project.tracks[(size_t) it->track].plugins[(size_t) it->slot];
        const int a = it->action->getSelectedId();
        it->backupAlt = ps.alt;
        it->backupDisabled = ps.disabled;
        if (a == 2) { engine.unloadSlot (it->track, it->slot); ps.disabled = true; continue; }
        if (a == 4) continue;
        const PluginDescription* d = a == 1 && it->hasOther ? &it->other : a == 3 && it->hasChosen ? &it->chosen : nullptr;
        if (d == nullptr) continue;
        ps.alt.platform = PluginSlot::thisPlatform();
        ps.alt.id = PluginHost::idFor (*d);
        ps.alt.name = d->name;
        ps.alt.state = {};
        ps.disabled = false;
        String err;
        it->tried = true;
        if (engine.loadSlot (it->track, it->slot, err))
        {
            int n = 0;
            if (auto* inst = engine.getPlugin (it->track, it->slot)) n = PluginHost::applyParams (*inst, ps.params);
            it->result = d->name + " (" + d->pluginFormatName + TR (") caricato. Impostazioni riprese per nome: ") + String (n)
                         + TR (". Ascolta e decidi:");
        }
        else
        {
            it->result = TR ("Non si carica: ") + err + TR (". Torno all'originale.");
            ps.alt = it->backupAlt;
            ps.disabled = true;
            it->tried = false;
        }
    }
    engine.rebuild();
    stage2 = true;
    bool anyTried = false;
    for (auto& it : items)
    {
        it->action->setEnabled (false);
        it->resultLabel->setText (it->result, dontSendNotification);
        it->resultLabel->setVisible (it->result.isNotEmpty());
        it->decision->setVisible (it->tried);
        anyTried = anyTried || it->tried;
    }
    bTry.setVisible (false);
    bConfirm.setVisible (anyTried);
    if (notify) notify();
    resized();
}

void PluginFixPanel::confirm()
{
    engine.capturePluginStates();
    for (auto& it : items)
    {
        if (! it->tried) continue;
        auto& ps = project.tracks[(size_t) it->track].plugins[(size_t) it->slot];
        const int d = it->decision->getSelectedId();
        if (d == 2)
        {
            ps.id = ps.alt.id;
            ps.name = ps.alt.name;
            ps.state = ps.alt.state;
            ps.alt = {};
        }
        else if (d == 3)
        {
            engine.unloadSlot (it->track, it->slot);
            ps.alt = it->backupAlt;
            ps.disabled = true;
        }
    }
    engine.rebuild();
    if (notify) notify();
    close();
}

void PluginFixPanel::close()
{
    if (auto* dw = findParentComponentOfClass<DialogWindow>()) dw->exitModalState (0);
}

void PluginFixPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    title.setBounds (r.removeFromTop (30));
    warning.setBounds (r.removeFromTop (70));
    auto b = r.removeFromBottom (48);
    bClose.setBounds (b.removeFromRight (140).reduced (4));
    bTry.setBounds (b.removeFromRight (160).reduced (4));
    bConfirm.setBounds (b.removeFromRight (160).reduced (4));
    viewport.setBounds (r);
    const int w = viewport.getMaximumVisibleWidth();
    int y = 0;
    for (auto& it : items)
    {
        it->label->setBounds (0, y, w, 24); y += 26;
        it->action->setBounds (0, y, w - 10, 28); y += 32;
        if (stage2)
        {
            it->resultLabel->setBounds (0, y, w, 22); y += 24;
            if (it->tried) { it->decision->setBounds (0, y, w - 10, 28); y += 32; }
        }
        y += 10;
    }
    holder.setSize (w, y);
}
