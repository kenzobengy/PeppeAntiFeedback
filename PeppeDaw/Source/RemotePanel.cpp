#include "RemotePanel.h"
#include "WifiInfo.h"
#include "Diag.h"
#include "BinaryData.h"
#include "../ThirdParty/qrcodegen/qrcodegen.hpp"

using namespace juce;

RemoteManager::RemoteManager (AudioEngine& e) : engine (e)
{
    loadWifi();
    server.page = String::fromUTF8 (BinaryData::telecomando_html, BinaryData::telecomando_htmlSize).replace ("%VERSIONE%", DAW_VERSION_TEXT)
                      .replace ("%COLORI%", look::coloursForRemote()).replace ("%ICONE%", look::iconsForRemote());
    server.onMessage = [this] (int c, const var& v) { message (c, v); };
    server.onClient = [this] (int c, bool on) {
        Diag::log (String ("Telecomando ") + String (c) + (on ? " collegato" : " scollegato"));
        if (on) lastState.clear();               // manda subito lo stato al nuovo arrivato
        else subs.erase (c);
    };
}

RemoteManager::~RemoteManager()
{
    if (window != nullptr) delete window.getComponent();
    server.stop();
}

void RemoteManager::setView (ProjectView* v)
{
    view = v;
    subs.clear();
    lastState.clear();
}

String RemoteManager::pin() const
{
    auto p = engine.settings().getValue ("telecomando_pin");
    if (p.length() != 6)
    {
        p = String (Random::getSystemRandom().nextInt (1000000)).paddedLeft ('0', 6);
        engine.settings().setValue ("telecomando_pin", p);
        engine.settings().saveIfNeeded();
    }
    return p;
}

void RemoteManager::newPin()
{
    engine.settings().setValue ("telecomando_pin", "");
    server.setPin (pin());
}

void RemoteManager::loadWifi()
{
    auto& s = engine.settings();
    wifiName = s.getValue ("telecomando_wifi_nome");
    wifiPassword = s.getValue ("telecomando_wifi_password");
    wifiRemember = wifiPassword.isNotEmpty();
}

void RemoteManager::saveWifi()
{
    auto& s = engine.settings();
    s.setValue ("telecomando_wifi_nome", wifiName);
    // la password resta sul computer solo se lo chiede l'utente
    if (wifiRemember) s.setValue ("telecomando_wifi_password", wifiPassword);
    else s.removeValue ("telecomando_wifi_password");
    s.saveIfNeeded();
}

String RemoteManager::wifiCode() const
{
    auto esc = [] (const String& t) {
        String r;
        for (auto p = t.getCharPointer(); ! p.isEmpty();)
        {
            const auto c = p.getAndAdvance();
            if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') r << '\\';
            r << String::charToString (c);
        }
        return r;
    };
    return "WIFI:T:" + String (wifiPassword.isEmpty() ? "nopass" : "WPA") + ";S:" + esc (wifiName) + ";"
           + (wifiPassword.isEmpty() ? String() : "P:" + esc (wifiPassword) + ";") + ";";
}

String RemoteManager::url (const String& address, bool withPin) const
{
    return "http://" + address + ":" + String (server.getPort()) + (withPin ? "/#" + pin() : String());
}

bool RemoteManager::setOn (bool on, String& error)
{
    subs.clear();
    lastState.clear();
    if (! on)
    {
        stopTimer();
        server.stop();
        awake.reset();
        if (onChanged) onChanged();
        return true;
    }
    if (! server.start (8765, pin(), error)) return false;
    // il computer resta da solo sul tavolo: non deve addormentarsi mentre lo comandi da lontano
    if (awake == nullptr) awake = std::make_unique<KeepAwake>();
    startTimer (80);
    if (onChanged) onChanged();
    return true;
}

StringArray RemoteManager::favourites (const String& plugin) const
{
    return StringArray::fromLines (engine.settings().getValue ("telecomando_pref_" + plugin));
}

