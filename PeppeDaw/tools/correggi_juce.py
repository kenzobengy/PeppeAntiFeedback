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
