#!/bin/bash
cd PalcoMix/app/src/main/assets
case $1 in
 tinta) echo '<style>.mh{background:#5fbf83!important}</style>' >> index.html;;
 fermi) sed -i "s/s.style.transform=s.flat?/if(!s.flat)s.style.transform=s.flat?/" app.js;;
 muto) sed -i 's/tocca.py Timeline;/tocca.py Pausa; sleep 1; python3 PalcoMix\/tools\/tocca.py Timeline;/' ../../../../tools/prova_emulatore.sh;;
 verticale) echo '<style>.mh{background:linear-gradient(0deg,#5fbf83,#e2574c)!important}</style>' >> index.html;;
 nomeglio) echo '<style>.mt s,.mh s,.cur{will-change:auto!important}</style>' >> index.html;;
esac
git diff --stat