void RemoteManager::message (int client, const var& v)
{
    if (view == nullptr) return;
    const auto c = v["c"].toString();
    if (c == "open")
    {
        // apre i parametri di un plugin su quel tablet
        Sub s;
        s.track = (int) v["i"];
        s.slot = (int) v["s"];
        const auto list = view->remoteParamList (s.track, s.slot, favourites (v["pn"].toString()));
        if (list.isEmpty()) return;
        view->remoteParamChanges (s.track, s.slot, s.last);     // fotografia di partenza
        subs[client] = s;
        server.send (client, list);
        return;
    }
    if (c == "close") { subs.erase (client); return; }
    if (c == "fav")
    {
        const auto plugin = v["pn"].toString();
        auto f = favourites (plugin);
        const auto key = v["k"].toString().replaceCharacters ("\r\n", "  ");
        f.removeString (key);
        if ((bool) v["v"]) f.add (key);
        f.removeEmptyStrings();
        engine.settings().setValue ("telecomando_pref_" + plugin, f.joinIntoString ("\n"));
        engine.settings().saveIfNeeded();
        return;
    }
    const auto msg = view->remoteCommand (v);
    view->remoteFlushEngine();
    if (msg.isNotEmpty())
    {
        auto* o = new DynamicObject();
        o->setProperty ("t", "msg");
        o->setProperty ("x", msg);
        server.send (client, JSON::toString (var (o), true));
    }
}

void RemoteManager::timerCallback()
{
    const int n = server.numClients();
    if (n != lastClients) { lastClients = n; if (onChanged) onChanged(); }
    if (n == 0) return;
    ++ticks;
    if (view == nullptr)
    {
        if (ticks % 12 == 0 || lastState.isEmpty()) { lastState = "-"; server.sendLatestToAll (0, "{\"t\":\"none\"}"); }
        return;
    }
    view->remoteFlushUi();
    const auto st = view->remoteState();
    if (st != lastState) { lastState = st; server.sendLatestToAll (0, st); }
    server.sendLatestToAll (1, view->remoteLevels());
    if (ticks % 3 == 0)
        for (auto& s : subs)
        {
            const auto ch = view->remoteParamChanges (s.second.track, s.second.slot, s.second.last);
            if (ch.isNotEmpty()) server.send (s.first, ch);
        }
}

//==============================================================================
class RemotePanel : public Component, private Timer
{
public:
    explicit RemotePanel (RemoteManager& m) : manager (m)
    {
        bOn.setClickingTogglesState (true);
        bOn.setColour (TextButton::buttonOnColourId, col::green.darker (0.35f));
        bOn.onClick = [this] {
            String err;
            if (! manager.setOn (bOn.getToggleState(), err))
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Telecomando", err);
            sync();
        };
        bPin.onClick = [this] { manager.newPin(); sync(); };
        bPin.setTooltip ("Cambia il PIN e scollega i telecomandi collegati");
        bCopy.onClick = [this] { SystemClipboard::copyTextToClipboard (manager.url (address(), false)); };
        net.onChange = [this] { manager.engine.settings().setValue ("telecomando_rete", address()); sync(); };
        for (auto* l : { &lNet, &lUrl, &lPin, &lStatus, &lHelp, &l1, &l2 }) addAndMakeVisible (*l);
        l1.setText ("1. Collegati al Wi-Fi", dontSendNotification);
        l2.setText ("2. Apri il telecomando", dontSendNotification);
        for (auto* l : { &l1, &l2 }) { l->setFont (FontOptions (16.0f, Font::bold)); l->setJustificationType (Justification::centred); }
        bWifi.onClick = [this] {
            if (manager.wifiName.isEmpty()) { editWifi(); return; }
            showWifi = ! showWifi;
            sync();
        };
        bWifiEdit.onClick = [this] { editWifi(); };
        bWifiNow.setTooltip ("Legge dal computer il nome della rete a cui e collegato");
        bWifiNow.onClick = [this] { useCurrent(); };
        addAndMakeVisible (bWifiNow);
        addAndMakeVisible (bWifi);
        addAndMakeVisible (bWifiEdit);
        lNet.setText ("Rete:", dontSendNotification);
        lUrl.setFont (FontOptions (21.0f, Font::bold));
        lUrl.setColour (Label::textColourId, col::accent);
        lPin.setFont (FontOptions (21.0f, Font::bold));
        lStatus.setFont (FontOptions (16.0f, Font::bold));
        lHelp.setColour (Label::textColourId, col::dim);
        lHelp.setFont (FontOptions (14.0f));
        lHelp.setJustificationType (Justification::topLeft);
        for (auto* c : { (Component*) &bOn, (Component*) &bPin, (Component*) &bCopy, (Component*) &net }) addAndMakeVisible (*c);
        fillNet();
        sync();
        setSize (700, 618);
        startTimer (700);
    }

