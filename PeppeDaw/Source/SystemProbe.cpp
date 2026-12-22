#include "SystemProbe.h"
#include <cstdlib>
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #ifndef SM_MAXIMUMTOUCHES
  #define SM_MAXIMUMTOUCHES 95
 #endif
bool SystemProbe::touchScreen() { return GetSystemMetrics (SM_MAXIMUMTOUCHES) > 0; }
SystemProbe SystemProbe::read()
{
    SystemProbe p;
    SYSTEM_POWER_STATUS s;
    if (GetSystemPowerStatus (&s))
    {
        if ((s.BatteryFlag & 128) == 0 && s.BatteryLifePercent <= 100) p.battery = s.BatteryLifePercent;
        p.plugged = s.ACLineStatus != 0;
    }
    MEMORYSTATUSEX m;
    m.dwLength = sizeof (m);
    if (GlobalMemoryStatusEx (&m)) p.freeMb = (long long) (m.ullAvailPhys / (1024 * 1024));
    return p;
}
#elif defined(__APPLE__)
bool SystemProbe::touchScreen() { return false; }
 #include <CoreFoundation/CoreFoundation.h>
 #include <IOKit/ps/IOPowerSources.h>
 #include <IOKit/ps/IOPSKeys.h>
 #include <mach/mach.h>
SystemProbe SystemProbe::read()
{
    SystemProbe p;
    if (CFTypeRef info = IOPSCopyPowerSourcesInfo())
    {
        if (CFArrayRef list = IOPSCopyPowerSourcesList (info))
        {
            for (CFIndex i = 0; i < CFArrayGetCount (list); ++i)
            {
                CFDictionaryRef d = IOPSGetPowerSourceDescription (info, CFArrayGetValueAtIndex (list, i));
                if (d == nullptr) continue;
                int cur = 0, max = 0;
                auto c = (CFNumberRef) CFDictionaryGetValue (d, CFSTR (kIOPSCurrentCapacityKey));
                auto m = (CFNumberRef) CFDictionaryGetValue (d, CFSTR (kIOPSMaxCapacityKey));
                if (c != nullptr && m != nullptr && CFNumberGetValue (c, kCFNumberIntType, &cur) && CFNumberGetValue (m, kCFNumberIntType, &max) && max > 0)
                    p.battery = cur * 100 / max;
                auto st = (CFStringRef) CFDictionaryGetValue (d, CFSTR (kIOPSPowerSourceStateKey));
                if (st != nullptr) p.plugged = CFStringCompare (st, CFSTR (kIOPSACPowerValue), 0) == kCFCompareEqualTo;
            }
            CFRelease (list);
        }
        CFRelease (info);
    }
    vm_statistics64_data_t vm;
    mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
    vm_size_t page = 0;
    const mach_port_t host = mach_host_self();
    if (host_page_size (host, &page) == KERN_SUCCESS
        && host_statistics64 (host, HOST_VM_INFO64, (host_info64_t) &vm, &n) == KERN_SUCCESS)
        p.freeMb = (long long) (((unsigned long long) vm.free_count + vm.inactive_count) * page / (1024 * 1024));
    mach_port_deallocate (mach_task_self(), host);
    return p;
}
#else
bool SystemProbe::touchScreen() { return std::getenv ("PALCO_TOUCH") != nullptr; }
SystemProbe SystemProbe::read() { return {}; }
#endif
