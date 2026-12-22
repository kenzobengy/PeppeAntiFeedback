#include "Touch.h"
#include <cstdlib>
// file a parte: i nomi di Windows non si mescolano con quelli di JUCE
#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #ifndef SM_MAXIMUMTOUCHES
  #define SM_MAXIMUMTOUCHES 95
 #endif
bool touchScreen() { return GetSystemMetrics (SM_MAXIMUMTOUCHES) > 0; }
#elif defined(__APPLE__)
bool touchScreen() { return false; }
#else
bool touchScreen() { return std::getenv ("PALCO_TOUCH") != nullptr; }
#endif
