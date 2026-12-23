// Impronta delle periferiche audio e MIDI presenti, chiesta direttamente a Windows.
// L'elenco MIDI classico, con una porta gia aperta, puo restare fermo a prima dello scambio.
#include <cstdint>
#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <cfgmgr32.h>
 #include <vector>
 #pragma comment (lib, "cfgmgr32.lib")

std::uint64_t midiHardwareStamp()
{
    static const GUID audioClass = { 0x6994AD04, 0x93EF, 0x11D0, { 0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 } };
    for (int attempt = 0; attempt < 3; ++attempt)
    {
        ULONG size = 0;
        if (CM_Get_Device_Interface_List_SizeW (&size, const_cast<GUID*> (&audioClass), nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return 0;
        std::vector<wchar_t> list ((size_t) size + 2, L'\0');
        const auto r = CM_Get_Device_Interface_ListW (const_cast<GUID*> (&audioClass), nullptr, list.data(), size, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (r == CR_BUFFER_SMALL) continue;
        if (r != CR_SUCCESS) return 0;
        std::uint64_t sum = 1;                       // somma: l'ordine dell'elenco non conta
        for (const wchar_t* p = list.data(); *p != 0;)
        {
            std::uint64_t h = 1469598103934665603ull;
            for (; *p != 0; ++p) h = (h ^ (std::uint64_t) *p) * 1099511628211ull;
            sum += h;
            ++p;
        }
        return sum;
    }
    return 0;
}
#else
std::uint64_t midiHardwareStamp() { return 0; }      // Mac e Linux avvisano da soli
#endif
