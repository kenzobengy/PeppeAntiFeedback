#!/bin/bash
# .deb (programma + VST3) e zip per le altre distribuzioni: pacchetti_linux.sh <cartella Release> <versione> <uscita>
set -e
REL=$1; VER=$2; OUT=$(realpath "$3"); HERE=$(cd "$(dirname "$0")/.." && pwd); ID=peppeantifeedback
ARCH=$(dpkg --print-architecture); CPU=$(uname -m)
W=$(mktemp -d); R=$W/deb
mkdir -p $R/usr/bin $R/usr/lib/vst3 $R/usr/share/applications $R/usr/share/doc/$ID $R/usr/share/icons/hicolor/512x512/apps $R/usr/share/icons/hicolor/128x128/apps $R/DEBIAN
install -m 755 "$REL/Standalone/PeppeAntiFeedback" $R/usr/bin/$ID
cp -r "$REL/VST3/PeppeAntiFeedback.vst3" $R/usr/lib/vst3/
strip $R/usr/bin/$ID $R/usr/lib/vst3/PeppeAntiFeedback.vst3/Contents/$CPU-linux/PeppeAntiFeedback.so
chmod -R u=rwX,go=rX $R/usr
python3 - "$HERE/Resources/icona.png" $R/usr/share/icons/hicolor $ID <<'P'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGBA")
for s in (512, 128): im.resize((s, s), Image.LANCZOS).save(f"{sys.argv[2]}/{s}x{s}/apps/{sys.argv[3]}.png")
P
cat > $R/usr/share/applications/$ID.desktop <<D
[Desktop Entry]
Type=Application
Name=Peppe AntiFeedback
GenericName=Feedback suppressor
GenericName[it]=Antilarsen
Comment=Removes microphone feedback
Comment[it]=Toglie il Larsen dai microfoni
Exec=$ID
Icon=$ID
Terminal=false
Categories=AudioVideo;Audio;
Keywords=feedback;larsen;microphone;VST3;
StartupWMClass=PeppeAntiFeedback
D
install -m 644 "$HERE/NOTE_TERZE_PARTI.txt" $R/usr/share/doc/$ID/copyright
cat > $R/DEBIAN/control <<D
Package: $ID
Version: $VER
Section: sound
Priority: optional
Architecture: $ARCH
Maintainer: Giuseppe Madonia <noreply@github.com>
Installed-Size: $(du -sk $R/usr | cut -f1)
Depends: libc6 (>= 2.35), libstdc++6 (>= 12), libasound2 | libasound2t64, libfreetype6, libfontconfig1, libx11-6, libxext6, libxrandr2, libxinerama1, libxcursor1
Recommends: pipewire-jack | libjack-jackd2-0 | libjack0
Description: Microphone feedback suppressor
 VST3 plugin and standalone program for live sound, with calibration
 profiles and automatic detection during the show.
D
dpkg-deb --root-owner-group --build $R "$OUT/PeppeAntiFeedback_V${VER}_Ubuntu_$ARCH.deb"
Z=$W/PeppeAntiFeedback; mkdir -p $Z; cp $R/usr/bin/$ID $Z/PeppeAntiFeedback; cp -r $R/usr/lib/vst3/PeppeAntiFeedback.vst3 $Z/; cp "$HERE/NOTE_TERZE_PARTI.txt" $Z/
(cd $W && zip -qr "$OUT/PeppeAntiFeedback_V${VER}_Linux_$CPU.zip" PeppeAntiFeedback)
rm -rf $W
