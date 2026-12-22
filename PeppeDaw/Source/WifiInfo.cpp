#include "WifiInfo.h"
#include <thread>
#include <atomic>
#include <vector>
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

using namespace juce;

// il Mac puo nascondere il nome scrivendo <redacted>
static String usable (String s)
{
    s = s.trim();
    return s.startsWithChar ('<') && s.containsIgnoreCase ("redacted") ? String() : s;
}

String WifiInfo::ssidFromSummary (const String& t)
{
    for (auto& l : StringArray::fromLines (t))
    {
        const auto x = l.trim();
        if (x.startsWith ("SSID :")) return usable (x.fromFirstOccurrenceOf (":", false, false));
    }
    return {};
}

String WifiInfo::ssidFromProfiler (const String& t)
{
    // il nome e nella riga dopo "Current Network Information:", con i due punti in fondo
    auto lines = StringArray::fromLines (t);
    for (int i = 0; i + 1 < lines.size(); ++i)
        if (lines[i].trim() == "Current Network Information:")
        {
            const auto n = lines[i + 1].trim();
            return n.endsWithChar (':') ? usable (n.dropLastCharacters (1)) : String();
        }
    return {};
}

String WifiInfo::firstPreferred (const String& t)
{
    auto lines = StringArray::fromLines (t);
    if (lines.size() < 2 || ! lines[0].contains ("Preferred networks")) return {};
    return usable (lines[1]);
}

String WifiInfo::ssidFromNetsh (const String& t)
{
    for (auto& l : StringArray::fromLines (t))
    {
        const auto x = l.trim();
        if (x.startsWith ("SSID") && ! x.startsWith ("SSID name") && x.containsChar (':')) return usable (x.fromFirstOccurrenceOf (":", false, false));
    }
    return {};
}

String WifiInfo::keyFromProfile (const String& text)
{
    auto xml = parseXML (text);
    if (xml == nullptr) return {};
    auto* sec = xml->getChildByName ("MSM") != nullptr ? xml->getChildByName ("MSM")->getChildByName ("security") : nullptr;
    auto* key = sec != nullptr ? sec->getChildByName ("sharedKey") : nullptr;
    if (key == nullptr || key->getChildElementAllSubText ("protected", "true") != "false") return {};
    return key->getChildElementAllSubText ("keyMaterial", {});
}

#if JUCE_MAC || JUCE_WINDOWS
static String runCommand (const StringArray& cmd, int timeoutMs, bool okOnly = false)
{
    ChildProcess p;
    if (! p.start (cmd, ChildProcess::wantStdOut)) return {};
    // la lettura si ferma se il comando resta appeso
    MemoryOutputStream out;
    const auto t0 = Time::getMillisecondCounter();
    std::atomic<bool> done { false };
    auto killer = std::make_unique<std::thread> ([&] {
        while (! done && Time::getMillisecondCounter() - t0 < (uint32) timeoutMs) Thread::sleep (30);
        if (! done) p.kill();
    });
    char buf[4096];
    for (;;)
    {
        const int n = p.readProcessOutput (buf, sizeof (buf));
        if (n <= 0) break;
        out.write (buf, (size_t) n);
    }
    p.waitForProcessToFinish (2000);
    done = true;
    killer->join();
    if (okOnly && p.getExitCode() != 0) return {};
   #if JUCE_WINDOWS
    // i comandi di Windows scrivono nella pagina codici della console
    const int w = MultiByteToWideChar (CP_OEMCP, 0, (const char*) out.getData(), (int) out.getDataSize(), nullptr, 0);
    std::vector<wchar_t> wide ((size_t) w + 1, 0);
    MultiByteToWideChar (CP_OEMCP, 0, (const char*) out.getData(), (int) out.getDataSize(), wide.data(), w);
    return String (wide.data());
   #else
    return String::fromUTF8 ((const char*) out.getData(), (int) out.getDataSize());
   #endif
}
#endif

WifiInfo::Network WifiInfo::current()
{
   #if JUCE_MAC
    // scheda Wi-Fi: di solito en0
    String dev = "en0";
    auto ports = StringArray::fromLines (runCommand ({ "/usr/sbin/networksetup", "-listallhardwareports" }, 8000));
    for (int i = 0; i + 1 < ports.size(); ++i)
        if (ports[i].contains ("Wi-Fi") || ports[i].contains ("AirPort")) { dev = ports[i + 1].fromFirstOccurrenceOf (":", false, false).trim(); break; }
    auto n = ssidFromSummary (runCommand ({ "/usr/sbin/ipconfig", "getsummary", dev }, 8000));
    if (n.isEmpty()) n = ssidFromProfiler (runCommand ({ "/usr/sbin/system_profiler", "SPAirPortDataType" }, 20000));
    if (n.isNotEmpty()) return { n, true };
    // ultima spiaggia: la prima rete dell'elenco e quasi sempre quella in uso, ma va confermata
    return { firstPreferred (runCommand ({ "/usr/sbin/networksetup", "-listpreferredwirelessnetworks", dev }, 8000)), false };
   #elif JUCE_WINDOWS
    return { ssidFromNetsh (runCommand ({ "netsh", "wlan", "show", "interfaces" }, 10000)), true };
   #else
    if (auto* v = getenv ("PALCO_WIFI")) return { String::fromUTF8 (v), false };
    return {};
   #endif
}

String WifiInfo::password (const String& name)
{
   #if JUCE_MAC
    // il Mac chiede da solo il permesso, con la sua finestra
    return runCommand ({ "/usr/bin/security", "find-generic-password", "-D", "AirPort network password", "-a", name, "-w" }, 120000, true).trimCharactersAtEnd ("\r\n");
   #elif JUCE_WINDOWS
    auto dir = File::createTempFile ("wifi");
    dir.createDirectory();
    runCommand ({ "netsh", "wlan", "export", "profile", "name=" + name, "key=clear", "folder=" + dir.getFullPathName() }, 15000);
    String key;
    for (auto& f : dir.findChildFiles (File::findFiles, false, "*.xml"))
    {
        key = keyFromProfile (f.loadFileAsString());
        f.replaceWithText ({});                      // la password non resta sul disco
    }
    dir.deleteRecursively();
    return key;
   #else
    if (auto* v = getenv ("PALCO_WIFI_PASS")) return String::fromUTF8 (v);
    ignoreUnused (name);
    return {};
   #endif
}
