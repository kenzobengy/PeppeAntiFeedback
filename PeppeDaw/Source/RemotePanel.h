#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "ProjectView.h"
#include "RemoteServer.h"

// Collega il server del telecomando al progetto aperto
class RemoteManager : private juce::Timer
{
public:
    explicit RemoteManager (AudioEngine& e);
    ~RemoteManager() override;

    void setView (ProjectView* v);               // nullptr = nessun progetto aperto
    bool setOn (bool on, juce::String& error);
    bool isOn() const { return server.isRunning(); }
    int numClients() const { return server.numClients(); }
    juce::String pin() const;
    void newPin();

    // Wi-Fi da dare agli ospiti (primo codice QR)
    juce::String wifiName, wifiPassword;
    bool wifiRemember = false;
    void loadWifi();
    void saveWifi();
    juce::String wifiCode() const;
    juce::String url (const juce::String& address, bool withPin) const;
    void showPanel (juce::Component* around);
    void closePanel() { if (window != nullptr) delete window.getComponent(); }
    std::function<void()> onChanged;             // acceso/spento, telecomandi collegati

    AudioEngine& engine;

private:
    void timerCallback() override;
    void message (int client, const juce::var& v);
    juce::StringArray favourites (const juce::String& plugin) const;

    std::unique_ptr<KeepAwake> awake;
    RemoteServer server;
    juce::Component::SafePointer<ProjectView> view;
    juce::String lastState;
    struct Sub { int track = -1, slot = -1; std::vector<float> last; };
    std::map<int, Sub> subs;                     // tablet con i parametri di un plugin aperti
    int ticks = 0, lastClients = -1;
    juce::Component::SafePointer<juce::DialogWindow> window;
};
