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
python3 PalcoMix/tools/tocca.py Timeline; sleep 4; adb exec-out screencap -p > foto_5b_timeline.png; adb shell input tap 1100 800; sleep 2; adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .; vivo; echo PASSATO; exit 0
