#include "RemoteServer.h"
#include "Diag.h"
#if ! JUCE_WINDOWS
 #include <csignal>
#endif

using namespace juce;

//==============================================================================
// SHA-1: serve solo per la stretta di mano del protocollo WebSocket (non per la sicurezza)
static MemoryBlock sha1 (const void* data, size_t len)
{
    uint32 h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    MemoryBlock m (data, len);
    const uint8 one = 0x80, zero = 0;
    m.append (&one, 1);
    while (m.getSize() % 64 != 56) m.append (&zero, 1);
    const uint64 bits = ByteOrder::swapIfLittleEndian ((uint64) len * 8);
    m.append (&bits, 8);
    auto rol = [] (uint32 x, int n) { return (x << n) | (x >> (32 - n)); };
    for (size_t off = 0; off < m.getSize(); off += 64)
    {
        uint32 w[80];
        for (int i = 0; i < 16; ++i) w[i] = ByteOrder::bigEndianInt (static_cast<const char*> (m.getData()) + off + i * 4);
        for (int i = 16; i < 80; ++i) w[i] = rol (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i)
        {
            const uint32 f = i < 20 ? ((b & c) | (~b & d)) : i < 40 ? (b ^ c ^ d) : i < 60 ? ((b & c) | (b & d) | (c & d)) : (b ^ c ^ d);
            const uint32 k = i < 20 ? 0x5A827999u : i < 40 ? 0x6ED9EBA1u : i < 60 ? 0x8F1BBCDCu : 0xCA62C1D6u;
            const uint32 t = rol (a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol (b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (auto& x : h) x = ByteOrder::swapIfLittleEndian (x);
    return MemoryBlock (h, 20);
}

String RemoteServer::acceptKey (const String& key)
{
    const auto s = key.trim() + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    auto d = sha1 (s.toRawUTF8(), s.getNumBytesAsUTF8());
    return Base64::toBase64 (d.getData(), d.getSize());
}

StringArray RemoteServer::localAddresses()
{
    StringArray s, last;
    for (auto& a : IPAddress::getAllAddresses (false))
    {
        const auto t = a.toString();
        if (t.startsWith ("127.") || t == "0.0.0.0") continue;
        if (t.startsWith ("169.254.")) last.addIfNotAlreadyThere (t);     // rete senza indirizzo assegnato: in fondo
        else s.addIfNotAlreadyThere (t);
    }
    s.addArray (last);
    return s;
}

//==============================================================================
class RemoteServer::Client : public Thread
{
public:
    Client (RemoteServer& s, StreamingSocket* sock, int clientId) : Thread ("PalcoDaw telecomando"), id (clientId), server (s), socket (sock) {}
    ~Client() override { finish(); }

    void finish()
    {
        signalThreadShouldExit();
        socket->close();          // sblocca anche una scrittura ferma su una rete caduta
        stopThread (4000);
    }

    void run() override
    {
        if (handshake()) loop();
        if (authorised.exchange (false)) server.post (id, {}, 2);
        socket->close();
        done = true;
    }

    void queue (const String& t)
    {
        const ScopedLock sl (outLock);
        if (out.size() < 200) out.push_back (t);
    }
    void queueLatest (int slot, const String& t)
    {
        const ScopedLock sl (outLock);
        latest[slot] = t;
    }

    const int id;
    std::atomic<bool> authorised { false }, done { false };

private:
    bool readSome (int ms)
    {
        const int r = socket->waitUntilReady (true, ms);
        if (r < 0) return false;
        if (r == 0) return true;
        char buf[4096];
        const int n = socket->read (buf, sizeof (buf), false);
        if (n <= 0) return false;
        in.append (buf, (size_t) n);
        lastHeard = Time::getMillisecondCounter();
        return in.getSize() < 262144;
    }

    bool writeAll (const void* d, size_t n)
    {
        auto* p = static_cast<const char*> (d);
        while (n > 0 && ! threadShouldExit())
        {
            const int w = socket->write (p, (int) jmin ((size_t) 65536, n));
            if (w <= 0) return false;
            p += w; n -= (size_t) w;
        }
        return n == 0;
    }

    void reply (const String& code, const String& type, const String& body)
    {
        String h;
        h << "HTTP/1.1 " << code << "\r\nContent-Type: " << type << "\r\nContent-Length: " << String (body.getNumBytesAsUTF8())
          << "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n" << body;
        if (writeAll (h.toRawUTF8(), h.getNumBytesAsUTF8()))
        {
            // lascia al browser il tempo di leggere tutto prima di chiudere
            const auto t0 = Time::getMillisecondCounter();
            char b[256];
            while (! threadShouldExit() && Time::getMillisecondCounter() - t0 < 1500)
                if (socket->waitUntilReady (true, 100) != 0 && socket->read (b, sizeof (b), false) <= 0) break;
        }
    }

    // vero = da qui in poi si parla WebSocket
    bool handshake()
    {
        const auto t0 = Time::getMillisecondCounter();
        lastHeard = t0;
        String text;
        int end = -1;
        while (end < 0)
        {
            if (threadShouldExit() || Time::getMillisecondCounter() - t0 > 6000 || ! readSome (100) || in.getSize() > 16384) return false;
            text = String::fromUTF8 (static_cast<const char*> (in.getData()), (int) in.getSize());
            end = text.indexOf ("\r\n\r\n");
        }
        auto lines = StringArray::fromLines (text.substring (0, end));
        in.reset();
        auto header = [&] (const char* name) {
            for (int i = 1; i < lines.size(); ++i)
                if (lines[i].upToFirstOccurrenceOf (":", false, false).trim().equalsIgnoreCase (name))
                    return lines[i].fromFirstOccurrenceOf (":", false, false).trim();
            return String();
        };
        auto first = StringArray::fromTokens (lines[0], " ", "");
        if (first.size() < 3 || first[0] != "GET") { reply ("405 Method Not Allowed", "text/plain", "no"); return false; }
        const auto path = first[1].upToFirstOccurrenceOf ("?", false, false);
        if (path == "/ws")
        {
            // solo la pagina servita da qui puo collegarsi (non un sito qualunque aperto sul tablet)
            const auto origin = header ("Origin").fromFirstOccurrenceOf ("://", false, false);
            const auto key = header ("Sec-WebSocket-Key");
            if (key.isEmpty() || (origin.isNotEmpty() && ! origin.equalsIgnoreCase (header ("Host")))) { reply ("403 Forbidden", "text/plain", "no"); return false; }
            const auto h = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + acceptKey (key) + "\r\n\r\n";
            return writeAll (h.toRawUTF8(), h.getNumBytesAsUTF8());
        }
        if (path == "/" || path == "/index.html") reply ("200 OK", "text/html; charset=utf-8", server.page);
        else reply ("404 Not Found", "text/plain", "no");
        return false;
    }

    bool sendFrame (int opcode, const void* d, size_t n)
    {
        MemoryBlock f;
        uint8 h[10] = { (uint8) (0x80 | opcode) };
        size_t hn = 2;
        if (n < 126) h[1] = (uint8) n;
        else if (n < 65536) { h[1] = 126; h[2] = (uint8) (n >> 8); h[3] = (uint8) n; hn = 4; }
        else { h[1] = 127; for (int i = 0; i < 8; ++i) h[2 + i] = (uint8) ((uint64) n >> (56 - 8 * i)); hn = 10; }
        f.append (h, hn);
        f.append (d, n);
        return writeAll (f.getData(), f.getSize());
    }
    bool sendText (const String& t) { return sendFrame (1, t.toRawUTF8(), t.getNumBytesAsUTF8()); }

    bool flush()
    {
        std::deque<String> o;
        std::map<int, String> l;
        {
            const ScopedLock sl (outLock);
            o.swap (out);
            l.swap (latest);
        }
        for (auto& t : o) if (! sendText (t)) return false;
        for (auto& t : l) if (! sendText (t.second)) return false;
        return true;
    }

    // legge i frame completi arrivati; falso = chiudere
    bool parse()
    {
        for (;;)
        {
            const auto size = in.getSize();
            auto* d = static_cast<uint8*> (in.getData());
            if (size < 2) return true;
            const int op = d[0] & 15;
            const bool fin = (d[0] & 0x80) != 0, masked = (d[1] & 0x80) != 0;
            uint64 len = d[1] & 127;
            size_t pos = 2;
            if (len == 126) { if (size < 4) return true; len = (uint64) (d[2] << 8 | d[3]); pos = 4; }
            else if (len == 127) return false;                     // i comandi sono piccoli
            if (! masked || ! fin || op == 0) return false;        // il browser non spezza messaggi cosi corti
            if (size < pos + 4 + len) return true;
            uint8 mask[4];
            memcpy (mask, d + pos, 4);
            pos += 4;
            for (size_t i = 0; i < (size_t) len; ++i) d[pos + i] ^= mask[i & 3];
            const auto text = String::fromUTF8 (reinterpret_cast<const char*> (d + pos), (int) len);
            in.removeSection (0, pos + (size_t) len);
            if (op == 8) return false;
            if (op == 9) { if (! sendFrame (10, text.toRawUTF8(), text.getNumBytesAsUTF8())) return false; continue; }
            if (op != 1) continue;
            auto v = JSON::parse (text);
            if (! v.isObject()) continue;
            const auto c = v["c"].toString();
            if (c == "ping") { if (! sendText ("{\"t\":\"pong\"}")) return false; continue; }
            if (! authorised)
            {
                if (c != "hello") return false;
                const int r = server.checkPin (v["pin"].toString(), socket->getHostName());
                if (! sendText ("{\"t\":\"pin\",\"err\":" + String (r) + "}")) return false;
                if (r != 0) { Thread::sleep (300); continue; }
                authorised = true;
                server.post (id, v, 1);
                continue;
            }
            server.post (id, v, 0);
        }
    }

    void loop()
    {
        const auto t0 = Time::getMillisecondCounter();
        while (! threadShouldExit())
        {
            if (! readSome (15) || ! parse() || ! flush()) return;
            const auto now = Time::getMillisecondCounter();
            if (now - lastHeard > 12000) return;                   // tablet sparito dalla rete
            if (! authorised && now - t0 > 180000) return;
        }
    }

    RemoteServer& server;
    std::unique_ptr<StreamingSocket> socket;
    MemoryBlock in;
    uint32 lastHeard = 0;
    CriticalSection outLock;
    std::deque<String> out;
    std::map<int, String> latest;
};

//==============================================================================
RemoteServer::RemoteServer() : Thread ("PalcoDaw telecomando ascolto")
{
   #if ! JUCE_WINDOWS
    std::signal (SIGPIPE, SIG_IGN);       // un tablet che sparisce non deve chiudere il programma
   #endif
}

RemoteServer::~RemoteServer() { onMessage = nullptr; onClient = nullptr; stop(); }

bool RemoteServer::start (int preferredPort, const String& newPin, String& error)
{
    stop();
    { const ScopedLock sl (pinLock); pin = newPin; tries.clear(); }
    for (int p = preferredPort; p < preferredPort + 20; ++p)
    {
        auto l = std::make_unique<StreamingSocket>();
        if (! l->createListener (p)) continue;
        listener = std::move (l);
        port = p;
        running = true;
        startThread();
        Diag::log ("Telecomando acceso, porta " + String (p));
        return true;
    }
    error = "Nessuna porta di rete libera.";
    return false;
}

void RemoteServer::stop()
{
    if (! running.exchange (false)) return;
    signalThreadShouldExit();
    stopThread (3000);
    listener.reset();
    OwnedArray<Client> old;
    { const ScopedLock sl (clientLock); old.swapWith (clients); }
    old.clear();
    cancelPendingUpdate();
    { const ScopedLock sl (inLock); inbox.clear(); }
    Diag::log ("Telecomando spento");
}

void RemoteServer::setPin (const String& p)
{
    { const ScopedLock sl (pinLock); pin = p; tries.clear(); }
    OwnedArray<Client> old;
    { const ScopedLock sl (clientLock); old.swapWith (clients); }
    old.clear();
}

int RemoteServer::checkPin (const String& p, const String& from)
{
    const ScopedLock sl (pinLock);
    if (tries.size() > 500) tries.clear();
    auto& wrongPins = tries[from].wrong;
    auto& blockedUntil = tries[from].blockedUntil;
    const auto now = Time::getMillisecondCounter();
    if (blockedUntil != 0)
    {
        if ((int32) (blockedUntil - now) > 0) return 2;
        blockedUntil = 0;
        wrongPins = 0;
    }
    if (p == pin) { wrongPins = 0; return 0; }
    if (++wrongPins >= 5) { blockedUntil = jmax ((uint32) 1, now + 30000); Diag::log ("Telecomando: troppi PIN sbagliati, attesa 30 s"); return 2; }
    return 1;
}

void RemoteServer::run()
{
    while (! threadShouldExit())
    {
        const int r = listener->waitUntilReady (true, 200);
        if (r < 0) { sleep (200); continue; }
        {
            // toglie i collegamenti finiti
            const ScopedLock sl (clientLock);
            for (int i = clients.size(); --i >= 0;)
                if (clients[i]->done && ! clients[i]->isThreadRunning()) clients.remove (i);
        }
        if (r == 0) continue;
        auto* s = listener->waitForNextConnection();
        if (s == nullptr) continue;
        const ScopedLock sl (clientLock);
        if (clients.size() >= 24) { delete s; continue; }
        clients.add (new Client (*this, s, nextId++))->startThread();
    }
}

int RemoteServer::numClients() const
{
    const ScopedLock sl (clientLock);
    int n = 0;
    for (auto* c : clients) if (c->authorised) ++n;
    return n;
}

void RemoteServer::send (int client, const String& t)
{
    const ScopedLock sl (clientLock);
    for (auto* c : clients) if (c->id == client && c->authorised) c->queue (t);
}
void RemoteServer::sendLatest (int client, int slot, const String& t)
{
    const ScopedLock sl (clientLock);
    for (auto* c : clients) if (c->id == client && c->authorised) c->queueLatest (slot, t);
}
void RemoteServer::sendLatestToAll (int slot, const String& t)
{
    const ScopedLock sl (clientLock);
    for (auto* c : clients) if (c->authorised) c->queueLatest (slot, t);
}

void RemoteServer::post (int client, var v, int kind)
{
    { const ScopedLock sl (inLock); if (inbox.size() < 5000) inbox.push_back ({ client, std::move (v), kind }); }
    triggerAsyncUpdate();
}

void RemoteServer::handleAsyncUpdate()
{
    std::deque<In> q;
    { const ScopedLock sl (inLock); q.swap (inbox); }
    for (auto& m : q)
    {
        if (m.kind == 0) { if (onMessage) onMessage (m.client, m.v); }
        else if (onClient) onClient (m.client, m.kind == 1);
    }
}
