# Brano finto per provare l'app sull'emulatore: due tracce, un effetto separato, suoni sintetici
import json, subprocess, sys, zipfile, tempfile
out = sys.argv[1]; d = tempfile.mkdtemp(); sec = 20
def flac(name, expr):
    subprocess.check_call(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', f'aevalsrc={expr}:s=48000:d={sec}', '-sample_fmt', 's32', '-bits_per_raw_sample', '24', f'{d}/{name}'])
flac('t0.flac', "0.1*sin(2*PI*440*t)*gt(mod(t\\,2)\\,1)|0.1*sin(2*PI*440*t)*gt(mod(t\\,2)\\,1)")
flac('t1.flac', "0.12*sin(2*PI*110*t)|0.06*sin(2*PI*110*t)")
flac('e0_1.flac', "0.05*sin(2*PI*440*t)|0.04*sin(2*PI*441*t)")
j = dict(palco=1, id='prova0001', titolo='Brano di prova', progetto='Prova', frequenza=48000.0, inizio=0, durata=48000 * sec, guadagno=4.0, bpm=97.0, battuta='4/4', master=0.0, parti=1,
         marker=[dict(nome='Ritornello', pos=48000 * 8)],
         tracce=[dict(id=0, nome='Voce', colore='#5fa8dc', tipo='voce', file='t0.flac', volume=0.0, pan=0.0, mute=False, solo=False, stampati='EQ', mono=True, mandate=[dict(fx=1, db=-10.0, pre=False, file='e0_1.flac')]),
                 dict(id=1, nome='Basso', colore='#dba14b', tipo='basso', file='t1.flac', volume=-3.0, pan=0.2, mute=False, solo=False, stampati='', mono=False, mandate=[])],
         effetti=[dict(id=1, nome='Raum', plugin='Raum', volume=0.0, pan=0.0, mute=False)])
with zipfile.ZipFile(out, 'w', zipfile.ZIP_STORED) as z:
    z.writestr('brano.json', json.dumps(j), zipfile.ZIP_DEFLATED)
    for f in ('e0_1.flac', 't0.flac', 't1.flac'): z.write(f'{d}/{f}', f)
