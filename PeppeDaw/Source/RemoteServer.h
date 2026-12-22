#pragma once
#include <juce_events/juce_events.h>
#include <atomic>
#include <deque>
#include <map>

// Piccolo server nella rete locale: serve la pagina del telecomando e parla con i tablet (WebSocket).
// Passano solo comandi e valori, mai l'audio. Tutto cio che tocca il progetto avviene sul thread
// dei messaggi (onMessage), quindi una rete lenta non puo disturbare il motore audio.
class RemoteServer : private juce::Thread, private juce::AsyncUpdater
{
public:
    RemoteServer();
    ~RemoteServer() override;

    bool start (int preferredPort, const juce::String& pin, juce::String& error);
    void stop();
    bool isRunning() const { return running.load(); }
    int getPort() const { return port; }
    void setPin (const juce::String& p);          // scollega tutti: serve il nuovo PIN

    int numClients() const;                       // telecomandi collegati (PIN accettato)
    void send (int client, const juce::String& text);
    // messaggi "ultimo valore": se la rete rallenta si manda solo il piu recente
    void sendLatest (int client, int slot, const juce::String& text);
    void sendLatestToAll (int slot, const juce::String& text);

    std::function<void (int client, const juce::var&)> onMessage;
    std::function<void (int client, bool connected)> onClient;
    juce::String page;                            // HTML del telecomando

    static juce::String acceptKey (const juce::String& key);   // risposta del protocollo WebSocket
    static juce::StringArray localAddresses();

private:
    class Client;
    void run() override;
    void handleAsyncUpdate() override;
    void post (int client, juce::var v, int kind);              // 0 messaggio, 1 collegato, 2 scollegato
    int checkPin (const juce::String& p, const juce::String& from);   // 0 giusto, 1 sbagliato, 2 troppi tentativi da quel dispositivo

    std::unique_ptr<juce::StreamingSocket> listener;
    std::atomic<bool> running { false };
    int port = 0, nextId = 1;
    juce::CriticalSection clientLock, pinLock, inLock;
    juce::OwnedArray<Client> clients;
    juce::String pin;
    struct Tries { int wrong = 0; juce::uint32 blockedUntil = 0; };
    std::map<juce::String, Tries> tries;         // per indirizzo: chi sbaglia non blocca gli altri
    struct In { int client; juce::var v; int kind; };
    std::deque<In> inbox;
};
