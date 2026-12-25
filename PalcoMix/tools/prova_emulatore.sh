#!/bin/bash
# installa l'app sull'emulatore, le passa un brano e lo fa suonare
set -x
P=com.peppe.palcodawmix
adb root; sleep 3; adb wait-for-device
adb install -r PalcoDawMix.apk || exit 1
adb logcat -c
adb shell am start -W -n $P/.MainActivity; sleep 6
adb exec-out screencap -p > foto_1_elenco.png
U=$(adb shell stat -c %u /data/data/$P | tr -d '\r')
adb shell mkdir -p /data/data/$P/cache/fuori
adb push prova.zip /data/data/$P/cache/fuori/prova.zip
adb shell chown -R $U:$U /data/data/$P/cache; adb shell restorecon -R /data/data/$P/cache
adb shell am start -W -a android.intent.action.VIEW -t application/zip -d content://$P.file/prova.zip -n $P/.MainActivity; sleep 10
adb exec-out screencap -p > foto_2_mix.png
adb shell uiautomator dump /sdcard/u.xml; adb pull /sdcard/u.xml .
python3 PalcoMix/tools/tocca.py Play; OK=$?
sleep 5
adb exec-out screencap -p > foto_3_play.png
adb shell dumpsys media.audio_flinger | grep -iE 'frames written|Total writes' | head
adb logcat -d > registro.txt
grep -E 'FATAL|UnsatisfiedLink|Uncaught' registro.txt && exit 1
adb shell ls -la /sdcard/Android/data/$P/files/Brani/prova0001
adb shell ls /sdcard/Android/data/$P/files/Brani/prova0001/t1.flac.pk || exit 1
exit $OK
