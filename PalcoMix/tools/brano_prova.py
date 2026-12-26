# Brano finto per provare l'app sull'emulatore: tre tracce (una suonata da un SF2), un effetto separato, suoni sintetici
import json, subprocess, sys, zipfile, tempfile
out = sys.argv[1]; d = tempfile.mkdtemp(); sec = 20
def flac(name, expr):
    subprocess.check_call(['ffmpeg', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', f'aevalsrc={expr}:s=48000:d={sec}', '-sample_fmt', 's32', '-bits_per_raw_sample', '24', f'{d}/{name}'])
flac('t0.flac', "0.1*sin(2*PI*440*t)*gt(mod(t\\,2)\\,1)|0.1*sin(2*PI*440*t)*gt(mod(t\\,2)\\,1)")
flac('t1.flac', "0.12*sin(2*PI*110*t)|0.06*sin(2*PI*110*t)")
flac('t2.flac', "0.05*sin(2*PI*220*t)|0.05*sin(2*PI*220*t)")
flac('e0_1.flac', "0.05*sin(2*PI*440*t)|0.04*sin(2*PI*441*t)")
# un SF2 minimo: due suoni, uno rotondo e uno brillante, dalla stessa forma
import struct, math
def sf2(path):
    sr, f0, n = 48000, 480, 4800                                    # 100 campioni a ciclo: nota 71 circa
    def wave(h): return b''.join(struct.pack('<h', int(9000 * sum(math.sin(2 * math.pi * f0 * k * i / sr) / k for k in range(1, h + 1)))) for i in range(n)) + b'\0' * 92
    smpl = wave(1) + wave(6); one = n + 46
    ck = lambda t, d: t + struct.pack('<I', len(d)) + d + (b'\0' if len(d) & 1 else b'')
    nm = lambda x: x.encode().ljust(20, b'\0')
    phdr = b''.join(nm(x) + struct.pack('<HHHIII', p, 0, b, 0, 0, 0) for x, p, b in (('Rotondo', 0, 0), ('Brillante', 1, 1), ('EOP', 0, 2)))
    pbag = struct.pack('<HHHHHH', 0, 0, 1, 0, 2, 0); pgen = struct.pack('<HHHHHH', 41, 0, 41, 1, 0, 0)
    inst = b''.join(nm(x) + struct.pack('<H', b) for x, b in (('A', 0), ('B', 1), ('EOI', 2)))
    ibag = struct.pack('<HHHHHH', 0, 0, 2, 0, 4, 0); igen = struct.pack('<HHHHHHHHHH', 54, 1, 53, 0, 54, 1, 53, 1, 0, 0)
    shdr = b''.join(nm(x) + struct.pack('<IIIIIBbHH', a, a + n, a + 100, a + 4700, sr, 71, 0, 0, 1) for x, a in (('A', 0), ('B', one))) + nm('EOS') + b'\0' * 26
    info = ck(b'ifil', struct.pack('<HH', 2, 1)) + ck(b'isng', b'EMU8000\0') + ck(b'INAM', b'Prova\0')
    pdta = b''.join(ck(t, d) for t, d in ((b'phdr', phdr), (b'pbag', pbag), (b'pmod', b'\0' * 10), (b'pgen', pgen), (b'inst', inst), (b'ibag', ibag), (b'imod', b'\0' * 10), (b'igen', igen), (b'shdr', shdr)))
    body = b'sfbk' + ck(b'LIST', b'INFO' + info) + ck(b'LIST', b'sdta' + ck(b'smpl', smpl)) + ck(b'LIST', b'pdta' + pdta)
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', len(body)) + body)
sf2(f'{d}/s0.sf2')
with open(f'{d}/t2.note', 'w') as o:
    for k in range(sec * 2 - 1): o.write(f'{k * 24000} 144 {60 + k % 5 * 2} {90 if k % 4 else 12}\n{k * 24000 + 18000} 128 {60 + k % 5 * 2} 0\n')
j = dict(palco=3, id='prova0001', titolo='Brano di prova', progetto='Prova', frequenza=48000.0, inizio=0, durata=48000 * sec, guadagno=4.0, bpm=97.0, battuta='4/4', master=0.0, parti=1,
         marker=[dict(nome='Ritornello', pos=48000 * 8)],
         tracce=[dict(id=0, nome='Voce', colore='#5fa8dc', tipo='voce', file='t0.flac', volume=0.0, pan=0.0, mute=False, solo=False, stampati='', mono=True, mandate=[dict(fx=1, db=-10.0, pre=False, file='e0_1.flac'), dict(fx=2, db=-8.0, pre=True)], catena=[dict(k='eq', on=1, lo=0, mi=0, hi=0, mf=1000, adv=1, b=[dict(on=1, t=0, f=90, g=0, q=.7, s=24), dict(on=1, t=1, f=900, g=4, q=1.2, s=12), dict(on=0, t=1, f=1000, g=0, q=1, s=12), dict(on=0, t=1, f=4000, g=0, q=1, s=12), dict(on=0, t=2, f=12000, g=0, q=.7, s=12)]), dict(k='dyn', on=1, q=50, mix=100, out=0, gate=1, gofs=0, grange=-12, ghold=180, grel=250, lev=1, ldown=5, lup=0, comp=1, thr=2, ratio=3, atk=8, rel=120, lim=1, ceil=-1, level=-20, floor=-60, preset='Voce'), dict(k='wide', on=1, width=140, mono=0, bass=1, freq=120, preset='')]),
                 dict(id=1, nome='Basso', colore='#dba14b', tipo='basso', file='t1.flac', volume=-3.0, pan=0.2, mute=False, solo=False, stampati='', mono=False, mandate=[], catena=[dict(k='amp', on=1, nam='A2.nam', ir='', full=0, cab=1, gain=5, bass=5, middle=5, treble=5, volume=5, preset='Neutro')]),
                 dict(id=2, nome='Tastiera', colore='#5fbf83', tipo='tastiera', file='t2.flac', volume=-6.0, pan=0.0, mute=False, solo=False, stampati='', mono=False, mandate=[], midi=dict(note='t2.note', sf2='Prova.sf2', zip='s0.sf2', banco=0, suono=0, volume=0.0, attacco=0.0, rilascio=100.0, trasponi=0.0, soglia=1.0, doppi=0.0))],
         effetti=[dict(id=1, nome='Raum', plugin='Raum', volume=0.0, pan=0.0, mute=False), dict(id=2, nome='Eco', plugin='', volume=0.0, pan=0.0, mute=False, vivo=True, catena=[dict(k='echo', on=1, mix=100, fb=30, ms=375, sync=3, beats=0.5, ping=1, duck=60, low=250, high=4500, throw=0, preset='Voce')])])
with zipfile.ZipFile(out, 'w', zipfile.ZIP_STORED) as z:
    z.writestr('brano.json', json.dumps(j), zipfile.ZIP_DEFLATED)
    for f in ('s0.sf2', 't2.note'): z.write(f'{d}/{f}', f, zipfile.ZIP_DEFLATED)
    for f in ('e0_1.flac', 't0.flac', 't1.flac', 't2.flac'): z.write(f'{d}/{f}', f)
