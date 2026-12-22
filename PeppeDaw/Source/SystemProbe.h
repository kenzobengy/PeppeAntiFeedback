#pragma once
// Stato del computer: batteria e memoria (senza JUCE, per non mescolare i nomi di sistema)
struct SystemProbe
{
    int battery = -1;        // percento, -1 = non c'e o non si sa
    bool plugged = true;     // collegato alla corrente
    long long freeMb = -1;   // memoria libera, -1 = non si sa
    static SystemProbe read();
    static bool touchScreen();   // schermo tattile (tablet Windows)
};