    String address() const { return net.getText().upToFirstOccurrenceOf (" ", false, false); }

    void fillNet()
    {
        auto a = RemoteServer::localAddresses();
        if (a == shown) return;
        shown = a;
        const auto want = manager.engine.settings().getValue ("telecomando_rete");
        net.clear (dontSendNotification);
        for (int i = 0; i < a.size(); ++i) net.addItem (a[i] + (a[i].startsWith ("169.254.") ? "  (non collegata)" : ""), i + 1);
        net.setSelectedId (jmax (0, a.indexOf (want)) + 1, dontSendNotification);
        net.setTextWhenNoChoicesAvailable ("Nessuna rete");
        net.setTextWhenNothingSelected ("Nessuna rete");
    }

    void sync()
    {
        const bool on = manager.isOn(), hasNet = ! shown.isEmpty();
        bOn.setToggleState (on, dontSendNotification);
        bOn.setButtonText (on ? "TELECOMANDO ACCESO" : "Accendi il telecomando");
        for (auto* c : { (Component*) &lUrl, (Component*) &lPin, (Component*) &bPin, (Component*) &bCopy }) c->setVisible (on && hasNet);
        const bool hasWifi = manager.wifiName.isNotEmpty();
        for (auto* c : { (Component*) &l1, (Component*) &l2, (Component*) &bWifi, (Component*) &bWifiNow }) c->setVisible (on && hasNet);
        bWifiEdit.setVisible (on && hasNet && hasWifi);
        bWifi.setButtonText (! hasWifi ? "Scrivi a mano..." : showWifi ? "Nascondi" : "Mostra il codice Wi-Fi");
        bWifi.setTooltip ("Per chi non conosce la password: inquadra il codice e si collega");
        qr = qrWifi = Image();
        if (on && hasNet && hasWifi && showWifi) qrWifi = makeQr (manager.wifiCode());
        if (on && hasNet)
        {
            lUrl.setText (manager.url (address(), false), dontSendNotification);
            lPin.setText ("PIN  " + manager.pin().substring (0, 3) + " " + manager.pin().substring (3), dontSendNotification);
            qr = makeQr (manager.url (address(), true));
        }
        updateStatus();
        resized();
        repaint();
    }

    void updateStatus()
    {
        const int n = manager.numClients();
        String s, h;
        if (shown.isEmpty()) { s = "Il computer non e collegato a nessuna rete"; h = "Collega il computer al Wi-Fi del mixer, a un router o al Wi-Fi della sala: poi torna qui."; }
        else if (! manager.isOn()) { s = "Spento"; h = String::fromUTF8 ("Si usa dal browser di un tablet o di un telefono, senza installare niente.\nTablet e computer devono essere sulla stessa rete Wi-Fi. Internet non serve."); }
        else if (n > 0)
        {
            s = n == 1 ? "1 telecomando collegato" : String (n) + " telecomandi collegati";
            h = String::fromUTF8 ("Se cade il Wi-Fi l'audio continua e le regolazioni restano: il telecomando si ricollega da solo.\nFinch\xc3\xa9 \xc3\xa8 acceso, lo schermo del computer non si spegne.\nPuoi chiudere questa finestra.");
        }
        else
        {
            s = "In attesa del tablet...";
            h = String::fromUTF8 ("Inquadra il codice 2 col tablet (prima l'1 se non \xc3\xa8 ancora sul Wi-Fi), oppure scrivi l'indirizzo nel browser e poi il PIN.\n\n"
                                  "Non si collega?\n"
                                  "- Tablet e computer devono essere sulla stessa rete Wi-Fi (non quella \"ospiti\").\n"
                                  "- Se ci sono pi\xc3\xb9 reti, prova a sceglierne un'altra qui sopra.\n"
                                  "- Sul tablet resta collegato anche se avvisa che manca Internet, e spegni i dati mobili.\n"
                                  "- Se il computer chiede di accettare le connessioni in entrata, consenti.");
        }
        lStatus.setText (s, dontSendNotification);
        lStatus.setColour (Label::textColourId, n > 0 ? col::green : col::orange);
        lHelp.setText (h, dontSendNotification);
    }

