#include "RemotePanel.h"
#include "Diag.h"
#include "BinaryData.h"
#include "../ThirdParty/qrcodegen/qrcodegen.hpp"

using namespace juce;

RemoteManager::RemoteManager (AudioEngine& e) : engine (e)
{
    server.page = String::fromUTF8 (BinaryData::telecomando_html, BinaryData::telecomando_htmlSize).replace ("%VERSIONE%", DAW_VERSION_TEXT);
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
    Desktop::getInstance().setScreenSaverEnabled (true);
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
        Desktop::getInstance().setScreenSaverEnabled (true);
        if (onChanged) onChanged();
        return true;
    }
    if (! server.start (8765, pin(), error)) return false;
    // il computer resta da solo sul tavolo: non deve addormentarsi mentre lo comandi da lontano
    Desktop::getInstance().setScreenSaverEnabled (false);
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
        for (auto* l : { &lNet, &lUrl, &lPin, &lStatus, &lHelp }) addAndMakeVisible (*l);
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
        setSize (640, 470);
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
        qr = Image();
        if (on && hasNet)
        {
            lUrl.setText (manager.url (address(), false), dontSendNotification);
            lPin.setText ("PIN  " + manager.pin().substring (0, 3) + " " + manager.pin().substring (3), dontSendNotification);
            makeQr (manager.url (address(), true));
        }
        updateStatus();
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
            h = String::fromUTF8 ("Inquadra il codice col tablet, oppure scrivi l'indirizzo nel browser e poi il PIN.\n\n"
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

    void makeQr (const String& text)
    {
        const auto q = qrcodegen::QrCode::encodeText (text.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int n = q.getSize(), border = 4, k = 6;
        qr = Image (Image::RGB, (n + 2 * border) * k, (n + 2 * border) * k, false);
        Graphics g (qr);
        g.fillAll (Colours::white);
        g.setColour (Colours::black);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (q.getModule (x, y)) g.fillRect ((x + border) * k, (y + border) * k, k, k);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (col::panel);
        if (qr.isValid()) g.drawImage (qr, qrArea.toFloat(), RectanglePlacement::centred);
        else { g.setColour (col::bg); g.fillRoundedRectangle (qrArea.toFloat(), 6.0f); }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        bOn.setBounds (r.removeFromTop (44));
        r.removeFromTop (12);
        auto top = r.removeFromTop (220);
        qrArea = top.removeFromLeft (220);
        top.removeFromLeft (16);
        auto a = top.removeFromTop (30);
        lNet.setBounds (a.removeFromLeft (50));
        net.setBounds (a);
        top.removeFromTop (10);
        lUrl.setBounds (top.removeFromTop (32));
        bCopy.setBounds (top.removeFromTop (30).removeFromLeft (150));
        top.removeFromTop (12);
        lPin.setBounds (top.removeFromTop (32));
        bPin.setBounds (top.removeFromTop (30).removeFromLeft (150));
        r.removeFromTop (8);
        lStatus.setBounds (r.removeFromTop (26));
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
    TextButton bOn, bPin { "Nuovo PIN" }, bCopy { "Copia indirizzo" };
    ComboBox net;
    Label lNet, lUrl, lPin, lStatus, lHelp;
    StringArray shown { "-" };
    Image qr;
    Rectangle<int> qrArea;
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
