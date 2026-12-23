#pragma once
#include <juce_core/juce_core.h>
#include <vector>

// Crea un progetto Ableton Live (.als, per Live 12 oppure per Live 10 e successivi) con una traccia audio per ogni file esportato, partendo dalla struttura
// di un progetto vero (Resources/ableton12.xml e ableton10.xml, senza dati personali).
// Per Live 10 entrano solo le tracce audio: le MIDI restano file .mid accanto, da trascinare dentro.
// I file WAV devono stare nella stessa cartella del .als.
// Sicurezza: nessuna traccia armata e nessun ingresso audio, altrimenti aprendo il progetto il microfono
// potrebbe finire nelle casse. Se il controllo finale trova qualcosa di acceso il file non si scrive.
struct AlsWriter
{
    struct Note { double timeBeats, durBeats; int key, velocity; };
    struct TrackInfo
    {
        juce::String name, file;
        juce::int64 lengthSamples = 0;
        float volumeDb = 0.0f, pan = 0.0f;
        bool midi = false;
        std::vector<Note> notes;     // tracce MIDI
    };

    static bool write (const juce::File& als, const std::vector<TrackInfo>& tracks, double sampleRate,
                       double bpm, int sigNum, int sigDen, juce::String& error, bool live10 = false);
    // true se nessuna traccia puo far entrare un ingresso
    static bool isSafe (const juce::XmlElement& ableton);
};