    static Image makeQr (const String& text)
    {
        const auto q = qrcodegen::QrCode::encodeText (text.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int n = q.getSize(), border = 4, k = 6;
        Image im (Image::RGB, (n + 2 * border) * k, (n + 2 * border) * k, false);
        Graphics g (im);
        g.fillAll (Colours::white);
        g.setColour (Colours::black);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (q.getModule (x, y)) g.fillRect ((x + border) * k, (y + border) * k, k, k);
        return im;
    }

    // rete a cui e collegato il computer: il nome si propone sempre, la password solo se l'utente dice di si
    void useCurrent()
    {
        bWifiNow.setEnabled (false);
        bWifiNow.setButtonText ("Cerco la rete...");
        auto sp = SafePointer<RemotePanel> (this);
        Thread::launch ([sp] {
            const auto w = WifiInfo::current();
            MessageManager::callAsync ([sp, w] { if (sp != nullptr) sp->foundCurrent (w); });
        });
    }

    void foundCurrent (const WifiInfo::Network& w)
    {
        bWifiNow.setEnabled (true);
        bWifiNow.setButtonText ("Usa la rete attuale");
        if (w.name.isEmpty())
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "Wi-Fi", String::fromUTF8 ("Il computer non mi dice il nome della rete (o non \xc3\xa8 collegato in Wi-Fi).\n"
                "Scrivilo a mano con \"Scrivi a mano...\" o \"Modifica...\"."));
            return;
        }
        String msg;
        msg << (w.sure ? String ("Rete collegata: ") : String::fromUTF8 ("Il computer non dice con certezza la rete a cui \xc3\xa8 collegato. Probabilmente:\n")) << w.name << "\n\n"
            << String::fromUTF8 ("Vuoi prendere anche la password salvata sul computer? Il sistema pu\xc3\xb2 chiederti la password del computer per darmela. "
                                 "Chi inquadra il codice QR potr\xc3\xa0 leggerla.");
        auto* aw = new AlertWindow ("Usa la rete attuale", msg, MessageBoxIconType::QuestionIcon, this);
        aw->addButton (String::fromUTF8 ("S\xc3\xac, prendi la password"), 1);
        aw->addButton ("No, la scrivo io", 2, KeyPress (KeyPress::returnKey));
        aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
        auto sp = SafePointer<RemotePanel> (this);
        aw->enterModalState (true, ModalCallbackFunction::create ([sp, w] (int r) {
            if (r == 0 || sp == nullptr) return;
            if (r == 2) { sp->editWifi (w.name, w.name == sp->manager.wifiName ? sp->manager.wifiPassword : String()); return; }
            sp->bWifiNow.setEnabled (false);
            sp->bWifiNow.setButtonText ("Chiedo la password...");
            Thread::launch ([sp, w] {
                const auto p = WifiInfo::password (w.name);
                MessageManager::callAsync ([sp, w, p] {
                    if (sp == nullptr) return;
                    sp->bWifiNow.setEnabled (true);
                    sp->bWifiNow.setButtonText ("Usa la rete attuale");
                    sp->editWifi (w.name, p, p.isEmpty() ? "Il sistema non ha dato la password: scrivila qui." : "Nome e password presi dal computer: controlla e premi OK.");
                });
            });
        }), true);
    }

    void editWifi() { editWifi (manager.wifiName, manager.wifiPassword); }

    void editWifi (const String& name, const String& password, const String& top = {})
    {
        auto* aw = new AlertWindow ("Wi-Fi per i tablet", (top.isNotEmpty() ? top + "\n" : String ("Scrivi nome e password della rete, come sono sul router.\n")) + String::fromUTF8 (
                                    "Il codice QR contiene la password: chi si collega potr\xc3\xa0 ritrovarla sul suo dispositivo."), MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", name, "Nome della rete (maiuscole e minuscole contano)");
        aw->addTextEditor ("p", password, "Password (vuota = rete aperta)", true);
        aw->addComboBox ("r", { "Non ricordare la password", "Ricorda la password su questo computer" });
        aw->getComboBoxComponent ("r")->setSelectedItemIndex (manager.wifiRemember ? 1 : 0);
        aw->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        aw->addButton ("Annulla", 0, KeyPress (KeyPress::escapeKey));
        aw->enterModalState (true, ModalCallbackFunction::create ([sp = SafePointer<RemotePanel> (this), aw] (int res) {
            if (res != 1 || sp == nullptr) return;
            auto& m = sp->manager;
            m.wifiName = aw->getTextEditorContents ("n").trim();
            m.wifiPassword = aw->getTextEditorContents ("p");
            m.wifiRemember = aw->getComboBoxComponent ("r")->getSelectedItemIndex() == 1;
            m.saveWifi();
            sp->showWifi = m.wifiName.isNotEmpty();
            sp->sync();
        }), true);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        for (int i = 0; i < 2; ++i)
        {
            const auto& im = i == 0 ? qrWifi : qr;
            const auto area = i == 0 ? wifiArea : qrArea;
            if (im.isValid()) { g.drawImage (im, area.toFloat(), RectanglePlacement::centred); continue; }
            g.setColour (col::bg);
            g.fillRoundedRectangle (area.toFloat(), 6.0f);
            if (i == 0 && manager.isOn())
            {
                g.setColour (col::dim);
                g.setFont (FontOptions (14.0f));
                g.drawFittedText (manager.wifiName.isEmpty() ? String ("Facoltativo: serve a chi non conosce la password del Wi-Fi") : "Rete: " + manager.wifiName + "\n\nCodice nascosto",
                                  area.reduced (16), Justification::centred, 6);
            }
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        bOn.setBounds (r.removeFromTop (44));
        r.removeFromTop (8);
        auto a = r.removeFromTop (30);
        lNet.setBounds (a.removeFromLeft (50));
        net.setBounds (a.removeFromLeft (260));
        r.removeFromTop (8);
        auto codes = r.removeFromTop (308);
        auto left = codes.removeFromLeft (codes.getWidth() / 2).reduced (6, 0), right = codes.reduced (6, 0);
        l1.setBounds (left.removeFromTop (24));
        l2.setBounds (right.removeFromTop (24));
        wifiArea = left.removeFromTop (210).withSizeKeepingCentre (210, 210);
        qrArea = right.removeFromTop (210).withSizeKeepingCentre (210, 210);
        left.removeFromTop (6);
        bWifiNow.setBounds (left.removeFromTop (30));
        left.removeFromTop (4);
        auto w = left.removeFromTop (30);
        if (bWifiEdit.isVisible()) { bWifiEdit.setBounds (w.removeFromRight (100)); w.removeFromRight (6); }
        bWifi.setBounds (w);
        right.removeFromTop (4);
        lUrl.setBounds (right.removeFromTop (28));
        lUrl.setJustificationType (Justification::centred);
        r.removeFromTop (2);
        auto p = r.removeFromTop (32);
        lPin.setBounds (p.removeFromLeft (180));
        bPin.setBounds (p.removeFromLeft (120).reduced (2, 1));
        bCopy.setBounds (p.removeFromRight (150).reduced (2, 1));
        r.removeFromTop (6);
        lStatus.setBounds (r.removeFromTop (24));
        lHelp.setBounds (r);
    }

private:
    void timerCallback() override
    {
        auto before = shown;
        fillNet();
        if (before != shown) sync(); else updateStatus();
    }
    RemoteManager& manager;
    TextButton bOn, bPin { "Nuovo PIN" }, bCopy { "Copia indirizzo" }, bWifi, bWifiEdit { "Modifica..." }, bWifiNow { "Usa la rete attuale" };
    ComboBox net;
    Label lNet, lUrl, lPin, lStatus, lHelp, l1, l2;
    bool showWifi = false;
    StringArray shown { "-" };
    Image qr, qrWifi;
    Rectangle<int> qrArea, wifiArea;
};

void RemoteManager::showPanel (Component* around)
{
    if (window != nullptr) { window->setVisible (true); window->toFront (true); return; }
    DialogWindow::LaunchOptions o;
    o.content.setOwned (new RemotePanel (*this));
    o.dialogTitle = "Telecomando Wi-Fi";
    o.dialogBackgroundColour = col::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = around;
    window = o.create();         // non blocca il resto del programma
    window->setVisible (true);
}
