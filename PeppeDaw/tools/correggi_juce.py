# Correzione di JUCE per PalcoDaw Lite (si applica prima di compilare).
# Mac: come Ableton e Logic, non si manda ai plugin VST3 la "scala dello schermo"
# (sul Mac la gestisce macOS). Alcuni plugin, es. Gateway, ricevendola si disegnano
# a meta' dentro un riquadro colorato. Si manda solo se l'utente sceglie un'altra scala.
import sys, pathlib
p = pathlib.Path(sys.argv[1]) / "modules/juce_audio_processors/format_types/juce_VST3PluginFormat.cpp"
s = p.read_text()
old = "[[maybe_unused]] const auto result = scaleInterface->setContentScaleFactor ((IPlugViewContentScaleSupport::ScaleFactor) getEffectiveScale());"
new = """#if JUCE_MAC
            if (userScaleFactor == 1.0f) return;   // PalcoDaw: sul Mac la scala la gestisce macOS
           #endif
            [[maybe_unused]] const auto result = scaleInterface->setContentScaleFactor ((IPlugViewContentScaleSupport::ScaleFactor) getEffectiveScale());"""
if "PalcoDaw: sul Mac" in s:
    print("JUCE gia corretto")
elif old in s:
    p.write_text(s.replace(old, new, 1)); print("JUCE corretto")
else:
    sys.exit("Correzione JUCE: testo non trovato")

# Linux: se un plugin viene chiuso mentre il suo evento e gia in lista, non va piu chiamato
# (senza questa correzione, chiudendo un progetto con plugin VST3 il programma si bloccava).
p = pathlib.Path(sys.argv[1]) / "modules/juce_events/native/juce_Messaging_linux.cpp"
s = p.read_text()
old = """        for (auto& fn : callbackStorage)
            (*fn)();
"""
new = """        for (auto& fn : callbackStorage)
            if (fn.use_count() > 1)     // PalcoDaw: solo quelli ancora registrati
                (*fn)();
"""
if "PalcoDaw: solo quelli" in s:
    print("JUCE (Linux) gia corretto")
elif old in s:
    p.write_text(s.replace(old, new, 1)); print("JUCE (Linux) corretto")
else:
    sys.exit("Correzione JUCE per Linux: testo non trovato")

# Linux: molti plugin LV2 risultavano tutti "Plugin" generici (strumenti compresi), perche il tipo
# si leggeva solo se sul computer c'erano le specifiche LV2. Qui si legge dal plugin stesso.
p = pathlib.Path(sys.argv[1]) / "modules/juce_audio_processors/format_types/juce_LV2PluginFormat.cpp"
s = p.read_text()
old = """        result.isInstrument     = isInstrument;
"""
new = """        result.isInstrument     = isInstrument;

        // PalcoDaw: tipo dichiarato dal plugin
        for (const auto* node : wrapped.getValue (world->newUri ("http://www.w3.org/1999/02/22-rdf-syntax-ns#type").get()))
        {
            const String type { CharPointer_UTF8 { lilv_node_as_string (node) } };
            if (! type.startsWith ("http://lv2plug.in/ns/lv2core#")) continue;
            const auto kind = type.fromLastOccurrenceOf ("#", false, false).upToLastOccurrenceOf ("Plugin", false, false);
            if (kind == "Instrument") result.isInstrument = true;
            if (kind.isNotEmpty() && (result.category.isEmpty() || result.category == "Plugin")) result.category = kind;
        }
"""
if "PalcoDaw: tipo dichiarato" in s:
    print("JUCE (LV2) gia corretto")
elif old in s:
    p.write_text(s.replace(old, new, 1)); print("JUCE (LV2) corretto")
else:
    sys.exit("Correzione JUCE per LV2: testo non trovato")

# Mac: quando ingresso e uscita sono due schede separate (succede anche con molti adattatori USB) JUCE le tiene insieme
# con un margine cosi stretto che un plugin pesante fa saltare ogni blocco. Un blocco in piu di margine.
p = pathlib.Path(sys.argv[1]) / "modules/juce_audio_devices/native/juce_CoreAudio_mac.cpp"
s = p.read_text()
old = "        targetLatency = bufferSize;\n"
new = "        targetLatency = bufferSize * 2;      // PalcoDaw: un blocco di margine in piu\n"
if "PalcoDaw: un blocco" in s:
    print("JUCE (schede separate) gia corretto")
elif s.count(old) == 1:
    p.write_text(s.replace(old, new, 1)); print("JUCE (schede separate) corretto")
else:
    sys.exit("Correzione JUCE per schede separate: testo non trovato")
