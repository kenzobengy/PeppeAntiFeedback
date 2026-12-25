#include "PluginFix.h"
#include "Lang.h"
#include "PluginChooser.h"

using namespace juce;

static String platformName() { const auto p = PluginSlot::thisPlatform(); return p == "mac" ? "Mac" : p == "linux" ? "Linux" : "Windows"; }
static String otherPlatformName() { return PluginSlot::thisPlatform() == "mac" ? "Windows" : PluginSlot::thisPlatform() == "linux" ? TR ("Windows o Mac") : "Mac"; }

bool PluginFixPanel::anyProblem (AudioEngine& e, const Project& p, bool includeDisabled)
{
    for (size_t t = 0; t < p.tracks.size(); ++t)
        for (int s = 0; s < kSlots; ++s)
        {
            auto& ps = p.tracks[t].plugins[(size_t) s];
            if (ps.activeId().isEmpty() || (ps.disabled && ! includeDisabled)) continue;
            if (! p.isOff (p.tracks[t]) && e.getPlugin ((int) t, s) == nullptr) return true;
        }
    return false;
}

// lo slot di questa voce: se le tracce sono cambiate si cerca di nuovo; nullptr = non c'e piu
PluginSlot* PluginFixPanel::locate (Item& it)
{
    auto good = [&] (int t, int s) { return t < (int) project.tracks.size() && project.tracks[(size_t) t].name == it.trackName
                                            && project.tracks[(size_t) t].plugins[(size_t) s].id == it.origId; };
    if (! good (it.track, it.slot))
    {
        int ft = -1, fs = -1;
        for (int t = 0; t < (int) project.tracks.size() && ft < 0; ++t)
            for (int s = 0; s < kSlots && ft < 0; ++s) if (good (t, s)) { ft = t; fs = s; }
        if (ft < 0) return nullptr;
        it.track = ft; it.slot = fs;
    }
    return &project.tracks[(size_t) it.track].plugins[(size_t) it.slot];
}

PluginFixPanel::PluginFixPanel (AudioEngine& e, Project& p, std::function<void()> onChange, std::function<void (int, int)> openEd, std::function<void (int)> closeEd)
    : engine (e), project (p), notify (std::move (onChange)), openEditor (std::move (openEd)), closeEditors (std::move (closeEd))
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
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    for (size_t t = 0; t < p.tracks.size(); ++t)
        for (int s = 0; s < kSlots; ++s)
        {
            auto& ps = p.tracks[t].plugins[(size_t) s];
            if (ps.activeId().isEmpty() || project.isOff (project.tracks[t]) || engine.getPlugin ((int) t, s) != nullptr) continue;
            auto it = std::make_unique<Item>();
            it->track = (int) t;
            it->slot = s;
            it->origId = ps.id;
            it->trackName = p.tracks[t].name;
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
            const bool instrument = p.tracks[t].midi && s == 0;
            const auto missing = ps.activeName();
            it->action->onChange = [this, raw, instrument, missing] {
                const int id = raw->action->getSelectedId();
                if (id != 5 && (id != 3 || raw->hasChosen)) return;
                // finche non scegli resta quello di prima (cosi Annulla non lascia una scelta a meta)
                raw->action->setSelectedId (raw->hasChosen ? 3 : raw->hasOther ? 1 : 2, dontSendNotification);
                if (engine.plugins.known.getNumTypes() == 0)
                {
                    AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"), TR ("Nessun plugin: cerca prima i plugin installati"));
                    return;
                }
                auto sp = Component::SafePointer<PluginFixPanel> (this);
                PluginChooser::show (engine, instrument, this, [sp, raw] (const PluginDescription& d) {
                    if (sp == nullptr) return;
                    if (! raw->hasChosen) raw->action->addItem (TR ("Cambia sostituto..."), 5);
                    raw->chosen = d;
                    raw->hasChosen = true;
                    raw->action->changeItemText (3, TR ("Sostituto: ") + d.name + " (" + d.pluginFormatName + ")");
                    raw->action->setSelectedId (3, dontSendNotification);
                }, nullptr, missing);
            };
            it->resultLabel = std::make_unique<Label>();
            it->resultLabel->setColour (Label::textColourId, col::dim);
            it->decision = std::make_unique<ComboBox>();
            it->decision->addItem (TR ("Tieni questa versione su ") + platformName() + TR (" (l'originale resta per il ") + otherPlatformName() + ")", 1);
            it->decision->addItem (TR ("Sostituisci per sempre l'originale"), 2);
            it->decision->addItem (TR ("Torna all'originale (slot disattivato, l'audio passa)"), 3);
            it->decision->setSelectedId (1, dontSendNotification);
            it->open = std::make_unique<TextButton> (TR ("Apri"));
            it->open->setTooltip (TR ("Apre la finestra del plugin"));
            it->open->onClick = [this, raw] { if (locate (*raw) != nullptr && openEditor) openEditor (raw->track, raw->slot); };
            holder.addChildComponent (*it->open);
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
    if (engine.isRecording())
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"), TR ("Prima ferma la registrazione."));
        return;
    }
    engine.stop();
    for (auto& it : items)
    {
        auto* found = locate (*it);
        if (found == nullptr) { it->result = TR ("Questo plugin non c'\xc3\xa8 pi\xc3\xb9 nel progetto."); continue; }
        auto& ps = *found;
        const int a = it->action->getSelectedId();
        it->backupAlt = ps.alt;
        it->backupDisabled = ps.disabled;
        if (a == 2) { if (closeEditors) closeEditors (it->track); engine.unloadSlot (it->track, it->slot); ps.disabled = true; continue; }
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
        it->open->setVisible (it->tried);
        anyTried = anyTried || it->tried;
    }
    if (anyTried)
        warning.setText (TR ("Ora prova con calma: questa finestra non blocca il programma. Premi PLAY, apri i plugin con il pulsante Apri e ascolta. "
                             "Quando hai deciso, scegli qui sotto e premi Conferma. L'originale resta salvato finch\xc3\xa9 non scegli di sostituirlo per sempre."), dontSendNotification);
    bTry.setVisible (false);
    bConfirm.setVisible (anyTried);
    if (notify) notify();
    resized();
}

void PluginFixPanel::confirm()
{
    if (engine.isRecording())
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, TR ("Plugin"), TR ("Prima ferma la registrazione."));
        return;
    }
    engine.stop();
    engine.capturePluginStates();
    for (auto& it : items)
    {
        if (! it->tried) continue;
        auto* found = locate (*it);
        if (found == nullptr || ! found->usesAlt()) continue;      // tolto o cambiato durante la prova
        auto& ps = *found;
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
            if (closeEditors) closeEditors (it->track);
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
    if (onClose) onClose();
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
            if (it->tried) { it->decision->setBounds (0, y, w - 120, 28); it->open->setBounds (w - 114, y, 104, 28); y += 32; }
        }
        y += 10;
    }
    holder.setSize (w, y);
}
