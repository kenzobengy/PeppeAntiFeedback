#!/bin/bash
# installa l'app sull'emulatore, le passa un brano e lo fa suonare
set -x
P=com.peppe.palcodawmix
adb root; sleep 3; adb wait-for-device
adb install -r PalcoDawMix.apk || exit 1
adb logcat -c
(adb logcat > registro_vivo.txt 2>&1 &)
vivo() { adb get-state >/dev/null 2>&1 || { echo 'emulatore fermo'; tail -c 60000 registro_vivo.txt | grep -vE 'Bluetooth|bt_' | tail -150; exit 1; }; }
adb shell am start -W -n $P/.MainActivity; sleep 6
adb exec-out screencap -p > foto_1_elenco.png
U=$(adb shell stat -c %u /data/data/$P | tr -d '\r')
adb shell mkdir -p /data/data/$P/cache/fuori
adb push prova.zip /data/data/$P/cache/fuori/prova.zip
adb shell chown -R $U:$U /data/data/$P/cache; adb shell restorecon -R /data/data/$P/cache
# il suono NAM entra dalla porta vera, come un file mandato all'app
adb push NeuralAmpModelerCore/example_models/A2.nam /data/data/$P/cache/fuori/A2.nam; adb shell chown -R $U:$U /data/data/$P/cache; adb shell restorecon -R /data/data/$P/cache
adb shell am start -W -a android.intent.action.VIEW -t application/octet-stream -d content://$P.file/A2.nam -n $P/.MainActivity; sleep 5
adb shell am start -W -a android.intent.action.VIEW -t application/zip -d content://$P.file/prova.zip -n $P/.MainActivity; sleep 10
adb exec-out screencap -p > foto_2_mix.png
for k in 1 2 3; do adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .; grep -q 'Play' u.xml && break; sleep 3; done
head -c 3000 u.xml
python3 PalcoMix/tools/tocca.py Play; OK=$?
if [ $OK != 0 ]; then W=$(adb shell wm size | grep -oE '[0-9]+x[0-9]+' | tail -1); adb shell input tap $((${W%x*} - 976)) 108; fi
sleep 5
adb exec-out screencap -p > foto_3_play.png
python3 PalcoMix/tools/tocca.py 'Basso'; sleep 6; adb exec-out screencap -p > foto_5_ampli.png; adb shell input keyevent BACK; sleep 1; adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .
adb shell dumpsys media.audio_flinger | grep -E 'Total writes: [1-9]' || exit 1
# Lettore SF2: si cambia suono e la traccia va rifatta dalle note
g() { adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .; }
python3 PalcoMix/tools/tocca.py 'Tastiera'; sleep 5; g; adb exec-out screencap -p > foto_a0_traccia.png; cp u.xml u_traccia.xml; python3 PalcoMix/tools/tocca.py 'Suono'; for k in 1 2 3 4; do sleep 3; g; grep -q 'Brillante' u.xml && break; done
adb exec-out screencap -p > foto_a_suono.png; python3 PalcoMix/tools/tocca.py 'Brillante 2' || python3 PalcoMix/tools/tocca.py 'Brillante'; for k in 1 2 3 4 5 6; do sleep 3; adb logcat -d | grep -q palcomix-sf2 && break; done
adb exec-out screencap -p > foto_b_brillante.png; adb logcat -d | grep "palcomix-sf2: t2 ''" || { head -c 6000 u.xml; exit 1; }
adb shell input keyevent BACK; sleep 1; g; python3 PalcoMix/tools/tocca.py 'Menu'; sleep 2; g; python3 PalcoMix/tools/tocca.py 'Uscita audio...'; sleep 3; adb exec-out screencap -p > foto_c_uscita.png; g; grep -q 'Automatica' u.xml || { head -c 6000 u.xml; exit 1; }; adb shell input keyevent BACK; sleep 1; g; vivo
python3 PalcoMix/tools/tocca.py Timeline; sleep 4; adb exec-out screencap -p > foto_5b_timeline.png; adb shell input tap 1100 800; sleep 2; adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .; vivo; python3 PalcoMix/tools/tocca.py Dividi; sleep 3; adb exec-out screencap -p > foto_6_timeline.png; adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .; python3 PalcoMix/tools/tocca.py Livella; sleep 6; adb exec-out screencap -p > foto_7_livella.png; adb shell input keyevent BACK; sleep 1; adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .
vivo
# Pulisci: opzioni, ascolto delle tracce, prova di 15 secondi, pulizia vera
u() { adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .; }
python3 PalcoMix/tools/tocca.py 'Opzioni di Pulisci'; for k in 1 2 3 4 5 6; do sleep 5; u; grep -q 'Ascolta 15 secondi' u.xml && break; done
python3 PalcoMix/tools/tocca.py 'Ascolta 15 secondi'; sleep 12; adb exec-out screencap -p > foto_8_pulisci.png; u; python3 PalcoMix/tools/tocca.py Ferma; sleep 2; u; python3 PalcoMix/tools/tocca.py 'Pulisci la traccia'
vivo
for k in $(seq 1 20); do sleep 5; adb logcat -d | grep -q palcomix-pulisci && break; done; sleep 2; adb exec-out screencap -p > foto_9_pulita.png
adb logcat -d | grep palcomix-pulisci || exit 1
adb shell ls -la /sdcard/Android/data/$P/files/Brani/prova0001 | grep -E 'flac.p1_[0-9]+$' || exit 1
u
python3 PalcoMix/tools/tocca.py Esporta; sleep 3
adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .
python3 PalcoMix/tools/tocca.py Esporta; sleep 12
adb exec-out screencap -p > foto_4_esporta.png
adb shell 'ls -la "/sdcard/Music/PalcoDaw Mix/"'
adb pull "/sdcard/Music/PalcoDaw Mix/Brano di prova.mp3" mix.mp3 && ffprobe -v error -show_entries format=duration,bit_rate mix.mp3 || exit 1
adb logcat -d > registro.txt
grep -E 'palcomix-ampli: t1 1 (due|uno)' registro.txt || exit 1
grep -E 'CONSOLE|palcodawmix' registro.txt | grep -v ActivityTask | tail -30
# solo gli errori della nostra app: nell'emulatore ne fanno anche i programmi di Google
N=$(grep -oE 'Start proc [0-9]+:com.peppe.palcodawmix/' registro.txt | grep -oE '[0-9]+' | sort -u | tr '\n' '|' | sed 's/|$//')
[ -n "$N" ] || N=$(adb shell pidof $P | tr -d '\r' | tr ' ' '|')
awk -v n="^($N)$" '$3 ~ n' registro.txt | grep -E 'FATAL EXCEPTION|libpalcomix.*not found|Uncaught|SyntaxError|TypeError' && exit 1
adb shell ls -la /sdcard/Android/data/$P/files/Brani/prova0001
adb shell ls /sdcard/Android/data/$P/files/Brani/prova0001/t1.flac.pk || exit 1
exit 0
