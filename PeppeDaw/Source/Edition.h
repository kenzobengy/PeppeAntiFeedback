#pragma once
// Quale programma si sta compilando: PalcoDaw Lite completo, oppure la StudioFree (solo lo Studio).
// Sono due programmi separati: nome, impostazioni e cartelle diversi.
#if PALCO_STUDIO_FREE
 #define APP_NAME "PalcoDawLite - StudioFree"
 #define APP_DATA "PalcoDawLite-StudioFree"
#else
 #define PALCO_STUDIO_FREE 0
 #define APP_NAME "PalcoDaw Lite"
 #define APP_DATA "PalcoDawLite"
#endif
