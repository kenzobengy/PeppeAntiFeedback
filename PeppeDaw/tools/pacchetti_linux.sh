#!/bin/bash
# Crea .deb e AppImage della StudioFree: pacchetti_linux.sh <programma> <versione> <cartella d'uscita> [appimagetool]
set -e
BIN=$1; VER=$2; OUT=$(realpath "$3"); TOOL=$4
HERE=$(cd "$(dirname "$0")/.." && pwd)
ID=palcodawlite-studiofree
ARCH=$(dpkg --print-architecture); CPU=$(uname -m)
W=$(mktemp -d)
R=$W/deb
mkdir -p $R/usr/bin $R/usr/share/applications $R/usr/share/mime/packages $R/usr/share/doc/$ID $R/usr/share/icons/hicolor/512x512/apps $R/usr/share/icons/hicolor/128x128/apps $R/DEBIAN
install -m 755 "$BIN" $R/usr/bin/$ID
strip $R/usr/bin/$ID
python3 - "$HERE/Resources/icona.png" $R/usr/share/icons/hicolor $ID <<'P'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGBA")
for s in (512, 128): im.resize((s, s), Image.LANCZOS).save(f"{sys.argv[2]}/{s}x{s}/apps/{sys.argv[3]}.png")
P
cat > $R/usr/share/applications/$ID.desktop <<D
[Desktop Entry]
Type=Application
Name=PalcoDawLite - StudioFree
GenericName=Digital audio workstation
GenericName[it]=Studio di registrazione
Comment=A light DAW to record, edit and mix
Comment[it]=Daw leggera per registrare, montare e mixare
Exec=$ID %f
Icon=$ID
Terminal=false
Categories=AudioVideo;Audio;Sequencer;Midi;Recorder;
MimeType=application/x-palcodaw;
Keywords=DAW;recording;multitrack;MIDI;mixer;VST3;LV2;
StartupWMClass=PalcoDawLite - StudioFree
D
cat > $R/usr/share/mime/packages/$ID.xml <<D
<?xml version="1.0" encoding="UTF-8"?>
<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">
  <mime-type type="application/x-palcodaw">
    <comment>PalcoDaw project</comment>
    <comment xml:lang="it">Progetto PalcoDaw</comment>
    <sub-class-of type="application/json"/>
    <glob pattern="*.pdaw" weight="80"/>
  </mime-type>
</mime-info>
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
Description: Light DAW to record, edit and mix (StudioFree)
 Multitrack audio and MIDI recording, note editor, mixer with VST3, LV2 and
 LADSPA plugins, built-in EQ, export to WAV, MP3 and Ableton Live 12.
D
F=$OUT/PalcoDawLite-StudioFree_V${VER}_Ubuntu_$ARCH.deb
dpkg-deb --root-owner-group --build $R "$F"
if [ -n "$TOOL" ]; then
  A=$W/AppDir
  mkdir -p $A; cp -r $R/usr $A/usr
  cp $R/usr/share/applications/$ID.desktop $A/; cp $R/usr/share/icons/hicolor/512x512/apps/$ID.png $A/; ln -s $ID.png $A/.DirIcon
  # la ricerca dei plugin rilancia il programma: con l'AppImage aperta il percorso interno resta valido
  printf '#!/bin/sh\nexec "$(dirname "$(readlink -f "$0")")/usr/bin/%s" "$@"\n' $ID > $A/AppRun; chmod +x $A/AppRun
  ARCH=$CPU "$TOOL" --appimage-extract-and-run --no-appstream $A "$OUT/PalcoDawLite-StudioFree_V${VER}_Linux_$CPU.AppImage"
fi
rm -rf $W
