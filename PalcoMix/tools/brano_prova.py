# Brano finto per provare l'app sull'emulatore: due tracce, un effetto separato, suoni sintetici
import json, subprocess, sys, zipfile, tempfile
out = sys.argv[1]; d = tempfile.mkdtemp(); sec = 20
def flac(name, expr):
    subprocess.check_call(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', f'aevalsrc={expr}:s=48000:d={sec}', '-sample_fmt', 's32', '-bits_per_raw_sample', '24', f'{d}/{name}'])
flac('t0.flac', "0.1*sin(2*PI*440*t)*gt(mod(t\\,2)\\,1)|0.1*sin(2*PI*440*t)*gt(mod(t\\,2)\\,1)")
flac('t1.flac', "0.12*sin(2*PI*110*t)|0.06*sin(2*PI*110*t)")
flac('e0_1.flac', "0.05*sin(2*PI*440*t)|0.04*sin(2*PI*441*t)")
j = dict(palco=2, id='prova0001', titolo='Brano di prova', progetto='Prova', frequenza=48000.0, inizio=0, durata=48000 * sec, guadagno=4.0, bpm=97.0, battuta='4/4', master=0.0, parti=1,
         marker=[dict(nome='Ritornello', pos=48000 * 8)],
         tracce=[dict(id=0, nome='Voce', colore='#5fa8dc', tipo='voce', file='t0.flac', volume=0.0, pan=0.0, mute=False, solo=False, stampati='EQ', mono=True, mandate=[dict(fx=1, db=-10.0, pre=False, file='e0_1.flac'), dict(fx=2, db=-8.0, pre=True)], catena=[dict(k='dyn', on=1, q=50, mix=100, out=0, gate=1, gofs=0, grange=-12, ghold=180, grel=250, lev=1, ldown=5, lup=0, comp=1, thr=2, ratio=3, atk=8, rel=120, lim=1, ceil=-1, level=-20, floor=-60, preset='Voce'), dict(k='wide', on=1, width=140, mono=0, bass=1, freq=120, preset='')]),
                 dict(id=1, nome='Basso', colore='#dba14b', tipo='basso', file='t1.flac', volume=-3.0, pan=0.2, mute=False, solo=False, stampati='', mono=False, mandate=[], catena=[dict(k='amp', on=1, nam='A2.nam', ir='', full=0, cab=1, gain=5, bass=5, middle=5, treble=5, volume=5, preset='Neutro')])],
         effetti=[dict(id=1, nome='Raum', plugin='Raum', volume=0.0, pan=0.0, mute=False), dict(id=2, nome='Eco', plugin='', volume=0.0, pan=0.0, mute=False, vivo=True, catena=[dict(k='echo', on=1, mix=100, fb=30, ms=375, sync=3, beats=0.5, ping=1, duck=60, low=250, high=4500, throw=0, preset='Voce')])])
with zipfile.ZipFile(out, 'w', zipfile.ZIP_STORED) as z:
    z.writestr('brano.json', json.dumps(j), zipfile.ZIP_DEFLATED)
    for f in ('e0_1.flac', 't0.flac', 't1.flac'): z.write(f'{d}/{f}', f)
